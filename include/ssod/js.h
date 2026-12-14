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
#include <dpp/dpp.h>
#include <dpp/json.h>
#include <map>
#include <string>
#include <ssod/ssod.h>
#include <ssod/paragraph.h>
#include <ssod/game_player.h>

/**
 * @brief This namespace contains functions which relate to the duktape javascript
 * interpreter. The interpreter supports cooperative execution using Duktape
 * threads, allowing scripts to suspend whilst awaiting asynchronous database
 * and paragraph parser operations.
 *
 * Scripts execute within C++ coroutines without requiring a dedicated thread
 * pool. Each execution has an independent interpreter heap and sandbox.
 * Existing javascript scripts do not require modification to support
 * asynchronous execution.
 */
namespace js {

	/**
	 * @brief A list of variables to instantiate in the javascript environment
	 */
	using var_list = std::map<std::string, json>;

	/**
	 * @brief The result of a javascript execution, new player and paragraph content
	 */
	struct script_result {
		/**
		 * @brief True if script didn't error
		 */
		bool success{};
		/**
		 * @brief New player data, may be mutated by script
		 */
		player current_player;
		/**
		 * @brief New paragraph data, may be mutated by script
		 */
		paragraph p;
	};

	/**
	 * @brief Initialise the duktape interpreter subsystem
	 * @param bot dpp cluster instance
	 */
	void init(dpp::cluster& bot);

	/**
	 * @brief Execute an asynchronous js script
	 *
	 * Script execution suspends when an asynchronous database or parser
	 * operation is required, and resumes when the result is available.
	 * Scripts which do not require asynchronous operations may complete
	 * without suspending.
	 *
	 * Each execution operates on independent copies of the paragraph
	 * and player, with the resulting state returned upon completion.
	 *
	 * @param script Script body
	 * @param p current paragraph
	 * @param current_player current player
	 * @param vars variables to create in the instance
	 * @return dpp::task to be co_awaited for script_result
	 */
	dpp::task<script_result> co_run(std::string script, paragraph& p, player& current_player, var_list vars);
}
