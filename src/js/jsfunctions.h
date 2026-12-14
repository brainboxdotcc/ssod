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
#include "duktape.h"

namespace js {

/**
 * @brief Register missing standard JavaScript functions on a new heap
 * @param ctx Duktape interpreter context
 * @param logger Native console logging callback (magic 0=debug, 1=info, 2=warning, 3=error)
 */
void register_stdlib(duk_context* ctx, duk_c_function logger);

}
