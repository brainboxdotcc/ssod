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
#include <ssod/ssod.h>
#include <ssod/lang.h>
#include <sys/stat.h>
#include <fmt/format.h>
#include <dpp/dpp.h>
#include <ssod/database.h>
#include <algorithm>
#include <limits>
#include <memory>
#include <string_view>
#include <tuple>
#include <cstring>

namespace i18n {

	std::shared_mutex lang_mutex;
	static dpp::interaction_create_t english{};
	time_t last_lang{0};
	json *lang{nullptr};

	/** @brief Compact index into the shared translation text buffer. */
	struct translation_entry {
		uint32_t table, key, language, value;
	};

	/** @brief Immutable snapshot of the database-backed translations. */
	struct translation_cache {
		std::vector<translation_entry> entries;
		std::string text;

		/**
		 * @brief Append a length-prefixed string to the text buffer.
		 * @param value String to store
		 * @return Offset of the stored string
		 */
		uint32_t append(std::string_view value) {
			if (text.size() + sizeof(uint32_t) + value.size() > std::numeric_limits<uint32_t>::max()) {
				throw std::length_error("Translation cache exceeds 4GB");
			}
			uint32_t offset = static_cast<uint32_t>(text.size());
			uint32_t length = static_cast<uint32_t>(value.size());
			text.append(reinterpret_cast<const char*>(&length), sizeof(length));
			text.append(value);
			return offset;
		}

		/**
		 * @brief Retrieve a string from the text buffer.
		 * @param offset String offset
		 * @return View valid for the lifetime of this snapshot
		 */
		std::string_view get(uint32_t offset) const {
			uint32_t length;
			std::memcpy(&length, text.data() + offset, sizeof(length));
			return {text.data() + offset + sizeof(length), length};
		}

		/**
		 * @brief Obtain the sortable key for an index entry.
		 * @param entry Index entry
		 * @return Table, row key and language
		 */
		auto key(const translation_entry& entry) const {
			return std::tuple{get(entry.table), get(entry.key), get(entry.language)};
		}

		/**
		 * @brief Find the first matching entry in the sorted index.
		 * @param table Table or translation field
		 * @param row Row identifier or source name
		 * @param language Language code
		 * @return Iterator to the first possible match
		 */
		auto find(std::string_view table, std::string_view row, std::string_view language) const {
			return std::lower_bound(entries.begin(), entries.end(), std::tuple{table, row, language},
				[this](const translation_entry& entry, const auto& wanted) { return key(entry) < wanted; });
		}
	};

	static std::mutex translation_mutex;
	static std::shared_ptr<const translation_cache> translations;
	static bool translation_loading{false};
	static std::map<std::string, std::string> translation_checksums;
	static time_t next_translation_reload{0};

	/** @brief Obtain a snapshot without holding the mutex during lookups. */
	static std::shared_ptr<const translation_cache> translation_snapshot() {
		std::lock_guard lock(translation_mutex);
		return translations;
	}

	/**
	 * @brief Normalise ASCII source item names for case-insensitive lookup.
	 * @param name Original item name
	 * @return Normalised name
	 */
	static std::string source_key(std::string name) {
		for (auto& c : name) {
			if (c >= 'A' && c <= 'Z') {
				c += 'a' - 'A';
			}
		}
		return name;
	}

	/** @brief Finish a translation refresh or checksum check and schedule the next check. */
	static void finish_translation_reload() {
		std::lock_guard lock(translation_mutex);
		next_translation_reload = time(nullptr) + 300;
		translation_loading = false;
	}

	/**
	 * @brief Rebuild the translation cache after a checksum change.
	 * @param bot Bot cluster used for logging
	 * @param checksums Table checksums obtained before loading the data
	 */
	static void rebuild_translations(dpp::cluster& bot, const std::map<std::string, std::string>& checksums) {
		db::query_callback(
			"SELECT table_col AS kind, CAST(row_id AS CHAR) AS row_key, language, translation AS value FROM translations "
			"WHERE table_col IN ('game_item_descs/name', 'game_item_descs/idesc', 'food/name', 'food/description', "
			"'ingredients/ingredient_name', 'books/title', 'quests/description', 'quests/title', "
			"'quest_steps/failure_text', 'quest_steps/step_text', 'quest_steps/success_text') "
			"UNION ALL SELECT 'game_item_descs', name, '', CAST(id AS CHAR) FROM game_item_descs "
			"UNION ALL SELECT 'food', name, '', CAST(id AS CHAR) FROM food "
			"UNION ALL SELECT 'ingredients', ingredient_name, '', CAST(id AS CHAR) FROM ingredients "
			"UNION ALL SELECT 'books', title, '', CAST(id AS CHAR) FROM books "
			"UNION ALL SELECT 'books/author', CAST(id AS CHAR), '', author FROM books", {},
			[&bot, checksums](const db::resultset& rows) {
				try {
					if (!rows.error.empty()) {
						throw std::runtime_error(rows.error);
					}
					auto cache = std::make_shared<translation_cache>();
					cache->entries.reserve(rows.size());
					std::map<std::string, uint32_t> common;
					auto intern = [&](const std::string& value) {
						auto found = common.find(value);
						if (found != common.end()) {
							return found->second;
						}
						return common.emplace(value, cache->append(value)).first->second;
					};
					for (const auto& row : rows) {
						auto kind = row.at("kind");
						auto key = row.at("row_key");
						if (kind.find('/') == std::string::npos) {
							key = source_key(key);
						}
						cache->entries.push_back({intern(kind), cache->append(key), intern(row.at("language")), cache->append(row.at("value"))});
					}
					std::stable_sort(cache->entries.begin(), cache->entries.end(), [&](const auto& a, const auto& b) {
						return cache->key(a) < cache->key(b);
					});
					cache->text.shrink_to_fit();
					bot.log(dpp::ll_info, fmt::format("Database translation cache: {} entries, {} bytes", cache->entries.size(), cache->text.capacity() + cache->entries.capacity() * sizeof(translation_entry)));
					std::lock_guard lock(translation_mutex);
					translation_checksums = checksums;
					translations = std::move(cache);
				} catch (const std::exception& e) {
					bot.log(dpp::ll_warning, fmt::format("Database translation cache reload failed: {}", e.what()));
				}
				finish_translation_reload();
			});
	}

	void reload_translations(dpp::cluster& bot) {
		{
			std::lock_guard lock(translation_mutex);
			if (translation_loading || time(nullptr) < next_translation_reload) {
				return;
			}
			translation_loading = true;
		}
		try {
			db::query_callback("CHECKSUM TABLE translations, game_item_descs, food, ingredients, books", {},
				[&bot](const db::resultset& rows) {
					try {
						if (!rows.error.empty()) {
							throw std::runtime_error(rows.error);
						}
						std::map<std::string, std::string> checksums;
						for (const auto& row : rows) {
							const auto& checksum = row.at("Checksum");
							if (checksum.empty()) {
								throw std::runtime_error("Table checksum unavailable: " + row.at("Table"));
							}
							checksums.emplace(row.at("Table"), checksum);
						}
						if (checksums.size() != 5) {
							throw std::runtime_error("Incomplete translation table checksums");
						}
						bool changed;
						{
							std::lock_guard lock(translation_mutex);
							changed = !translations || checksums != translation_checksums;
						}
						if (changed) {
							rebuild_translations(bot, checksums);
							return;
						}
					} catch (const std::exception& e) {
						bot.log(dpp::ll_warning, fmt::format("Database translation checksum check failed: {}", e.what()));
					}
					finish_translation_reload();
				});
		} catch (const std::exception& e) {
			bot.log(dpp::ll_warning, fmt::format("Database translation checksum check failed: {}", e.what()));
			finish_translation_reload();
		}
	}

	time_t get_mtime(const char *path) {
		struct stat stat_buf{};
		if (stat(path, &stat_buf) == -1) {
			return 0;
		}
		return stat_buf.st_mtime;
	}

	void check_lang_reload(dpp::cluster &bot) {
		reload_translations(bot);
		if (get_mtime("../lang.json") > last_lang) {
			std::unique_lock lang_lock(lang_mutex);
			last_lang = get_mtime("../lang.json");
			std::ifstream langfile("../lang.json");
			json *new_lang = new json();
			try {
				json *old_lang = lang;

				// Parse updated contents
				langfile >> *new_lang;

				lang = new_lang;
				delete old_lang;
			}
			catch (const std::exception &e) {
				bot.log(dpp::ll_error, fmt::format("Error in lang.json: ", e.what()));
				//sentry::log_catch(typeid(e).name(), e.what());
				delete new_lang;
			}
		}
	}

	void load_lang(dpp::cluster &bot) {
		std::unique_lock lang_lock(lang_mutex);
		last_lang = get_mtime("../lang.json");
		english.command.locale = "en";
		std::ifstream lang_file("../lang.json");
		lang = new json();
		lang_file >> *lang;
		bot.log(dpp::ll_info, fmt::format("Language strings count: {}", lang->size()));
	}

	std::string tr(const std::string &k, const dpp::interaction_create_t &interaction) {
		std::string lang_name{interaction.command.locale.substr(0, 2)};
		std::shared_lock lang_lock(lang_mutex);
		try {
			auto o = lang->find(k);
			if (o != lang->end()) {
				auto v = o->find(lang_name);
				if (v != o->end()) {
					return v->get<std::string>();
				}
				return tr(k, english);
			}
		}
		catch (const std::exception &e) {
			//sentry::log_catch(typeid(e).name(), e.what());
		}
		return k;
	}

	std::string discord_lang(const std::string &l) {
		if (l == "es") {
			return "es-ES";
		} else if (l == "pt") {
			return "pt-BR";
		} else if (l == "sv") {
			return "sv-SE";
		} else if (l == "zh") {
			return "zh-CN";
		}
		return l;
	};

	dpp::command_option_choice tr(dpp::command_option_choice choice) {
		auto o = lang->find(choice.name);
		if (o != lang->end()) {
			dpp::interaction_create_t e{};
			for (auto v = o->begin(); v != o->end(); ++v) {
				if (v.key() == "en") {
					continue;
				}
				/* Note: We don't translate the value for choice, this remains constant internally */
				e.command.locale = discord_lang(v.key());
				choice.add_localization(e.command.locale, tr(choice.name, e));
			}
			choice.name = tr(choice.name, english);
		}
		return choice;
	}

	dpp::command_option tr(dpp::command_option opt) {
		auto o = lang->find(opt.name);
		if (o != lang->end()) {
			dpp::interaction_create_t e{};
			for (auto v = o->begin(); v != o->end(); ++v) {
				if (v.key() == "en") {
					continue;
				}
				e.command.locale = discord_lang(v.key());
				opt.add_localization(e.command.locale, tr(opt.name, e), tr(opt.description, e));
			}
			opt.name = tr(opt.name, english);
			opt.description = tr(opt.description, english);
		}
		for (auto &choice: opt.choices) {
			choice = tr(choice);
		}
		for (auto &option: opt.options) {
			option = tr(option);
		}
		return opt;
	}

	/**
	 * @brief Retrieve matching translation rows from a single cache snapshot.
	 * @param cache Translation snapshot
	 * @param table_cols Translation fields
	 * @param row_id Source row identifier
	 * @param lang Language code
	 * @return Rows ordered by table_col
	 */
	static db::resultset fetch_cached(const translation_cache& cache, const std::vector<std::string>& table_cols, const std::string& row_id, const std::string& lang) {
		db::resultset result;
		auto fields = table_cols;
		std::sort(fields.begin(), fields.end());
		fields.erase(std::unique(fields.begin(), fields.end()), fields.end());
		for (const auto& field : fields) {
			auto wanted = std::tuple<std::string_view, std::string_view, std::string_view>{field, row_id, lang};
			for (auto it = cache.find(field, row_id, lang); it != cache.entries.end() && cache.key(*it) == wanted; ++it) {
				db::row row;
				row.emplace("table_col", field);
				row.emplace("row_id", row_id);
				row.emplace("language", lang);
				row.emplace("translation", std::string(cache.get(it->value)));
				result.emplace_back(row);
			}
		}
		return result;
	}

	db::resultset fetch_translations(const std::vector<std::string>& table_cols, const std::string& row_id, const std::string& lang) {
		auto cache = translation_snapshot();
		return cache ? fetch_cached(*cache, table_cols, row_id, lang) : db::resultset{};
	}

	/**
	 * @brief Find a source item identifier or author in the cache.
	 * @param cache Translation snapshot
	 * @param table Source table
	 * @param key Source name or identifier
	 * @return Matching value, if present
	 */
	static std::optional<std::string> source_value(const translation_cache& cache, std::string_view table, std::string_view key) {
		auto it = cache.find(table, key, "");
		if (it != cache.entries.end() && cache.key(*it) == std::tuple{table, key, std::string_view{}}) {
			return std::string(cache.get(it->value));
		}
		return std::nullopt;
	}

	std::optional<item_desc> try_translate_item_desc(const item& i, const std::string& lang) {
		auto cache = translation_snapshot();
		if (!cache) return std::nullopt;
		auto id = source_value(*cache, "game_item_descs", source_key(i.name));
		if (!id) return std::nullopt;
		auto translated = fetch_cached(*cache, {"game_item_descs/name", "game_item_descs/idesc"}, *id, lang);
		if (translated.size() == 2) {
			return item_desc{.name = translated[1].at("translation"), .description = translated[0].at("translation")};
		}
		return std::nullopt;
	}

	std::optional<item_desc> try_translate_food(const item& i, const std::string& lang) {
		auto cache = translation_snapshot();
		if (!cache) return std::nullopt;
		auto id = source_value(*cache, "food", source_key(i.name));
		if (!id) return std::nullopt;
		auto translated = fetch_cached(*cache, {"food/name", "food/description"}, *id, lang);
		if (translated.size() == 2) {
			return item_desc{.name = translated[1].at("translation"), .description = translated[0].at("translation")};
		}
		return std::nullopt;
	}

	std::optional<item_desc> try_translate_ingredient(const item& i, const std::string& lang, const dpp::interaction_create_t& event) {
		auto cache = translation_snapshot();
		if (!cache) return std::nullopt;
		auto id = source_value(*cache, "ingredients", source_key(i.name));
		if (!id) return std::nullopt;
		auto translated = fetch_cached(*cache, {"ingredients/ingredient_name"}, *id, lang);
		if (!translated.empty()) {
			return item_desc{.name = translated[0].at("translation"), .description = tr("COOK_ME", event)};
		}
		return std::nullopt;
	}

	std::optional<item_desc> try_translate_book(const item& i, const std::string& lang) {
		auto cache = translation_snapshot();
		if (!cache) return std::nullopt;
		auto id = source_value(*cache, "books", source_key(i.name));
		if (!id) return std::nullopt;
		auto translated = fetch_cached(*cache, {"books/title"}, *id, lang);
		if (!translated.empty()) {
			return item_desc{.name = translated[0].at("translation"), .description = source_value(*cache, "books/author", *id).value_or("")};
		}
		return std::nullopt;
	}


	item_desc tr(const item &i, const std::string &description, const dpp::interaction_create_t &event) {
		const std::string language = event.command.locale.substr(0, 2);

		if (language == "en") {
			return {.name = i.name, .description = description};
		}

		if (auto result = try_translate_item_desc(i, language)) {
			return *result;
		}
		if (auto result = try_translate_food(i, language)) {
			return *result;
		}
		if (auto result = try_translate_ingredient(i, language, event)) {
			return *result;
		}
		if (auto result = try_translate_book(i, language)) {
			return *result;
		}

		return {.name = i.name, .description = description};
	}

	item_desc tr(const stacked_item &i, const std::string &description, const dpp::interaction_create_t &event) {
		return tr(item{ .name = i.name, .flags = i.flags}, description, event);
	}

	dpp::slashcommand tr(dpp::slashcommand cmd) {
		auto o = lang->find(cmd.name);
		if (o != lang->end()) {
			dpp::interaction_create_t e{};
			for (auto v = o->begin(); v != o->end(); ++v) {
				if (v.key() == "en") {
					continue;
				}
				e.command.locale = discord_lang(v.key());
				cmd.add_localization(e.command.locale, tr(cmd.name, e), tr(cmd.description, e));
			}
			cmd.name = tr(cmd.name, english);
			cmd.description = tr(cmd.description, english);
		}
		for (auto &option: cmd.options) {
			option = tr(option);
		}
		return cmd;
	}

};
