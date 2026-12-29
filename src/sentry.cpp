/************************************************************************************
 *
 * The Seven Spells Of Destruction
 *
 * Copyright 1993,2001,2023 Craig Edwards <brain@ssod.org>
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 ************************************************************************************/

#include <mutex>
#include <chrono>
#include <fstream>
#include <memory>
#include <optional>
#include <unordered_set>
#include <utility>
#include <dpp/dpp.h>
#include <ssod/sentry.h>
#include <ssod/config.h>
#include <fmt/format.h>
#include <sentry.h>

namespace sentry {

class transaction_context {
public:
	const std::string name;
	const std::string operation;

	transaction_context(const std::string& name, const std::string& operation) : name(name), operation(operation)
	{
	}
};

struct transaction_user {
	std::string id;
	std::string username;
	std::string guild_id;
};

struct transaction_state {
	sentry_transaction_t* native{nullptr};
	std::optional<transaction_user> user;
	size_t active_spans{0};
	bool closing{false};
	bool root{false};
};

struct span_state {
	sentry_span_t* native{nullptr};
	std::shared_ptr<transaction_state> parent;
};

struct runtime_state {
	std::mutex mutex;
	bool initialised{false};
	transaction_ptr root_transaction;
	std::string root_trace_header;
	std::unordered_set<std::shared_ptr<transaction_state>> transactions;
	std::unordered_set<std::shared_ptr<span_state>> spans;
};

/**
 * @brief Obtain the process-lifetime Sentry runtime.
 *
 * Retained until process exit so outstanding handles can safely
 * be destroyed even during static object destruction.
 */
static runtime_state& runtime()
{
	static auto* instance = new runtime_state();
	return *instance;
}

/**
 * @brief Construct a Sentry user object using the original schema.
 */
static sentry_value_t make_user_value(const transaction_user& user)
{
	sentry_value_t u = sentry_value_new_object();
	sentry_value_set_by_key(u, "id", sentry_value_new_string(user.id.c_str()));
	sentry_value_set_by_key(u, "username", sentry_value_new_string(user.username.c_str()));
	sentry_value_set_by_key(u, "guild_id", sentry_value_new_string(user.guild_id.c_str()));
	return u;
}

/**
 * @brief Finish a transaction once its outstanding spans have completed.
 *
 * The runtime mutex must be held by the caller.
 */
static void finish_transaction_locked(std::shared_ptr<transaction_state> state)
{
	if (!state || !state->native || !state->closing || state->active_spans != 0) {
		return;
	}

	if (state->user) {
		sentry_set_user(make_user_value(*state->user));
	}

	sentry_transaction_finish(std::exchange(state->native, nullptr));

	if (state->user) {
		sentry_remove_user();
		state->user.reset();
	}

	runtime().transactions.erase(state);
}

/**
 * @brief Request completion of a transaction.
 *
 * The runtime mutex must be held by the caller.
 */
static void end_transaction_locked(std::shared_ptr<transaction_state> state, bool shutdown = false)
{
	if (!state || !state->native || (state->root && !shutdown)) {
		return;
	}

	state->closing = true;
	finish_transaction_locked(state);
}

/**
 * @brief Finish a span and release its parent transaction.
 *
 * The runtime mutex must be held by the caller.
 */
static void end_span_locked(std::shared_ptr<span_state> state)
{
	if (!state || !state->native) {
		return;
	}

	sentry_span_finish(std::exchange(state->native, nullptr));

	auto parent = std::move(state->parent);

	runtime().spans.erase(state);

	if (parent) {
		--parent->active_spans;
		finish_transaction_locked(parent);
	}
}

class transaction {
public:
	const std::shared_ptr<transaction_state> state;

	explicit transaction(std::shared_ptr<transaction_state> state) : state(std::move(state))
	{
	}

	transaction(const transaction&) = delete;
	transaction& operator=(const transaction&) = delete;

	~transaction()
	{
		std::lock_guard lock(runtime().mutex);
		end_transaction_locked(state);
	}
};

class span_handle {
public:
	const std::shared_ptr<span_state> state;

	explicit span_handle(std::shared_ptr<span_state> state) : state(std::move(state))
	{
	}

	span_handle(const span_handle&) = delete;
	span_handle& operator=(const span_handle&) = delete;

	~span_handle()
	{
		std::lock_guard lock(runtime().mutex);
		end_span_locked(state);
	}
};

void custom_transport(sentry_envelope_t *envelope, void *state)
{
	size_t size_out{0};
	char *env_str = sentry_envelope_serialize(envelope, &size_out);
	std::ofstream envelope_file;
	envelope_file.open(fmt::format("/tmp/.sentry_envelope_{}.json", dpp::utility::time_f()), std::ios::out);
	envelope_file << env_str;
	envelope_file.close();
	sentry_free(env_str);
	sentry_envelope_free(envelope);
}

/**
 * @brief Obtain the propagation header of the process root.
 */
static void collect_trace_header(const char* key, const char* value, void* userdata) noexcept
{
	if (key && value && std::string_view(key) == "sentry-trace") {
		auto* header = static_cast<std::string*>(userdata);
		try {
			*header = value;
		} catch (...) {
			header->clear();
		}
	}
}

/**
 * @brief Start a native transaction using a fresh native context.
 *
 * The runtime mutex must be held by the caller.
 */
static bool start_transaction_locked(const std::shared_ptr<transaction_state>& state, const context_ptr& context)
{
	auto& rt = runtime();

	if (!rt.initialised || !context) {
		return false;
	}

	rt.transactions.insert(state);

	auto* native_context = sentry_transaction_context_new(context->name.c_str(), context->operation.c_str());

	if (!native_context) {
		rt.transactions.erase(state);
		return false;
	}

	if (!state->root) {
		sentry_transaction_context_update_from_header(native_context, "sentry-trace", rt.root_trace_header.c_str());
		sentry_transaction_context_remove_sampled(native_context);
	}

	state->native = sentry_transaction_start(native_context, sentry_value_new_null());

	if (!state->native) {
		rt.transactions.erase(state);
		return false;
	}

	return true;
}

bool init(dpp::cluster& creator)
{
	auto& rt = runtime();

	auto root_context = register_transaction_type("Seven Spells", "process");
	auto root_state = std::make_shared<transaction_state>();
	auto root_handle = std::make_shared<transaction>(root_state);

	root_state->root = true;

	std::lock_guard lock(rt.mutex);

	if (rt.initialised) {
		return true;
	}

	std::string dsn = config::get("sentry_dsn");
	std::string env = config::get("environment");
	double sample_rate = config::get("sentry_sample_rate").get<double>();

	sentry_options_t* options = sentry_options_new();

	if (!options) {
		return false;
	}

	sentry_options_set_handler_path(options, "/usr/local/bin/crashpad_handler");
	sentry_options_set_dsn(options, dsn.c_str());
	sentry_options_set_database_path(options, ".sentry-native");
	sentry_options_set_release(options, SSOD_VERSION.data());
	sentry_options_set_debug(options, 0);
	sentry_options_set_environment(options, env.c_str());
	sentry_options_set_traces_sample_rate(options, sample_rate);

	sentry_transport_t* transport = sentry_transport_new(custom_transport);

	if (!transport) {
		sentry_options_free(options);
		return false;
	}

	sentry_transport_set_state(transport, nullptr);
	sentry_options_set_transport(options, transport);

	if (sentry_init(options) != 0) {
		return false;
	}

	rt.initialised = true;

	sentry_set_tag("cluster", std::to_string(creator.cluster_id).c_str());

	if (!start_transaction_locked(root_state, root_context)) {
		rt.initialised = false;
		sentry_close();
		return false;
	}

	rt.root_trace_header.clear();

	sentry_transaction_iter_headers(root_state->native, collect_trace_header, &rt.root_trace_header);

	if (rt.root_trace_header.empty()) {
		end_transaction_locked(root_state, true);
		rt.initialised = false;
		sentry_close();
		return false;
	}

	rt.root_transaction = root_handle;

	return true;
}

context_ptr register_transaction_type(const std::string& transaction_name, const std::string& transaction_operation)
{
	return std::make_shared<const transaction_context>(transaction_name, transaction_operation);
}

transaction_ptr start_transaction(const context_ptr& tx_ctx)
{
	if (!tx_ctx) {
		return nullptr;
	}

	auto state = std::make_shared<transaction_state>();
	auto handle = std::make_shared<transaction>(state);

	bool started{false};

	{
		std::lock_guard lock(runtime().mutex);
		started = start_transaction_locked(state, tx_ctx);
	}

	return started ? handle : nullptr;
}

transaction_ptr make_new_transaction(const std::string& command)
{
	return start_transaction(register_transaction_type(command, "interaction.response.create"));
}

transaction_ptr get_root_transaction()
{
	auto& rt = runtime();
	std::lock_guard lock(rt.mutex);
	return rt.root_transaction;
}

void end_transaction(const transaction_ptr& tx)
{
	if (tx) {
		std::lock_guard lock(runtime().mutex);
		end_transaction_locked(tx->state);
	}
}

/**
 * @brief Start a native span belonging to the specified transaction.
 *
 * The runtime mutex must be held by the caller.
 */
static bool start_span_locked(const std::shared_ptr<span_state>& state, const transaction_ptr& tx, const std::string& query, const std::string& op)
{
	auto& rt = runtime();

	if (!rt.initialised || !tx || !tx->state->native || tx->state->closing) {
		return false;
	}

	rt.spans.insert(state);

	state->native = sentry_transaction_start_child(tx->state->native, op.c_str(), query.c_str());

	if (!state->native) {
		rt.spans.erase(state);
		return false;
	}

	state->parent = tx->state;
	++state->parent->active_spans;

	return true;
}

span_ptr span(const transaction_ptr& tx, const std::string& query, const std::string& op)
{
	if (!tx) {
		return nullptr;
	}

	auto state = std::make_shared<span_state>();
	auto handle = std::make_shared<span_handle>(state);

	bool started{false};

	{
		std::lock_guard lock(runtime().mutex);
		started = start_span_locked(state, tx, query, op);
	}

	return started ? handle : nullptr;
}

span_ptr http_span(const transaction_ptr& tx, const std::string& url, const std::string& method)
{
	if (!tx) {
		return nullptr;
	}

	auto state = std::make_shared<span_state>();
	auto handle = std::make_shared<span_handle>(state);

	bool started{false};

	{
		std::lock_guard lock(runtime().mutex);

		started = start_span_locked(state, tx, method + " " + url, "http.client");

		if (started) {
			sentry_span_set_data(state->native, "http.request.method", sentry_value_new_string(method.c_str()));
		}
	}

	return started ? handle : nullptr;
}

span_ptr db_span(const transaction_ptr& tx, const std::string& query, const std::vector<std::string>& parameters)
{
	if (!tx) {
		return nullptr;
	}

	auto state = std::make_shared<span_state>();
	auto handle = std::make_shared<span_handle>(state);

	bool started{false};

	{
		std::lock_guard lock(runtime().mutex);

		started = start_span_locked(state, tx, query, "db.sql.query");

		if (started) {
			sentry_value_t list = sentry_value_new_list();

			for (const auto& p : parameters) {
				sentry_value_append(list, sentry_value_new_string(p.c_str()));
			}

			sentry_span_set_data(state->native, "bindings", list);
		}
	}

	return started ? handle : nullptr;
}

void end_http_span(const span_ptr& spn, uint16_t s)
{
	if (!spn) {
		return;
	}

	sentry_status status{};

	switch (s) {
		case 401: status = STATUS_UNAUTHENTICATED; break;
		case 403: status = STATUS_PERMISSION_DENIED; break;
		case 404: status = STATUS_NOT_FOUND; break;
		case 409: status = STATUS_ALREADY_EXISTS; break;
		case 413: status = STATUS_FAILED_PRECONDITION; break;
		case 429: status = STATUS_RESOURCE_EXHAUSTED; break;
		case 501: status = STATUS_UNIMPLEMENTED; break;
		case 503: status = STATUS_UNAVAILABLE; break;
		case 504: status = STATUS_DEADLINE_EXCEEDED; break;
		default:
			if (s < 400) {
				status = STATUS_OK;
			} else if (s < 600) {
				status = STATUS_INTERNAL_ERROR;
			} else {
				status = STATUS_UNKNOWN;
			}
			break;
	}

	std::lock_guard lock(runtime().mutex);

	if (spn->state->native) {
		sentry_span_set_data(spn->state->native, "http.response.status_code", sentry_value_new_int32(s));
		sentry_span_set_status(spn->state->native, static_cast<sentry_span_status_t>(status));
		end_span_locked(spn->state);
	}
}

void set_span_status(const span_ptr& tx, sentry_status s)
{
	if (tx) {
		std::lock_guard lock(runtime().mutex);

		if (tx->state->native) {
			sentry_span_set_status(tx->state->native, static_cast<sentry_span_status_t>(s));
		}
	}
}

void end_span(const span_ptr& span)
{
	if (span) {
		std::lock_guard lock(runtime().mutex);
		end_span_locked(span->state);
	}
}

void set_user(const transaction_ptr& tx, const dpp::user& user, uint64_t guild_id)
{
	if (!tx) {
		return;
	}

	std::lock_guard lock(runtime().mutex);

	if (tx->state->native && !tx->state->closing && !tx->state->root) {
		tx->state->user = transaction_user{
			user.id.str(),
			user.format_username(),
			std::to_string(guild_id)
		};
	}
}

void unset_user(const transaction_ptr& tx)
{
	if (tx) {
		std::lock_guard lock(runtime().mutex);

		if (tx->state->native && !tx->state->closing) {
			tx->state->user.reset();
		}
	}
}

void log_catch(const std::string& exception_type, const std::string& what)
{
	auto& rt = runtime();
	std::lock_guard lock(rt.mutex);

	if (!rt.initialised) {
		return;
	}

	sentry_value_t exc = sentry_value_new_exception(exception_type.c_str(), what.c_str());
	sentry_value_set_stacktrace(exc, nullptr, 0);
	sentry_value_t event = sentry_value_new_event();
	sentry_event_add_exception(event, exc);
	sentry_capture_event(event);
}

void log_message_event(const std::string& logger, const std::string& message, sentry_level_t level)
{
	auto& rt = runtime();
	std::lock_guard lock(rt.mutex);

	if (!rt.initialised) {
		return;
	}

	sentry_value_t event = sentry_value_new_message_event(level, logger.c_str(), message.c_str());
	sentry_event_value_add_stacktrace(event, nullptr, 0);
	sentry_capture_event(event);
}

void log_error(const std::string& logger, const std::string& message)
{
	log_message_event(logger.c_str(), message.c_str(), SENTRY_LEVEL_ERROR);
}

void log_warning(const std::string& logger, const std::string& message)
{
	log_message_event(logger.c_str(), message.c_str(), SENTRY_LEVEL_WARNING);
}

void log_critical(const std::string& logger, const std::string& message)
{
	log_message_event(logger.c_str(), message.c_str(), SENTRY_LEVEL_FATAL);
}

std::string version()
{
	return sentry_sdk_version();
}

void close()
{
	auto& rt = runtime();
	transaction_ptr root;

	{
		std::lock_guard lock(rt.mutex);

		if (!rt.initialised) {
			return;
		}

		rt.initialised = false;
		root = std::move(rt.root_transaction);

		while (!rt.spans.empty()) {
			end_span_locked(*rt.spans.begin());
		}

		while (!rt.transactions.empty()) {
			auto it = rt.transactions.begin();

			if ((*it)->root) {
				++it;
			}

			if (it == rt.transactions.end()) {
				break;
			}

			end_transaction_locked(*it, true);
		}

		if (root) {
			end_transaction_locked(root->state, true);
		}

		rt.root_trace_header.clear();

		sentry_close();
	}
}

};