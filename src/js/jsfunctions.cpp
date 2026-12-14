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

#include "jsfunctions.h"
#include <cmath>
#include <algorithm>
#include <cstring>

extern "C" duk_bool_t check_exec_timeout(void* udata);

namespace js {

/** @brief Check the existing sandbox deadline during native loops */
static void check_timeout(duk_context* ctx) {
	duk_memory_functions funcs;
	duk_get_memory_functions(ctx, &funcs);
	if (check_exec_timeout(funcs.udata)) {
		duk_error(ctx, DUK_ERR_RANGE_ERROR, "execution timeout");
	}
}

/** @brief Convert a value to an integer, preserving infinities */
static double integer(duk_context* ctx, duk_idx_t index) {
	double value = duk_to_number(ctx, index);
	return std::isnan(value) ? 0 : std::trunc(value);
}

/** @brief Obtain an array-like length within Duktape's array index range */
static duk_uarridx_t length(duk_context* ctx, duk_idx_t index) {
	duk_get_prop_string(ctx, index, "length");
	double value = integer(ctx, -1);
	duk_pop(ctx);
	if (value > 4294967295.0) {
		duk_error(ctx, DUK_ERR_RANGE_ERROR, "array-like length exceeds engine limit");
	}
	return static_cast<duk_uarridx_t>(std::max(0.0, value));
}

/** @brief Push the object-coerced receiver */
static duk_idx_t receiver(duk_context* ctx) {
	duk_push_this(ctx);
	duk_require_object_coercible(ctx, -1);
	duk_to_object(ctx, -1);
	return duk_get_top_index(ctx);
}

/** @brief Define an ordinary writable, configurable, non-enumerable method if absent */
static void define_method(duk_context* ctx, const char* name, duk_c_function function, duk_idx_t nargs, duk_int_t magic = 0) {
	if (!duk_has_prop_string(ctx, -1, name)) {
		duk_push_string(ctx, name);
		duk_push_c_function(ctx, function, nargs);
		duk_set_magic(ctx, -1, magic);
		duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE | DUK_DEFPROP_SET_WC);
	}
}

/** @brief Implement Array.prototype.includes using SameValueZero */
static duk_ret_t array_includes(duk_context* ctx) {
	duk_idx_t object = receiver(ctx);
	duk_uarridx_t count = length(ctx, object);
	double start = integer(ctx, 1);
	start = start < 0 ? std::max(0.0, count + start) : start;
	for (double i = start; i < count; ++i) {
		check_timeout(ctx);
		duk_get_prop_index(ctx, object, static_cast<duk_uarridx_t>(i));
		bool equal = duk_strict_equals(ctx, 0, -1) || (duk_is_nan(ctx, 0) && duk_is_nan(ctx, -1));
		duk_pop(ctx);
		if (equal) {
			duk_push_true(ctx);
			return 1;
		}
	}
	duk_push_false(ctx);
	return 1;
}

/** @brief Implement Array.prototype.at, including negative indices */
static duk_ret_t array_at(duk_context* ctx) {
	duk_idx_t object = receiver(ctx);
	duk_uarridx_t count = length(ctx, object);
	double index = integer(ctx, 0);
	if (index < 0) {
		index += count;
	}
	if (index < 0 || index >= count) {
		duk_push_undefined(ctx);
	} else {
		duk_get_prop_index(ctx, object, static_cast<duk_uarridx_t>(index));
	}
	return 1;
}

/** @brief Implement find/findIndex/findLast/findLastIndex with native callbacks */
static duk_ret_t array_find(duk_context* ctx) {
	duk_idx_t object = receiver(ctx);
	duk_uarridx_t count = length(ctx, object);
	duk_require_callable(ctx, 0);
	int mode = duk_get_current_magic(ctx);
	for (duk_uarridx_t offset = 0; offset < count; ++offset) {
		check_timeout(ctx);
		duk_uarridx_t index = mode & 2 ? count - offset - 1 : offset;
		duk_get_prop_index(ctx, object, index);
		duk_dup(ctx, 0);
		duk_dup(ctx, 1);
		duk_dup(ctx, -3);
		duk_push_uint(ctx, index);
		duk_dup(ctx, object);
		duk_call_method(ctx, 3);
		bool found = duk_to_boolean(ctx, -1);
		duk_pop(ctx);
		if (found) {
			if (mode & 1) {
				duk_push_uint(ctx, index);
			}
			return 1;
		}
		duk_pop(ctx);
	}
	if (mode & 1) {
		duk_push_int(ctx, -1);
	} else {
		duk_push_undefined(ctx);
	}
	return 1;
}

/** @brief Implement Array.of for ordinary arrays */
static duk_ret_t array_of(duk_context* ctx) {
	duk_idx_t count = duk_get_top(ctx);
	duk_idx_t result = duk_push_array(ctx);
	for (duk_idx_t i = 0; i < count; ++i) {
		check_timeout(ctx);
		duk_dup(ctx, i);
		duk_put_prop_index(ctx, result, i);
	}
	return 1;
}

/** @brief Implement Array.from for array-like objects, with optional mapping */
static duk_ret_t array_from(duk_context* ctx) {
	duk_require_object_coercible(ctx, 0);
	duk_to_object(ctx, 0);
	bool map = !duk_is_undefined(ctx, 1);
	if (map) {
		duk_require_callable(ctx, 1);
	}
	duk_uarridx_t count = length(ctx, 0);
	duk_idx_t result = duk_push_array(ctx);
	for (duk_uarridx_t i = 0; i < count; ++i) {
		check_timeout(ctx);
		if (map) {
			duk_dup(ctx, 1);
			duk_dup(ctx, 2);
		}
		duk_get_prop_index(ctx, 0, i);
		if (map) {
			duk_push_uint(ctx, i);
			duk_call_method(ctx, 2);
		}
		duk_put_prop_index(ctx, result, i);
	}
	return 1;
}

/** @brief Flatten an array into a result, skipping holes and checking the sandbox */
static void flatten(duk_context* ctx, duk_idx_t source, duk_idx_t result, double depth, duk_uarridx_t& next, unsigned nesting, bool map) {
	duk_require_stack(ctx, 12);
	if (nesting > 128) {
		duk_error(ctx, DUK_ERR_RANGE_ERROR, "array nesting limit");
	}
	duk_uarridx_t count = length(ctx, source);
	for (duk_uarridx_t i = 0; i < count; ++i) {
		check_timeout(ctx);
		if (!duk_has_prop_index(ctx, source, i)) {
			continue;
		}
		if (map) {
			duk_dup(ctx, 0);
			duk_dup(ctx, 1);
		}
		duk_get_prop_index(ctx, source, i);
		if (map) {
			duk_push_uint(ctx, i);
			duk_dup(ctx, source);
			duk_call_method(ctx, 3);
		}
		if (depth > 0 && duk_is_array(ctx, -1)) {
			flatten(ctx, duk_get_top_index(ctx), result, depth - 1, next, nesting + 1, false);
			duk_pop(ctx);
		} else {
			if (next == 4294967295U) {
				duk_error(ctx, DUK_ERR_RANGE_ERROR, "array length limit");
			}
			duk_put_prop_index(ctx, result, next++);
		}
	}
}

/** @brief Implement Array.prototype.flat and flatMap */
static duk_ret_t array_flat(duk_context* ctx) {
	bool map = duk_get_current_magic(ctx) != 0;
	if (map) {
		duk_require_callable(ctx, 0);
	}
	double depth = map || duk_is_undefined(ctx, 0) ? 1 : integer(ctx, 0);
	duk_idx_t source = receiver(ctx);
	duk_idx_t result = duk_push_array(ctx);
	duk_uarridx_t next = 0;
	flatten(ctx, source, result, depth, next, 0, map);
	return 1;
}

/** @brief Implement Object.values and Object.entries */
static duk_ret_t object_values(duk_context* ctx) {
	duk_require_object_coercible(ctx, 0);
	duk_to_object(ctx, 0);
	duk_idx_t result = duk_push_array(ctx);
	duk_enum(ctx, 0, DUK_ENUM_OWN_PROPERTIES_ONLY);
	duk_uarridx_t index = 0;
	while (duk_next(ctx, -1, 1)) {
		check_timeout(ctx);
		if (duk_get_current_magic(ctx)) {
			duk_idx_t pair = duk_push_array(ctx);
			duk_dup(ctx, -3);
			duk_put_prop_index(ctx, pair, 0);
			duk_dup(ctx, -2);
			duk_put_prop_index(ctx, pair, 1);
			duk_put_prop_index(ctx, result, index++);
			duk_pop_2(ctx);
		} else {
			duk_put_prop_index(ctx, result, index++);
			duk_pop(ctx);
		}
	}
	duk_pop(ctx);
	return 1;
}

/** @brief Implement Object.fromEntries for array-like entry collections */
static duk_ret_t object_from_entries(duk_context* ctx) {
	duk_require_object_coercible(ctx, 0);
	duk_to_object(ctx, 0);
	duk_uarridx_t count = length(ctx, 0);
	duk_idx_t result = duk_push_object(ctx);
	for (duk_uarridx_t i = 0; i < count; ++i) {
		check_timeout(ctx);
		duk_get_prop_index(ctx, 0, i);
		duk_require_object(ctx, -1);
		duk_get_prop_index(ctx, -1, 0);
		duk_get_prop_index(ctx, -2, 1);
		duk_def_prop(ctx, result, DUK_DEFPROP_HAVE_VALUE | DUK_DEFPROP_SET_WEC);
		duk_pop(ctx);
	}
	return 1;
}

/** @brief Implement Object.hasOwn without consulting the prototype chain */
static duk_ret_t object_has_own(duk_context* ctx) {
	duk_require_object_coercible(ctx, 0);
	duk_to_object(ctx, 0);
	duk_dup(ctx, 1);
	duk_get_prop_desc(ctx, 0, 0);
	duk_push_boolean(ctx, !duk_is_undefined(ctx, -1));
	return 1;
}

/** @brief Implement String.prototype.trimStart and trimEnd using native trim */
static duk_ret_t string_trim(duk_context* ctx) {
	duk_push_this(ctx);
	duk_require_object_coercible(ctx, -1);
	duk_to_string(ctx, -1);
	duk_idx_t source = duk_get_top_index(ctx);
	duk_get_global_string(ctx, "RegExp");
	duk_push_string(ctx, duk_get_current_magic(ctx) ? "[\\s\\uFEFF]+$" : "^[\\s\\uFEFF]+");
	duk_new(ctx, 1);
	duk_get_prop_string(ctx, source, "replace");
	duk_dup(ctx, source);
	duk_dup(ctx, -3);
	duk_push_string(ctx, "");
	duk_call_method(ctx, 2);
	return 1;
}

/** @brief Implement String.prototype.padStart and padEnd using heap-managed strings */
static duk_ret_t string_pad(duk_context* ctx) {
	duk_push_this(ctx);
	duk_require_object_coercible(ctx, -1);
	duk_to_string(ctx, -1);
	duk_idx_t source = duk_get_top_index(ctx);
	double target = integer(ctx, 0);
	duk_size_t count = duk_get_length(ctx, source);
	if (target <= count) {
		return 1;
	}
	if (duk_is_undefined(ctx, 1)) {
		duk_push_string(ctx, " ");
	} else {
		duk_dup(ctx, 1);
		duk_to_string(ctx, -1);
	}
	duk_idx_t fill = duk_get_top_index(ctx);
	duk_size_t fill_length = duk_get_length(ctx, fill);
	if (!fill_length) {
		duk_dup(ctx, source);
		return 1;
	}
	if (target > 8 * 1024 * 1024) {
		return duk_error(ctx, DUK_ERR_RANGE_ERROR, "padding exceeds sandbox limit");
	}
	duk_size_t needed = static_cast<duk_size_t>(target) - count;
	duk_get_prop_string(ctx, fill, "repeat");
	duk_dup(ctx, fill);
	duk_push_number(ctx, std::ceil(static_cast<double>(needed) / fill_length));
	duk_call_method(ctx, 1);
	duk_substring(ctx, -1, 0, needed);
	duk_dup(ctx, source);
	if (duk_get_current_magic(ctx)) {
		duk_swap_top(ctx, -2);
	}
	duk_concat(ctx, 2);
	return 1;
}

/** @brief Implement replaceAll by delegating replacement semantics to native replace */
static duk_ret_t string_replace_all(duk_context* ctx) {
	duk_push_this(ctx);
	duk_require_object_coercible(ctx, -1);
	duk_to_string(ctx, -1);
	duk_idx_t source = duk_get_top_index(ctx);
	duk_get_global_string(ctx, "RegExp");
	if (duk_is_object(ctx, 0) && duk_instanceof(ctx, 0, -1)) {
		duk_get_prop_string(ctx, 0, "global");
		if (!duk_to_boolean(ctx, -1)) {
			return duk_error(ctx, DUK_ERR_TYPE_ERROR, "replaceAll requires a global regexp");
		}
		duk_pop_2(ctx);
		duk_dup(ctx, 0);
	} else {
		duk_size_t size;
		const char* text = duk_to_lstring(ctx, 0, &size);
		if (size > 4 * 1024 * 1024) {
			return duk_error(ctx, DUK_ERR_RANGE_ERROR, "replacement pattern exceeds sandbox limit");
		}
		char* pattern = static_cast<char*>(duk_push_fixed_buffer(ctx, size * 2));
		duk_size_t used = 0;
		for (duk_size_t i = 0; i < size; ++i) {
			check_timeout(ctx);
			if (text[i] && std::strchr("\\^$.*+?()[]{}|", text[i])) {
				pattern[used++] = '\\';
			}
			pattern[used++] = text[i];
		}
		duk_push_lstring(ctx, pattern, used);
		duk_remove(ctx, -2);
		duk_push_string(ctx, "g");
		duk_new(ctx, 2);
	}
	duk_get_prop_string(ctx, source, "replace");
	duk_dup(ctx, source);
	duk_dup(ctx, -3);
	duk_dup(ctx, 1);
	duk_call_method(ctx, 2);
	return 1;
}

void register_stdlib(duk_context* ctx, duk_c_function logger) {
	duk_get_global_string(ctx, "String");
	duk_get_prop_string(ctx, -1, "prototype");
	define_method(ctx, "padStart", string_pad, 2);
	define_method(ctx, "padEnd", string_pad, 2, 1);
	define_method(ctx, "trimStart", string_trim, 0);
	define_method(ctx, "trimEnd", string_trim, 0, 1);
	define_method(ctx, "replaceAll", string_replace_all, 2);
	duk_pop_2(ctx);
	duk_get_global_string(ctx, "Array");
	define_method(ctx, "from", array_from, 3);
	define_method(ctx, "of", array_of, DUK_VARARGS);
	duk_get_prop_string(ctx, -1, "prototype");
	define_method(ctx, "includes", array_includes, 2);
	define_method(ctx, "at", array_at, 1);
	define_method(ctx, "find", array_find, 2);
	define_method(ctx, "findIndex", array_find, 2, 1);
	define_method(ctx, "findLast", array_find, 2, 2);
	define_method(ctx, "findLastIndex", array_find, 2, 3);
	define_method(ctx, "flat", array_flat, 1);
	define_method(ctx, "flatMap", array_flat, 2, 1);
	duk_pop_2(ctx);
	duk_get_global_string(ctx, "Object");
	define_method(ctx, "values", object_values, 1);
	define_method(ctx, "entries", object_values, 1, 1);
	define_method(ctx, "fromEntries", object_from_entries, 1);
	define_method(ctx, "hasOwn", object_has_own, 2);
	duk_pop(ctx);
	duk_push_global_object(ctx);
	if (!duk_has_prop_string(ctx, -1, "globalThis")) {
		duk_push_string(ctx, "globalThis");
		duk_dup(ctx, -2);
		duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE | DUK_DEFPROP_SET_WC);
	}
	if (!duk_has_prop_string(ctx, -1, "console")) {
		duk_push_object(ctx);
		define_method(ctx, "log", logger, DUK_VARARGS);
		define_method(ctx, "debug", logger, DUK_VARARGS);
		define_method(ctx, "info", logger, DUK_VARARGS, 1);
		define_method(ctx, "warn", logger, DUK_VARARGS, 2);
		define_method(ctx, "error", logger, DUK_VARARGS, 3);
		duk_put_prop_string(ctx, -2, "console");
	}
	duk_pop(ctx);
}

}
