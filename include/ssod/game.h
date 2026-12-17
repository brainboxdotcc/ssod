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
#include <ssod/game_player.h>
#include <ssod/component_builder.h>

/**
 * @brief Handle navigation and gameplay actions initiated through buttons.
 *
 * Provides the entry point for button-driven gameplay, including movement
 * between locations and actions available within the current game state.
 *
 * @param event Button interaction initiated by the player.
 */
dpp::task<void> game_nav(const dpp::button_click_t& event);

/**
 * @brief Continue gameplay from the supplied player state.
 *
 * Provides a common entry point for presenting the current game state
 * following navigation, combat, inventory management and other actions.
 *
 * @param event Interaction responsible for continuing gameplay.
 * @param p Player state from which to continue.
 * @param long_response Whether an extended interaction response is required.
 */
dpp::task<void> continue_game(const dpp::interaction_create_t& event, player p, bool long_response = false);

/**
 * @brief Handle gameplay actions initiated through selection menus.
 *
 * Allows players to choose between available items, spells and other
 * gameplay options presented through interactive menus.
 *
 * @param event Selection menu interaction initiated by the player.
 */
dpp::task<void> game_select(const dpp::select_click_t &event);

/**
 * @brief Handle gameplay input submitted through interactive forms.
 *
 * Provides support for gameplay actions requiring free-form input
 * rather than a predefined selection.
 *
 * @param event Form submission containing the player's input.
 */
dpp::task<void> game_input(const dpp::form_submit_t & event);

/**
 * @brief Publish a message or gameplay event to the in-game chat system.
 *
 * Allows players to communicate and observe events occurring within
 * the world independently of their Discord channel or client.
 *
 * @param user_id Identifier of the player responsible for the message.
 * @param paragraph Location associated with the message.
 * @param message Content of the message or gameplay event.
 * @param type Category of chat event being published.
 * @param guild_id Associated in-game guild identifier, or zero for
 * messages without a guild association.
 */
dpp::task<void> send_chat(dpp::snowflake user_id, uint32_t paragraph, const std::string& message, const std::string& type = "chat", uint64_t guild_id = 0);

/**
 * @brief Determine the emoji representing an item.
 *
 * Provides consistent visual identification of items throughout the
 * game, taking into account their names, categories and modifier flags.
 *
 * @param name Internal name of the item.
 * @param flags Modifier flags associated with the item.
 * @return Emoji representing the item.
 */
dpp::task<dpp::emoji> get_emoji(const std::string& name, const std::string& flags);

/**
 * @brief Determine the emojis representing a collection of items.
 *
 * Intended for interfaces displaying multiple items, such as inventories,
 * banks, merchant menus and combat equipment selections, where individual
 * database lookups would incur unnecessary latency.
 *
 * @param items Collection of items requiring visual representations.
 * @return Emojis in the same order as the supplied items.
 */
dpp::task<std::vector<dpp::emoji>> get_emoji(const std::vector<stacked_item>& items);

/**
 * @brief Handle the death of a player and present the available options.
 *
 * Provides a common mechanism for handling player death regardless
 * of the gameplay action or encounter responsible for it.
 *
 * @param p Player whose death is being handled.
 * @param cb Component builder used to present the death interface.
 */
dpp::task<void> death(player& p, component_builder& cb);

/**
 * @brief Present pending notifications to a player.
 *
 * Allows notifications to be announced as part of the
 * normal gameplay interface without requiring a separate interaction.
 *
 * @param p Player receiving notifications.
 * @param cb Component builder to which notifications are added.
 */
dpp::task<void> do_toasts(player &p, component_builder& cb);