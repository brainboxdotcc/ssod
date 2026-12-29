
#include <ssod/query_builder.h>

namespace {

	using select_test = decltype(
		db::table<"players">()
			.select<"id", "name">()
			.where<"level", db::gte>(10)
			.where<"active">(true)
			.order_by<"name">()
			.limit<20>()
	);

	static_assert(
		select_test::select_sql().view() ==
		"SELECT `id`, `name` FROM `players` "
		"WHERE `level` >= ? AND `active` = ? "
		"ORDER BY `name` ASC LIMIT 20"
	);

	static_assert(select_test::parameter_count == 2);

	/*
	 * Verify that fluent call order does not affect SQL grammar.
	 */
	using reordered_test = decltype(
		db::table<"players">()
			.limit<20>()
			.order_by<"name">()
			.where<"level", db::gte>(10)
			.select<"id", "name">()
			.where<"active">(true)
	);

	static_assert(
		reordered_test::select_sql().view() ==
		select_test::select_sql().view()
	);

	/*
	 * Qualified identifiers must quote each component separately.
	 */
	static_assert(
		db::query_detail::identifier<"players.id">().view() ==
		"`players`.`id`"
	);

	/*
	 * Invalid identifiers must be rejected.
	 */
	static_assert(
		!db::query_detail::valid_identifier<"players; DROP TABLE">()
	);

	static_assert(
		!db::query_detail::valid_identifier<"players..id">()
	);

	/*
	 * Strongly typed SQL operators.
	 */
	static_assert(
		db::query_detail::comparison_sql<db::gte>().view() == ">="
	);

	static_assert(
		!std::is_convertible_v<int, db::comparison>
	);

	static_assert(
		!std::is_convertible_v<db::direction, db::comparison>
	);

	/*
	 * UPDATE parameter count and SQL grammar.
	 */
	using update_test = decltype(
		db::table<"players">()
			.where<"id">(123)
			.increment<"gold">(500)
	);

	static_assert(
		update_test::update_sql().view() ==
		"UPDATE `players` SET `gold` = `gold` + ? "
		"WHERE `id` = ?"
	);

	static_assert(update_test::parameter_count == 2);

	/*
	 * INSERT with a mixture of bound values and SQL expressions.
	 */
	using insert_test = decltype(
		db::table<"players">()
			.set<"id">(123)
			.set<"name">("Merlin")
			.set_null<"guild_id">()
			.set_now<"created_at">()
	);

	static_assert(
		insert_test::plain_insert_sql().view() ==
		"INSERT INTO `players` "
		"(`id`, `name`, `guild_id`, `created_at`) "
		"VALUES (?, ?, NULL, NOW())"
	);

	static_assert(insert_test::parameter_count == 2);

	/*
	 * Atomic inventory upsert.
	 */
	using upsert_test = decltype(
		db::table<"inventory">()
			.set<"player_id">(123)
			.set<"item_id">(456)
			.set<"quantity">(5)
			.on_duplicate_key()
			.increment_from_insert<"quantity">()
	);

	static_assert(
		upsert_test::upsert_sql().view() ==
		"INSERT INTO `inventory` "
		"(`player_id`, `item_id`, `quantity`) "
		"VALUES (?, ?, ?) "
		"ON DUPLICATE KEY UPDATE "
		"`quantity` = `quantity` + VALUES(`quantity`)"
	);

	static_assert(upsert_test::parameter_count == 3);

	/*
	 * Implicit duplicate key assignments.
	 */
	using implicit_upsert_test = decltype(
		db::table<"players">()
			.set<"id">(123)
			.set<"gold">(500)
	);

	static_assert(
		implicit_upsert_test::upsert_sql<"gold">().view() ==
		"INSERT INTO `players` (`id`, `gold`) VALUES (?, ?) "
		"ON DUPLICATE KEY UPDATE `gold` = VALUES(`gold`)"
	);

	/*
	 * Nested query composition.
	 */
	using subquery_test = decltype(
		db::table<"players">()
			.where<"level", db::gt>(10)
			.where_in<"id">(
				db::table<"inventory">()
					.select<"player_id">()
					.where<"item_id">(456)
			)
			.where<"active">(true)
	);

	static_assert(
		subquery_test::select_sql().view() ==
		"SELECT * FROM `players` WHERE `level` > ? "
		"AND `id` IN (SELECT `player_id` FROM `inventory` "
		"WHERE `item_id` = ?) AND `active` = ?"
	);

	static_assert(subquery_test::parameter_count == 3);

	/*
	 * Fixed-size placeholder generation.
	 */
	static_assert(
		db::query_detail::placeholders<3>().view() == "?, ?, ?"
	);

	/*
	 * Runtime LIMIT and OFFSET remain bound parameters.
	 */
	using pagination_test = decltype(
		db::table<"players">()
			.limit(20)
			.offset(100)
	);

	static_assert(
		pagination_test::select_sql().view() ==
		"SELECT * FROM `players` LIMIT ? OFFSET ?"
	);

	static_assert(pagination_test::parameter_count == 2);

}
