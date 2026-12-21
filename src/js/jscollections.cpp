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

#include "jscollections.h"
#include <cstring>

extern "C" duk_bool_t check_exec_timeout(void* udata);

namespace js {

static constexpr const char* storage_key = DUK_HIDDEN_SYMBOL("collection.storage");
static constexpr const char* kind_key = DUK_HIDDEN_SYMBOL("collection.kind");
static constexpr const char* marker = "$ssod.collection.v1";
static constexpr const char* parse_key = DUK_HIDDEN_SYMBOL("collection.parse");
static constexpr const char* reviver_key = DUK_HIDDEN_SYMBOL("collection.reviver");
static constexpr const char* map_proto = DUK_HIDDEN_SYMBOL("collection.map.prototype");
static constexpr const char* set_proto = DUK_HIDDEN_SYMBOL("collection.set.prototype");

/** @brief Enforce the existing interpreter deadline during native iteration. */
static void check_timeout(duk_context* ctx) {
	duk_memory_functions funcs;
	duk_get_memory_functions(ctx, &funcs);
	if (check_exec_timeout(funcs.udata)) {
		duk_error(ctx, DUK_ERR_RANGE_ERROR, "execution timeout");
	}
}

/** @brief Push a collection's private array, validating its receiver and kind. */
static duk_idx_t storage(duk_context* ctx, duk_idx_t object, int kind = 0) {
	object = duk_normalize_index(ctx, object);
	duk_get_prop_string(ctx, object, kind_key);
	int actual = duk_get_int(ctx, -1);
	duk_pop(ctx);
	if (!actual || (kind && actual != kind)) {
		duk_error(ctx, DUK_ERR_TYPE_ERROR, "invalid collection receiver");
	}
	duk_get_prop_string(ctx, object, storage_key);
	if (!duk_is_array(ctx, -1)) {
		duk_error(ctx, DUK_ERR_TYPE_ERROR, "invalid collection storage");
	}
	return duk_get_top_index(ctx);
}

/** @brief Find a key using SameValueZero, returning length when absent. */
static duk_uarridx_t find_key(duk_context* ctx, duk_idx_t array, duk_idx_t key, bool map) {
	array = duk_normalize_index(ctx, array);
	key = duk_normalize_index(ctx, key);
	duk_uarridx_t count = duk_get_length(ctx, array);
	for (duk_uarridx_t i = 0; i < count; ++i) {
		check_timeout(ctx);
		duk_get_prop_index(ctx, array, i);
		if (map) {
			duk_get_prop_index(ctx, -1, 0);
		}
		bool equal = duk_strict_equals(ctx, key, -1) || (duk_is_nan(ctx, key) && duk_is_nan(ctx, -1));
		duk_pop_n(ctx, map ? 2 : 1);
		if (equal) {
			return i;
		}
	}
	return count;
}

/** @brief Insert or replace an entry, retaining insertion order. */
static void insert(duk_context* ctx, duk_idx_t array, duk_idx_t key, duk_idx_t value, bool map) {
	array = duk_normalize_index(ctx, array);
	key = duk_normalize_index(ctx, key);
	value = duk_normalize_index(ctx, value);
	duk_uarridx_t index = find_key(ctx, array, key, map);
	if (map) {
		duk_push_array(ctx);
		duk_dup(ctx, key);
		duk_put_prop_index(ctx, -2, 0);
		duk_dup(ctx, value);
		duk_put_prop_index(ctx, -2, 1);
	} else {
		duk_dup(ctx, key);
	}
	duk_put_prop_index(ctx, array, index);
}

/** @brief Initialise private storage and populate it from an array of values or pairs. */
static void initialise(duk_context* ctx, duk_idx_t object, duk_idx_t input, bool map) {
	object = duk_normalize_index(ctx, object);
	input = duk_normalize_index(ctx, input);
	duk_push_int(ctx, map ? 1 : 2);
	duk_put_prop_string(ctx, object, kind_key);
	duk_push_array(ctx);
	duk_dup(ctx, -1);
	duk_put_prop_string(ctx, object, storage_key);
	duk_idx_t array = duk_get_top_index(ctx);
	if (!duk_is_null_or_undefined(ctx, input)) {
		if (!duk_is_array(ctx, input)) {
			duk_error(ctx, DUK_ERR_TYPE_ERROR, "collection constructor requires an array");
		}
		duk_uarridx_t count = duk_get_length(ctx, input);
		for (duk_uarridx_t i = 0; i < count; ++i) {
			check_timeout(ctx);
			duk_get_prop_index(ctx, input, i);
			if (map) {
				duk_require_object(ctx, -1);
				duk_get_prop_index(ctx, -1, 0);
				duk_get_prop_index(ctx, -2, 1);
				insert(ctx, array, -2, -1, true);
				duk_pop_2(ctx);
			} else {
				insert(ctx, array, -1, -1, false);
			}
			duk_pop(ctx);
		}
	}
	duk_pop(ctx);
}

/** @brief Construct a Map or Set from an optional array. */
static duk_ret_t construct(duk_context* ctx) {
	if (!duk_is_constructor_call(ctx)) {
		return duk_error(ctx, DUK_ERR_TYPE_ERROR, "collection requires new");
	}
	duk_push_this(ctx);
	initialise(ctx, -1, 0, duk_get_current_magic(ctx) == 1);
	return 0;
}

/** @brief Implement Map.set and Set.add, returning the receiver. */
static duk_ret_t add(duk_context* ctx) {
	bool map = duk_get_current_magic(ctx) == 1;
	duk_push_this(ctx);
	duk_idx_t object = duk_get_top_index(ctx);
	duk_idx_t array = storage(ctx, object, map ? 1 : 2);
	insert(ctx, array, 0, map ? 1 : 0, map);
	duk_dup(ctx, object);
	return 1;
}

/** @brief Implement Map.get and both collection has methods. */
static duk_ret_t lookup(duk_context* ctx) {
	int mode = duk_get_current_magic(ctx);
	duk_push_this(ctx);
	duk_idx_t array = storage(ctx, -1, mode == 2 ? 2 : 1);
	duk_uarridx_t index = find_key(ctx, array, 0, mode != 2);
	bool found = index < duk_get_length(ctx, array);
	if (mode == 0) {
		if (found) {
			duk_get_prop_index(ctx, array, index);
			duk_get_prop_index(ctx, -1, 1);
		} else {
			duk_push_undefined(ctx);
		}
	} else {
		duk_push_boolean(ctx, found);
	}
	return 1;
}

/** @brief Delete an entry and compact the backing array. */
static duk_ret_t remove(duk_context* ctx) {
	bool map = duk_get_current_magic(ctx) == 1;
	duk_push_this(ctx);
	duk_idx_t array = storage(ctx, -1, map ? 1 : 2);
	duk_uarridx_t count = duk_get_length(ctx, array);
	duk_uarridx_t index = find_key(ctx, array, 0, map);
	if (index == count) {
		duk_push_false(ctx);
		return 1;
	}
	for (duk_uarridx_t i = index; i + 1 < count; ++i) {
		check_timeout(ctx);
		duk_get_prop_index(ctx, array, i + 1);
		duk_put_prop_index(ctx, array, i);
	}
	duk_set_length(ctx, array, count - 1);
	duk_push_true(ctx);
	return 1;
}

/** @brief Clear all collection entries. */
static duk_ret_t clear(duk_context* ctx) {
	duk_push_this(ctx);
	duk_idx_t array = storage(ctx, -1, duk_get_current_magic(ctx));
	duk_set_length(ctx, array, 0);
	return 0;
}

/** @brief Return the number of entries through the size getter. */
static duk_ret_t size(duk_context* ctx) {
	duk_push_this(ctx);
	duk_idx_t array = storage(ctx, -1, duk_get_current_magic(ctx));
	duk_push_uint(ctx, duk_get_length(ctx, array));
	return 1;
}

/** @brief Push an independent array of keys, values or entry pairs. */
static duk_idx_t snapshot(duk_context* ctx, duk_idx_t array, bool map, int mode) {
	array = duk_normalize_index(ctx, array);
	duk_idx_t result = duk_push_array(ctx);
	duk_uarridx_t count = duk_get_length(ctx, array);
	for (duk_uarridx_t i = 0; i < count; ++i) {
		check_timeout(ctx);
		duk_get_prop_index(ctx, array, i);
		if (mode == 2) {
			duk_idx_t pair = duk_push_array(ctx);
			for (duk_uarridx_t j = 0; j < 2; ++j) {
				if (map) {
					duk_get_prop_index(ctx, pair - 1, j);
				} else {
					duk_dup(ctx, pair - 1);
				}
				duk_put_prop_index(ctx, pair, j);
			}
			duk_remove(ctx, pair - 1);
		} else if (map) {
			duk_get_prop_index(ctx, -1, mode);
			duk_remove(ctx, -2);
		}
		duk_put_prop_index(ctx, result, i);
	}
	return result;
}

/** @brief Return a snapshot array (rather than an ES iterator). */
static duk_ret_t enumerate(duk_context* ctx) {
	int magic = duk_get_current_magic(ctx);
	bool map = magic < 3;
	duk_push_this(ctx);
	duk_idx_t array = storage(ctx, -1, map ? 1 : 2);
	snapshot(ctx, array, map, magic % 3);
	return 1;
}

/** @brief Produce a tagged JSON representation without exposing private storage. */
static duk_ret_t to_json(duk_context* ctx) {
	bool map = duk_get_current_magic(ctx) == 1;
	duk_push_this(ctx);
	duk_idx_t array = storage(ctx, -1, map ? 1 : 2);
	duk_idx_t result = duk_push_bare_object(ctx);
	duk_push_string(ctx, map ? "Map" : "Set");
	duk_put_prop_string(ctx, result, marker);
	snapshot(ctx, array, map, map ? 2 : 1);
	duk_put_prop_string(ctx, result, "data");
	return 1;
}

/** @brief Recognise only the reserved two-property JSON envelope. */
static bool is_envelope(duk_context* ctx, duk_idx_t object) {
	duk_enum(ctx, object, DUK_ENUM_OWN_PROPERTIES_ONLY);
	unsigned int count = 0;
	bool has_marker = false;
	bool has_data = false;
	while (duk_next(ctx, -1, 0)) {
		const char* key = duk_get_string(ctx, -1);
		has_marker |= key && std::strcmp(key, marker) == 0;
		has_data |= key && std::strcmp(key, "data") == 0;
		duk_pop(ctx);
		if (++count > 2) {
			break;
		}
	}
	duk_pop(ctx);
	return count == 2 && has_marker && has_data;
}

/** @brief Restore tagged collections bottom-up, then invoke an optional user reviver. */
static duk_ret_t revive(duk_context* ctx) {
	check_timeout(ctx);
	if (duk_is_object(ctx, 1) && !duk_is_array(ctx, 1) && is_envelope(ctx, 1)) {
		duk_get_prop_string(ctx, 1, marker);
		const char* type = duk_get_string(ctx, -1);
		int kind = type && std::strcmp(type, "Map") == 0 ? 1 : type && std::strcmp(type, "Set") == 0 ? 2 : 0;
		duk_pop(ctx);
		if (kind) {
			duk_get_prop_string(ctx, 1, "data");
			if (duk_is_array(ctx, -1)) {
				duk_idx_t input = duk_get_top_index(ctx);
				duk_idx_t object = duk_push_object(ctx);
				duk_push_heap_stash(ctx);
				duk_get_prop_string(ctx, -1, kind == 1 ? map_proto : set_proto);
				duk_remove(ctx, -2);
				duk_set_prototype(ctx, object);
				initialise(ctx, object, input, kind == 1);
				duk_replace(ctx, 1);
			}
			duk_pop(ctx);
		}
	}
	duk_push_current_function(ctx);
	duk_get_prop_string(ctx, -1, reviver_key);
	if (duk_is_callable(ctx, -1)) {
		duk_push_this(ctx);
		duk_dup(ctx, 0);
		duk_dup(ctx, 1);
		duk_call_method(ctx, 2);
	} else {
		duk_dup(ctx, 1);
	}
	return 1;
}

/** @brief Delegate parsing to Duktape's original JSON parser with our reviver. */
static duk_ret_t parse(duk_context* ctx) {
	duk_push_heap_stash(ctx);
	duk_get_prop_string(ctx, -1, parse_key);
	duk_dup(ctx, 0);
	duk_push_c_function(ctx, revive, 2);
	duk_dup(ctx, 1);
	duk_put_prop_string(ctx, -2, reviver_key);
	duk_call(ctx, 2);
	return 1;
}

/** @brief Register a writable, configurable, non-enumerable native method. */
static void method(duk_context* ctx, const char* name, duk_c_function function, duk_idx_t nargs, int magic) {
	duk_push_string(ctx, name);
	duk_push_c_function(ctx, function, nargs);
	duk_set_magic(ctx, -1, magic);
	duk_def_prop(ctx, -3, DUK_DEFPROP_HAVE_VALUE | DUK_DEFPROP_SET_WC);
}

/** @brief Install one collection constructor and its prototype. */
static void register_collection(duk_context* ctx, bool map) {
	int kind = map ? 1 : 2;
	duk_idx_t constructor = duk_push_c_function(ctx, construct, 1);
	duk_set_magic(ctx, constructor, kind);
	duk_idx_t prototype = duk_push_object(ctx);
	method(ctx, map ? "set" : "add", add, map ? 2 : 1, kind);
	if (map) {
		method(ctx, "get", lookup, 1, 0);
	}
	method(ctx, "has", lookup, 1, kind);
	method(ctx, "delete", remove, 1, kind);
	method(ctx, "clear", clear, 0, kind);
	method(ctx, "keys", enumerate, 0, map ? 0 : 3);
	method(ctx, "values", enumerate, 0, map ? 1 : 4);
	method(ctx, "entries", enumerate, 0, map ? 2 : 5);
	method(ctx, "toJSON", to_json, 0, kind);
	duk_push_string(ctx, "size");
	duk_push_c_function(ctx, size, 0);
	duk_set_magic(ctx, -1, kind);
	duk_def_prop(ctx, prototype, DUK_DEFPROP_HAVE_GETTER | DUK_DEFPROP_SET_C);
	duk_push_string(ctx, "constructor");
	duk_dup(ctx, constructor);
	duk_def_prop(ctx, prototype, DUK_DEFPROP_HAVE_VALUE | DUK_DEFPROP_SET_WC);
	duk_push_heap_stash(ctx);
	duk_dup(ctx, prototype);
	duk_put_prop_string(ctx, -2, map ? map_proto : set_proto);
	duk_pop(ctx);
	duk_put_prop_string(ctx, constructor, "prototype");
	duk_put_global_string(ctx, map ? "Map" : "Set");
}

void register_collections(duk_context* ctx) {
	register_collection(ctx, true);
	register_collection(ctx, false);
	duk_get_global_string(ctx, "JSON");
	duk_get_prop_string(ctx, -1, "parse");
	duk_push_heap_stash(ctx);
	duk_dup(ctx, -2);
	duk_put_prop_string(ctx, -2, parse_key);
	duk_pop_2(ctx);
	method(ctx, "parse", parse, 2, 0);
	duk_pop(ctx);
}

}
