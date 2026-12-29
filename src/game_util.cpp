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
#include <ssod/game_util.h>
#include <fmt/format.h>
#include <ssod/database.h>
#include <ssod/query_builder.h>
#include <dpp/dpp.h>
#include <ssod/aes.h>
#include <ssod/ssod.h>
#include <ssod/js.h>
#include <ssod/paragraph.h>
#include <ssod/game_player.h>
#include <ssod/tables.h>

using namespace i18n;

dpp::component help_button(const dpp::interaction_create_t& event) {
	return dpp::component()
		.set_type(dpp::cot_button)
		.set_id(security::encrypt("player_nav_help"))
		.set_label(tr("GET_HELP", event))
		.set_url("https://discord.gg/brainbox")
		.set_style(dpp::cos_link);
}

dpp::task<sale_info> get_sale_info(const std::string& name) {
	std::vector<std::string> names{name};
	auto results = co_await get_sale_info(names);
	co_return results.empty() ? sale_info{} : results.front();
}

dpp::task<std::vector<sale_info>> get_sale_info(const std::vector<std::string>& names) {
	if (names.empty()) {
		co_return std::vector<sale_info>{};
	}

	auto res = co_await db::co_query(
		"SELECT "
		"CASE "
			"WHEN d.name IS NOT NULL THEN d.value "
			"WHEN b.title IS NOT NULL THEN 0 "
			"WHEN f.name IS NOT NULL THEN f.value "
			"WHEN i.ingredient_name IS NOT NULL THEN 1 "
			"ELSE 0 "
		"END AS value, "
		"CASE "
			"WHEN d.name IS NOT NULL THEN d.sellable "
			"WHEN b.title IS NOT NULL THEN 0 "
			"WHEN f.name IS NOT NULL THEN 1 "
			"WHEN i.ingredient_name IS NOT NULL THEN 1 "
			"ELSE 0 "
		"END AS sellable, "
		"COALESCE(d.quest_item, 0) AS quest_item, "
		"COALESCE(d.flags, '') AS flags "
		"FROM JSON_TABLE(?, '$[*]' COLUMNS ("
			"position FOR ORDINALITY, "
			"item_name TEXT PATH '$'"
		")) AS items "
		"LEFT JOIN game_item_descs d ON d.name = items.item_name "
		"LEFT JOIN books b ON b.title = items.item_name "
		"LEFT JOIN food f ON f.name = items.item_name "
		"LEFT JOIN ingredients i ON i.ingredient_name = items.item_name "
		"ORDER BY items.position",
		{json(names).dump()}
	);

	std::vector<sale_info> results;
	results.reserve(res.size());

	for (const auto& row : res) {
		results.push_back({
			.flags = row.at("flags"),
			.value = row.number("value"),
			.sellable = row.boolean("sellable"),
			.quest_item = row.boolean("quest_item"),
		});
	}

	co_return results;
}

std::string ellipsis(const std::string& in, size_t max_len) {
	if (in.length() > max_len) {
		return dpp::utility::utf8substr(in, 0, max_len) + "…";
	}
	return in;
}

static std::string format_item_description(const std::string& modifier_flags, const std::string& name, const db::row& row, const dpp::interaction_create_t& event, bool ansi, size_t max_desc_len) {
	auto i = tr(item{ .name = name, .flags = modifier_flags }, row.boolean("has_desc") ? row.at("idesc") : name, event);
	std::string rv{ellipsis(i.description, max_desc_len)};

	if (modifier_flags.substr(0, 3) == "ST+") {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("STAMINA", event) + "\033[0m \033[2;34m+{}\033[0m: {}" : tr("STAMINA", event) + " **+{}**: {}"), modifier_flags.substr(3), rv);
	} else if (modifier_flags.substr(0, 3) == "SK+") {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("SKILL", event) + "\033[0m \033[2;34m+{}\033[0m: {}" : tr("SKILL", event) + " **+{}**: {}"), modifier_flags.substr(3), rv);
	} else if (modifier_flags.substr(0, 3) == "LK+") {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("LUCK", event) + "\033[0m \033[2;34m+{}\033[0m: {}" : tr("LUCK", event) + " **+{}**: {}"), modifier_flags.substr(3), rv);
	} else if (modifier_flags.substr(0, 3) == "MA+") {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("MANA", event) + "\033[0m \033[2;34m+{}\033[0m: {}" : tr("MANA", event) + " **+{}**: {}"), modifier_flags.substr(3), rv);
	} else if (modifier_flags.substr(0, 3) == "SN+") {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("SNEAK", event) + "\033[0m \033[2;34m+{}\033[0m: {}" : tr("SNEAK", event) + " **+{}**: {}"), modifier_flags.substr(3), rv);
	} else if (modifier_flags.substr(0, 2) == "W+") {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("WEAPON", event) + "\033[0m \033[2;34m+{}\033[0m: {}" : tr("WEAPON", event) + " **+{}**: {}"), modifier_flags.substr(2), rv);
	} else if (modifier_flags.substr(0, 2) == "A+") {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("ARMOUR", event) + "\033[0m \033[2;34m+{}\033[0m: {}" : tr("ARMOUR", event) + " **+{}**: {}"), modifier_flags.substr(2), rv);
	} else if (!modifier_flags.empty() && modifier_flags[0] == 'W') {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("WEAPON", event) + "\033[0m \033[2;34m{}\033[0m: {}" : tr("WEAPON", event) + " **{}**: {}"), modifier_flags.substr(1), rv);
	} else if (!modifier_flags.empty() && modifier_flags[0] == 'A') {
		return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("ARMOUR", event) + "\033[0m \033[2;34m{}\033[0m: {}" : tr("ARMOUR", event) + " **{}**: {}"), modifier_flags.substr(1), rv);
	} else {
		if (row.boolean("consumable")) {
			return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("CONSUMABLE", event) + "\033[0m: {}" : tr("CONSUMABLE", event) + ": {}"), rv);
		}
		if (row.boolean("has_food")) {
			i = tr(item{ .name = row.at("food_name"), .flags = "" }, row.at("food_description"), event);
			return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("FOOD", event) + "\033[0m: {}" : tr("FOOD", event) + ": {}"), ellipsis(i.description, max_desc_len));
		}
		if (row.boolean("ingredient")) {
			return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("INGREDIENT", event) + "\033[0m: {}" : tr("INGREDIENT", event) + ": {}"), tr("COOK_ME", event));
		}
		if (row.boolean("has_book")) {
			return fmt::format(fmt::runtime(ansi ? "\033[2;36m" + tr("BOOK", event) + "\033[0m: {}" : tr("BOOK", event) + ": {}"), tr("AUTHOR", event, row.at("author")));
		}
	}
	return rv;
}

dpp::task<std::string> describe_item(const std::string& modifier_flags, const std::string& name, const dpp::interaction_create_t& event, bool ansi, size_t max_desc_len) {
	std::vector<stacked_item> items{{.name = name, .flags = modifier_flags}};
	auto results = co_await describe_item(items, event, ansi, max_desc_len);
	co_return results.front();
}

dpp::task<std::vector<std::string>> describe_item(const std::vector<stacked_item>& items, const dpp::interaction_create_t& event, bool ansi, size_t max_desc_len) {
	if (items.empty()) {
		co_return std::vector<std::string>{};
	}
	json input = json::array();
	for (const auto& i : items) {
		input.push_back({{"name", i.name}, {"flags", i.flags}});
	}
	/* Limit each lookup to one row, as the singular lookup used only its first result. */
	auto res = co_await db::co_query(
		"SELECT d.name IS NOT NULL AS has_desc, d.idesc, "
		"EXISTS(SELECT 1 FROM passive_effect_types WHERE type = 'Consumable' AND requirements = items.item_name) AS consumable, "
		"f.name IS NOT NULL AS has_food, f.name AS food_name, f.description AS food_description, "
		"EXISTS(SELECT 1 FROM ingredients WHERE ingredient_name = items.item_name) AS ingredient, "
		"b.id IS NOT NULL AS has_book, b.author "
		"FROM JSON_TABLE(?, '$[*]' COLUMNS (position FOR ORDINALITY, item_name TEXT PATH '$.name', item_flags TEXT PATH '$.flags')) AS items "
		"LEFT JOIN LATERAL (SELECT name, idesc FROM game_item_descs WHERE name = items.item_name LIMIT 1) d ON TRUE "
		"LEFT JOIN LATERAL (SELECT name, description FROM food WHERE name = items.item_name LIMIT 1) f ON TRUE "
		"LEFT JOIN LATERAL (SELECT id, author FROM books WHERE id = SUBSTRING(items.item_flags, 2) LIMIT 1) b ON TRUE "
		"ORDER BY items.position",
		{input.dump()}
	);
	std::vector<std::string> results;
	results.reserve(items.size());
	for (size_t n = 0; n < items.size(); ++n) {
		results.push_back(format_item_description(items[n].flags, items[n].name, res[n], event, ansi, max_desc_len));
	}
	co_return results;
}

void premium_required(const dpp::interaction_create_t& event) {
	event.reply(
		dpp::message(tr("PREMIUMUPSELL", event))
		.set_flags(dpp::m_ephemeral)
		.add_component(
			dpp::component().add_component(
				dpp::component()
				.set_type(dpp::cot_button)
				.set_id(security::encrypt("player_premium_cta"))
				.set_label(tr("GETPREMIUM", event))
				.set_url("https://premium.ssod.org/?user=" + event.command.usr.id.str())
				.set_style(dpp::cos_link)
			)
		)
	);
}

dpp::task<void> trigger_effect(dpp::cluster& bot, const dpp::interaction_create_t& event, player& player, const std::string& type, const std::string& requirements) {
	uint64_t effect_id{0};
	auto eff_type = co_await tables::passive_effect_types()
		.where<"type">(type)
		.where<"requirements">(requirements)
		.get();
	if (type.empty()) {
		co_return;
	}
	effect_id = atol(eff_type[0].at("id"));
	auto status = co_await tables::passive_effect_status()
		.where<"user_id">(event.command.usr.id)
		.where<"passive_effect_id">(effect_id)
		.get();
	if (!status.empty()) {
		co_return;
	}
	co_await db::co_query(
		"INSERT INTO passive_effect_status (user_id, passive_effect_id, current_state, last_transition_time) VALUES(?, ?, 'active', UNIX_TIMESTAMP())",
		{ event.command.usr.id, effect_id }
	);
	bot.log(dpp::ll_debug, "Passive effect " + eff_type[0].at("type") + "/" + eff_type[0].at("requirements") + " on player " + event.command.usr.id.str() + " started");
	paragraph p;
	p.cur_player = &player;
	p.id = player.paragraph;
	auto v = co_await js::co_run(eff_type[0].at("on_start"), p, player, {});
	player = std::move(v.current_player);
	co_return;
}

dpp::task<void> check_effects(dpp::cluster& bot) {
	auto rs = co_await db::co_query("SELECT passive_effect_status.*, on_end, on_after, type, requirements, duration, withdrawl FROM `passive_effect_status` join passive_effect_types on passive_effect_id = passive_effect_types.id where UNIX_TIMESTAMP() > last_transition_time + IF(current_state = 'active', duration, withdrawl)");
	for (const auto& row : rs) {
		dpp::interaction_create_t event;
		event.command.usr.id = atoll(row.at("user_id"));
		if (co_await player_is_live(event)) {
			player player = co_await get_live_player(event);
			/* Initialise this paragraph 'empty' as we don't want to parse it and trigger any changes within */
			paragraph p;
			if (player.event.command.usr.id.empty()) {
				player.event = event;
			}
			p.cur_player = &player;
			p.id = player.paragraph;
			if (row.at("current_state") == "active") {
				if (!row.at("on_end").empty()) {
					auto v = co_await js::co_run(row.at("on_end"), p, player, {});
					p = v.p;
					player = std::move(v.current_player);
					update_live_player(event, player);
					co_await player.save(event.command.usr.id);
				}
				co_await db::co_query("UPDATE passive_effect_status SET current_state = 'withdrawl', last_transition_time = UNIX_TIMESTAMP() WHERE id = ?", {row.at("id")});
				bot.log(dpp::ll_debug, "Passive effect " + row.at("type") + "/" + row.at("requirements") + " on player " + event.command.usr.id.str() + " moved to state 'withdrawl'");
			} else if (row.at("current_state") == "withdrawl") {
				if (!row.at("on_after").empty()) {
					auto v = co_await js::co_run(row.at("on_after"), p, player, {});
					player = std::move(v.current_player);
					update_live_player(event, player);
					co_await player.save(event.command.usr.id);
				}
				co_await tables::passive_effect_status()
					.where<"id">(row.at("id"))
					.remove();
				bot.log(dpp::ll_debug, "Passive effect " + row.at("type") + "/" + row.at("requirements") + " on player " + event.command.usr.id.str() + " ended");
			}
		} else {
			/* If the player /reset's and abandons the game, while still having passive effects active, this clears their passive effects */
			co_await tables::passive_effect_status()
				.where<"id">(row.at("id"))
				.remove();
			bot.log(dpp::ll_debug, "Passive effect " + row.at("type") + "/" + row.at("requirements") + " on deleted player " + event.command.usr.id.str());
		}
	}
	co_return;
}

std::string human_readable_spell_name(const std::string& spell, const dpp::interaction_create_t& event) {
	return tr(dpp::uppercase(spell), event);
}

std::string human_readable_herb_name(const std::string& herb, const dpp::interaction_create_t& event) {
	return tr(dpp::uppercase(herb), event);
}

dpp::task<spell_info> get_spell_info(const std::string& name) {
	auto rs = co_await tables::spells()
		.where<"name">(name)
		.get();
	if (rs.empty()) {
		co_return spell_info{};
	}
	co_return spell_info{ .name = rs[0].at("name"), .component_herb = rs[0].at("herb"), .combat_rating = rs[0].number("combat_rating"), .mana_cost = rs[0].number("mana_cost") };
}