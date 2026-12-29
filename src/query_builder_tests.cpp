
#include <ssod/query_builder.h>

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

/*
 * Wildcard projections, including qualified identifiers.
 */
using wildcard_test = decltype(
	db::table<"players">()
		.select<"players.*", "guilds.name">()
);

static_assert(
	wildcard_test::select_sql().view() ==
	"SELECT `players`.*, `guilds`.`name` FROM `players`"
);

static_assert(wildcard_test::has_wildcard_projection);
static_assert(!select_test::has_wildcard_projection);

using explicit_wildcard_test = decltype(
	db::table<"players">().select<"*">()
);

static_assert(
	explicit_wildcard_test::select_sql().view() ==
	"SELECT * FROM `players`"
);

static_assert(explicit_wildcard_test::has_wildcard_projection);

/*
 * Wildcards must not weaken ordinary identifier validation.
 */
static_assert(!db::query_detail::valid_identifier<"*">());
static_assert(!db::query_detail::valid_identifier<"players.*">());

/*
 * COUNT(*) is a single-column projection, not a wildcard projection.
 */
using aggregate_test = decltype(
	db::table<"players">().select_count()
);

static_assert(!aggregate_test::has_wildcard_projection);
static_assert(aggregate_test::projection_count == 1);

/*
 * UNION with duplicate elimination.
 */
using union_test = decltype(
	db::table<"players">()
		.select<"id", "name">()
		.where<"active">(true)
		.union_with(
			db::table<"archived_players">()
				.select<"id", "name">()
				.where<"level", db::gt>(10)
		)
);

static_assert(
	union_test::select_sql().view() ==
	"(SELECT `id`, `name` FROM `players` WHERE `active` = ?) "
	"UNION "
	"(SELECT `id`, `name` FROM `archived_players` WHERE `level` > ?)"
);

static_assert(union_test::parameter_count == 2);
static_assert(union_test::projection_count == 2);
static_assert(!union_test::has_wildcard_projection);

/*
 * UNION ALL with constituent ordering and pagination.
 */
using union_all_test = decltype(
	db::table<"players">()
		.select<"id">()
		.order_by<"id">()
		.limit<10>()
		.union_all(
			db::table<"archived_players">()
				.select<"id">()
				.limit(20)
		)
);

static_assert(
	union_all_test::select_sql().view() ==
	"(SELECT `id` FROM `players` ORDER BY `id` ASC LIMIT 10) "
	"UNION ALL "
	"(SELECT `id` FROM `archived_players` LIMIT ?)"
);

static_assert(union_all_test::parameter_count == 1);

/*
 * Chained UNION operations preserve grouping.
 */
using chained_union_test = decltype(
	db::table<"players">()
		.select<"id">()
		.union_all(
			db::table<"archived_players">().select<"id">()
		)
		.union_with(
			db::table<"deleted_players">().select<"id">()
		)
);

static_assert(
	chained_union_test::select_sql().view() ==
	"((SELECT `id` FROM `players`) "
	"UNION ALL (SELECT `id` FROM `archived_players`)) "
	"UNION (SELECT `id` FROM `deleted_players`)"
);

/*
 * UNION composition inside an IN subquery.
 */
using union_subquery_test = decltype(
	db::table<"inventory">()
		.where_in<"player_id">(
			db::table<"players">()
				.select<"id">()
				.where<"active">(true)
				.union_all(
					db::table<"archived_players">()
						.select<"id">()
						.where<"level", db::gt>(10)
				)
		)
);

static_assert(
	union_subquery_test::select_sql().view() ==
	"SELECT * FROM `inventory` WHERE `player_id` IN "
	"((SELECT `id` FROM `players` WHERE `active` = ?) "
	"UNION ALL "
	"(SELECT `id` FROM `archived_players` WHERE `level` > ?))"
);

static_assert(union_subquery_test::parameter_count == 2);

/*
 * UNION with an unknown projection width.
 * Column-count validation is deferred to MySQL.
 */
using wildcard_union_test = decltype(
	db::table<"players">()
		.select<"*">()
		.union_all(
			db::table<"archived_players">().select<"id", "name">()
		)
);

static_assert(wildcard_union_test::has_wildcard_projection);

/*
 * Runtime-sized IN lists.
 */
using dynamic_in_test = decltype(
	db::table<"players">()
		.where_in_dynamic<"id">(std::vector<uint64_t>{})
		.where<"active">(true)
);

static_assert(dynamic_in_test::has_dynamic_parameters);
static_assert(dynamic_in_test::parameter_count == 1);
static_assert(!select_test::has_dynamic_parameters);

using dynamic_not_in_test = decltype(
	db::table<"players">()
		.where_not_in_dynamic<"id">(std::vector<uint64_t>{})
);

static_assert(dynamic_not_in_test::has_dynamic_parameters);

/*
 * Dynamic lists retain a compile-time SQL skeleton.
 */
static_assert(
	dynamic_in_test::select_sql().view() ==
	"SELECT * FROM `players` WHERE `id` IN (\x1f) AND `active` = ?"
);

static_assert(
	dynamic_not_in_test::select_sql().view() ==
	"SELECT * FROM `players` WHERE `id` NOT IN (\x1f)"
);