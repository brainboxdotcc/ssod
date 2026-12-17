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
#include <cstdint>
#include <dpp/dpp.h>
#include <ssod/game_player.h>
#include <ssod/paragraph.h>

/**
 * @brief Commercial and quest-related properties of an item.
 *
 * Used to determine whether an item may be sold or discarded,
 * and its monetary value independently of its current owner.
 */
struct sale_info {
	/**
	 * @brief Default modifier flags associated with the item definition.
	 */
	std::string flags;

	/**
	 * @brief Monetary value of a single item, in gold.
	 */
	long value{1};

	/**
	 * @brief Whether merchants will purchase this item.
	 */
	bool sellable{false};

	/**
	 * @brief Whether the item is protected from ordinary disposal
	 * because it is required for a quest.
	 */
	bool quest_item{false};
};

/**
 * @brief Properties governing the use of a magical spell.
 */
struct spell_info {
	/**
	 * @brief Internal name identifying the spell.
	 */
	std::string name;

	/**
	 * @brief Herb required as a component when casting the spell.
	 */
	std::string component_herb;

	/**
	 * @brief Effectiveness of the spell when used in combat.
	 */
	long combat_rating{0};

	/**
	 * @brief Amount of mana consumed when casting the spell.
	 */
	long mana_cost{0};
};

/**
 * @brief Generate a localised description of an item for display.
 *
 * The description accounts for the item's modifier flags, allowing
 * items sharing a name but having different properties to be
 * distinguished by the player.
 *
 * @param modifier_flags Modifier flags of the specific item.
 * @param name Internal name of the item.
 * @param event Interaction providing the player's locale.
 * @param ansi Whether to include ANSI colour formatting.
 * @param max_desc_len Maximum length of the description.
 * @return Localised and formatted item description.
 */
dpp::task<std::string> describe_item(const std::string& modifier_flags, const std::string& name, const dpp::interaction_create_t& event, bool ansi = false, size_t max_desc_len = 250);

/**
 * @brief Generate localised descriptions for multiple items.
 *
 * Intended for interfaces displaying collections of items, such as
 * inventories and merchant menus, to avoid individual database
 * round trips for each description.
 *
 * @param items Items to describe, including their modifier flags.
 * @param event Interaction providing the player's locale.
 * @param ansi Whether to include ANSI colour formatting.
 * @param max_desc_len Maximum length of each description.
 * @return Item descriptions in the same order as the supplied items.
 */
dpp::task<std::vector<std::string>> describe_item(const std::vector<stacked_item>& items, const dpp::interaction_create_t& event, bool ansi = false, size_t max_desc_len = 250);

/**
 * @brief Create a localised button providing access to game help.
 *
 * @param event Interaction providing the player's locale.
 * @return Help button component suitable for inclusion in a message.
 */
dpp::component help_button(const dpp::interaction_create_t& event);

/**
 * @brief Inform a player that an attempted action requires premium access.
 *
 * @param event Interaction associated with the attempted action.
 */
void premium_required(const dpp::interaction_create_t& event);

/**
 * @brief Retrieve the commercial and quest-related properties of an item.
 *
 * Used when determining whether an item can be sold or discarded,
 * without requiring the caller to know which category of item it is.
 *
 * @param name Internal name of the item.
 * @return Sale information for the item.
 */
dpp::task<sale_info> get_sale_info(const std::string& name);

/**
 * @brief Retrieve sale information for multiple items.
 *
 * Allows inventories and other collections to be evaluated without
 * issuing a separate database query for every item.
 *
 * @param names Internal names of the items to evaluate.
 * @return Sale information in the same order as the supplied names.
 */
dpp::task<std::vector<sale_info>> get_sale_info(const std::vector<std::string>& names);

/**
 * @brief Obtain the localised display name of a spell.
 *
 * Separates the name presented to the player from the internal
 * identifier used by the game.
 *
 * @param spell Internal name of the spell.
 * @param event Interaction providing the player's locale.
 * @return Human-readable spell name.
 */
std::string human_readable_spell_name(const std::string& spell, const dpp::interaction_create_t& event);

/**
 * @brief Obtain the localised display name of a herb.
 *
 * Separates the name presented to the player from the internal
 * identifier used for spell components and inventory management.
 *
 * @param herb Internal name of the herb.
 * @param event Interaction providing the player's locale.
 * @return Human-readable herb name.
 */
std::string human_readable_herb_name(const std::string& herb, const dpp::interaction_create_t& event);

/**
 * @brief Retrieve the properties governing the casting of a spell.
 *
 * Provides the information needed to determine component requirements,
 * mana consumption and combat effectiveness.
 *
 * @param name Internal name of the spell.
 * @return Properties of the requested spell.
 */
dpp::task<spell_info> get_spell_info(const std::string& name);

/**
 * @brief Trigger passive effects associated with a gameplay action.
 *
 * Allows gameplay actions to activate data-defined effects without
 * embedding the behaviour of individual effects in the calling code.
 *
 * @param bot Bot cluster associated with the game.
 * @param event Interaction responsible for triggering the effect.
 * @param player Player affected by the effect.
 * @param type Category of effect to trigger.
 * @param requirements Requirement identifying applicable effects.
 */
dpp::task<void> trigger_effect(dpp::cluster& bot, const dpp::interaction_create_t& event, player& player, const std::string& type, const std::string& requirements);

/**
 * @brief Process pending transitions of timed passive effects.
 *
 * Allows effects to expire and progress through their lifecycle
 * independently of further interactions from the affected players.
 *
 * @param bot Bot cluster associated with the game.
 */
dpp::task<void> check_effects(dpp::cluster& bot);