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
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <typeinfo>
#include <vector>

namespace dpp {
class cluster;
class user;
}

namespace sentry {

	constexpr std::string_view SSOD_VERSION{"ssod@1.0.0"};

	enum sentry_status {
		STATUS_OK,
		STATUS_CANCELLED,
		STATUS_UNKNOWN,
		STATUS_INVALID_ARGUMENT,
		STATUS_DEADLINE_EXCEEDED,
		STATUS_NOT_FOUND,
		STATUS_ALREADY_EXISTS,
		STATUS_PERMISSION_DENIED,
		STATUS_RESOURCE_EXHAUSTED,
		STATUS_FAILED_PRECONDITION,
		STATUS_ABORTED,
		STATUS_OUT_OF_RANGE,
		STATUS_UNIMPLEMENTED,
		STATUS_INTERNAL_ERROR,
		STATUS_UNAVAILABLE,
		STATUS_DATA_LOSS,
		STATUS_UNAUTHENTICATED,
	};

	class transaction_context;
	class transaction;
	class span_handle;

	using context_ptr = std::shared_ptr<const transaction_context>;
	using transaction_ptr = std::shared_ptr<transaction>;
	using span_ptr = std::shared_ptr<span_handle>;

	/**
	 * @brief Initialise Sentry and create the persistent process transaction.
	 */
	bool init(dpp::cluster& creator);

	/**
	 * @brief Finish outstanding transactions and spans and close Sentry.
	 */
	void close();

	/**
	 * @brief Register an immutable, reusable transaction type.
	 */
	context_ptr register_transaction_type(const std::string& transaction_name, const std::string& transaction_operation);

	/**
	 * @brief Start an independent transaction descended from the process root.
	 */
	transaction_ptr start_transaction(const context_ptr& tx_ctx);

	/**
	 * @brief Finish a transaction after all outstanding child spans finish.
	 *
	 * Repeated calls are safe. The process root can only be finished
	 * during shutdown.
	 */
	void end_transaction(const transaction_ptr& tx);

	/**
	 * @brief Obtain the persistent process transaction.
	 */
	transaction_ptr get_root_transaction();

	/**
	 * @brief Create a child span belonging to the specified transaction.
	 */
	span_ptr span(const transaction_ptr& tx, const std::string& query, const std::string& op);

	/**
	 * @brief Set the status of an unfinished span.
	 */
	void set_span_status(const span_ptr& tx, sentry_status s);

	/**
	 * @brief Capture an exception independently of any transaction.
	 */
	void log_catch(const std::string& exception_type, const std::string& what);

	/**
	 * @brief Capture an error message.
	 */
	void log_error(const std::string& logger, const std::string& message);

	/**
	 * @brief Capture a warning message.
	 */
	void log_warning(const std::string& logger, const std::string& message);

	/**
	 * @brief Capture a critical error message.
	 */
	void log_critical(const std::string& logger, const std::string& message);

	/**
	 * @brief Finish a span. Repeated calls are safe.
	 */
	void end_span(const span_ptr& span);

	/**
	 * @brief Return the native Sentry SDK version.
	 */
	std::string version();

	/**
	 * @brief Associate a user with a specific transaction.
	 *
	 * The attribution is retained by the transaction and applied
	 * when the native transaction is finished.
	 */
	void set_user(const transaction_ptr& tx, const dpp::user& user, uint64_t guild_id);

	/**
	 * @brief Remove user attribution from a specific transaction.
	 */
	void unset_user(const transaction_ptr& tx);

	/**
	 * @brief Create an independently owned application command transaction.
	 */
	transaction_ptr make_new_transaction(const std::string& command);

	/**
	 * @brief Create an HTTP client span.
	 */
	span_ptr http_span(const transaction_ptr& tx, const std::string& url, const std::string& method = "GET");

	/**
	 * @brief Record the HTTP response status and finish the span.
	 */
	void end_http_span(const span_ptr& spn, uint16_t s = 200);

	/**
	 * @brief Create a database query span with parameter bindings.
	 */
	span_ptr db_span(const transaction_ptr& tx, const std::string& query, const std::vector<std::string>& parameters = {});

};