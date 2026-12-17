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
#include <string>
#include <vector>
#include <deque>
#include <dpp/dpp.h>
#include <ssod/game_enums.h>
#include <ssod/ssod.h>
#include <ssod/database.h>

/**
 * @brief Equipment with a gameplay rating for combat resolution.
 */
struct rated_item {
	std::string name{}; ///< Equipment name.
	long rating{1}; ///< Equipment effectiveness in combat.
};

/**
 * @brief Registration and gameplay stages used to select the appropriate interaction.
 */
enum game_state {
	state_roll_stats, ///< Generate or review starting statistics.
	state_pick_magic, ///< Choose starting magic resources.
	state_name_player, ///< Choose the character name.
	state_play, ///< Normal adventure gameplay.
};

/**
 * @brief Opponent statistics and reward for resolving PvE combat.
 */
struct enemy {
	std::string name; ///< Opponent name for display.
	long stamina{}; ///< Remaining health before defeat.
	long skill{}; ///< Combat ability.
	long armour{}; ///< Defensive equipment rating.
	long weapon{}; ///< Offensive equipment rating.
	long xp_value{}; ///< Experience reward for defeating the opponent.
};

/**
 * @brief Player stance used to resolve combat choices.
 */
enum combat_stance {
	OFFENSIVE = 1, ///< Prioritise attacking.
	DEFENSIVE = 2, ///< Prioritise defence.
};

/**
 * @brief Attack style selected for combat resolution.
 */
enum combat_strike {
	CUTTING = 1, ///< Use a cutting attack.
	PIERCING = 2, ///< Use a piercing attack.
};

/**
 * @brief Transient gameplay feedback shown with an associated image.
 */
struct toast {
	std::string message; ///< Gameplay feedback text.
	std::string image; ///< Image associated with the notification.
};

/**
 * @brief Character snapshot used by registration, gameplay and persistence.
 *
 * Cached characters avoid repeated database loads. Working copies allow interactions
 * to modify character state without exposing shared cache storage.
 */
struct player {
	/**
	 * @brief The current player state in the game's state machine
	 */
	game_state state;
	/**
	 * @brief The last D++ app command event for the player
	 */
	dpp::interaction_create_t event;
	/**
	 * @brief Current combat stance
	 */
	combat_stance stance;
	/**
	 * @brief Current combat attack type
	 */
	combat_strike attack;
	/**
	 * @brief True if in combat
	 */
	bool in_combat{};
	/**
	 * @brief True if in inventory
	 */
	bool in_inventory{};
	/**
	 * @brief True if in bank
	 */
	bool in_bank{};
	/**
	 * @brief True if in the grimoire
	 */
	bool in_grimoire{};
	/**
	 * @brief True if in the campfire
	 */
	bool in_campfire{};
	/**
	 * @brief True if in PVP picker
	 */
	bool in_pvp_picker{};
	/**
	 * @brief Inventory, spells or herbs have changed
	 */
	bool inv_change{};
	/**
	 * @brief Book we are currently reading, or 0 if not reading a book
	 */
	long reading_book_id{};
	/**
	 * @brief Book page index if reading a book, zero based
	 */
	long book_page{};
	/**
	 * @brief Is in quest log
	 */
	bool in_quest_log{};
	/**
	 * @brief Quest log page index if in the quest log, zero based
	 */
	long quests_page{};
	/**
	 * @brief True if next hit in pve combat is to be a critical
	 */
	bool next_crit{};
	/**
	 * @brief Who has challenged this user to pvp
	 */
	dpp::snowflake challenged_by{};
	/**
	 * @brief Current fragment of a paragraph with combat
	 */
	int after_fragment;
	/**
	 * @brief Combatant for pve combat
	 */
	enemy combatant;
	/**
	 * @brief Player name
	 */
	std::string name;
	/**
	 * @brief Player race
	 */
	player_race race;
	/**
	 * @brief Player profession
	 */
	player_profession profession;
	/**
	 * @brief Player gender
	 */
	std::string gender;
	/**
	 * @brief Player stamina
	 * Zero stamina = dead
	 */
	long stamina;
	/**
	 * @brief Player skill
	 */
	long skill;
	/**
	 * @brief Player luck
	 */
	long luck;
	/**
	 * @brief Player sneak
	 */
	long sneak;
	/**
	 * @brief Player speed
	 */
	long speed;
	/**
	 * @brief Player silver
	 */
	long silver;
	/**
	 * @brief Player gold
	 */
	long gold;
	/**
	 * @brief Player rations
	 */
	long rations;
	/**
	 * @brief Player experience
	 */
	long experience;
	/**
	 * @brief Player notoriety
	 */
	long notoriety;
	/**
	 * @brief Player days
	 */
	long days;
	/**
	 * @brief Player scroll count
	 */
	long scrolls;
	/**
	 * @brief Player paragraph
	 */
	uint32_t paragraph;
	/**
	 * @brief Player armour
	 */
	rated_item armour;
	/**
	 * @brief Player weapon
	 */
	rated_item weapon;
	/**
	 * @brief Player inventory
	 */
	std::vector<stacked_item> possessions;
	/**
	 * @brief Player notes
	 */
	std::vector<std::string> notes;
	/**
	 * @brief Toast messages
	 */
	std::vector<toast> toasts;
	/**
	 * @brief Player spells
	 */
	std::vector<item> spells;
	/**
	 * @brief Player herbs
	 * (used as components for spell casting)
	 */
	std::vector<item> herbs;
	/**
	 * @brief Time player last accessed
	 */
	time_t last_use;
	/**
	 * @brief Time player last landed a blow in combat
	 */
	time_t last_strike;
	/**
	 * @brief If non-zero, player can't move until this time
	 */
	time_t pinned;
	/**
	 * @brief If non-zero, player muted until this time
	 */
	time_t muted;
	/**
	 * @brief Spellcasting mana
	 * (stops spell spamming in pvp)
	 */
	long mana;
	/**
	 * @brief Mana last time_t value when mana was ticked up
	 */
	time_t mana_tick;
	/**
	 * @brief Current inventory page number
	 */
	size_t inventory_page;
	/**
	 * @brief Previous paragraphs travelled through that:
	 * 1) did not contain combat
	 * 2) contained a choice and displayed text
	 * If the player is offered a do-over (normal users get two per day,
	 * premium users get six) then they can restart from the start of their
	 * breadcrumb trail. This puts them back somewhere safe where they can
	 * potentially explore a different path. If they have no do-overs,
	 * they must restart from the start. Do overs are called resurrections.
	 */
	std::deque<long> breadcrumb_trail;

	/**
	 * @brief Last resurrection time
	 */
	time_t last_resurrect;

	/**
	 * @brief Last dice roll
	 */
	int g_dice{0};

	/**
	 * @brief Paragraph scratch registers
	 */
	long regs[32]{0};

	/**
	 * @brief Release the character snapshot.
	 */
	~player();
	/**
	 * @brief Create a character without accessing persistent storage.
	 * @param reroll True to generate a new character with starting statistics and equipment
	 */
	player(bool reroll = false);
	/**
	 * @brief Load a fully constructed player from the database.
	 * @param user_id Discord user ID
	 * @param get_backup Load the original character instead of the live character
	 * @return Loaded player
	 */
	static dpp::task<player> load(dpp::snowflake user_id, bool get_backup = false);
	/**
	 * @brief Prevent synchronous database construction; use load() instead.
	 * @param user_id Discord user ID
	 * @param get_backup Whether to load the original character
	 */
	player(dpp::snowflake user_id, bool get_backup = false) = delete;
	/**
	 * @brief Commit character statistics and inventory together so a failed save cannot lose or duplicate possessions.
	 * @param user_id Discord user ID
	 * @param put_backup Also preserve the original character for restarting the adventure
	 * @return True if persistence succeeded
	 */
	dpp::task<bool> save(dpp::snowflake user_id, bool put_backup = false);
	/**
	 * @brief Commit both sides of an asset transfer together to prevent duplication or loss.
	 * @param user_id Player ID
	 * @param before Player snapshot before the transfer
	 * @param transfer Asset transfer details
	 * @return True on successful commit
	 */
	dpp::task<bool> save_transfer(dpp::snowflake user_id, const player& before, json transfer);
private:
	/**
	 * @brief Share the persistence path so ordinary saves and asset transfers preserve the same character state.
	 * @param user_id Player ID
	 * @param put_backup Save backup record
	 * @param transfer Transfer details or JSON null
	 * @return True on successful commit
	 */
	dpp::task<bool> save_internal(dpp::snowflake user_id, bool put_backup, const json& transfer);
public:
	/**
	 * @brief Identify the Discord account associated with this character.
	 * @return Discord user ID from the stored interaction
	 */
	dpp::snowflake get_user() const;
	/**
	 * @brief Record combat activity for tracking the time of the last blow.
	 */
	void strike();
	/**
	 * @brief Return the character to the starting location appropriate to their race.
	 */
	void reset_to_spawn_point();
	/**
	 * @brief Resolve whether the character can evade a monster using opposing sneak scores.
	 * @param monster_sneak Opponent sneak score
	 * @return True if the character wins the sneak test
	 */
	bool sneak_test(long monster_sneak) const;
	/**
	 * @brief Apply a gameplay adjustment to stamina within the character's permitted limits. Dead characters cannot be healed by ordinary adjustments.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_stamina(long modifier);
	/**
	 * @brief Apply experience changes and recognise level advancement through notifications and achievements.
	 * @param modifier Signed experience adjustment
	 */
	dpp::task<void> add_experience(long modifier);
	/**
	 * @brief Determine whether normal gameplay must give way to death handling.
	 * @return True if stamina is exhausted
	 */
	bool is_dead() const;
	/**
	 * @brief Determine whether the adventure time allowance has expired.
	 * @return True if no days remain
	 */
	bool time_up() const;
	/**
	 * @brief Apply a gameplay adjustment to skill within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_skill(long modifier);
	/**
	 * @brief Provide the equipment appropriate to a newly generated character.
	 */
	void set_starting_equipment();

	/**
	 * @brief Resolve a chance-based gameplay challenge against luck. Testing luck consumes one luck point, even on failure.
	 * @return True if the test succeeds
	 */
	bool test_luck();
	/**
	 * @brief Resolve a chance-based gameplay challenge against stamina.
	 * @return True if the test succeeds
	 */
	bool test_stamina() const;
	/**
	 * @brief Resolve a chance-based gameplay challenge against skill.
	 * @return True if the test succeeds
	 */
	bool test_skill() const;
	/**
	 * @brief Resolve a chance-based gameplay challenge against speed.
	 * @return True if the test succeeds
	 */
	bool test_speed() const;
	/**
	 * @brief Resolve a chance-based gameplay challenge against experience.
	 * @return True if the test succeeds
	 */
	bool test_experience() const;

	/**
	 * @brief Apply a gameplay adjustment to luck within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_luck(long modifier);
	/**
	 * @brief Apply a gameplay adjustment to sneak within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_sneak(long modifier);
	/**
	 * @brief Apply a gameplay adjustment to speed within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_speed(long modifier);
	/**
	 * @brief Apply a gameplay adjustment to gold within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_gold(long modifier);
	/**
	 * @brief Apply a gameplay adjustment to silver within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_silver(long modifier);
	/**
	 * @brief Apply a gameplay adjustment to notoriety without allowing negative values.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_notoriety(long modifier);
	/**
	 * @brief Apply a gameplay adjustment to mana within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_mana(long modifier);
	/**
	 * @brief Feed the character using rations or cooked food, applying hunger penalties when neither is available.
	 * @return True if food was consumed
	 */
	dpp::task<bool> eat_ration();
	/**
	 * @brief Apply a gameplay adjustment to rations within the character's permitted limits.
	 * @param modifier Signed amount to add or subtract
	 */
	void add_rations(long modifier);
	/**
	 * @brief Consume a day of the adventure time allowance.
	 * @return True if a day was available to consume
	 */
	bool remove_day();

	/**
	 * @brief Determine the character-specific limit for stamina.
	 * @return Maximum permitted stamina
	 */
	long max_stamina() const;
	/**
	 * @brief Determine the character-specific limit for skill.
	 * @return Maximum permitted skill
	 */
	long max_skill() const;
	/**
	 * @brief Determine the character-specific limit for luck.
	 * @return Maximum permitted luck
	 */
	long max_luck() const;
	/**
	 * @brief Determine the character-specific limit for sneak.
	 * @return Maximum permitted sneak
	 */
	long max_sneak() const;
	/**
	 * @brief Determine the character-specific limit for speed.
	 * @return Maximum permitted speed
	 */
	long max_speed() const;
	/**
	 * @brief Determine the character-specific limit for gold.
	 * @return Maximum permitted gold
	 */
	long max_gold() const;
	/**
	 * @brief Determine the character-specific limit for silver.
	 * @return Maximum permitted silver
	 */
	long max_silver() const;
	/**
	 * @brief Determine the character-specific limit for mana.
	 * @return Maximum permitted mana
	 */
	long max_mana() const;
	/**
	 * @brief Determine the character-specific limit for rations.
	 * @return Maximum permitted rations
	 */
	long max_rations() const;
	/**
	 * @brief Determine the character-specific limit for stored critical hits.
	 * @return Maximum permitted critical hits
	 */
	long max_crits() const;

	/**
	 * @brief Regenerate spellcasting resources over time without exceeding the character limit.
	 */
	void tick_mana();

	/**
	 * @brief Queue gameplay feedback for the next display without overwhelming the interface.
	 * @param message Notification to queue
	 */
	void add_toast(const toast& message);
	/**
	 * @brief Consume pending notifications so they are not displayed repeatedly.
	 * @return Pending notifications, which are removed from the character
	 */
	std::vector<toast> get_toasts();

	/**
	 * @brief Record a persistent gameplay milestone.
	 * @param flag Gameplay flag name
	 * @param paragraph Location scope, or -1 for a character-wide flag
	 */
	dpp::task<void> add_flag(const std::string flag, long paragraph = -1);
	/**
	 * @brief Check whether a persistent gameplay condition has been recorded.
	 * @param flag Gameplay flag name
	 * @param paragraph Location scope, or -1 for a character-wide flag
	 * @return True if the flag exists
	 */
	dpp::task<bool> has_flag(const std::string flag, long paragraph = -1);
	/**
	 * @brief Retrieve a persisted game-state value for use by adventure logic.
	 * @param flag Game-state flag name
	 * @return Stored value, or an empty string if absent
	 */
	dpp::task<std::string> get_flag(const std::string& flag);
	/**
	 * @brief Store a persistent gameplay value for later encounters.
	 * @param flag Gameplay flag name
	 * @param paragraph Location scope, or -1 for a character-wide flag
	 * @param value Value to persist
	 */
	dpp::task<void> set_flag(const std::string& flag, long paragraph = -1, const std::string& value = "1");

	/**
	 * @brief Check whether the character owns the named herb, independently of name casing.
	 * @param herb_name Name to look for
	 * @return True if present
	 */
	bool has_herb(std::string herb_name) const;
	/**
	 * @brief Determine whether the character meets the herb requirement for casting a spell.
	 * @param spell Spell name
	 * @return True if the required herb is owned or no herb is required
	 */
	dpp::task<bool> has_component_herb(const std::string& spell) const;
	/**
	 * @brief Check whether the character owns the named spell, independently of name casing.
	 * @param spell_name Name to look for
	 * @return True if present
	 */
	bool has_spell(std::string spell_name) const;
	/**
	 * @brief Check whether the character owns the named possession, independently of name casing.
	 * @param name Name to look for
	 * @return True if present
	 */
	bool has_possession(std::string name) const;
	/**
	 * @brief Determine the total quantity owned across stacks of the same named item.
	 * @param name Item name
	 * @return Total quantity, or zero if absent
	 */
	int count_item(const std::string& name) const;
	/**
	 * @brief Provide a bounded selection of possessions for the inventory interface.
	 * @param page_number Zero-based inventory page
	 * @return Items on the requested page
	 */
	std::vector<stacked_item> possessions_page(size_t page_number);
	/**
	 * @brief Determine carrying capacity including acquired storage and transport upgrades.
	 * @return Maximum number of inventory slots
	 */
	dpp::task<size_t> max_inventory_slots();

	/**
	 * @brief Remove one owned item from the character snapshot for consumption or transfer. Does not itself place an item on the floor.
	 * @param i Item to remove, matched by name
	 * @return True if an item was removed
	 */
	bool drop_possession(const item& i);
	/**
	 * @brief Add one item to the character snapshot, preserving distinct item variants.
	 * @param i Item to acquire
	 */
	void pickup_possession(item i);
	/**
	 * @brief Add a quantity of items to the character snapshot, preserving distinct item variants.
	 * @param i Item stack to acquire
	 */
	void pickup_possession(stacked_item i);
	/**
	 * @brief Release ordinary possessions at the current location and clear the inventory. Quest items and scrolls are not placed on the floor.
	 * @note This legacy operation does not commit the player save atomically; use save_transfer() for atomic respawn transfers.
	 */
	dpp::task<void> drop_everything();
	/**
	 * @brief Remove a spell from the character's available magic resources.
	 * @param i Resource to remove, matched by name
	 * @return True if the resource was removed
	 */
	bool drop_spell(const item& i);
	/**
	 * @brief Remove a herb from the character's available magic resources.
	 * @param i Resource to remove, matched by name
	 * @return True if the resource was removed
	 */
	bool drop_herb(const item& i);

	/**
	 * @brief Derive character progression from accumulated experience.
	 * @return Current level within the supported level range
	 */
	long get_level() const;
	/**
	 * @brief Apply the experience penalty for death without demoting the character below their current level.
	 */
	void death_xp_loss();
	/**
	 * @brief Provide progress towards the next level for the character interface.
	 * @return Percentage progress, or zero at maximum level
	 */
	double get_percent_of_current_level() const;
	/**
	 * @brief Determine the experience value associated with the character level.
	 * @return Experience reward value
	 */
	long xp_worth() const;

	/**
	 * @brief Present the interactive character registration interface.
	 * @param cluster Bot cluster
	 * @param event Interaction requesting the interface
	 * @return Message containing the relevant controls
	 */
	dpp::task<dpp::message> get_registration_message(class dpp::cluster& cluster, const dpp::interaction_create_t &event);
	/**
	 * @brief Present the interactive starting magic selection interface.
	 * @param cluster Bot cluster
	 * @param event Interaction requesting the interface
	 * @return Message containing the relevant controls
	 */
	dpp::task<dpp::message> get_magic_selection_message(dpp::cluster& cluster, const dpp::interaction_create_t &event);

	/**
	 * @brief Treat ration items as food reserves rather than ordinary inventory possessions.
	 * @param i Item to examine
	 * @return True if the item represents rations
	 */
	bool convert_rations(const item& i);

	/**
	 * @brief Store temporary state in a character scratch register.
	 * @param index Register index (0–31); invalid indices are ignored
	 * @param value Value to store
	 */
	void set_reg(uint8_t index, long value);

	/**
	 * @brief Retrieve temporary state.
	 * @param index Register index (0–31)
	 * @return Register value, or zero for an invalid index
	 */
	long get_reg(uint8_t index) const;

private:
	/**
	 * @brief Construct a player from retrieved database rows.
	 * @param a_row Character rows
	 * @param res Owned items
	 * @param rs Original spells and herbs
	 * @param get_backup Restore original equipment and magic
	 */
	player(const db::resultset& a_row, const db::resultset& res, const db::resultset& rs, bool get_backup);
};

/**
 * @brief Associate character snapshots with their Discord account IDs for cache lookups.
 */
using player_list = std::unordered_map<dpp::snowflake, player>;

/**
 * @brief Determine whether an account has an unfinished character registration.
 * @param user_id Discord user ID
 * @return True if registration is cached
 */
bool player_is_registering(dpp::snowflake user_id);
/**
 * @brief Measure the number of characters currently retained in the registration and live caches.
 * @return Combined cache entry count
 */
uint64_t get_active_player_count();
/**
 * @brief Obtain a working copy of an unfinished character, creating one if necessary.
 * @param event Interaction identifying the account
 * @return Independent character snapshot
 */
player get_registering_player(const dpp::interaction_create_t& event);
/**
 * @brief Publish registration changes for subsequent interactions.
 * @param event Interaction identifying the account
 * @param p Character snapshot to publish
 */
void update_registering_player(const dpp::interaction_create_t& event, player p);
/**
 * @brief Transfer a completed registration into the live character cache.
 * @param event Interaction identifying the account
 * @param p Character snapshot to publish
 */
void move_from_registering_to_live(const dpp::interaction_create_t& event, player p);
/**
 * @brief Determine whether an account has a registered character, loading it into cache if needed.
 * @param event Interaction identifying the account
 * @return True if a live character exists
 */
dpp::task<bool> player_is_live(const dpp::interaction_create_t& event);
/**
 * @brief Obtain an independent character snapshot for gameplay without exposing shared cache storage.
 * @param event Interaction identifying the account
 * @param update_event Associate the interaction when loading an uncached character
 * @return Character snapshot
 */
dpp::task<player> get_live_player(const dpp::interaction_create_t& event, bool update_event = true);
/**
 * @brief Publish a character snapshot for subsequent gameplay interactions.
 * @param event Interaction identifying the account
 * @param p Character snapshot to publish
 */
void update_live_player(const dpp::interaction_create_t& event, player p);
/**
 * @brief Permanently remove a character and associated gameplay records so the account can start afresh.
 * @param event Interaction identifying the account
 */
dpp::task<void> delete_live_player(const dpp::interaction_create_t& event);
/**
 * @brief Reclaim memory occupied by inactive characters and honour externally requested cache invalidations without deleting persisted characters.
 */
dpp::task<void> cleanup_idle_live_players();
/**
 * @brief Reclaim memory occupied by abandoned character registrations.
 */
void cleanup_idle_reg_players();
/**
 * @brief Invalidate a cached character without deleting persistent gameplay data.
 * @param id Discord user ID
 */
void unload_live_player(uint64_t id);

/**
 * @brief Statistics eligible for racial and professional bonuses.
 */
enum bonus_type_t {
	bonus_stamina, ///< Adjustment to stamina.
	bonus_skill, ///< Adjustment to skill.
	bonus_luck, ///< Adjustment to luck.
	bonus_sneak, ///< Adjustment to sneak.
	bonus_speed, ///< Adjustment to speed.
};

/**
 * @brief Describe the racial and professional adjustment to a character statistic.
 * @param type Statistic being evaluated
 * @param R Character race
 * @param P Character profession
 * @return Numeric bonus
 */
long bonuses_numeric(bonus_type_t type, player_race R, player_profession P);
/**
 * @brief Describe the racial and professional adjustment to a character statistic.
 * @param type Statistic being evaluated
 * @param R Character race
 * @param P Character profession
 * @return Formatted bonus for display
 */
std::string bonuses(bonus_type_t type, player_race R, player_profession P);

/**
 * @brief Resolve a character name without issuing a database query.
 * @param user_id Discord user ID
 * @return Cached name, or std::nullopt if the character is not cached
 */
std::optional<std::string> get_cached_player_name(dpp::snowflake user_id);
