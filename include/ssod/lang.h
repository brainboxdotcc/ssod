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

#include <sys/stat.h>
#include <sys/types.h>
#include <dpp/dpp.h>
#include <optional>
#include <ssod/database.h>

/**
 * @brief Internationalisation and translation management.
 *
 * Provides localised game content and interface strings whilst
 * allowing the underlying game logic to operate independently
 * of the player's chosen language.
 */
namespace i18n {

	/**
	 * @brief Obtain the last modification time of a file.
	 *
	 * Used to detect changes to language resources without
	 * unnecessarily reloading their contents.
	 *
	 * @param path Path to the file.
	 * @return Last modification time of the file.
	 */
	time_t get_mtime(const char *path);

	/**
	 * @brief Load language resources for use by the game.
	 *
	 * Makes localised strings available to gameplay and interface
	 * code without requiring repeated reads of language files.
	 *
	 * @param bot Bot cluster used for logging.
	 */
	void load_lang(dpp::cluster &bot);

	/**
	 * @brief Schedule an asynchronous checksum check and refresh changed translations if due.
	 *
	 * Allows translated game content to be updated without restarting
	 * the bot or introducing database latency into gameplay.
	 *
	 * @param bot Bot cluster used for logging.
	 */
	void reload_translations(dpp::cluster& bot);

	/**
	 * @brief Check whether language resources require reloading.
	 *
	 * Allows changes to language files to take effect whilst
	 * the game remains operational.
	 *
	 * @param bot Bot cluster used for logging.
	 */
	void check_lang_reload(dpp::cluster &bot);

	/**
	 * @brief Attempt to obtain a localised book description.
	 *
	 * @param i Book item to translate.
	 * @param lang Requested language code.
	 * @return Translated book information, or std::nullopt if unavailable.
	 */
	std::optional<item_desc> try_translate_book(const item& i, const std::string& lang);

	/**
	 * @brief Attempt to obtain a localised food description.
	 *
	 * @param i Food item to translate.
	 * @param lang Requested language code.
	 * @return Translated food information, or std::nullopt if unavailable.
	 */
	std::optional<item_desc> try_translate_food(const item& i, const std::string& lang);

	/**
	 * @brief Attempt to obtain a localised ingredient description.
	 *
	 * @param i Ingredient item to translate.
	 * @param lang Requested language code.
	 * @return Translated ingredient information, or std::nullopt if unavailable.
	 */
	std::optional<item_desc> try_translate_ingredient(const item& i, const std::string& lang);

	/**
	 * @brief Attempt to obtain a localised game item description.
	 *
	 * Keeps translated item information separate from the internal
	 * item identifiers used by gameplay and persistence.
	 *
	 * @param i Game item to translate.
	 * @param lang Requested language code.
	 * @return Translated item information, or std::nullopt if unavailable.
	 */
	std::optional<item_desc> try_translate_item_desc(const item& i, const std::string& lang);

	/**
	 * @brief Retrieve translations for specified fields of a game content record.
	 *
	 * Provides access to cached translations without requiring
	 * individual database queries during gameplay. The result set
	 * interface allows callers to consume translations in the same
	 * manner as other game content.
	 *
	 * @param table_cols Table and column identifiers for the requested translations.
	 * @param row_id Identifier of the source content record.
	 * @param lang Requested language code.
	 * @return Result set containing the available translations.
	 */
	db::resultset fetch_translations(const std::vector<std::string>& table_cols, const std::string& row_id, const std::string& lang);
}