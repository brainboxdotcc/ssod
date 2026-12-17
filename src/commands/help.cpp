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
#include <ssod/commands/help.h>
#include <ssod/listeners.h>

using namespace i18n;

dpp::slashcommand help_command::register_command(dpp::cluster& bot)
{
	return tr(dpp::slashcommand("cmd_help", "help_description", bot.me.id)
		.set_interaction_contexts({dpp::itc_guild, dpp::itc_bot_dm, dpp::itc_private_channel}));
}

dpp::task<void> help_command::route(const dpp::slashcommand_t &event)
{
	dpp::cluster* bot = event.owner;
	dpp::embed embed = dpp::embed()
		.set_url("https://ssod.org/")
		.set_title(tr("HELP_TITLE", event))
		.set_footer(dpp::embed_footer{ 
			.text = tr("REQUESTED_BY", event, event.command.usr.format_username()),
			.icon_url = bot->me.get_avatar_url(), 
			.proxy_url = "",
		})
		.set_colour(EMBED_COLOUR)
		.set_description(tr("HELP_TOP", event))
		.add_field(listeners::command_mention("help"), tr("HELP_HELP_DESC", event), false)
		.add_field(listeners::command_mention("start"), tr("HELP_START_DESC", event), false)
		.add_field(listeners::command_mention("lore"), tr("HELP_LORE_DESC", event), false)
		.add_field(listeners::command_mention("map"), tr("HELP_MAP_DESC", event), false)
		.add_field(listeners::command_mention("vote"), tr("HELP_VOTE_DESC", event), false)
		.add_field(listeners::command_mention("profile"), tr("HELP_PROFILE_DESC", event), false)
		.add_field(listeners::command_mention("guild create"), tr("HELP_GUILD_DESC", event), false)
		.add_field(listeners::command_mention("body"), tr("HELP_GENDER_DESC", event), false)
		.add_field(listeners::command_mention("premium"), tr("HELP_PREMIUM_DESC", event), false)
		.add_field(listeners::command_mention("bio picture"), tr("HELP_BIO_DESC", event), false)
		.add_field(listeners::command_mention("bio text"), tr("HELP_BIO_DESC", event), false)
		.add_field(listeners::command_mention("rename"), tr("HELP_RENAME_DESC", event), false)
		.add_field(listeners::command_mention("info"), tr("HELP_INFO_DESC", event), false)
		;

	event.reply(dpp::message().add_embed(embed).set_flags(dpp::m_ephemeral));
	co_return;
}
