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
#include <ssod/game_player.h>
#include <fmt/format.h>
#include <ssod/database.h>
#include <ssod/game_dice.h>
#include <ssod/game_util.h>
#include <ssod/aes.h>
#include <ssod/achievement.h>
#include <ssod/wildcard.h>
#include <span>

using namespace i18n;

/* List of registering players, creating character profiles. These don't get saved to the database until
 * they name their character at the end of the process. The old version of this used to save them temporarily
 * to a table which would need regular cleaning.
 */
player_list registering_players;

/* List of live players, this is a cache of players from the database who have been interacting with the bot.
 */
player_list live_players;

/* Thread safety */
std::mutex reg_list_lock;
std::mutex live_list_lock;

constexpr long MAX_LEVEL = 50;
constexpr long levels[MAX_LEVEL + 1] = {
	-100000000,
	0,       // 1
	10,      // 2
	20,      // 3
	40,      // 4
	80,      // 5
	150,     // 6
	240,     // 7
	400,     // 8
	550,     // 9
	1000,    // 10
	1450,    // 11
	1910,    // 12
	2380,    // 13
	2860,    // 14
	3350,    // 15
	3850,    // 16
	4360,    // 17
	4880,    // 18
	5410,    // 19
	5950,    // 20
	6500,    // 21
	7500,    // 22
	8500,    // 23
	9500,    // 24
	10000,   // 25
	12000,   // 26
	14000,   // 27
	16000,   // 28
	18000,   // 29
	20000,   // 30
	25000,   // 31
	35000,   // 32
	50000,   // 33
	65000,   // 34
	85000,   // 35
	110000,  // 36
	140000,  // 37
	175000,  // 38
	215000,  // 39
	260000,  // 40
	310000,  // 41
	365000,  // 42
	425000,  // 43
	490000,  // 44
	560000,  // 45
	635000,  // 46
	715000,  // 47
	800000,  // 48
	890000,  // 49
	985000,  // 50
};

bool player_is_registering(dpp::snowflake user_id) {
	std::lock_guard<std::mutex> l(reg_list_lock);
	return registering_players.find(user_id) != registering_players.end();
}

uint64_t get_active_player_count() {
	std::lock(reg_list_lock, live_list_lock);
	uint64_t count = registering_players.size() + live_players.size();
	reg_list_lock.unlock();
	live_list_lock.unlock();
	return count;
}

dpp::task<bool> player_is_live(const dpp::interaction_create_t& event) {
	{
		std::lock_guard<std::mutex> l(live_list_lock);
		auto f = live_players.find(event.command.usr.id);
		if (f != live_players.end()) {
			co_return true;
		}
	}
	auto rs = co_await db::co_query("SELECT * FROM game_users WHERE user_id = ?", { event.command.usr.id });
	if (!rs.empty()) {
		/* Load the player into cache */
		player p = co_await player::load(event.command.usr.id);
		p.event = event;
		p.state = state_play;
		{
			std::lock_guard<std::mutex> l(live_list_lock);
			live_players.try_emplace(event.command.usr.id, p);
		}
		co_return true;
	}
	co_return false;
}

player get_registering_player(const dpp::interaction_create_t& event) {
	std::lock_guard<std::mutex> l(reg_list_lock);
	auto f = registering_players.find(event.command.usr.id);
	if (f != registering_players.end()) {
		return f->second;
	}
	player p(true);
	p.event = event;
	registering_players[event.command.usr.id] = p;
	return p;
}

dpp::task<void> cleanup_idle_live_players() {
	/**
	 * These functions remove players from the list who havent interacted with the bot in 10 mins.
	 * This just ensures they are removed from local cache,they still exist in the database. Also
	 * serves to rehash the unordered maps saving memory.
	 */
	auto rs = co_await db::co_query("SELECT * FROM cache_purge_queue ORDER BY id");
	std::lock_guard<std::mutex> l(live_list_lock);
	if (!rs.empty()) {
		for (const auto &row : rs) {
			auto p = live_players.find(atoll(row.at("user_id")));
			if (p != live_players.end()) {
				p->second.last_use = 0;
			}
		}
		co_await db::co_query("DELETE FROM cache_purge_queue");
	}
	player_list copy;
	time_t ten_mins_ago = time(nullptr) - 3600;
	for (const std::pair<const dpp::snowflake, player> &pair: live_players) {
		if (pair.second.last_use > ten_mins_ago) {
			copy[pair.first] = pair.second;
		}
	}
	live_players = copy;
}

void unload_live_player(uint64_t id) {
	std::lock_guard<std::mutex> l(live_list_lock);
	player_list copy;
	for (const std::pair<const dpp::snowflake, player>& pair : live_players) {
		if (pair.first != id) {
			copy[pair.first] = pair.second;
		}
	}
	live_players = copy;
}

void cleanup_idle_reg_players() {
	std::lock_guard<std::mutex> l(reg_list_lock);
	player_list copy;
	time_t ten_mins_ago = time(nullptr) - 3600;
	for (const std::pair<const dpp::snowflake, player> &pair: registering_players) {
		if (pair.second.last_use > ten_mins_ago) {
			copy[pair.first] = pair.second;
		}
	}
	registering_players = copy;
}

void update_registering_player(const dpp::interaction_create_t& event, player p) {
	std::lock_guard<std::mutex> l(reg_list_lock);
	registering_players[event.command.usr.id] = p;
}

void update_live_player(const dpp::interaction_create_t& event, player p) {
	std::lock_guard<std::mutex> l(live_list_lock);
	live_players[event.command.usr.id] = p;
}

void move_from_registering_to_live(const dpp::interaction_create_t& event, player p) {
	std::lock(reg_list_lock, live_list_lock);
	auto f = registering_players.find(event.command.usr.id);
	if (f != registering_players.end()) {
		live_players[event.command.usr.id] = p;
		registering_players.erase(f);
	}
	reg_list_lock.unlock();
	live_list_lock.unlock();
}

dpp::task<void> delete_live_player(const dpp::interaction_create_t& event) {
	{
		std::lock_guard<std::mutex> l(live_list_lock);
		auto f = live_players.find(event.command.usr.id);
		if (f != live_players.end()) {
			live_players.erase(f);
		}
	}
	co_await db::co_query("DELETE FROM game_users WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM game_default_users WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM game_default_spells WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM game_bank WHERE owner_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM game_owned_items WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM timed_flags WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM potion_drops WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM kv_store WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM passive_effect_status WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM quest_progress WHERE user_id = ?", { event.command.usr.id });
	co_await db::co_query("DELETE FROM character_bio WHERE user_id = ?", { event.command.usr.id });
	co_return;
}

dpp::task<player> get_live_player(const dpp::interaction_create_t& event, bool update_event) {
	{
		std::lock_guard<std::mutex> l(live_list_lock);
		auto f = live_players.find(event.command.usr.id);
		if (f != live_players.end()) {
			co_return f->second;
		}
	}
	/* Retrieve from database */
	player p = co_await player::load(event.command.usr.id);
	if (update_event) {
		p.event = event;
	}
	p.state = state_play;
	std::lock_guard<std::mutex> l(live_list_lock);
	co_return live_players.try_emplace(event.command.usr.id, p).first->second;
}

player::~player() = default;

long player::get_level() const {
	return std::clamp(static_cast<long>(std::upper_bound(levels + 1, levels + MAX_LEVEL + 1, experience) - levels - 1), 1L, MAX_LEVEL);
}

long player::xp_worth() const {
	long level = std::min(get_level(), MAX_LEVEL - 1);
	return (levels[level + 1] - levels[level]) / 10;
}

void player::death_xp_loss() {
	long level = get_level();
	if (level > 1) {
		long effective_level = std::min(level, MAX_LEVEL - 1);
		experience -= (levels[effective_level + 1] - levels[effective_level]) / 4;
		if (experience < levels[level]) {
			experience = levels[level];
		}
	}
}

double player::get_percent_of_current_level() const {
	long level = get_level();
	if (level == MAX_LEVEL) {
		return 0.0;
	}
	return static_cast<double>(experience - levels[level]) / (levels[level + 1] - levels[level]) * 100.0;
}

dpp::task<dpp::message> player::get_registration_message(dpp::cluster& cluster, const dpp::interaction_create_t &event) {

	std::string file = matrix_image(race, profession, gender == "male");
	std::string lower_race = replace_string(dpp::lowercase(std::string(::race(race))), " ", "_");
	std::string lower_prof = dpp::lowercase(std::string(::profession(profession)));
	dpp::embed embed = dpp::embed()
		.set_url("https://ssod.org/")
		.set_title(tr("NEWCHAR", event))
		.set_footer(dpp::embed_footer{ 
			.text = tr("NEWPLAY", event, event.command.usr.format_username()),
			.icon_url = cluster.me.get_avatar_url(), 
			.proxy_url = "",
		})
		.set_colour(EMBED_COLOUR)
		.set_description(tr("WELCOME_MSG", event))
		.add_field(tr("STAMINA", event), std::to_string(stamina) + bonuses(bonus_stamina, race, profession), true)
		.add_field(tr("SKILL", event), std::to_string(skill) + bonuses(bonus_skill, race, profession), true)
		.add_field(tr("LUCK", event), std::to_string(luck) + bonuses(bonus_luck, race, profession), true)
		.add_field(tr("SNEAK", event), std::to_string(sneak) + bonuses(bonus_sneak, race, profession), true)
		.add_field(tr("SPEED", event), std::to_string(speed) + bonuses(bonus_speed, race, profession), true)
		.add_field(tr("GOLD", event), std::to_string(gold), true)
		.add_field(tr("SILVER", event), std::to_string(silver), true)
		.add_field(tr("RATIONS", event), std::to_string(rations), true)
		.add_field(tr("NOTORIETY", event), std::to_string(notoriety), true)
		.add_field(tr("ARMOUR", event), fmt::format("{} ({} {})", armour.name, tr("RATING", event), armour.rating), true)
		.add_field(tr("WEAPON", event), fmt::format("{} ({} {})", weapon.name, tr("RATING", event), weapon.rating), true)
		.add_field(tr("BACKSTORY", event), tr("backstory_" + lower_race + "_" + lower_prof, event).substr(0, 1024), false)
		.set_image(file);

		dpp::component race_select_menu, profession_select_menu, gender_select_menu;
		race_select_menu.set_type(dpp::cot_selectmenu)
			.set_min_values(1)
			.set_max_values(1)
			.set_required(true)
			.set_placeholder(tr("SELECTRACE", event))
			.set_id(security::encrypt("select_player_race"))
			.add_select_option(dpp::select_option(tr("HUMAN", event), "1", tr("HUMAN_DESC", event)).set_default(race == race_human))
			.add_select_option(dpp::select_option(tr("ELF", event), "2", tr("ELF_DESC", event)).set_default(race == race_elf))
			.add_select_option(dpp::select_option(tr("ORC", event), "3", tr("ORC_DESC", event)).set_default(race == race_orc))
			.add_select_option(dpp::select_option(tr("DWARF", event), "4", tr("DWARF_DESC", event)).set_default(race == race_dwarf))
			.add_select_option(dpp::select_option(tr("LORC", event), "5", tr("LORC_DESC", event)).set_default(race == race_lesser_orc))
			.add_select_option(dpp::select_option(tr("BARBARIAN", event), "6", tr("BARBARIAN_DESC", event)).set_default(race == race_barbarian))
			.add_select_option(dpp::select_option(tr("GOBLIN", event), "7", tr("GOBLIN_DESC", event)).set_default(race == race_goblin))
			.add_select_option(dpp::select_option(tr("DARKELF", event), "8", tr("DARKELF_DESC", event)).set_default(race == race_dark_elf));
		profession_select_menu.set_type(dpp::cot_selectmenu)
			.set_min_values(1)
			.set_max_values(1)
			.set_placeholder(tr("SELECTPROFESSION", event))
			.set_required(true)
			.set_id(security::encrypt("select_player_profession"))
			.add_select_option(dpp::select_option(tr("WARRIOR", event), "1", tr("WARRIOR_DESC", event)).set_default(profession == prof_warrior))
			.add_select_option(dpp::select_option(tr("WIZARD", event), "2", tr("WIZARD_DESC", event)).set_default(profession == prof_wizard))
			.add_select_option(dpp::select_option(tr("THIEF", event), "3", tr("THIEF_DESC", event)).set_default(profession == prof_thief))
			.add_select_option(dpp::select_option(tr("WOODSMAN", event), "4", tr("WOODSMAN_DESC", event)).set_default(profession == prof_woodsman))
			.add_select_option(dpp::select_option(tr("ASSASSIN", event), "5", tr("ASSASSIN_DESC", event)).set_default(profession == prof_assassin))
			.add_select_option(dpp::select_option(tr("MERCENARY", event), "6", tr("MERCENARY_DESC", event)).set_default(profession == prof_mercenary));
		gender_select_menu.set_type(dpp::cot_selectmenu)
			.set_min_values(1)
			.set_max_values(1)
			.set_placeholder(tr("SELGENDER", event))
			.set_required(true)
			.set_default_value("male")
			.set_id(security::encrypt("select_player_gender"))
			.add_select_option(dpp::select_option(tr("male", event), "male").set_default(gender == "male"))
			.add_select_option(dpp::select_option(tr("female", event), "female").set_default(gender == "female"));

	dpp::message m = dpp::message()
		.add_embed(embed)
		.add_component(dpp::component()
			.add_component(race_select_menu)
		)
		.add_component(dpp::component()
			.add_component(profession_select_menu)
		)
		.add_component(dpp::component()
			.add_component(gender_select_menu)
		)
		.add_component(
			dpp::component()
			.add_component(dpp::component()
				.set_type(dpp::cot_button)
				.set_id(security::encrypt("player_reroll"))
				.set_label(tr("REROLL", event))
				.set_style(dpp::cos_danger)
				.set_emoji("🎲")
			)
			.add_component(dpp::component()
				.set_type(dpp::cot_button)
				.set_id(security::encrypt("player_herb_spell_selection"))
				.set_label(tr("CONTINUE", event))
				.set_style(dpp::cos_success)
				.set_emoji("➡️")
			)
			.add_component(help_button(event))
		).set_flags(dpp::m_ephemeral);
	m.nonce = "none;dread";
	co_return m;
}

bool player::has_herb(std::string herb_name) {
	herb_name = dpp::lowercase(herb_name);
	for (const item& herb : herbs) {
		if (dpp::lowercase(herb.name) == herb_name) {
			return true;
		}
	}
	return false;
}

bool player::has_spell(std::string spell_name) {
	spell_name = dpp::lowercase(spell_name);
	for (const item& spell : spells) {
		if (dpp::lowercase(spell.name) == spell_name) {
			return true;
		}
	}
	return false;
}

bool player::has_possession(std::string name) {
	name = dpp::lowercase(name);
	for (const stacked_item& inv : possessions) {
		if (dpp::lowercase(inv.name) == name) {
			return true;
		}
	}
	return false;
}

int player::count_item(const std::string& name) {
	size_t n{};
	if (has_possession(name)) {
		for (const auto& item : possessions) {
			if (dpp::lowercase(item.name) == dpp::lowercase(name)) {
				n += item.qty;
			}
		}
	}
	return n;
}

bool player::drop_possession(const item& i) {
	for (auto inv = possessions.begin(); inv != possessions.end(); ++inv) {
		if (dpp::lowercase(inv->name) == dpp::lowercase(i.name)) {
			if (inv->qty == 1) {
				possessions.erase(inv);
			} else {
				inv->qty--;
			}
			inv_change = true;
			return true;
		}
	}
	return false;
}

void player::pickup_possession(item i) {
	if (i.flags == "") {
		i.flags = "[none]";
	}
	for (auto inv = possessions.begin(); inv != possessions.end(); ++inv) {
		if (dpp::lowercase(inv->name) == dpp::lowercase(i.name) && i.flags == inv->flags) {
			inv->qty++;
			return;
		}
	}
	possessions.push_back(stacked_item{ .name = i.name, .flags = i.flags, .qty = 1});
}

void player::pickup_possession(stacked_item i) {
	if (i.flags == "") {
		i.flags = "[none]";
	}
	for (auto inv = possessions.begin(); inv != possessions.end(); ++inv) {
		if (dpp::lowercase(inv->name) == dpp::lowercase(i.name) && i.flags == inv->flags) {
			inv->qty += i.qty;
			return;
		}
	}
	possessions.push_back(i);
}



bool player::drop_spell(const item& i) {
	for (auto inv = spells.begin(); inv != spells.end(); ++inv) {
		if (dpp::lowercase(inv->name) == dpp::lowercase(i.name)) {
			spells.erase(inv);
			inv_change = true;
			return true;
		}
	}
	return false;
}

bool player::drop_herb(const item& i) {
	for (auto inv = herbs.begin(); inv != herbs.end(); ++inv) {
		if (dpp::lowercase(inv->name) == dpp::lowercase(i.name)) {
			herbs.erase(inv);
			inv_change = true;
			return true;
		}
	}
	return false;
}

dpp::task<bool> player::has_component_herb(const std::string& spell) {
	spell_info si = co_await get_spell_info(spell);
	co_return si.component_herb.empty() || has_herb(si.component_herb);
}


dpp::task<dpp::message> player::get_magic_selection_message(dpp::cluster& cluster, const dpp::interaction_create_t &event) {
	size_t max_spells = (profession == prof_wizard ? 5 : 2);
	dpp::embed embed = dpp::embed()
		.set_url("https://ssod.org/")
		.set_title(tr("SELMAGIC", event))
		.set_footer(dpp::embed_footer{ 
			.text = tr("NEWPLAY", event, event.command.usr.format_username()),
			.icon_url = cluster.me.get_avatar_url(), 
			.proxy_url = "",
		})
		.set_colour(EMBED_COLOUR)
		.set_description(tr("MAGIC_MSG", event, herbs.size(), 3, spells.size(), max_spells));

	dpp::component herb_select_menu, spell_select_menu;
	herb_select_menu.set_type(dpp::cot_selectmenu)
		.set_min_values(0)
		.set_max_values(3)
		.set_placeholder(tr("SELHERB", event))
		.set_id(security::encrypt("select_player_herbs"))
		.add_select_option(dpp::select_option(tr("HARTLEAF", event), "hartleaf", tr("HARTLEAFD", event)).set_default(has_herb("hartleaf")))
		.add_select_option(dpp::select_option(tr("ELFBANE", event), "elfbane", tr("ELFBANED", event)).set_default(has_herb("elfbane")))
		.add_select_option(dpp::select_option(tr("MONKGRASS", event), "monkgrass", tr("MONKGRASSD", event)).set_default(has_herb("monkgrass")))
		.add_select_option(dpp::select_option(tr("FIRESEEDS", event), "fireseeds", tr("FIRESEEDSD", event)).set_default(has_herb("fireseeds")))
		.add_select_option(dpp::select_option(tr("WOODWEED", event), "woodweed", tr("WOODWEEDD", event)).set_default(has_herb("woodweed")))
		.add_select_option(dpp::select_option(tr("BLIDVINES", event), "blidvines", tr("BLIDVINESD", event)).set_default(has_herb("blidvines")))
		.add_select_option(dpp::select_option(tr("STICKWART", event), "stickwart", tr("STICKWARTD", event)).set_default(has_herb("stickwart")))
		.add_select_option(dpp::select_option(tr("SPIKEGRASS", event), "spikegrass", tr("SPIKEGRASSD", event)).set_default(has_herb("spikegrass")))
		.add_select_option(dpp::select_option(tr("HALLUCINOGEN", event), "hallucinogen", tr("HALLUCINOGEND", event)).set_default(has_herb("hallucinogen")))
		.add_select_option(dpp::select_option(tr("WIZARDSIVY", event), "wizardsivy", tr("WIZARDSIVYD", event)).set_default(has_herb("wizardsivy")))
		.add_select_option(dpp::select_option(tr("ORCWEED", event), "orcweed", tr("ORCWEEDD", event)).set_default(has_herb("orcweed")));
	spell_select_menu.set_type(dpp::cot_selectmenu)
		.set_min_values(0)
		.set_placeholder(tr("SELSPELL", event))
		.set_id(security::encrypt("select_player_spells"));
	/* Fill spell select menu only with spells applicable to the chosen herbs up to a max of 25 choices */
	std::vector<dpp::select_option> all_spells;
	auto rs = co_await db::co_query("SELECT * FROM spells WHERE in_grimoire = 1 ORDER BY name");
	for (const auto& row : rs) {
		all_spells.emplace_back(tr(dpp::uppercase(row.at("name")), event), row.at("name"), tr(dpp::uppercase(row.at("name")) + "D", event));
	}

	size_t spell_count = 0;
	for (auto spell : all_spells) {
		if (co_await has_component_herb(spell.value)) {
			spell_select_menu.add_select_option(spell.set_default(has_spell(spell.value)));
			spell_count++;
		}
	}
	if (!spell_count) {
		spell_select_menu.add_select_option(dpp::select_option(tr("SELECTONEHERB", event), "0", tr("MUSTCHOOSE", event)));
		spell_select_menu.set_disabled(true);
	} else {
		if (spell_count < max_spells) {
			spell_select_menu.set_max_values(spell_count);
		} else {
			spell_select_menu.set_max_values(max_spells);
		}
	}

	co_return dpp::message()
		.add_embed(embed)
		.add_component(dpp::component()
			.add_component(herb_select_menu)
		)
		.add_component(dpp::component()
			.add_component(spell_select_menu)
		)
		.add_component(
			dpp::component()
			.add_component(dpp::component()
				.set_type(dpp::cot_button)
				.set_id(security::encrypt("player_name"))
				.set_label(tr("CONTINUE", event))
				.set_style(dpp::cos_success)
				.set_emoji("➡️")
			)
			.add_component(help_button(event))
		).set_flags(dpp::m_ephemeral);
}

std::vector<stacked_item> player::possessions_page(size_t page_number) {
	if (possessions.size() < page_number * 25) {
		return {};
	}
	std::vector<stacked_item> nv;
	for (size_t i = page_number * 25; i < (page_number + 1) * 25; ++i) {
		if (i < possessions.size()) {
			nv.emplace_back(possessions[i]);
		}
	}
	return nv;
}

dpp::task<size_t> player::max_inventory_slots() {
	int pages_max = 2;
	if (co_await has_flag("horse")) {
		pages_max++;
	}
	if (co_await has_flag("pack")) {
		pages_max++;
	}
	if (co_await has_flag("saddlebags")) {
		pages_max++;
	}
	if (co_await has_flag("steamcopter")) {
		pages_max += 3;
	}
	co_return pages_max * 25;
}

void player::set_starting_equipment() {
	static constexpr const char* starting_weapons[9][7] = {
		// Error,      Warrior,              Wizard,              Thief,                Woodsman,            Assassin,             Mercenary
		{ nullptr,     nullptr,              nullptr,             nullptr,              nullptr,             nullptr,              nullptr },          // Error
		{ nullptr,     "Rusty Sword",        "Oak Staff",         "Pocket Knife",       "Hunting Spear",     "Stiletto",           "Chipped Mace" },   // Human
		{ nullptr,     "Elven Shortsword",   "Willow Wand",       "Silver Dagger",      "Ashwood Bow",       "Moonblade",          "Elven Spear" },    // Elf
		{ nullptr,     "Notched Cleaver",    "Bone Staff",        "Jagged Shiv",        "Boar Spear",        "Gutting Knife",      "Iron Club" },      // Orc
		{ nullptr,     "Hand Axe",           "Runic Rod",         "Miner's Pick",       "Throwing Axe",      "Beard Knife",        "Smith's Hammer" }, // Dwarf
		{ nullptr,     "Crude Hatchet",      "Gnawed Bone",       "Sharpened Scrap",    "Pointed Stick",     "Rusty Shank",        "Knotted Cudgel" }, // Lesser Orc
		{ nullptr,     "Stone Axe",          "Totem Staff",       "Skinning Knife",     "Hunting Javelin",   "Serrated Blade",     "War Club" },       // Barbarian
		{ nullptr,     "Bent Scimitar",      "Mushroom Staff",    "Filching Knife",     "Rat Spear",         "Poisoner's Needle",  "Scrap Hammer" },   // Goblin
		{ nullptr,     "Serrated Sabre",     "Ivory Sceptre",     "Slimblade",          "Yew Longbow",       "Needlepoint",        "Barbed Spear" },   // Dark Elf
	};

	static constexpr const char* starting_armours[9][7] = {
		// Error,      Warrior,              Wizard,              Thief,                Woodsman,            Assassin,             Mercenary
		{ nullptr,     nullptr,              nullptr,             nullptr,              nullptr,             nullptr,              nullptr },            // Error
		{ nullptr,     "Leather Jerkin",     "Scholar's Robe",    "Worn Doublet",       "Ranger's Tunic",    "Fitted Leather",     "Padded Jack" },      // Human
		{ nullptr,     "Leafweave Vest",     "Linen Robe",        "Soft Leather",       "Forest Cloak",      "Supple Jerkin",      "Reinforced Tunic" }, // Elf
		{ nullptr,     "Hide Vest",          "Bone-Trimmed Robe", "Ragged Leathers",   "Boarhide Coat",     "Tight Hide",         "Stitched Hides" },    // Orc
		{ nullptr,     "Riveted Jerkin",     "Woollen Robe",      "Miner's Coat",       "Fur-Lined Vest",    "Leather Waistcoat",  "Workman's Jack" },   // Dwarf
		{ nullptr,     "Patchwork Hide",     "Tattered Robe",     "Stolen Coat",        "Rough Pelt",        "Scrappy Leather",    "Mismatched Hides" }, // Lesser Orc
		{ nullptr,     "Wolfskin Vest",      "Shaman's Robe",     "Fur Jerkin",         "Deerskin Coat",     "Hunting Leathers",   "Thick Hide" },       // Barbarian
		{ nullptr,     "Scrap Leather",      "Moth-Eaten Robe",   "Pilfered Waistcoat", "Ratfur Vest",       "Tight-Fitting Rags", "Patched Jerkin" },   // Goblin
		{ nullptr,     "Studded Leather",    "Embroidered Robe",  "Fine Doublet",       "Travelling Coat",   "Tailored Jerkin",    "Hardened Leather" }, // Dark Elf
	};

	std::erase_if(possessions, [](const stacked_item& i) {
		return i.flags == "W1" || i.flags == "A1";
	});

	const std::string starting_weapon = starting_weapons[race][profession];
	const std::string starting_armour = starting_armours[race][profession];
	weapon = { .name = starting_weapon, .rating = 1 };
	armour = { .name = starting_armour, .rating = 1 };
	possessions.emplace_back(stacked_item{ .name = starting_weapon, .flags = "W1", .qty = 1 });
	possessions.emplace_back(stacked_item{ .name = starting_armour, .flags = "A1", .qty = 1 });
}

player::player(bool reroll) :
	state(state_roll_stats), in_combat(false), in_inventory(false), in_bank(false), in_pvp_picker(false), inv_change(false),
	challenged_by(0), after_fragment(0), race(player_race::race_error), profession(player_profession::prof_error), stamina(0),
	skill(0), luck(0), sneak(0), speed(0), silver(0), gold(0), rations(0), experience(0), notoriety(0), days(0), scrolls(0),
	last_use(0), last_strike(0), pinned(0), muted(0), mana(0), mana_tick(0), inventory_page(0) {

	if (reroll) {
		skill = dice() + 5;
		stamina = dice() + 5;
		speed = dice() + 5;
		sneak = dice();
		rations = dice() + 4;
		luck = dice() + dice() + 4;
		gold = 10;
		days = 14;
		notoriety = 0;
		mana = max_mana();
		gender = "male";
		int d;
		while ((d = dice()) == 6);
		race = (player_race)d;
		profession = (player_profession)dice();
		last_resurrect = 0;

		set_starting_equipment();
		possessions.emplace_back(stacked_item{ .name = "Stamina Potion", .flags = "ST+4", .qty = 1 });
		possessions.emplace_back(stacked_item{ .name = "Skill Potion", .flags = "SK+4", .qty = 1 });
		breadcrumb_trail = {};
		inv_change = true;
		reset_to_spawn_point();

		if (profession == prof_warrior) {
			add_stamina(5);
		}
		if (race == race_barbarian || race == race_orc) {
			add_stamina(3); 
		}

		std::memset(regs, 0, sizeof(regs));
	}
}

dpp::task<player> player::load(dpp::snowflake user_id, bool get_backup) {
	db::resultset a_row = co_await db::co_query(fmt::format("SELECT * FROM {} WHERE user_id = ?", get_backup ? "game_default_users" : "game_users"), {user_id});
	auto res = co_await db::co_query("SELECT item_desc, item_flags, SUM(qty) AS qty FROM game_owned_items WHERE user_id = ? GROUP BY item_desc, item_flags", {user_id});
	db::resultset rs;
	if (get_backup) {
		rs = co_await db::co_query("SELECT * FROM game_default_spells WHERE user_id = ?", {user_id});
	}
	co_return player(a_row, res, rs, get_backup);
}

player::player(const db::resultset& a_row, const db::resultset& res, const db::resultset& rs, bool get_backup) : player() {
	if (a_row.size()) {
		race = (player_race)atoi(a_row[0].at("race"));
		profession = (player_profession)atoi(a_row[0].at("profession"));
		name = a_row[0].at("name");
		stamina = atol(a_row[0].at("stamina"));
		skill = atol(a_row[0].at("skill"));
		luck = atol(a_row[0].at("luck"));
		sneak = atol(a_row[0].at("sneak"));
		speed = atol(a_row[0].at("speed"));
		silver = atol(a_row[0].at("silver"));
		gold = atol(a_row[0].at("gold"));
		rations = atol(a_row[0].at("rations"));
		experience = atol(a_row[0].at("experience"));
		notoriety = atol(a_row[0].at("notoriety"));
		days = atol(a_row[0].at("days"));
		scrolls = atol(a_row[0].at("scrolls"));
		paragraph = atol(a_row[0].at("paragraph"));
		armour.name = a_row[0].at("armour");
		weapon.name = a_row[0].at("weapon");
		armour.rating = atol(a_row[0].at("armour_rating"));
		weapon.rating = atol(a_row[0].at("weapon_rating"));
		gender = a_row[0].at("gender");
		// TODO: NOTES
		last_use = atoll(a_row[0].at("lastuse"));
		last_strike = atoll(a_row[0].at("laststrike"));
		pinned = atoll(a_row[0].at("pinned"));
		muted = atoll(a_row[0].at("muted"));
		mana = atol(a_row[0].at("mana"));
		mana_tick = atoll(a_row[0].at("manatick"));
		last_resurrect = atoll(a_row[0].at("last_resurrect"));
		after_fragment = 0;
		in_combat = false;
		try {
			json crumbs = json::parse(a_row[0].at("breadcrumb_trail"));
			for (const auto& crumb : crumbs) {
				long p{crumb.get<long>()};
				breadcrumb_trail.push_back(p);
			}
		}
		catch (const std::exception&) {
		}
	}

	for (const auto& item_row : res) {
		const std::string& item_desc = item_row.at("item_desc");
		const std::string& item_flags = item_row.at("item_flags");
		const long qty = atol(item_row.at("qty"));
		if (item_flags == "SPELL" && !item_desc.empty()) {
			spells.emplace_back(item{ .name = item_desc, .flags = item_flags });
		} else if (item_flags == "HERB" && !item_desc.empty()) {
			herbs.emplace_back(item{ .name = item_desc, .flags = item_flags });
		} else if (!item_desc.empty()) {
			possessions.emplace_back(stacked_item{ .name = item_desc, .flags = item_flags.empty() ? "[none]" : item_flags, .qty = qty });
		}
	}
	if (get_backup) {
		possessions.clear();
		possessions.emplace_back(stacked_item{ .name = "Hunting Dagger", .flags = "W1", .qty = 1 });
		possessions.emplace_back(stacked_item{ .name = "Leather Coat", .flags = "A1", .qty = 1 });
		possessions.emplace_back(stacked_item{ .name = "Stamina Potion", .flags = "ST+4", .qty = 1 });
		possessions.emplace_back(stacked_item{ .name = "Skill Potion", .flags = "SK+4", .qty = 1 });
		herbs.clear();
		spells.clear();
		for (const auto & row : rs) {
			if (row.at("flags") == "HERB") {
				herbs.emplace_back(item{ .name = row.at("name"), .flags = row.at("flags") });
			} else {
				spells.emplace_back(item{ .name = row.at("name"), .flags = row.at("flags") });
			}
		}
		inv_change = true;
	}
}

long player::max_mana() const {
	if (profession == prof_wizard) {
		return 10 + (get_level() * 6);
	} else {
		return 10 + (get_level() * 2);
	}
}

long player::max_rations() const {
	return 16 + (get_level() * 4);
}

long player::max_crits() const {
	return floor(get_level() / 6) + 1 + (profession == prof_assassin ? 1 : 0);
}

void player::tick_mana() {
	if (mana_tick < time(nullptr) - 60) {
		// Wizards regain 2 mana per 1 min. other professions gain 1 mana point per min.
		mana_tick = time(nullptr);
		mana += (profession == prof_wizard ? 2 : 1);
	}
	mana = std::min(max_mana(), mana);
}

void player::set_reg(uint8_t index, long value) {
	if (index > 31) {
		return;
	}
	regs[index] = value;
}

long player::get_reg(uint8_t index) const {
	if (index > 31) {
		return 0;
	}
	return regs[index];
}

dpp::task<void> player::drop_everything() {
	/* Drop everything to floor */
	for (const auto& i : possessions) {
		/* We don't drop quest items */
		sale_info value = co_await get_sale_info(i.name);
		if (!value.quest_item && dpp::lowercase(i.name) != "scroll") {
			for (long qty = 0; qty < i.qty; ++qty) {
				/* BUG: g++14.1 ICE: Can't pass members of `this` to an initialiser list within a coroutine */
				int32_t p = paragraph;
				co_await db::co_query("INSERT INTO game_dropped_items (location_id, item_desc, item_flags) VALUES(?,?,?)", {p, i.name, i.flags});
			}
		}
	}
	possessions.clear();
	inv_change = true;
}

/**
 * @brief Serialise the inventory of a player snapshot.
 * @param p Player snapshot
 * @return Inventory JSON array
 */
static json serialise_inventory(const player& p) {
	json inventory = json::array();
	for (const auto& item : p.possessions) {
		if (item.name != "[none]") {
			inventory.push_back({{"name", item.name}, {"flags", item.flags}, {"qty", item.qty}});
		}
	}
	for (const auto& item : p.herbs) {
		if (item.name != "[none]") {
			inventory.push_back({{"name", item.name}, {"flags", item.flags}, {"qty", 1}});
		}
	}
	for (const auto& item : p.spells) {
		if (item.name != "[none]") {
			inventory.push_back({{"name", item.name}, {"flags", item.flags}, {"qty", 1}});
		}
	}
	return inventory;
}

dpp::task<bool> player::save(dpp::snowflake user_id, bool put_backup) {
	co_return co_await save_internal(user_id, put_backup, nullptr);
}

dpp::task<bool> player::save_transfer(dpp::snowflake user_id, const player& before, json transfer) {
	transfer["old_gold"] = before.gold;
	transfer["old_rations"] = before.rations;
	transfer["old_inventory"] = serialise_inventory(before);
	co_return co_await save_internal(user_id, false, transfer);
}

dpp::task<bool> player::save_internal(dpp::snowflake user_id, bool put_backup, const json& transfer) {
	if (user_id.empty()) {
		co_return false;
	}
	tick_mana();

	json inventory = inv_change ? serialise_inventory(*this) : json(nullptr);
	last_use = time(nullptr);
	json crumbs = json::array();
	for (long p : breadcrumb_trail) {
		crumbs.push_back(p);
	}
	const bool save_inventory = inv_change;
	db::paramlist parameters{user_id, name, race, profession, stamina, skill, luck, sneak, speed, silver, gold, rations, experience, notoriety, days, scrolls, paragraph, armour.name, weapon.name, armour.rating, weapon.rating, last_use, last_strike, pinned, muted, mana, mana_tick, gender, crumbs.dump(), last_resurrect, put_backup, inventory.dump()};
	std::string query = "CALL ssod_save_player(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
	if (!transfer.is_null()) {
		query = "CALL ssod_save_player_transfer(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
		parameters.emplace_back(transfer.dump());
	}
	const auto result = co_await db::co_query(query, parameters);
	if (!result.error.empty()) {
		co_return false;
	}
	if (save_inventory) {
		inv_change = false;
	}

	co_return true;
}

dpp::task<void> player::insert_owned_list(dpp::snowflake user_id, const std::vector<item>& items) {
	db::paramlist p;
	std::string query{"INSERT INTO game_owned_items (user_id, item_desc, item_flags, qty) VALUES"};
	for (const item& item : items) {
		if (item.name != "[none]") {
			db::paramlist new_item{user_id, item.name, item.flags, 1};
			p.insert(std::end(p), std::begin(new_item), std::end(new_item));
			query += "(?,?,?,?),";
		}
	}
	co_await run_inventory_insert_query(query, p);
}

dpp::task<void> player::insert_owned_list(dpp::snowflake user_id, const std::vector<stacked_item>& items) {
	db::paramlist p;
	std::string query{"INSERT INTO game_owned_items (user_id, item_desc, item_flags, qty) VALUES"};
	for (const stacked_item& item : items) {
		if (item.name != "[none]") {
			db::paramlist new_item{user_id, item.name, item.flags, item.qty};
			p.insert(std::end(p), std::begin(new_item), std::end(new_item));
			query += "(?,?,?,?),";
		}
	}
	co_await run_inventory_insert_query(query, p);
}

dpp::task<void> player::run_inventory_insert_query(std::string &query, const db::paramlist &p) {
	if (p.empty()) {
		co_return;
	}
	query.pop_back();
	co_await db::co_query(query, p);
}

dpp::task<void> player::add_flag(const std::string flag, long p) {
	db::paramlist params{event.command.usr.id, flag + std::to_string(p)};
	co_await db::co_query("INSERT INTO kv_store (user_id, kv_key, kv_value) VALUES(?,?,1) ON DUPLICATE KEY UPDATE kv_value = 1", params);
}

dpp::task<bool> player::has_flag(const std::string flag, long p) {
	db::paramlist params{event.command.usr.id, flag + std::to_string(p)};
	co_return !(co_await db::co_query("SELECT kv_value FROM kv_store WHERE user_id = ? AND kv_key = ?", params)).empty();
}

dpp::task<std::string> player::get_flag(const std::string& flag) {
	db::paramlist params{event.command.usr.id, "gamestate_" + flag + "%"};
	auto q = co_await db::co_query("SELECT kv_value FROM kv_store WHERE user_id = ? AND kv_key LIKE ?", params);
	if (q.empty()) {
		co_return "";
	} else {
		co_return q[0].at("kv_value");
	}
}

void player::strike() {
	// store this time as the time a hit was last made in combat
	last_strike = time(nullptr);
}

void player::reset_to_spawn_point() {
	switch (race) {
		case race_human:
			paragraph = 1306;
		break;
		case race_orc:
			paragraph = 1306;
		break;
		case race_lesser_orc:
			paragraph = 1325;
		break;
		case race_elf:
			paragraph = 1325;
		break;
		default:
		case race_dwarf:
			paragraph = 1332;
		break;
	}
}

bool player::convert_rations(const item& i) {
	std::string possession_name{dpp::lowercase(i.name)};
	if (possession_name.find("12 ration") != std::string::npos) {
		add_rations(12);
		return true;
	} else if (possession_name.find("5 ration") != std::string::npos) {
		add_rations(5);
		return true;
	} else if (possession_name.find("4 ration") != std::string::npos) {
		add_rations(4);
		return true;
	} else if (possession_name.find("3 ration") != std::string::npos) {
		add_rations(3);
		return true;
	} else if (possession_name.find("2 ration") != std::string::npos) {
		add_rations(2);
		return true;
	} else if (possession_name.find("ration") != std::string::npos) {
		add_rations(1);
		return true;
	}
	return false;
}

bool player::sneak_test(long monster_sneak) const {
	return ((sneak + dice()) > (monster_sneak + dice()));
}

void player::add_stamina(long modifier) {
	if (stamina < 1) {
		// cant add stamina to a dead person (stops resurrect bugs)
		return;
	}
	stamina = std::max((long)0, stamina + modifier);
	stamina = std::min(stamina, max_stamina());
}

dpp::snowflake player::get_user() const {
	return event.command.usr.id;
}

dpp::task<void> player::add_experience(long modifier) {
	long old_value = get_level();
	experience = std::max((long)0, experience + modifier);
	long new_value = get_level();
	if (new_value > old_value && new_value > 1) {
		add_toast({ .message = tr("LEVELUP", event, new_value), .image = "level-up.png" });
		co_await achievement_check("LEVEL_UP", event, *this, {{"level", new_value}});
	}
}


bool player::is_dead() const {
	return (stamina <= 0);
}

bool player::time_up() const {
	return (days <= 0);
}

void player::add_skill(long modifier) {
	skill = std::max((long)0, skill + modifier);
	skill = std::min(skill, max_skill());
}

bool player::test_luck()
{
	bool result = (dice() + dice() <= luck);
	luck = std::max((long)0, luck - 1);
	return result;
}

bool player::test_stamina() const {
	return(dice() + dice() <= stamina);
}

bool player::test_skill() const {
	return(dice() + dice() <= skill);
}

bool player::test_speed() const {
	return(dice() + dice() <= speed);
}

bool player::test_experience() const {
	return(dice() + dice() * 4 <= experience);
}

void player::add_luck(long modifier) {
	luck = std::max((long)0, luck + modifier);
	luck = std::min(luck, max_luck());
}

void player::add_notoriety(long modifier) {
	notoriety = std::max((long)0, notoriety + modifier);
}

void player::add_sneak(long modifier) {
	sneak = std::max((long)0, sneak + modifier);
	sneak = std::min(sneak, max_sneak());
}

void player::add_speed(long modifier) {
	speed = std::max((long)0, speed + modifier);
	speed = std::min(speed, max_speed());
}

void player::add_gold(long modifier) {
	gold = std::max((long)0, gold + modifier);
	gold = std::min(gold, max_gold());
}

void player::add_silver(long modifier) {
	silver = std::max((long)0, silver + modifier);
	silver = std::min(silver, max_silver());
}

// Remove a ration point, or subtract 2 stamina if none left -
// returns false if out of rations (so warnings can be displayed)
dpp::task<bool> player::eat_ration() {
	if (rations > 0) {
		--rations;
		co_return true;
	}

	rations = 0;

	/* No rations: eat the least valuable cooked food instead */
	db::paramlist p{event.command.usr.id};
	auto cooked_food = co_await db::co_query(
		"SELECT food.name FROM food "
		"JOIN game_owned_items ON game_owned_items.item_desc = food.name "
		"WHERE game_owned_items.user_id = ? "
		"ORDER BY food.value ASC, food.id ASC LIMIT 1",
		p
	);

	if (!cooked_food.empty()) {
		item food_item;
		food_item.name = cooked_food[0].at("name");

		if (drop_possession(food_item)) {
			add_toast({ .message = tr("ATE_COOKED_FOOD", event, food_item.name), .image = "food.png" });
			co_return true;
		}
	}

	/* No rations or cooked food: suffer hunger penalty */
	if (stamina > 3) {
		add_stamina(-2);
		add_toast({ .message = tr("HUNGER", event), .image = "food.png" });
	}

	co_return false;
}

void player::add_rations(long modifier) {
	rations = std::max((long)0, rations + modifier);
	rations = std::min(rations, max_rations());
}

void player::add_mana(long modifier) {
	mana = std::max((long)0, mana + modifier);
	mana = std::min(mana, max_mana());
}

// Remove a day and return false if the time is now up

bool player::remove_day() {
	if (days-- < 1) {
		days = 0;
		return false;
	}
	return true;
}

long bonuses_numeric(bonus_type_t type, player_race R, player_profession P) {
	long mod_stm = 0, mod_skl = 0, mod_luk = 0, mod_snk = 0, mod_spd = 0, bonus = 0;
	
	switch (type)
	{
		case bonus_stamina:
			if (R==race_human)		mod_stm+=1;
			if (R==race_elf)		mod_stm+=-1;
			if (R==race_orc)   		mod_stm+=4;
			if (R==race_lesser_orc)		mod_stm+=-1;
			if (R==race_goblin)		mod_stm+=-1;
			if (R==race_dwarf)		mod_stm+=1;
			if (R==race_barbarian)		mod_stm+=3;
			if (R==race_dark_elf)		mod_stm+=-1;

			if (P==prof_warrior)		mod_stm+=3;
			if (P==prof_mercenary)		mod_stm+=2;
			bonus = mod_stm;
		break;
		case bonus_skill:
			if (R==race_human)		mod_skl+=1;
			if (R==race_elf)		mod_skl+=2;
			if (R==race_orc)   		mod_skl+=-1;
			if (R==race_lesser_orc)		mod_skl+=-2;
			if (R==race_goblin)		mod_skl+=-1;
			if (R==race_dwarf)		mod_skl+=1;
			if (R==race_barbarian)		mod_skl+=-1;
			if (R==race_dark_elf)		mod_skl+=+2;

			if (P==prof_wizard)		mod_skl+=3;
			if (P==prof_assassin)		mod_skl+=2;
			if (P==prof_mercenary)		mod_skl+=1;
			bonus = mod_skl;
		break;
		case bonus_luck:
			if (R==race_human)		mod_luk+=0;
			if (R==race_elf)		mod_luk+=-2;
			if (R==race_orc)   		mod_luk+=-1;
			if (R==race_lesser_orc)		mod_luk+=2;
			if (R==race_goblin)		mod_luk+=1;
			if (R==race_dwarf)		mod_luk+=0;
			if (R==race_barbarian)		mod_luk+=0;
			if (R==race_dark_elf)		mod_luk+=-4;

			if (P==prof_woodsman)	mod_luk+=2;
			bonus = mod_luk;
		break;
		case bonus_sneak:
			if (R==race_human)		mod_snk+=-1;
			if (R==race_elf)		mod_snk+=0;
			if (R==race_orc)   		mod_snk+=-1;
			if (R==race_lesser_orc)		mod_snk+=2;
			if (R==race_goblin)		mod_snk+=1;
			if (R==race_dwarf)		mod_snk+=0;
			if (R==race_barbarian)		mod_snk+=-1;
			if (R==race_dark_elf)		mod_snk+=2;

			if (P==prof_thief)		mod_snk+=3;
			if (P==prof_assassin)		mod_snk+=1;
			bonus = mod_snk;
		break;
		case bonus_speed:
			if (R==race_human)		mod_spd+=-1;
			if (R==race_elf)		mod_spd+=1;
			if (R==race_orc)   		mod_spd+=-1;
			if (R==race_lesser_orc)		mod_spd+=0;
			if (R==race_goblin)		mod_spd+=0;
			if (R==race_dwarf)		mod_spd+=-2;
			if (R==race_barbarian)		mod_spd+=-1;
			if (R==race_dark_elf)		mod_spd+=1;

			if (P==prof_woodsman)		mod_spd+=1;
			bonus = mod_spd;
		break;
	}

	return bonus;

}

std::string bonuses(bonus_type_t type, player_race R, player_profession P) {
	long bonus = bonuses_numeric(type, R, P);
	if (bonus > 0) {
		return fmt::format(" (+{})", bonus);
	} else if (bonus == 0) {
		return " ";
	} else {
		return fmt::format(" ({})", bonus);
	}
}

long player::max_stamina() const {
	long level = get_level();
	return 20 + level + bonuses_numeric(bonus_stamina, race, profession);
}

long player::max_skill() const {
	long level = get_level();
	return 18 + level + bonuses_numeric(bonus_skill, race, profession);
}

long player::max_luck() const {
	long level = get_level();
	return 16 + level + bonuses_numeric(bonus_luck, race, profession);
}

long player::max_sneak() const {
	long level = get_level();
	return 15 + level + bonuses_numeric(bonus_sneak, race, profession);
}

long player::max_speed() const {
	long level = get_level();
	return 20 + level + bonuses_numeric(bonus_speed, race, profession);
}

long player::max_gold() const {
	long level = get_level();
	return 50 + (level * 10);
}

long player::max_silver() const {
	long level = get_level();
	return 100 + (level * 10);
}

void player::add_toast(const toast& message) {
	if (toasts.size() < 8) {
		toasts.push_back(message);
	}
}

std::vector<toast> player::get_toasts() {
	std::vector<toast> return_toast = toasts;
	toasts.clear();
	return return_toast;
}

dpp::task<void> player::set_flag(const std::string& flag, long p, const std::string &value) {
	db::paramlist params{
		event.command.usr.id,
		flag + std::to_string(p),
		value, value
	};
	co_await db::co_query("INSERT INTO kv_store (user_id, kv_key, kv_value) VALUES (?, ?, ?) ON DUPLICATE KEY UPDATE kv_value = ?", params);
}

std::optional<std::string> get_cached_player_name(dpp::snowflake user_id) {
	std::lock_guard<std::mutex> lock(live_list_lock);

	auto it = live_players.find(user_id);
	if (it == live_players.end()) {
		return std::nullopt;
	}

	return it->second.name;
}