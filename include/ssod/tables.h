#pragma once

#include <ssod/query_builder.h>

namespace tables {

	using abuse_reports = db::query_builder<"abuse_reports">;
	using achievements = db::query_builder<"achievements">;
	using achievements_kv = db::query_builder<"achievements_kv">;
	using achievements_unlocked = db::query_builder<"achievements_unlocked">;
	using books = db::query_builder<"books">;
	using book_flavour_text = db::query_builder<"book_flavour_text">;
	using book_pages = db::query_builder<"book_pages">;
	using cache_purge_queue = db::query_builder<"cache_purge_queue">;
	using character_bio = db::query_builder<"character_bio">;
	using criticals = db::query_builder<"criticals">;
	using discord_access_tokens = db::query_builder<"discord_access_tokens">;
	using diseases = db::query_builder<"diseases">;
	using failed_jobs = db::query_builder<"failed_jobs">;
	using food = db::query_builder<"food">;
	using frequently_asked_questions = db::query_builder<"frequently_asked_questions">;
	using game_admins = db::query_builder<"game_admins">;
	using game_babble_lists = db::query_builder<"game_babble_lists">;
	using game_bank = db::query_builder<"game_bank">;
	using game_chat_events = db::query_builder<"game_chat_events">;
	using game_default_spells = db::query_builder<"game_default_spells">;
	using game_default_users = db::query_builder<"game_default_users">;
	using game_dropped_items = db::query_builder<"game_dropped_items">;
	using game_global_flags = db::query_builder<"game_global_flags">;
	using game_item_descs = db::query_builder<"game_item_descs">;
	using game_last_spells = db::query_builder<"game_last_spells">;
	using game_locations = db::query_builder<"game_locations">;
	using game_npcs = db::query_builder<"game_npcs">;
	using game_owned_items = db::query_builder<"game_owned_items">;
	using game_users = db::query_builder<"game_users">;
	using grafana_statistics = db::query_builder<"grafana_statistics">;
	using guilds = db::query_builder<"guilds">;
	using guild_cache = db::query_builder<"guild_cache">;
	using guild_config = db::query_builder<"guild_config">;
	using guild_members = db::query_builder<"guild_members">;
	using ingredients = db::query_builder<"ingredients">;
	using invite_logs = db::query_builder<"invite_logs">;
	using kv_store = db::query_builder<"kv_store">;
	using languages = db::query_builder<"languages">;
	using larascord_access_tokens = db::query_builder<"larascord_access_tokens">;
	using larascord_accounts = db::query_builder<"larascord_accounts">;
	using migrations = db::query_builder<"migrations">;
	using news = db::query_builder<"news">;
	using npc_chat_logs = db::query_builder<"npc_chat_logs">;
	using pages = db::query_builder<"pages">;
	using passive_effect_status = db::query_builder<"passive_effect_status">;
	using passive_effect_types = db::query_builder<"passive_effect_types">;
	using password_reset_tokens = db::query_builder<"password_reset_tokens">;
	using personal_access_tokens = db::query_builder<"personal_access_tokens">;
	using player_activity_days = db::query_builder<"player_activity_days">;
	using player_daily_activity = db::query_builder<"player_daily_activity">;
	using potion_drops = db::query_builder<"potion_drops">;
	using premium_credits = db::query_builder<"premium_credits">;
	using premium_plans = db::query_builder<"premium_plans">;
	using quests = db::query_builder<"quests">;
	using quest_progress = db::query_builder<"quest_progress">;
	using quest_steps = db::query_builder<"quest_steps">;
	using quest_step_goals = db::query_builder<"quest_step_goals">;
	using spells = db::query_builder<"spells">;
	using standalone_auth = db::query_builder<"standalone_auth">;
	using standalone_discord_auth = db::query_builder<"standalone_discord_auth">;
	using timed_flags = db::query_builder<"timed_flags">;
	using translations = db::query_builder<"translations">;
	using users = db::query_builder<"users">;
	using vendor_ai_lore = db::query_builder<"vendor_ai_lore">;

}