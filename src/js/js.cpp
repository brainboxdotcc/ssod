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

#include <dpp/dpp.h>
#include <dpp/json.h>
#include <ssod/js.h>
#include <streambuf>
#include <cstdio>
#include "duktape.h"
#include <ssod/paragraph.h>
#include <ssod/database.h>
#include <memory>
#include <optional>
#include <tuple>
#include <variant>
#include <type_traits>
#include <utility>
#include <cmath>
#include <limits>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <malloc.h>
#include "jsfunctions.h"
#include "jscollections.h"

namespace js {

dpp::cluster* bot = nullptr;

using yield_handler = dpp::task<duk_ret_t> (*)(duk_context*, paragraph&);

constexpr duk_idx_t stack_bottom = 0;
constexpr duk_idx_t stack_top = -1;
constexpr duk_idx_t stack_below_top = -2;

using js_value = std::variant<std::string, double>;

/**
 * @brief Per-execution sandbox context for the duktape javascript interpreter.
 *
 * Tracks memory allocation, cumulative interpreter execution time and the
 * number of asynchronous operations performed by a script. Each interpreter
 * heap has its own sandbox context, allowing concurrent script execution
 * without shared state or locking.
 *
 * Time spent suspended awaiting asynchronous operations does not count
 * towards the execution time limit.
 */
struct sandbox_context {
        /**
         * @brief Monotonic clock used for execution time accounting
         */
        using clock = std::chrono::steady_clock;

        /**
         * @brief Maximum cumulative active interpreter execution time
         */
        static constexpr auto time_limit = std::chrono::milliseconds(100);

        /**
         * @brief Maximum memory allocated by the interpreter heap, in bytes
         */
        static constexpr size_t memory_limit = 8 * 1024 * 1024;

        /**
         * @brief Maximum number of asynchronous operations per script execution
         */
        static constexpr size_t operation_limit = 512;

        /**
         * @brief Current paragraph associated with this script execution
         */
        paragraph& p;

        /**
         * @brief Total memory currently allocated by the sandbox allocator
         */
        size_t allocated = 0;

        /**
         * @brief Number of asynchronous operations requested by the script
         */
        size_t operations = 0;

        /**
         * @brief Cumulative execution time from previous active execution periods
         */
        clock::duration elapsed{};

        /**
         * @brief Time at which the current active execution period began
         */
        clock::time_point started{};

        /**
         * @brief True whilst the interpreter is actively executing
         */
        bool active = false;

        /**
         * @brief True once the script has exceeded its execution time limit
         */
        bool timed_out = false;

        /**
         * @brief True once an allocation has been rejected due to the memory limit
         */
        bool memory_exceeded = false;

        /**
         * @brief Memory usage threshold at which a warning is logged
         */
        static constexpr size_t memory_warning = memory_limit / 2;

        /**
         * @brief True if the memory usage warning has already been logged
         */
        bool memory_warned = false;

        /**
         * @brief Current function being executed asynchronously
         */
        std::string current_operation{};

        /**
         * @brief Asynchronous handlers registered for this execution
         */
        std::map<std::string, yield_handler> yield_handlers{};

        /**
         * @brief Check and report excessive interpreter memory usage
         */
        void check_memory() {
               if (!memory_warned && allocated > memory_warning) {
                      memory_warned = true;
                      bot->log(dpp::ll_warning, fmt::format("JS sandbox on paragraph {} using {} bytes of memory (limit: {} bytes)", p.id, allocated, memory_limit));
               }
        }

        /**
         * @brief Begin or resume execution time accounting
         *
         * Called immediately before entering or resuming the interpreter.
         * Must not be called whilst execution is already active.
         */
        void start() {
               started = clock::now();
               active = true;
        }

        /**
         * @brief Suspend execution time accounting
         *
         * Accumulates the duration of the current execution period.
         * Called when the interpreter yields or returns, ensuring that time
         * spent awaiting asynchronous operations is excluded.
         * Must only be called whilst execution is active.
         */
        void stop() {
               elapsed += clock::now() - started;
               active = false;
        }

        /**
         * @brief Check whether the script has exceeded its execution time limit
         *
         * Includes both previously accumulated execution time and the duration
         * of the current active execution period, if any.
         *
         * Once the timeout has been reached, subsequent calls will always
         * return true, preventing javascript exception handlers from bypassing
         * the execution time limit.
         *
         * @return true if the execution time limit has been exceeded
         */
        bool expired() {
               return timed_out = timed_out || elapsed + (active ? clock::now() - started : clock::duration{}) >= time_limit;
        }
};

/**
 * @brief Allocate memory and update the sandbox memory counter
 * @param udata Sandbox context
 * @param size Requested allocation size
 * @return Allocated memory or nullptr on failure
 */
void* sandbox_alloc(void* udata, duk_size_t size) {
        auto& state = *static_cast<sandbox_context*>(udata);
        if (!size) {
               return nullptr;
        }
        if (state.allocated >= state.memory_limit || size > state.memory_limit - state.allocated) {
               state.memory_exceeded = true;
               return nullptr;
        }
        void* ptr = std::malloc(size);
        if (ptr) {
               state.allocated += malloc_usable_size(ptr);
               state.check_memory();
        }
        return ptr;
}

/**
 * @brief Free memory and update the sandbox memory counter
 * @param udata Sandbox context
 * @param ptr Memory to free
 */
void sandbox_free(void* udata, void* ptr) {
        auto& state = *static_cast<sandbox_context*>(udata);
        if (ptr) {
               state.allocated -= malloc_usable_size(ptr);
               std::free(ptr);
        }
}

/**
 * @brief Resize memory and update the sandbox memory counter
 * @param udata Sandbox context
 * @param ptr Existing allocation
 * @param size Requested allocation size
 * @return Resized memory or nullptr on failure
 */
void* sandbox_realloc(void* udata, void* ptr, duk_size_t size) {
        if (!ptr) {
               return sandbox_alloc(udata, size);
        }
        if (!size) {
               sandbox_free(udata, ptr);
               return nullptr;
        }
        auto& state = *static_cast<sandbox_context*>(udata);
        size_t old_size = malloc_usable_size(ptr);
        size_t remaining = state.allocated - old_size;
        if (remaining >= state.memory_limit || size > state.memory_limit - remaining) {
               state.memory_exceeded = true;
               return nullptr;
        }
        void* replacement = std::realloc(ptr, size);
        if (replacement) {
               state.allocated = remaining + malloc_usable_size(replacement);
               state.check_memory();
        }
        return replacement;
}

extern "C" duk_bool_t check_exec_timeout(void* udata) {
        return static_cast<sandbox_context*>(udata)->expired();
}

[[noreturn]] void sandbox_fatal(void *udata, const char *msg) {
        throw std::runtime_error("Fatal JS error: " + std::string(msg ? msg : "Unknown error"));
}

static paragraph& duk_get_udata(duk_context* ctx) {
        duk_memory_functions funcs;
        duk_get_memory_functions(ctx, &funcs);
        return static_cast<sandbox_context*>(funcs.udata)->p;
}

template<auto Handler> static duk_ret_t native_handler(duk_context* cx) {
        if constexpr (std::is_invocable_v<decltype(Handler), duk_context*, paragraph&>) {
                return Handler(cx, duk_get_udata(cx));
        } else {
                return Handler(cx);
        }
}

/* The native stack is unwound between each Duktape resume and C++ await. */
static void define_yield(duk_context* ctx, const std::string& name, int nargs) {
        std::string args;
        for (int i = 0; i < nargs; ++i) {
                if (i) {
                        args += ",";
                }
                args += "a" + std::to_string(i);
        }
        duk_push_string(ctx, name.c_str());
        std::string source = "(function(y){return function(" + args + "){return y([\"" + name + "\", Array.prototype.slice.call(arguments)]);};})(Duktape.Thread.yield)";
        duk_eval_string(ctx, source.c_str());
        duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE);
}

/**
 * @brief Register a synchronous or asynchronous JavaScript function.
 *
 * Determines the registration mechanism at compile time from the handler
 * type. Synchronous handlers are registered as native Duktape functions
 * through the native_handler adapter. Asynchronous handlers are registered
 * as yielding JavaScript functions and added to the per-execution sandbox
 * handler map for coroutine dispatch.
 *
 * A nullptr handler registers a yielding function which terminates script
 * execution successfully without invoking a native handler.
 *
 * @tparam Handler Native function, asynchronous coroutine or nullptr
 * @param ctx Duktape interpreter context
 * @param name Function name exposed to JavaScript
 * @param nargs Number of formal arguments, or DUK_VARARGS for variadic functions
 */
template<auto Handler> static void define_func(duk_context* ctx, const std::string& name, int nargs) {
        if constexpr (std::is_same_v<decltype(Handler), yield_handler> || std::is_same_v<decltype(Handler), std::nullptr_t>) {
                duk_memory_functions funcs;
                duk_get_memory_functions(ctx, &funcs);
                auto& sandbox = *static_cast<sandbox_context*>(funcs.udata);
                sandbox.yield_handlers.emplace(name, Handler);
                define_yield(ctx, name, nargs);
        } else {
                duk_push_string(ctx, name.c_str());
                duk_push_c_function(ctx, native_handler<Handler>, nargs);
                duk_push_string(ctx, "name");
                duk_push_string(ctx, name.c_str());
                duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE | DUK_DEFPROP_FORCE);
                duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE);
        }
}

static void define_number(duk_context* ctx, const std::string &name, duk_double_t num) {
        duk_push_string(ctx, name.c_str());
        duk_push_number(ctx, num);
        duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE);
}

static void define_string(duk_context* ctx, const std::string &name, const std::string &value) {
        duk_push_string(ctx, name.c_str());
        duk_push_string(ctx, value.c_str());
        duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE);
}

static std::string variadic_string(duk_context* cx) {
        int argc = duk_get_top(cx);
        std::string output;
        if (argc < 1) {
               return "";
        }
        for (int i = 0; i < argc; i++) {
               output.append(duk_to_string(cx, i - argc)).append(" ");
        }
        return output;
}

static duk_ret_t js_print(duk_context *cx, paragraph& p) {
        std::string output = variadic_string(cx);
        (*p.output) << output;
        return 0;
}

static duk_ret_t js_log(duk_context *cx) {
        std::string output = variadic_string(cx);
        bot->log(dpp::ll_debug, output);
        return 0;
}

static dpp::task<duk_ret_t> js_tag(duk_context *cx, paragraph& p) {
        std::string output = variadic_string(cx);
        if (p.id == 0) {
               bot->log(dpp::ll_warning, "JS tag(): Cannot recursively execute a script tag inside tag()!");
               co_return 0;
        }
        paragraph inner = co_await paragraph::create(output, *p.cur_player);

        (*p.output) << inner.text;
        p.links += inner.links;
        for (const auto& nav : inner.navigation_links) {
               p.navigation_links.push_back(nav);
        }
        co_return 0;
}

void init(dpp::cluster& _bot) {
        bot = &_bot;
}

/**
 * @brief Extract a JavaScript parameter as the specified C++ type.
 *
 * Supports strings, booleans, integral and floating-point types, and
 * js_value variants containing either a string or a double.
 *
 * Parameters must have the appropriate JavaScript type; no implicit
 * type coercion is performed. Integral values are truncated towards
 * zero and checked against the representable range of the target type.
 * Strings are extracted with their explicit length, preserving embedded
 * null characters.
 *
 * Unsupported C++ types result in a compile-time error.
 * The Duktape value stack is left unchanged.
 *
 * @tparam T Target C++ type of the parameter
 * @param cx Duktape interpreter context
 * @param index Stack index of the parameter to extract
 * @return Extracted value, or std::nullopt if the parameter is missing,
 *         has an incompatible type or exceeds the checked integral range
 */
template<typename T> static inline std::optional<T> get_parameter(duk_context* cx, duk_idx_t index) {
        if constexpr (std::is_same_v<T, std::string>) {
               if (duk_is_string(cx, index)) {
                      duk_size_t len;
                      const char* str = duk_get_lstring(cx, index, &len);
                      return std::string(str, len);
               }
        } else if constexpr (std::is_same_v<T, bool>) {
               if (duk_is_boolean(cx, index)) {
                      return duk_get_boolean(cx, index) != 0;
               }
        } else if constexpr (std::is_integral_v<T>) {
               if (duk_is_number(cx, index)) {
                      double value = std::trunc(duk_get_number(cx, index));
                      double limit = std::ldexp(1.0, std::numeric_limits<T>::digits);
                      double lower = std::is_signed_v<T> ? -limit : 0.0;

                      if (value >= lower && value < limit) {
                             return static_cast<T>(value);
                      }
               }
        } else if constexpr (std::is_floating_point_v<T>) {
               if (duk_is_number(cx, index)) {
                      return static_cast<T>(duk_get_number(cx, index));
               }
        } else if constexpr (std::is_same_v<T, js_value>) {
               if (auto str = get_parameter<std::string>(cx, index)) {
                      return js_value{std::move(*str)};
               }
               if (auto num = get_parameter<double>(cx, index)) {
                      return js_value{*num};
               }
        } else {
               static_assert(!std::is_same_v<T, T>, "Unsupported JS parameter type");
        }

        return std::nullopt;
}

static inline std::string current_function_name(duk_context* cx) {
        duk_memory_functions funcs;
        duk_get_memory_functions(cx, &funcs);

        auto& sandbox = *static_cast<sandbox_context*>(funcs.udata);

        if (!sandbox.current_operation.empty()) {
               return sandbox.current_operation;
        }

        duk_push_current_function(cx);

        if (!duk_is_object(cx, -1)) {
               duk_pop(cx);
               return "<unknown>";
        }

        duk_get_prop_string(cx, -1, "name");

        const char* name = duk_get_string(cx, -1);
        std::string result = name ? name : "<anonymous>";

        duk_pop_2(cx);
        return result;
}

/**
 * @brief Extract and validate JavaScript function parameters.
 *
 * Validates the argument count and extracts each parameter from the
 * Duktape value stack in order, using the corresponding template type.
 * If the argument count, type or value is invalid, a warning is logged
 * using the current JavaScript function name.
 *
 * An empty template parameter pack validates that no arguments were supplied.
 * The Duktape value stack is left unchanged.
 *
 * @tparam Args Expected C++ types of the JavaScript arguments, in order
 * @param cx Duktape interpreter context
 * @return Tuple containing the extracted parameters, or std::nullopt
 *         if validation fails
 */
template<typename... Args> static inline std::optional<std::tuple<Args...>> get_parameters(duk_context* cx) {
        auto argc = duk_get_top(cx);

        if (argc != sizeof...(Args)) {
               bot->log(dpp::ll_warning, fmt::format("JS {}: incorrect number of parameters: {} (expected {})", current_function_name(cx), argc, sizeof...(Args)));
               return std::nullopt;
        }

        duk_idx_t index = 0;
        std::tuple<std::optional<Args>...> params{get_parameter<Args>(cx, index++)...};

        if (!std::apply([](const auto&... args) { return (args.has_value() && ...); }, params)) {
               bot->log(dpp::ll_warning, fmt::format("JS {}: incorrect parameter type or value", current_function_name(cx)));
               return std::nullopt;
        }

        return std::apply([](auto&... args) { return std::tuple<Args...>{std::move(*args)...}; }, params);
}

inline std::string js_value_to_string(const js_value& value) {
        return std::holds_alternative<std::string>(value) ? std::get<std::string>(value) : fmt::format("{0:f}", std::get<double>(value));
}

static duk_ret_t js_get_name(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_string(cx, p.cur_player->name.c_str());
        return 1;
}

static duk_ret_t js_get_race(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx, (duk_double_t)p.cur_player->race);
        return 1;
}

static duk_ret_t js_get_profession(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->profession);
        return 1;
}

static duk_ret_t js_get_gender(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_string(cx, p.cur_player->gender.c_str());
        return 1;
}

static duk_ret_t js_get_stamina(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx, (duk_double_t)p.cur_player->stamina);
        return 1;
}

static duk_ret_t js_get_skill(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx, (duk_double_t)p.cur_player->skill);
        return 1;
}

static duk_ret_t js_get_luck(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx, (duk_double_t)p.cur_player->luck);
        return 1;
}

static duk_ret_t js_get_sneak(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->sneak);
        return 1;
}

static duk_ret_t js_get_speed(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->speed);
        return 1;
}

static duk_ret_t js_get_silver(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->silver);
        return 1;
}

static duk_ret_t js_get_gold(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->gold);
        return 1;
}

static duk_ret_t js_get_rations(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->rations);
        return 1;
}

static duk_ret_t js_get_experience(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->experience);
        return 1;
}

static duk_ret_t js_get_level(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->get_level());
        return 1;
}

static duk_ret_t js_get_notoriety(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->notoriety);
        return 1;
}

static duk_ret_t js_get_days(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->days);
        return 1;
}

static duk_ret_t js_get_scrolls(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->scrolls);
        return 1;
}

static duk_ret_t js_get_paragraph(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->paragraph);
        return 1;
}

static duk_ret_t js_get_parent(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.parent);
        return 1;
}


static duk_ret_t js_get_armour(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->armour.rating);
        return 1;
}

static duk_ret_t js_get_weapon(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->weapon.rating);
        return 1;
}

static duk_ret_t js_get_last_use(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->last_use);
        return 1;
}

static duk_ret_t js_get_last_strike(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->last_strike);
        return 1;
}

static duk_ret_t js_get_pinned(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->pinned);
        return 1;
}

static duk_ret_t js_get_muted(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->muted);
        return 1;
}

static duk_ret_t js_get_mana(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->mana);
        return 1;
}

static duk_ret_t js_get_mana_tick(duk_context *cx, paragraph& p) {
        if (!get_parameters<>(cx)) {
               return 0;
        }
        duk_push_number(cx,(duk_double_t)p.cur_player->mana_tick);
        return 1;
}

static dpp::task<duk_ret_t> js_get_key(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [key] = *params;
        auto rs = co_await db::co_query("SELECT kv_value FROM kv_store WHERE user_id = ? AND kv_key = ?", { p.cur_player->event.command.usr.id, key });
        if (rs.empty()) {
               duk_push_string(cx, "");
        } else {
               duk_push_string(cx, rs[0].at("kv_value").c_str());
        }
        co_return 1;
}

static dpp::task<duk_ret_t> js_delete_key(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [key] = *params;
        co_await db::co_query("DELETE FROM kv_store WHERE user_id = ? AND kv_key = ?", { p.cur_player->event.command.usr.id, key });
        co_return 0;
}


static dpp::task<duk_ret_t> js_set_key(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string, js_value>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [key, value] = *params;
        std::string v = js_value_to_string(value);
        co_await db::co_query("INSERT INTO kv_store (user_id, kv_key, kv_value) VALUES(?, ?, ?) ON DUPLICATE KEY UPDATE kv_value = ?", { p.cur_player->event.command.usr.id, key, v, v });
        co_return 0;
}

static duk_ret_t js_toast(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string, std::string>(cx);
        if (!params) {
               return 0;
        }
        auto& [text, image] = *params;
        p.cur_player->add_toast(toast{ .message = text, .image = image });
        return 0;
}


static duk_ret_t js_set_name(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->name = new_value;
        return 0;
}

static duk_ret_t js_set_race(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->race = (player_race)new_value;
        return 0;
}

static duk_ret_t js_set_profession(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->profession = (player_profession)new_value;
        return 0;
}

static duk_ret_t js_set_gender(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->gender = new_value;
        return 0;
}

static duk_ret_t js_set_stamina(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->stamina = new_value;
        return 0;
}

static duk_ret_t js_set_skill(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->skill = new_value;
        return 0;
}

static duk_ret_t js_set_luck(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->luck = new_value;
        return 0;
}

static duk_ret_t js_set_sneak(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->sneak = new_value;
        return 0;
}

static duk_ret_t js_set_speed(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->speed = new_value;
        return 0;
}

static duk_ret_t js_set_silver(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->silver = new_value;
        return 0;
}

static duk_ret_t js_set_gold(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->gold = new_value;
        return 0;
}

static duk_ret_t js_set_rations(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->rations = new_value;
        return 0;
}

static duk_ret_t js_set_experience(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->experience = new_value;
        return 0;
}

static duk_ret_t js_set_notoriety(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->notoriety = new_value;
        return 0;
}

static duk_ret_t js_set_days(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->days = new_value;
        return 0;
}

static duk_ret_t js_set_scrolls(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->scrolls = std::min(7L, std::max(0L, new_value));
        return 0;
}

static duk_ret_t js_set_paragraph(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->paragraph = new_value;
        return 0;
}

static duk_ret_t js_set_armour(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->armour.rating = new_value;
        return 0;
}

static duk_ret_t js_set_weapon(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->weapon.rating = new_value;
        return 0;
}

static duk_ret_t js_set_last_use(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->last_use = new_value;
        return 0;
}

static duk_ret_t js_set_last_strike(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->last_strike = new_value;
        return 0;
}

static duk_ret_t js_set_pinned(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->pinned = new_value;
        return 0;
}

static duk_ret_t js_set_muted(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->muted = new_value;
        return 0;
}

static duk_ret_t js_set_mana(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->mana = new_value;
        return 0;
}

static duk_ret_t js_set_mana_tick(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->mana_tick = new_value;
        return 0;
}

static duk_ret_t js_add_stamina(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_stamina(new_value);
        return 0;
}

static duk_ret_t js_add_skill(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_skill(new_value);
        return 0;
}

static duk_ret_t js_add_luck(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_luck(new_value);
        return 0;
}

static duk_ret_t js_add_sneak(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_sneak(new_value);
        return 0;
}

static duk_ret_t js_add_speed(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_speed(new_value);
        return 0;
}

static duk_ret_t js_add_silver(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_silver(new_value);
        return 0;
}

static duk_ret_t js_add_gold(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_gold(new_value);
        return 0;
}

static duk_ret_t js_add_rations(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_rations(new_value);
        return 0;
}

static dpp::task<duk_ret_t> js_add_experience(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [new_value] = *params;
        co_await p.cur_player->add_experience(new_value);
        co_return 0;
}

static duk_ret_t js_add_notoriety(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_notoriety(new_value);
        return 0;
}

static duk_ret_t js_add_mana(duk_context *cx, paragraph& p) {
        auto params = get_parameters<long>(cx);
        if (!params) {
               return 0;
        }
        auto& [new_value] = *params;
        p.cur_player->add_mana(new_value);
        return 0;
}

static dpp::task<duk_ret_t> js_get_ach_key(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [key] = *params;
        auto rs = co_await db::co_query("SELECT kv_value FROM achievements_kv WHERE user_id = ? AND kv_key = ?", { p.cur_player->event.command.usr.id, key });
        if (rs.empty()) {
               duk_push_string(cx, "");
        } else {
               duk_push_string(cx, rs[0].at("kv_value").c_str());
        }
        co_return 1;
}

static dpp::task<duk_ret_t> js_delete_ach_key(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [key] = *params;
        co_await db::co_query("DELETE FROM achievements_kv WHERE user_id = ? AND kv_key = ?", { p.cur_player->event.command.usr.id, key });
        co_return 0;
}


static dpp::task<duk_ret_t> js_set_ach_key(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string, js_value>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [key, value] = *params;
        std::string v = js_value_to_string(value);
        co_await db::co_query("INSERT INTO achievements_kv (user_id, kv_key, kv_value) VALUES(?, ?, ?) ON DUPLICATE KEY UPDATE kv_value = ?", { p.cur_player->event.command.usr.id, key, v, v });
        co_return 0;
}

static dpp::task<duk_ret_t> js_has_ach(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [slug] = *params;
        auto rs = co_await db::co_query("SELECT achievements.id FROM achievements JOIN achievements_unlocked ON achievements.id = achievements_unlocked.achievement_id AND user_id = ? WHERE slug = ?", { p.cur_player->event.command.usr.id, slug });
        duk_push_boolean(cx, !rs.empty());
        co_return 1;
}

static dpp::task<duk_ret_t> js_unlock_ach(duk_context *cx, paragraph& p) {
        auto params = get_parameters<std::string>(cx);
        if (!params) {
               co_return 0;
        }
        auto& [slug] = *params;
        auto achievement = co_await db::co_query("SELECT achievements.* FROM achievements WHERE slug = ?", { slug });
        if (!achievement.empty()) {
               co_await db::co_query("INSERT INTO achievements_unlocked (user_id, achievement_id, announced, created_at) VALUES(?, ?, 0, UNIX_TIMESTAMP())", {p.cur_player->event.command.usr.id, achievement[0].at("id")});
        }
        co_return 0;
}

dpp::task<script_result> co_run(std::string script, paragraph& original, player& current_player, var_list vars) {
        // Work on local copies of the paragraph and player.
        paragraph p = original;
        player working = current_player;
        std::stringstream discard;
        p.cur_player = &working;
        if (!p.output) {
               p.output = &discard;
        }

        // Create an isolated JavaScript heap for this execution.
        sandbox_context sandbox{p};
        std::unique_ptr<duk_context, decltype(&duk_destroy_heap)> heap(duk_create_heap(sandbox_alloc, sandbox_realloc, sandbox_free, &sandbox, sandbox_fatal), duk_destroy_heap);
        duk_context* ctx = heap.get();
        if (!ctx) {
               throw std::runtime_error("Unable to allocate JavaScript heap");
        }

        // Restore external pointers and return the modified game state.
        auto finish = [&](bool success) {
               p.cur_player = &current_player;
               p.output = original.output;
               return script_result{.success = success, .current_player = std::move(working), .p = std::move(p)};
        };

        register_stdlib(ctx, js_log);
        register_collections(ctx);

        // Register global constants and native JavaScript bindings.
        duk_push_global_object(ctx);
        define_string(ctx, "BOT_ID", bot->me.id.str());
        define_number(ctx, "PARAGRAPH_ID", p.id);
        define_func<js_print>(ctx, "print", DUK_VARARGS);
        define_func<js_log>(ctx, "log", DUK_VARARGS);
        define_func<js_tag>(ctx, "tag", DUK_VARARGS);
        define_func<nullptr>(ctx, "exit", 1);
        define_func<js_get_name>(ctx, "get_name", 0);
        define_func<js_get_race>(ctx, "get_race", 0);
        define_func<js_get_profession>(ctx, "get_profession", 0);
        define_func<js_get_gender>(ctx, "get_gender", 0);
        define_func<js_get_stamina>(ctx, "get_stamina", 0);
        define_func<js_get_skill>(ctx, "get_skill", 0);
        define_func<js_get_luck>(ctx, "get_luck", 0);
        define_func<js_get_sneak>(ctx, "get_sneak", 0);
        define_func<js_get_speed>(ctx, "get_speed", 0);
        define_func<js_get_silver>(ctx, "get_silver", 0);
        define_func<js_get_gold>(ctx, "get_gold", 0);
        define_func<js_get_rations>(ctx, "get_rations", 0);
        define_func<js_get_experience>(ctx, "get_experience", 0);
        define_func<js_get_level>(ctx, "get_level", 0);
        define_func<js_get_notoriety>(ctx, "get_notoriety", 0);
        define_func<js_get_days>(ctx, "get_days", 0);
        define_func<js_get_scrolls>(ctx, "get_scrolls", 0);
        define_func<js_get_paragraph>(ctx, "get_paragraph", 0);
        define_func<js_get_parent>(ctx, "get_parent", 0);
        define_func<js_get_armour>(ctx, "get_armour", 0);
        define_func<js_get_weapon>(ctx, "get_weapon", 0);
        define_func<js_get_last_use>(ctx, "get_last_use", 0);
        define_func<js_get_last_strike>(ctx, "get_last_strike", 0);
        define_func<js_get_pinned>(ctx, "get_pinned", 0);
        define_func<js_get_muted>(ctx, "get_muted", 0);
        define_func<js_get_mana>(ctx, "get_mana", 0);
        define_func<js_get_mana_tick>(ctx, "get_mana_tick", 0);
        define_func<js_set_name>(ctx, "set_name", 1);
        define_func<js_set_race>(ctx, "set_race", 1);
        define_func<js_set_profession>(ctx, "set_profession", 1);
        define_func<js_set_gender>(ctx, "set_gender", 1);
        define_func<js_set_stamina>(ctx, "set_stamina", 1);
        define_func<js_set_skill>(ctx, "set_skill", 1);
        define_func<js_set_luck>(ctx, "set_luck", 1);
        define_func<js_set_sneak>(ctx, "set_sneak", 1);
        define_func<js_set_speed>(ctx, "set_speed", 1);
        define_func<js_set_silver>(ctx, "set_silver", 1);
        define_func<js_set_gold>(ctx, "set_gold", 1);
        define_func<js_set_rations>(ctx, "set_rations", 1);
        define_func<js_set_experience>(ctx, "set_experience", 1);
        define_func<js_set_notoriety>(ctx, "set_notoriety", 1);
        define_func<js_set_days>(ctx, "set_days", 1);
        define_func<js_set_scrolls>(ctx, "set_scrolls", 1);
        define_func<js_set_paragraph>(ctx, "set_paragraph", 1);
        define_func<js_set_armour>(ctx, "set_armour", 1);
        define_func<js_set_weapon>(ctx, "set_weapon", 1);
        define_func<js_set_last_use>(ctx, "set_last_use", 1);
        define_func<js_set_last_strike>(ctx, "set_last_strike", 1);
        define_func<js_set_pinned>(ctx, "set_pinned", 1);
        define_func<js_set_muted>(ctx, "set_muted", 1);
        define_func<js_set_mana>(ctx, "set_mana", 1);
        define_func<js_set_mana_tick>(ctx, "set_mana_tick", 1);
        define_func<js_add_stamina>(ctx, "add_stamina", 1);
        define_func<js_add_skill>(ctx, "add_skill", 1);
        define_func<js_add_luck>(ctx, "add_luck", 1);
        define_func<js_add_sneak>(ctx, "add_sneak", 1);
        define_func<js_add_speed>(ctx, "add_speed", 1);
        define_func<js_add_silver>(ctx, "add_silver", 1);
        define_func<js_add_gold>(ctx, "add_gold", 1);
        define_func<js_add_rations>(ctx, "add_rations", 1);
        define_func<js_add_experience>(ctx, "add_experience", 1);
        define_func<js_add_notoriety>(ctx, "add_notoriety", 1);
        define_func<js_add_mana>(ctx, "add_mana", 1);
        define_func<js_set_key>(ctx, "set_key", 2);
        define_func<js_get_key>(ctx, "get_key", 1);
        define_func<js_delete_key>(ctx, "delete_key", 1);
        define_func<js_toast>(ctx, "toast", 2);
        define_func<js_set_ach_key>(ctx, "set_ach_key", 2);
        define_func<js_get_ach_key>(ctx, "get_ach_key", 1);
        define_func<js_delete_ach_key>(ctx, "delete_ach_key", 1);
        define_func<js_has_ach>(ctx, "has_ach", 1);
        define_func<js_unlock_ach>(ctx, "unlock_ach", 1);

        // Remove the global object from the stack.
        duk_pop(ctx);

        // Prepend supplied variables to the script source.
        duk_push_string(ctx, "paragraph.js");
        std::string source;
        for (const auto & var : vars) {
               source += var.first + "=" + var.second.dump() + ";";
        }
        source += ";" + script;

        // Compile as global code to preserve variable scoping.
        if (duk_pcompile_string_filename(ctx, 0, source.c_str()) != 0) {
               bot->log(dpp::ll_error, "JS compile error on paragraph " + std::to_string(p.id) + ": " + duk_safe_to_string(ctx, -1));
               co_return finish(false);
        }

        // Create a resumable JavaScript thread which returns null on completion
        duk_eval_string(ctx, "(function(f){var t=new Duktape.Thread(function(){f();return null;});var resume=Duktape.Thread.resume;return function(v){return resume(t,v);};})");
        duk_swap_top(ctx, stack_below_top);
        if (duk_pcall(ctx, 1) != DUK_EXEC_SUCCESS) {
               bot->log(dpp::ll_error, duk_safe_to_string(ctx, -1));
               co_return finish(false);
        }

        // Store the resume closure outside the argument stack
        duk_push_heap_stash(ctx);
        duk_dup(ctx, stack_below_top);
        duk_put_prop_string(ctx, stack_below_top, DUK_HIDDEN_SYMBOL("ssod_resume"));

        // Start the thread with an undefined resume value
        duk_set_top(ctx, 0);
        duk_push_undefined(ctx);
        while (true) {
               // Retrieve the resume closure and place it before its argument
               duk_push_heap_stash(ctx);
               duk_get_prop_string(ctx, stack_top, DUK_HIDDEN_SYMBOL("ssod_resume"));
               duk_remove(ctx, stack_below_top);
               duk_swap_top(ctx, stack_below_top);

               // Execute JavaScript until it yields or completes
               sandbox.start();
               const auto status = duk_pcall(ctx, 1);
               sandbox.stop();

               // Check resource limits and execution errors
               if (sandbox.expired() || sandbox.memory_exceeded) {
                      bot->log(dpp::ll_error, "JS sandbox limit on paragraph " + std::to_string(p.id) + (sandbox.timed_out ? ": execution timeout" : ": heap allocation limit"));
                      co_return finish(false);
               }
               if (status != DUK_EXEC_SUCCESS) {
                      bot->log(dpp::ll_error, "JS error on paragraph " + std::to_string(p.id) + ": " + duk_safe_to_string(ctx, stack_top));
                      co_return finish(false);
               }

               // A null result indicates normal script completion
               if (duk_is_null(ctx, stack_top)) {
                      co_return finish(true);
               }

               // Limit the number of asynchronous operations per script
               if (++sandbox.operations > sandbox.operation_limit) {
                      bot->log(dpp::ll_error, "JS asynchronous operation limit on paragraph " + std::to_string(p.id));
                      co_return finish(false);
               }

               // Extract the operation name from [name, arguments]
               duk_get_prop_index(ctx, stack_bottom, 0);
               std::string op = duk_safe_to_string(ctx, stack_top);
               duk_pop(ctx);

               // Extract the operation's argument array
               duk_get_prop_index(ctx, stack_bottom, 1);
               if (!duk_is_array(ctx, stack_top)) {
                      co_return finish(false);
               }

               // Push individual arguments onto the native argument stack
               duk_uarridx_t count = duk_get_length(ctx, stack_top);
               for (duk_uarridx_t i = 0; i < count; ++i) {
                      duk_get_prop_index(ctx, 1, i);
               }

               // Remove both arrays, leaving only the arguments
               duk_remove(ctx, 1);
               duk_remove(ctx, stack_bottom);

               // Unknown operations fail; registered empty handlers terminate successfully
               auto handler = sandbox.yield_handlers.find(op);
               if (handler == sandbox.yield_handlers.end() || !handler->second) {
                      co_return finish(handler != sandbox.yield_handlers.end());
               }

               // Execute the asynchronous native handler
               sandbox.current_operation = op;
               if ((co_await handler->second(ctx, p)) == 0) {
                      // No return value: resume JavaScript with undefined
                      duk_set_top(ctx, 0);
                      duk_push_undefined(ctx);
               } else {
                      // Retain only the handler's return value for resumption
                      duk_replace(ctx, stack_bottom);
                      duk_set_top(ctx, 1);
               }
               sandbox.current_operation.clear();
        }
}

}

