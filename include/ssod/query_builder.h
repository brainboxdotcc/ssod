/************************************************************************************
 *
 * The Seven Spells Of Destruction
 *
 * Copyright 2026 Craig Edwards <brain@ssod.org>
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

#include <ssod/database.h>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <stdexcept>

namespace db {

	/**
	 * @brief Structural compile-time string.
	 *
	 * Suitable for use as a C++20 non-type template parameter.
	 * The stored size includes the terminating null character.
	 */
	template <std::size_t N>
	struct fixed_string {
		char value[N]{};

		constexpr fixed_string() = default;

		// NOLINTNEXTLINE(google-explicit-constructor)
		constexpr fixed_string(const char (&str)[N]) {
			for (std::size_t i = 0; i < N; ++i) {
				value[i] = str[i];
			}
		}

		// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
		[[nodiscard]] constexpr std::size_t size() const {
			return N - 1;
		}

		[[nodiscard]] constexpr const char* c_str() const {
			return value;
		}

		[[nodiscard]] constexpr std::string_view view() const {
			return {value, N - 1};
		}

		constexpr bool operator==(const fixed_string&) const = default;
	};

	/**
	 * @brief Concatenate two compile-time strings.
	 */
	template <std::size_t A, std::size_t B>
	consteval auto operator+(const fixed_string<A>& lhs, const fixed_string<B>& rhs) {
		fixed_string<A + B - 1> result;

		for (std::size_t i = 0; i < A - 1; ++i) {
			result.value[i] = lhs.value[i];
		}

		for (std::size_t i = 0; i < B; ++i) {
			result.value[A - 1 + i] = rhs.value[i];
		}

		return result;
	}

	/**
	 * @brief Supported binary SQL comparison operators.
	 */
	enum class comparison { eq, ne, lt, lte, gt, gte, like, not_like, null_safe_eq };

	inline constexpr auto eq = comparison::eq;
	inline constexpr auto ne = comparison::ne;
	inline constexpr auto lt = comparison::lt;
	inline constexpr auto lte = comparison::lte;
	inline constexpr auto gt = comparison::gt;
	inline constexpr auto gte = comparison::gte;
	inline constexpr auto like = comparison::like;
	inline constexpr auto not_like = comparison::not_like;
	inline constexpr auto null_safe_eq = comparison::null_safe_eq;

	/**
	 * @brief SQL ordering direction.
	 */
	enum class direction { asc, desc };

	inline constexpr auto asc = direction::asc;
	inline constexpr auto desc = direction::desc;

	/**
	 * @brief Supported SQL join types.
	 *
	 * CROSS JOIN has a different operand structure and is
	 * deliberately not represented here.
	 */
	enum class join_type { inner, left, right };

	inline constexpr auto inner = join_type::inner;
	inline constexpr auto left = join_type::left;
	inline constexpr auto right = join_type::right;

	/**
	 * @brief SQL aggregate functions.
	 */
	enum class aggregate { count, sum, avg, min, max };

	/**
	 * @brief Arithmetic operations on existing column values.
	 */
	enum class arithmetic { add, subtract, multiply, divide, modulo };

	/**
	 * @brief Boolean connective between predicates.
	 */
	enum class logical { conjunction, disjunction };

	namespace query_detail {

		template <auto>
		inline constexpr bool dependent_false = false;

		/**
		 * @brief Render a strongly typed comparison operator.
		 */
		template <comparison Op>
		consteval auto comparison_sql() {
			if constexpr (Op == eq) {
				return fixed_string{"="};
			} else if constexpr (Op == ne) {
				return fixed_string{"<>"};
			} else if constexpr (Op == lt) {
				return fixed_string{"<"};
			} else if constexpr (Op == lte) {
				return fixed_string{"<="};
			} else if constexpr (Op == gt) {
				return fixed_string{">"};
			} else if constexpr (Op == gte) {
				return fixed_string{">="};
			} else if constexpr (Op == like) {
				return fixed_string{"LIKE"};
			} else if constexpr (Op == not_like) {
				return fixed_string{"NOT LIKE"};
			} else if constexpr (Op == null_safe_eq) {
				return fixed_string{"<=>"};
			} else {
				static_assert(dependent_false<Op>, "Invalid SQL comparison operator");
			}
		}

		template <direction Dir>
		consteval auto direction_sql() {
			if constexpr (Dir == asc) {
				return fixed_string{" ASC"};
			} else if constexpr (Dir == desc) {
				return fixed_string{" DESC"};
			} else {
				static_assert(dependent_false<Dir>, "Invalid SQL ordering direction");
			}
		}

		template <join_type Join>
		consteval auto join_sql() {
			if constexpr (Join == inner) {
				return fixed_string{"INNER JOIN "};
			} else if constexpr (Join == left) {
				return fixed_string{"LEFT JOIN "};
			} else if constexpr (Join == right) {
				return fixed_string{"RIGHT JOIN "};
			} else {
				static_assert(dependent_false<Join>, "Invalid SQL join type");
			}
		}

		template <aggregate Function>
		consteval auto aggregate_sql() {
			if constexpr (Function == aggregate::count) {
				return fixed_string{"COUNT"};
			} else if constexpr (Function == aggregate::sum) {
				return fixed_string{"SUM"};
			} else if constexpr (Function == aggregate::avg) {
				return fixed_string{"AVG"};
			} else if constexpr (Function == aggregate::min) {
				return fixed_string{"MIN"};
			} else if constexpr (Function == aggregate::max) {
				return fixed_string{"MAX"};
			} else {
				static_assert(dependent_false<Function>, "Invalid SQL aggregate function");
			}
		}

		template <arithmetic Op>
		consteval auto arithmetic_sql() {
			if constexpr (Op == arithmetic::add) {
				return fixed_string{"+"};
			} else if constexpr (Op == arithmetic::subtract) {
				return fixed_string{"-"};
			} else if constexpr (Op == arithmetic::multiply) {
				return fixed_string{"*"};
			} else if constexpr (Op == arithmetic::divide) {
				return fixed_string{"/"};
			} else if constexpr (Op == arithmetic::modulo) {
				return fixed_string{"%"};
			} else {
				static_assert(dependent_false<Op>, "Invalid SQL arithmetic operator");
			}
		}

		/**
		 * @brief Validate a conventional ASCII SQL identifier.
		 *
		 * V1 deliberately restricts identifiers to alphanumeric
		 * characters, underscores, and qualified-name separators.
		 *
		 * Examples:
		 *   players
		 *   player_id
		 *   players.id
		 *   database.players.id
		 *
		 * Arbitrary SQL expressions are not identifiers.
		 */
		template <fixed_string Name>
		consteval bool valid_identifier() {
			if (Name.size() == 0) {
				return false;
			}

			bool component_start = true;

			for (char c : Name.view()) {
				const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';

				const bool digit = c >= '0' && c <= '9';

				if (c == '.') {
					if (component_start) {
						return false;
					}
					component_start = true;
				} else if (alpha || (!component_start && digit)) {
					component_start = false;
				} else {
					return false;
				}
			}

			return !component_start;
		}

		/**
		 * @brief Quote an identifier, including qualified names.
		 *
		 * players.id becomes `players`.`id`, not `players.id`.
		 */
		template <fixed_string Name>
		consteval auto identifier() {
			static_assert(valid_identifier<Name>(), "Invalid SQL identifier");

			constexpr std::size_t dots = [] {
				std::size_t count = 0;

				for (char c : Name.view()) {
					if (c == '.') {
						++count;
					}
				}

				return count;
			}();

			fixed_string<Name.size() + 3 + dots * 2> result;

			std::size_t pos = 0;
			result.value[pos++] = '`';

			for (char c : Name.view()) {
				if (c == '.') {
					result.value[pos++] = '`';
					result.value[pos++] = '.';
					result.value[pos++] = '`';
				} else {
					result.value[pos++] = c;
				}
			}

			result.value[pos++] = '`';
			result.value[pos] = '\0';

			return result;
		}

		/**
		 * @brief Render a projection identifier, including qualified wildcards.
		 */
		template <fixed_string Name>
		consteval auto projection_identifier() {
			if constexpr (Name.view() == "*") {
				return fixed_string{"*"};
			} else if constexpr (Name.view().ends_with(".*")) {
				constexpr auto qualifier = [] {
					fixed_string<Name.size() - 1> result;
					for (std::size_t i = 0; i < Name.size() - 2; ++i) {
						result.value[i] = Name.value[i];
					}
					return result;
				}();
				return identifier<qualifier>() + fixed_string{".*"};
			} else {
				return identifier<Name>();
			}
		}

		/**
		 * @brief Quote an unqualified identifier.
		 *
		 * Used for aliases and INSERT column names.
		 */
		template <fixed_string Name>
		consteval auto simple_identifier() {
			static_assert(Name.view().find('.') == std::string_view::npos, "Expected an unqualified SQL identifier");

			return identifier<Name>();
		}

		/**
		 * @brief Render a non-negative integer at compile time.
		 *
		 * Used for static LIMIT and OFFSET values.
		 */
		template <std::size_t Value>
		consteval auto decimal() {
			constexpr std::size_t digits = [] {
				std::size_t n = Value;
				std::size_t count = 1;

				while (n >= 10) {
					n /= 10;
					++count;
				}

				return count;
			}();

			fixed_string<digits + 1> result;

			std::size_t n = Value;

			for (std::size_t i = digits; i > 0; --i) {
				result.value[i - 1] = static_cast<char>('0' + n % 10);

				n /= 10;
			}

			return result;
		}

		/**
		 * @brief Generate N comma-separated parameter placeholders.
		 */
		template <std::size_t N>
		consteval auto placeholders() {
			static_assert(N > 0, "Empty placeholder list");

			fixed_string<N * 3 - 1> result;

			std::size_t pos = 0;

			for (std::size_t i = 0; i < N; ++i) {
				if (i != 0) {
					result.value[pos++] = ',';
					result.value[pos++] = ' ';
				}

				result.value[pos++] = '?';
			}

			return result;
		}

		/**
		 * @brief Convert a value into the existing database variant.
		 *
		 * No changes to parameter_type are required.
		 *
		 * Strings and string views are materialised as std::string.
		 * Integral values are normalised to the existing supported
		 * 32-bit and 64-bit signed/unsigned alternatives.
		 */
		template <typename T>
		parameter_type parameter(T&& value) {
			using type = std::remove_cvref_t<T>;

			if constexpr (std::same_as<type, parameter_type>) {
				return std::forward<T>(value);
			} else if constexpr (std::same_as<type, bool>) {
				return value;
			} else if constexpr (std::is_enum_v<type>) {
				return parameter(static_cast<std::underlying_type_t<type>>(value));
			} else if constexpr (std::is_same_v<type, dpp::snowflake>) {
				return parameter<uint64_t>(value);
			} else if constexpr (std::is_integral_v<type>) {
				static_assert(sizeof(type) <= sizeof(uint64_t), "Unsupported integral parameter width");

				if constexpr (std::is_unsigned_v<type>) {
					if constexpr (sizeof(type) <= sizeof(uint32_t)) {
						return static_cast<uint32_t>(value);
					} else {
						return static_cast<uint64_t>(value);
					}
				} else {
					if constexpr (sizeof(type) <= sizeof(int32_t)) {
						return static_cast<int32_t>(value);
					} else {
						return static_cast<int64_t>(value);
					}
				}
			} else if constexpr (std::same_as<type, float>) {
				return value;
			} else if constexpr (std::same_as<type, double>) {
				return value;
			} else if constexpr (std::is_constructible_v<std::string, T>) {
				return std::string(std::forward<T>(value));
			} else {
				static_assert(!std::is_same_v<type, type>, "Unsupported database parameter type");
				return {};
			}
		}

		/**
		 * @brief Categories of SQL syntax tree nodes.
		 *
		 * Their declaration order is not SQL grammar order.
		 * Terminal renderers explicitly determine clause order.
		 */
		enum class clause { projection, join, where, group, having, order, limit, offset, assignment, duplicate_assignment };

		/**
		 * @brief A compile-time SQL fragment with runtime parameters.
		 *
		 * Each node knows its SQL text, category, parameter count,
		 * optional column identity and boolean connective.
		 *
		 * Only the parameter values occupy runtime instance storage.
		 */
		template <clause Kind, fixed_string SQL, std::size_t N = 0, fixed_string Column = "", logical Logic = logical::conjunction,
			fixed_string InsertValue = "?">
		struct node {
			static constexpr auto kind = Kind;
			static constexpr auto sql = SQL;
			static constexpr auto column = Column;
			static constexpr auto logic = Logic;
			static constexpr auto insert_value = InsertValue;
			static constexpr std::size_t parameter_count = N;
			static constexpr bool dynamic = false;

			std::array<parameter_type, N> values{};
		};

		template <fixed_string SQL>
		struct dynamic_in_node {
			static constexpr auto kind = clause::where;
			static constexpr auto sql = SQL;
			static constexpr auto column = fixed_string{""};
			static constexpr auto logic = logical::conjunction;
			static constexpr auto insert_value = fixed_string{""};
			static constexpr std::size_t parameter_count = 0;
			static constexpr bool dynamic = true;

			paramlist values;
		};

		inline std::string expand_sql(std::string_view sql, const std::vector<std::size_t>& list_sizes) {
			std::string result;
			std::size_t index = 0;
			result.reserve(sql.size());

			for (char c : sql) {
				if (c != '\x1f') {
					result += c;
					continue;
				}

				const auto size = list_sizes.at(index++);
				for (std::size_t i = 0; i < size; ++i) {
					if (i != 0) {
						result += ", ";
					}
					result += '?';
				}
			}
			return result;
		}

		/**
		 * @brief Construct a node containing bound parameter values.
		 */
		template <clause Kind, fixed_string SQL, fixed_string Column = "", logical Logic = logical::conjunction, typename... Args>
		auto make_node(Args&&... args) {
			return node<Kind, SQL, sizeof...(Args), Column, Logic>{{parameter(std::forward<Args>(args))...}};
		}

		/**
		 * @brief Construct a node containing parameters from a subquery.
		 */
		template <clause Kind, fixed_string SQL, std::size_t N, logical Logic = logical::conjunction>
		auto make_nested_node(std::array<parameter_type, N> values) {
			return node<Kind, SQL, N, "", Logic>{std::move(values)};
		}

		/**
		 * @brief Count nodes belonging to a particular clause.
		 */
		template <clause Kind, typename... Nodes>
		inline constexpr std::size_t count_nodes = (std::size_t{0} + ... + static_cast<std::size_t>(Nodes::kind == Kind));

		/**
		 * @brief Count bound parameters belonging to a clause.
		 */
		template <clause Kind, typename... Nodes>
		inline constexpr std::size_t count_parameters = (std::size_t{0} + ... + (Nodes::kind == Kind ? Nodes::parameter_count : 0));

		/**
		 * @brief Determine whether a column has already been assigned.
		 */
		template <clause Kind, fixed_string Column, typename... Nodes>
		inline constexpr bool contains_column = (false || ... || (Nodes::kind == Kind && Nodes::column.view() == Column.view()));

		/**
		 * @brief Render a clause's nodes in their original relative order.
		 *
		 * Predicates use their individual boolean connectives.
		 * Other clauses use the supplied separator.
		 */
		template <clause Kind, fixed_string Separator, bool First = true, typename... Nodes>
		struct renderer;

		template <clause Kind, fixed_string Separator, bool First>
		struct renderer<Kind, Separator, First> {
			static consteval auto render() {
				return fixed_string{""};
			}
		};

		template <clause Kind, fixed_string Separator, bool First, typename Head, typename... Tail>
		struct renderer<Kind, Separator, First, Head, Tail...> {
			static consteval auto render() {
				if constexpr (Head::kind != Kind) {
					return renderer<Kind, Separator, First, Tail...>::render();
				} else {
					constexpr auto prefix = [] {
						if constexpr (First) {
							return fixed_string{""};
						} else if constexpr (Kind == clause::where || Kind == clause::having) {
							if constexpr (Head::logic == logical::disjunction) {
								return fixed_string{" OR "};
							} else {
								return fixed_string{" AND "};
							}
						} else {
							return Separator;
						}
					}();

					return prefix + Head::sql + renderer<Kind, Separator, false, Tail...>::render();
				}
			}
		};

		/**
		 * @brief Render INSERT columns or INSERT value expressions.
		 *
		 * Assignment nodes carry both their UPDATE representation
		 * and their corresponding INSERT value representation.
		 */
		template <bool Columns, bool First, typename... Nodes>
		struct insert_renderer;

		template <bool Columns, bool First>
		struct insert_renderer<Columns, First> {
			static consteval auto render() {
				return fixed_string{""};
			}
		};

		template <bool Columns, bool First, typename Head, typename... Tail>
		struct insert_renderer<Columns, First, Head, Tail...> {
			static consteval auto render() {
				if constexpr (Head::kind != clause::assignment) {
					return insert_renderer<Columns, First, Tail...>::render();
				} else {
					constexpr auto prefix = [] {
						if constexpr (First) {
							return fixed_string{""};
						} else {
							return fixed_string{", "};
						}
					}();

					constexpr auto fragment = [] {
						if constexpr (Columns) {
							return simple_identifier<Head::column>();
						} else {
							return Head::insert_value;
						}
					}();

					return prefix + fragment + insert_renderer<Columns, false, Tail...>::render();
				}
			}
		};

		/**
		 * @brief Render a comma-separated list of identifiers.
		 */
		template <fixed_string First, fixed_string... Rest>
		consteval auto identifier_list() {
			return (identifier<First>() + ... + (fixed_string{", "} + identifier<Rest>()));
		}

		/**
		 * @brief Render assignments referencing inserted values.
		 *
		 * VALUES(column) is used for MySQL/MariaDB compatibility.
		 * This syntax is deprecated in newer MySQL releases.
		 */
		template <fixed_string Column>
		consteval auto inserted_assignment() {
			return simple_identifier<Column>() + fixed_string{" = VALUES("} + simple_identifier<Column>() + fixed_string{")"};
		}

		template <fixed_string First, fixed_string... Rest>
		consteval auto inserted_assignments() {
			return (inserted_assignment<First>() + ... + (fixed_string{", "} + inserted_assignment<Rest>()));
		}

		/**
		 * @brief Count placeholders in generated SQL.
		 *
		 * Generated identifiers cannot contain question marks and
		 * the compiler does not embed runtime string literals.
		 */
		template <fixed_string SQL>
		consteval std::size_t placeholder_count() {
			std::size_t count = 0;

			for (char c : SQL.view()) {
				if (c == '?') {
					++count;
				}
			}

			return count;
		}

	}

	/**
	 * @brief Compose complete SELECT statements using UNION or UNION ALL.
	 *
	 * Dynamic IN lists are not supported in compound queries.
	 */
	template <typename Left, typename Right, bool All>
	class union_builder {
		Left lhs;
		Right rhs;

	public:
		using query_builder_tag = void;
		static constexpr bool has_dynamic_parameters = false;
		static constexpr bool has_wildcard_projection = Left::has_wildcard_projection || Right::has_wildcard_projection;
		static constexpr std::size_t projection_count = Left::projection_count;
		static constexpr std::size_t parameter_count = Left::parameter_count + Right::parameter_count;

		static_assert(!Left::has_dynamic_parameters && !Right::has_dynamic_parameters, "Dynamic IN lists are not supported in UNION queries");
		static_assert(has_wildcard_projection || Left::projection_count == Right::projection_count, "UNION projection counts differ");

		static_assert(Left::select_sql().size() > 0 && Right::select_sql().size() > 0, "UNION requires SELECT operands");

		union_builder(Left left_query, Right right_query) : lhs(std::move(left_query)), rhs(std::move(right_query)) {
		}

		static consteval auto select_sql() {
			constexpr auto op = [] {
				if constexpr (All) {
					return fixed_string{") UNION ALL ("};
				} else {
					return fixed_string{") UNION ("};
				}
			}();
			return fixed_string{"("} + Left::select_sql() + op + Right::select_sql() + fixed_string{")"};
		}

		auto select_parameters() const {
			std::array<parameter_type, parameter_count> result{};
			std::size_t pos = 0;
			for (auto& value : lhs.select_parameters()) {
				result[pos++] = std::move(value);
			}
			for (auto& value : rhs.select_parameters()) {
				result[pos++] = std::move(value);
			}
			return result;
		}

		template <typename Query>
		requires requires { typename Query::query_builder_tag; } auto union_with(Query query) && {
			return union_builder<union_builder, Query, false>{std::move(*this), std::move(query)};
		}

		template <typename Query>
		requires requires { typename Query::query_builder_tag; } auto union_all(Query query) && {
			return union_builder<union_builder, Query, true>{std::move(*this), std::move(query)};
		}

		[[nodiscard]] std::string to_sql() const {
			constexpr auto sql = select_sql();
			return std::string{sql.c_str()};
		}

		[[nodiscard]] dpp::async<resultset> get() const {
			constexpr auto sql = select_sql();
			static_assert(query_detail::placeholder_count<sql>() == parameter_count, "SQL placeholder and parameter counts differ");
			static const std::string statement{sql.c_str()};
			paramlist parameters;
			parameters.reserve(parameter_count);
			for (auto& value : select_parameters()) {
				parameters.emplace_back(std::move(value));
			}
			return db::co_query(statement, parameters);
		}
	};

	/**
	 * @brief Query builder type.
	 *
	 * Each fluent operation returns a new specialisation containing
	 * an additional SQL syntax node or a modified compile-time flag.
	 *
	 * The runtime representation consists of a tuple of nodes,
	 * each containing only its bound parameter values.
	 *
	 * All execution is delegated to db::co_query().
	 */
	template <fixed_string Table, bool Distinct = false, bool AllowAll = false, bool Duplicate = false, typename... Nodes>
	class query_builder {
		using clause = query_detail::clause;

		template <fixed_string, bool, bool, bool, typename...>
		friend class query_builder;

		std::tuple<Nodes...> nodes;

		template <clause Kind>
		static constexpr std::size_t count = query_detail::count_nodes<Kind, Nodes...>;

		template <clause Kind>
		static constexpr std::size_t params = query_detail::count_parameters<Kind, Nodes...>;

		static constexpr clause assignment_kind = Duplicate ? clause::duplicate_assignment : clause::assignment;

		/**
		 * @brief Append a node and return the next builder type.
		 */
		template <typename Node>
		auto append(Node&& value) && {
			using next_type = query_builder<Table, Distinct, AllowAll, Duplicate, Nodes..., std::remove_cvref_t<Node>>;

			return next_type{std::tuple_cat(std::move(nodes), std::make_tuple(std::forward<Node>(value)))};
		}

		/**
		 * @brief Render a complete clause, including its prefix.
		 */
		template <clause Kind, fixed_string Prefix, fixed_string Separator = ", ">
		static consteval auto render_clause() {
			if constexpr (count<Kind> == 0) {
				return fixed_string{""};
			} else {
				return Prefix + query_detail::renderer<Kind, Separator, true, Nodes...>::render();
			}
		}

		/**
		 * @brief Collect a clause's parameters in SQL emission order.
		 */
		template <clause Kind, std::size_t N>
		void collect_clause(std::array<parameter_type, N>& result, std::size_t& pos) const {
			std::apply(
				[&]<typename... Entries>(const Entries&... entries) {
					(
						[&] {
							if constexpr (Entries::kind == Kind) {
								for (const auto& value : entries.values) {
									result[pos++] = value;
								}
							}
						}(),
					...);
				},
			nodes);
		}

		/**
		 * @brief Materialise parameters in canonical SQL clause order.
		 *
		 * This is deliberately independent of the order in which
		 * the caller invoked the fluent builder methods.
		 */
		template <clause... Kinds>
		auto collect() const {
			static_assert(!has_dynamic_parameters, "Dynamic queries require runtime parameter collection");
			constexpr std::size_t size = (std::size_t{0} + ... + params<Kinds>);

			std::array<parameter_type, size> result{};
			std::size_t pos = 0;

			(collect_clause<Kinds>(result, pos), ...);

			return result;
		}

		struct dynamic_parameters {
			paramlist values;
			std::vector<std::size_t> list_sizes;
		};

		template <clause Kind>
		void collect_dynamic_clause(dynamic_parameters& result) const {
			std::apply(
				[&]<typename... Entries>(const Entries&... entries) {
					(
						[&] {
							if constexpr (Entries::kind == Kind) {
								if constexpr (Entries::dynamic) {
									result.list_sizes.push_back(entries.values.size());
								}
								for (const auto& value : entries.values) {
									result.values.emplace_back(value);
								}
							}
						}(),
						...);
				},
				nodes);
		}

		template <clause... Kinds>
		auto collect_dynamic() const {
			dynamic_parameters result;
			(collect_dynamic_clause<Kinds>(result), ...);
			return result;
		}

		template <fixed_string SQL, clause... Kinds>
		dpp::async<resultset> execute_dynamic() const {
			auto parameters = collect_dynamic<Kinds...>();
			return db::co_query(query_detail::expand_sql(SQL.view(), parameters.list_sizes), parameters.values);
		}

		/**
		 * @brief Execute compiled SQL using the existing interface.
		 *
		 * Each unique SQL string has a static std::string instance.
		 * The existing prepared statement cache remains responsible
		 * for all MySQL statement preparation and reuse.
		 */
		template <fixed_string SQL, std::size_t N>
		static dpp::async<resultset> execute(std::array<parameter_type, N> values) {
			static_assert(query_detail::placeholder_count<SQL>() == N, "SQL placeholder and parameter counts differ");

			static const std::string statement{SQL.c_str()};

			paramlist parameters;
			parameters.reserve(N);

			for (auto& value : values) {
				parameters.emplace_back(std::move(value));
			}

			return db::co_query(statement, parameters);
		}

		/**
		 * @brief Validate that the builder represents a SELECT.
		 */
		static consteval void validate_select() {
			static_assert(
				count<clause::assignment> == 0 && count<clause::duplicate_assignment> == 0 && !Duplicate, "SELECT cannot contain assignments");

			static_assert(count<clause::offset> == 0 || count<clause::limit> != 0, "MySQL OFFSET requires LIMIT");
		}

		/**
		 * @brief Validate a simple single-table UPDATE or DELETE.
		 *
		 * V1 does not implement multi-table mutations.
		 */
		static consteval void validate_mutation() {
			static_assert(count<clause::projection> == 0 && count<clause::join> == 0 && count<clause::group> == 0 && count<clause::having> == 0 &&
					count<clause::offset> == 0 && count<clause::duplicate_assignment> == 0 && !Distinct && !Duplicate,
				"Unsupported clause in UPDATE or DELETE");

			static_assert(count<clause::where> != 0 || AllowAll, "Unconditional mutation requires allow_all()");
		}

		/**
		 * @brief Validate an INSERT or UPSERT.
		 */
		static consteval void validate_insert() {
			static_assert(count<clause::assignment> != 0, "INSERT requires at least one assignment");

			static_assert(count<clause::projection> == 0 && count<clause::join> == 0 && count<clause::where> == 0 && count<clause::group> == 0 &&
					count<clause::having> == 0 && count<clause::order> == 0 && count<clause::limit> == 0 && count<clause::offset> == 0 &&
					!Distinct,
				"Unsupported clause in INSERT");
		}

		/**
		 * @brief Render the common INSERT portion of a query.
		 */
		static consteval auto insert_sql() {
			validate_insert();

			return fixed_string{"INSERT INTO "} + query_detail::identifier<Table>() + fixed_string{" ("} +
				query_detail::insert_renderer<true, true, Nodes...>::render() + fixed_string{") VALUES ("} +
				query_detail::insert_renderer<false, true, Nodes...>::render() + fixed_string{")"};
		}

		/**
		 * @brief Add a comparison predicate.
		 */
		template <clause Kind, fixed_string Column, comparison Op, logical Logic, typename T>
		auto predicate(T&& value) && {
			static_assert(Logic != logical::disjunction || count<Kind> != 0, "OR requires a preceding predicate");

			constexpr auto sql = query_detail::identifier<Column>() + fixed_string{" "} + query_detail::comparison_sql<Op>() + fixed_string{" ?"};

			return std::move(*this).append(query_detail::make_node<Kind, sql, "", Logic>(std::forward<T>(value)));
		}

	public:
		/**
		 * @brief Marker used to identify composable query builders.
		 */
		using query_builder_tag = void;

		static constexpr std::size_t parameter_count = (std::size_t{0} + ... + Nodes::parameter_count);

		static constexpr bool has_dynamic_parameters = (false || ... || Nodes::dynamic);

		static constexpr std::size_t projection_count = count<clause::projection>;
		static constexpr bool has_wildcard_projection = projection_count == 0 ||
			(false || ... || (Nodes::kind == clause::projection && (Nodes::sql.view() == "*" || Nodes::sql.view().ends_with(".*"))));

		/**
		 * @brief Construct an empty query.
		 */
		query_builder() requires (sizeof...(Nodes) == 0) = default;

		/**
		 * @brief Construct a query from its syntax nodes.
		 */
		explicit query_builder(std::tuple<Nodes...> entries) : nodes(std::move(entries)) {
		}

		/**
		 * @brief Add one or more projected columns.
		 *
		 * Each column is represented by a separate node, allowing
		 * scalar subqueries to validate projection counts.
		 */
		template <fixed_string First, fixed_string... Rest>
		auto select() && {
			auto next = std::move(*this).append(query_detail::make_node<clause::projection, query_detail::projection_identifier<First>()>());

			if constexpr (sizeof...(Rest) == 0) {
				return next;
			} else {
				return std::move(next).template select<Rest...>();
			}
		}

		/**
		 * @brief Select a column with an explicit resultset field name.
		 */
		template <fixed_string Column, fixed_string Alias>
		auto select_as() && {
			constexpr auto sql = query_detail::identifier<Column>() + fixed_string{" AS "} + query_detail::simple_identifier<Alias>();

			return std::move(*this).append(query_detail::make_node<clause::projection, sql>());
		}

		/**
		 * @brief Select an aggregate expression.
		 */
		template <aggregate Function, fixed_string Column, fixed_string Alias>
		auto select_aggregate() && {
			constexpr auto argument = [] {
				if constexpr (Column.view() == "*") {
					static_assert(Function == aggregate::count, "Only COUNT supports a wildcard argument");

					return fixed_string{"*"};
				} else {
					return query_detail::identifier<Column>();
				}
			}();

			constexpr auto sql = query_detail::aggregate_sql<Function>() + fixed_string{"("} + argument + fixed_string{") AS "} +
				query_detail::simple_identifier<Alias>();

			return std::move(*this).append(query_detail::make_node<clause::projection, sql>());
		}

		template <fixed_string Alias = "count">
		auto select_count() && {
			return std::move(*this).template select_aggregate<aggregate::count, "*", Alias>();
		}

		template <fixed_string Column, fixed_string Alias = "sum">
		auto select_sum() && {
			return std::move(*this).template select_aggregate<aggregate::sum, Column, Alias>();
		}

		/**
		 * @brief Enable SELECT DISTINCT.
		 */
		auto distinct() && requires (!Distinct) {
			return query_builder<Table, true, AllowAll, Duplicate, Nodes...>{std::move(nodes)};
		}

		/**
		 * @brief Add a bound WHERE comparison.
		 */
		template <fixed_string Column, comparison Op = eq, typename T>
		auto where(T&& value) && {
			return std::move(*this).template predicate<clause::where, Column, Op, logical::conjunction>(std::forward<T>(value));
		}

		/**
		 * @brief Add an OR WHERE comparison.
		 */
		template <fixed_string Column, comparison Op = eq, typename T>
		auto or_where(T&& value) && {
			return std::move(*this).template predicate<clause::where, Column, Op, logical::disjunction>(std::forward<T>(value));
		}

		/**
		 * @brief Compare two columns without binding either operand.
		 *
		 * Useful for correlated subqueries.
		 */
		template <fixed_string Lhs, fixed_string Rhs, comparison Op = eq>
		auto where_column() && {
			constexpr auto sql = query_detail::identifier<Lhs>() + fixed_string{" "} + query_detail::comparison_sql<Op>() + fixed_string{" "} +
				query_detail::identifier<Rhs>();

			return std::move(*this).append(query_detail::make_node<clause::where, sql>());
		}

		/**
		 * @brief Add IS NULL or IS NOT NULL.
		 *
		 * SQL NULL is represented by syntax, not by adding a new
		 * alternative to db::parameter_type.
		 */
		template <fixed_string Column, bool Negated = false>
		auto where_null() && {
			constexpr auto suffix = [] {
				if constexpr (Negated) {
					return fixed_string{" IS NOT NULL"};
				} else {
					return fixed_string{" IS NULL"};
				}
			}();

			constexpr auto sql = query_detail::identifier<Column>() + suffix;

			return std::move(*this).append(query_detail::make_node<clause::where, sql>());
		}

		template <fixed_string Column>
		auto where_not_null() && {
			return std::move(*this).template where_null<Column, true>();
		}

		/**
		 * @brief Add a BETWEEN predicate.
		 */
		template <fixed_string Column, typename A, typename B>
		auto where_between(A&& lower, B&& upper) && {
			constexpr auto sql = query_detail::identifier<Column>() + fixed_string{" BETWEEN ? AND ?"};

			return std::move(*this).append(query_detail::make_node<clause::where, sql>(std::forward<A>(lower), std::forward<B>(upper)));
		}

		/**
		 * @brief Add an IN or NOT IN predicate with a fixed-size array.
		 *
		 * Array length is known at compile time, allowing all
		 * placeholders to be generated by consteval.
		 *
		 * Empty IN is always false.
		 * Empty NOT IN is always true.
		 */
		template <fixed_string Column, bool Negated = false, typename T, std::size_t N>
		auto where_in(const std::array<T, N>& values) && {
			constexpr auto sql = [] {
				if constexpr (N == 0) {
					if constexpr (Negated) {
						return fixed_string{"1 = 1"};
					} else {
						return fixed_string{"0 = 1"};
					}
				} else {
					constexpr auto op = [] {
						if constexpr (Negated) {
							return fixed_string{" NOT IN ("};
						} else {
							return fixed_string{" IN ("};
						}
					}();

					return query_detail::identifier<Column>() + op + query_detail::placeholders<N>() + fixed_string{")"};
				}
			}();

			std::array<parameter_type, N> converted{};

			for (std::size_t i = 0; i < N; ++i) {
				converted[i] = query_detail::parameter(values[i]);
			}

			return std::move(*this).append(query_detail::make_nested_node<clause::where, sql>(std::move(converted)));
		}

		/**
		 * @brief Add an IN or NOT IN subquery.
		 *
		 * The subquery is compiled into the parent SQL statement.
		 * It is never executed separately.
		 */
		template <fixed_string Column, bool Negated = false, typename Query>
		requires requires { typename Query::query_builder_tag; } auto where_in(const Query& subquery) && {
			static_assert(!Query::has_dynamic_parameters, "Dynamic IN lists are not supported in subqueries");
			static_assert(!Query::has_wildcard_projection && Query::projection_count == 1, "IN subquery must select exactly one column");

			constexpr auto op = [] {
				if constexpr (Negated) {
					return fixed_string{" NOT IN ("};
				} else {
					return fixed_string{" IN ("};
				}
			}();

			constexpr auto sql = query_detail::identifier<Column>() + op + Query::select_sql() + fixed_string{")"};

			return std::move(*this).append(query_detail::make_nested_node<clause::where, sql>(subquery.select_parameters()));
		}

		/**
		 * @brief Add an IN predicate with a non-empty runtime-sized list.
		 */
		template <fixed_string Column, bool Negated = false, typename Container>
		auto where_in_dynamic(const Container& values) && {
			constexpr auto name = query_detail::identifier<Column>();
			constexpr auto op = [] {
				if constexpr (Negated) {
					return fixed_string{" NOT IN ("};
				} else {
					return fixed_string{" IN ("};
				}
			}();
			constexpr auto fragment = name + op + fixed_string{"\x1f)"};

			if (values.empty()) {
				throw std::invalid_argument("Dynamic IN list cannot be empty");
			}

			paramlist converted;
			converted.reserve(values.size());
			for (const auto& value : values) {
				converted.emplace_back(query_detail::parameter(value));
			}
			return std::move(*this).append(query_detail::dynamic_in_node<fragment>{std::move(converted)});
		}

		/**
		 * @brief Add a NOT IN predicate with a non-empty runtime-sized list.
		 */
		template <fixed_string Column, typename Container>
		auto where_not_in_dynamic(const Container& values) && {
			return std::move(*this).template where_in_dynamic<Column, true>(values);
		}

		template <fixed_string Column, typename T>
		auto where_not_in(const T& value) && {
			return std::move(*this).template where_in<Column, true>(value);
		}

		/**
		 * @brief Add an EXISTS or NOT EXISTS subquery.
		 */
		template <bool Negated = false, typename Query>
		requires requires { typename Query::query_builder_tag; } auto where_exists(const Query& subquery) && {
			static_assert(!Query::has_dynamic_parameters, "Dynamic IN lists are not supported in subqueries");
			constexpr auto prefix = [] {
				if constexpr (Negated) {
					return fixed_string{"NOT EXISTS ("};
				} else {
					return fixed_string{"EXISTS ("};
				}
			}();

			constexpr auto sql = prefix + Query::select_sql() + fixed_string{")"};

			return std::move(*this).append(query_detail::make_nested_node<clause::where, sql>(subquery.select_parameters()));
		}

		template <typename Query>
		auto where_not_exists(const Query& subquery) && {
			return std::move(*this).template where_exists<true>(subquery);
		}

		/**
		 * @brief Add a parenthesised group of predicates.
		 *
		 * The callable receives an empty builder and returns a
		 * builder containing WHERE predicates only.
		 *
		 * Example:
		 *
		 * .where_group([&](auto q) {
		 *     return std::move(q)
		 *         .template where<"gold", db::gt>(100)
		 *         .template or_where<"admin">(true);
		 * })
		 */
		template <logical Logic = logical::conjunction, typename Callable>
		auto where_group(Callable&& callable) && {
			static_assert(Logic != logical::disjunction || count<clause::where> != 0, "OR group requires a preceding predicate");

			auto group = std::forward<Callable>(callable)(query_builder<Table>{});

			using group_type = decltype(group);
			static_assert(!group_type::has_dynamic_parameters, "Dynamic IN lists are not supported in predicate groups");

			constexpr auto sql = fixed_string{"("} + group_type::predicate_sql() + fixed_string{")"};

			return std::move(*this).append(
				query_detail::make_nested_node<clause::where, sql, group_type::parameter_count, Logic>(group.predicate_parameters()));
		}

		template <typename Callable>
		auto or_where_group(Callable&& callable) && {
			return std::move(*this).template where_group<logical::disjunction>(std::forward<Callable>(callable));
		}

		/**
		 * @brief Render a builder containing only predicates.
		 *
		 * Used by grouped conditions, not by query execution.
		 */
		static consteval auto predicate_sql() {
			static_assert(count<clause::where> != 0, "Empty predicate group");

			static_assert(count<clause::where> == sizeof...(Nodes) && !Distinct && !Duplicate && !AllowAll,
				"Predicate group may contain only WHERE clauses");

			return query_detail::renderer<clause::where, "", true, Nodes...>::render();
		}

		auto predicate_parameters() const {
			return collect<clause::where>();
		}

		/**
		 * @brief Add a scalar subquery to the SELECT projection.
		 */
		template <fixed_string Alias, typename Query>
		requires requires { typename Query::query_builder_tag; } auto select_sub(const Query& subquery) && {
			static_assert(!Query::has_dynamic_parameters, "Dynamic IN lists are not supported in subqueries");
			static_assert(!Query::has_wildcard_projection && Query::projection_count == 1, "Scalar subquery must select exactly one column");

			constexpr auto sql = fixed_string{"("} + Query::select_sql() + fixed_string{") AS "} + query_detail::simple_identifier<Alias>();

			return std::move(*this).append(query_detail::make_nested_node<clause::projection, sql>(subquery.select_parameters()));
		}

		/**
		 * @brief Join a table using a column comparison.
		 */
		template <fixed_string JoinedTable, fixed_string Lhs, fixed_string Rhs, join_type Join = inner, comparison Op = eq>
		auto join() && {
			constexpr auto sql = query_detail::join_sql<Join>() + query_detail::identifier<JoinedTable>() + fixed_string{" ON "} +
				query_detail::identifier<Lhs>() + fixed_string{" "} + query_detail::comparison_sql<Op>() + fixed_string{" "} +
				query_detail::identifier<Rhs>();

			return std::move(*this).append(query_detail::make_node<clause::join, sql>());
		}

		/**
		 * @brief Join a derived table represented by a subquery.
		 */
		template <fixed_string Alias, fixed_string Lhs, fixed_string Rhs, join_type Join = inner, typename Query>
		requires requires { typename Query::query_builder_tag; } auto join_sub(const Query& subquery) && {
			static_assert(!Query::has_dynamic_parameters, "Dynamic IN lists are not supported in subqueries");
			constexpr auto sql = query_detail::join_sql<Join>() + fixed_string{"("} + Query::select_sql() + fixed_string{") AS "} +
				query_detail::simple_identifier<Alias>() + fixed_string{" ON "} + query_detail::identifier<Lhs>() + fixed_string{" = "} +
				query_detail::identifier<Rhs>();

			return std::move(*this).append(query_detail::make_nested_node<clause::join, sql>(subquery.select_parameters()));
		}

		/**
		 * @brief Add a CROSS JOIN.
		 */
		template <fixed_string JoinedTable>
		auto cross_join() && {
			constexpr auto sql = fixed_string{"CROSS JOIN "} + query_detail::identifier<JoinedTable>();

			return std::move(*this).append(query_detail::make_node<clause::join, sql>());
		}

		/**
		 * @brief Add one or more GROUP BY columns.
		 */
		template <fixed_string First, fixed_string... Rest>
		auto group_by() && {
			constexpr auto sql = query_detail::identifier_list<First, Rest...>();

			return std::move(*this).append(query_detail::make_node<clause::group, sql>());
		}

		/**
		 * @brief Add a HAVING comparison.
		 *
		 * Column may refer to an aggregate projection alias.
		 */
		template <fixed_string Column, comparison Op = eq, typename T>
		auto having(T&& value) && {
			return std::move(*this).template predicate<clause::having, Column, Op, logical::conjunction>(std::forward<T>(value));
		}

		template <fixed_string Column, comparison Op = eq, typename T>
		auto or_having(T&& value) && {
			return std::move(*this).template predicate<clause::having, Column, Op, logical::disjunction>(std::forward<T>(value));
		}

		/**
		 * @brief Add an ORDER BY column.
		 */
		template <fixed_string Column, direction Dir = asc>
		auto order_by() && {
			constexpr auto sql = query_detail::identifier<Column>() + query_detail::direction_sql<Dir>();

			return std::move(*this).append(query_detail::make_node<clause::order, sql>());
		}

		/**
		 * @brief Set a compile-time LIMIT.
		 */
		template <std::size_t Limit>
			auto limit() && requires (count<clause::limit> == 0) {
			return std::move(*this).append(query_detail::make_node<clause::limit, query_detail::decimal<Limit>()>());
		}

		/**
		 * @brief Set a runtime LIMIT using a bound parameter.
		 */
		auto limit(uint64_t value) && requires (count<clause::limit> == 0) {
			return std::move(*this).append(query_detail::make_node<clause::limit, "?">(value));
		}

		/**
		 * @brief Set a compile-time OFFSET.
		 */
		template <std::size_t Offset>
			auto offset() && requires (count<clause::offset> == 0) {
			return std::move(*this).append(query_detail::make_node<clause::offset, query_detail::decimal<Offset>()>());
		}

		/**
		 * @brief Set a runtime OFFSET using a bound parameter.
		 */
		auto offset(uint64_t value) && requires (count<clause::offset> == 0) {
			return std::move(*this).append(query_detail::make_node<clause::offset, "?">(value));
		}

		/**
		 * @brief Assign a bound value to a column.
		 *
		 * Before on_duplicate_key(), this is an ordinary INSERT
		 * or UPDATE assignment.
		 *
		 * After on_duplicate_key(), it belongs to the duplicate
		 * key UPDATE clause.
		 */
		template <fixed_string Column, typename T>
		auto set(T&& value) && {
			static_assert(!query_detail::contains_column<assignment_kind, Column, Nodes...>, "Column has already been assigned");

			constexpr auto sql = query_detail::simple_identifier<Column>() + fixed_string{" = ?"};

			return std::move(*this).append(query_detail::make_node<assignment_kind, sql, Column>(std::forward<T>(value)));
		}

		/**
		 * @brief Assign SQL NULL without consuming a parameter.
		 */
		template <fixed_string Column>
		auto set_null() && {
			static_assert(!query_detail::contains_column<assignment_kind, Column, Nodes...>, "Column has already been assigned");

			constexpr auto sql = query_detail::simple_identifier<Column>() + fixed_string{" = NULL"};

			return std::move(*this).append(query_detail::node<assignment_kind, sql, 0, Column, logical::conjunction, "NULL">{});
		}

		/**
		 * @brief Assign the current database timestamp.
		 */
		template <fixed_string Column>
		auto set_now() && {
			static_assert(!query_detail::contains_column<assignment_kind, Column, Nodes...>, "Column has already been assigned");

			constexpr auto sql = query_detail::simple_identifier<Column>() + fixed_string{" = NOW()"};

			return std::move(*this).append(query_detail::node<assignment_kind, sql, 0, Column, logical::conjunction, "NOW()">{});
		}

		/**
		 * @brief Perform an atomic arithmetic assignment.
		 *
		 * The existing column value is read and modified by MySQL
		 * within the same statement.
		 *
		 * Ordinary arithmetic assignments are valid for UPDATE,
		 * not for the initial INSERT portion of an UPSERT.
		 */
		template <fixed_string Column, arithmetic Op, typename T>
		auto modify(T&& value) && {
			static_assert(!query_detail::contains_column<assignment_kind, Column, Nodes...>, "Column has already been assigned");

			constexpr auto name = query_detail::simple_identifier<Column>();

			constexpr auto sql = name + fixed_string{" = "} + name + fixed_string{" "} + query_detail::arithmetic_sql<Op>() + fixed_string{" ?"};

			/*
			 * An empty InsertValue marks an UPDATE-only assignment.
			 * INSERT rendering explicitly rejects these nodes.
			 */
			return std::move(*this).append(query_detail::node<assignment_kind, sql, 1, Column, logical::conjunction, "">{
				{query_detail::parameter(std::forward<T>(value))}});
		}

		template <fixed_string Column, typename T>
		auto increment(T&& value) && {
			return std::move(*this).template modify<Column, arithmetic::add>(std::forward<T>(value));
		}

		template <fixed_string Column, typename T>
		auto decrement(T&& value) && {
			return std::move(*this).template modify<Column, arithmetic::subtract>(std::forward<T>(value));
		}

		/**
		 * @brief Begin the ON DUPLICATE KEY UPDATE clause.
		 *
		 * Subsequent assignments are directed into a separate
		 * clause of the compile-time syntax tree.
		 */
		auto on_duplicate_key() && requires (!Duplicate) {
			static_assert(count<clause::assignment> != 0, "Duplicate key handling requires INSERT values");

			return query_builder<Table, Distinct, AllowAll, true, Nodes...>{std::move(nodes)};
		}

		/**
		 * @brief Assign a column from its attempted INSERT value.
		 *
		 * Does not consume an additional bound parameter.
		 */
		template <fixed_string Column>
			auto set_from_insert() && requires (Duplicate) {
			static_assert(query_detail::contains_column<clause::assignment, Column, Nodes...>, "Column is absent from INSERT assignments");

			static_assert(!query_detail::contains_column<clause::duplicate_assignment, Column, Nodes...>,
				"Duplicate key column has already been assigned");

			constexpr auto sql = query_detail::inserted_assignment<Column>();

			return std::move(*this).append(query_detail::make_node<clause::duplicate_assignment, sql, Column>());
		}

		/**
		 * @brief Increment an existing column by its INSERT value.
		 *
		 * Example: atomically add an item to an inventory stack.
		 */
		template <fixed_string Column>
			auto increment_from_insert() && requires (Duplicate) {
			static_assert(query_detail::contains_column<clause::assignment, Column, Nodes...>, "Column is absent from INSERT assignments");

			static_assert(!query_detail::contains_column<clause::duplicate_assignment, Column, Nodes...>,
				"Duplicate key column has already been assigned");

			constexpr auto name = query_detail::simple_identifier<Column>();

			constexpr auto sql = name + fixed_string{" = "} + name + fixed_string{" + VALUES("} + name + fixed_string{")"};

			return std::move(*this).append(query_detail::make_node<clause::duplicate_assignment, sql, Column>());
		}

		/**
		 * @brief Explicitly permit an unconditional UPDATE or DELETE.
		 */
		auto allow_all() && requires (!AllowAll) {
			return query_builder<Table, Distinct, true, Duplicate, Nodes...>{std::move(nodes)};
		}

		/**
		 * @brief Combine this SELECT with another SELECT, removing duplicates.
		 */
		template <typename Query>
		requires requires { typename Query::query_builder_tag; } auto union_with(Query query) && {
			return union_builder<query_builder, Query, false>{std::move(*this), std::move(query)};
		}

		/**
		 * @brief Combine this SELECT with another SELECT, retaining duplicates.
		 */
		template <typename Query>
		requires requires { typename Query::query_builder_tag; } auto union_all(Query query) && {
			return union_builder<query_builder, Query, true>{std::move(*this), std::move(query)};
		}

		/**
		 * @brief Compile the SELECT statement.
		 *
		 * Clause order is canonical, regardless of fluent call order.
		 */
		static consteval auto select_sql() {
			validate_select();

			constexpr auto prefix = [] {
				if constexpr (Distinct) {
					return fixed_string{"SELECT DISTINCT "};
				} else {
					return fixed_string{"SELECT "};
				}
			}();

			constexpr auto projection = [] {
				if constexpr (count<clause::projection> == 0) {
					return fixed_string{"*"};
				} else {
					return query_detail::renderer<clause::projection, ", ", true, Nodes...>::render();
				}
			}();

			return prefix + projection + fixed_string{" FROM "} + query_detail::identifier<Table>() + render_clause<clause::join, " ", " ">() +
				render_clause<clause::where, " WHERE ">() + render_clause<clause::group, " GROUP BY ">() +
				render_clause<clause::having, " HAVING ">() + render_clause<clause::order, " ORDER BY ">() +
				render_clause<clause::limit, " LIMIT ">() + render_clause<clause::offset, " OFFSET ">();
		}

		/**
		 * @brief Collect SELECT parameters in SQL emission order.
		 *
		 * Also used when this builder is embedded as a subquery.
		 */
		auto select_parameters() const {
			return collect<clause::projection, clause::join, clause::where, clause::group, clause::having, clause::order, clause::limit,
				clause::offset>();
		}

		/**
		 * @brief Compile an UPDATE statement.
		 */
		static consteval auto update_sql() {
			validate_mutation();

			static_assert(count<clause::assignment> != 0, "UPDATE requires at least one assignment");

			return fixed_string{"UPDATE "} + query_detail::identifier<Table>() + render_clause<clause::assignment, " SET ">() +
				render_clause<clause::where, " WHERE ">() + render_clause<clause::order, " ORDER BY ">() +
				render_clause<clause::limit, " LIMIT ">();
		}

		/**
		 * @brief Compile a DELETE statement.
		 */
		static consteval auto delete_sql() {
			validate_mutation();

			static_assert(count<clause::assignment> == 0, "DELETE cannot contain assignments");

			return fixed_string{"DELETE FROM "} + query_detail::identifier<Table>() + render_clause<clause::where, " WHERE ">() +
				render_clause<clause::order, " ORDER BY ">() + render_clause<clause::limit, " LIMIT ">();
		}

		/**
		 * @brief Reject UPDATE-only assignments in an INSERT.
		 */
		static consteval void validate_insert_values() {
			static_assert(((Nodes::kind != clause::assignment || Nodes::insert_value.size() != 0) && ...),
				"INSERT cannot contain UPDATE-only assignments");
		}

		/**
		 * @brief Compile an INSERT statement without executing it.
		 */
		static consteval auto plain_insert_sql() {
			validate_insert_values();

			static_assert(!Duplicate && count<clause::duplicate_assignment> == 0, "Use upsert() for duplicate key assignments");

			return insert_sql();
		}

		/**
		 * @brief Compile an UPSERT with explicit duplicate assignments.
		 */
		static consteval auto upsert_sql() {
			validate_insert_values();

			static_assert(Duplicate && count<clause::duplicate_assignment> != 0, "UPSERT requires duplicate key assignments");

			return insert_sql() + render_clause<clause::duplicate_assignment, " ON DUPLICATE KEY UPDATE ">();
		}

		/**
		 * @brief Compile an UPSERT that reuses selected INSERT values.
		 */
		template <fixed_string First, fixed_string... Rest>
		static consteval auto upsert_sql() {
			validate_insert_values();

			static_assert(!Duplicate && count<clause::duplicate_assignment> == 0, "Cannot mix implicit and explicit duplicate assignments");

			static_assert(query_detail::contains_column<clause::assignment, First, Nodes...> &&
					(query_detail::contains_column<clause::assignment, Rest, Nodes...> && ...),
				"UPSERT column is absent from INSERT assignments");

			return insert_sql() + fixed_string{" ON DUPLICATE KEY UPDATE "} + query_detail::inserted_assignments<First, Rest...>();
		}

		/**
		 * @brief Inspect the generated SELECT SQL.
		 *
		 * For other statement types, use the corresponding static
		 * update_sql(), delete_sql(), or upsert_sql() method.
		 */
		[[nodiscard]] std::string to_sql() const {
			constexpr auto sql = select_sql();
			if constexpr (has_dynamic_parameters) {
				auto parameters = collect_dynamic<clause::projection, clause::join, clause::where, clause::group, clause::having, clause::order,
					clause::limit, clause::offset>();
				return query_detail::expand_sql(sql.view(), parameters.list_sizes);
			} else {
				return std::string{sql.c_str()};
			}
		}

		/**
		 * @brief Execute a SELECT and return the existing resultset.
		 */
		[[nodiscard]] dpp::async<resultset> get() const {
			if constexpr (has_dynamic_parameters) {
				return execute_dynamic<select_sql(), clause::projection, clause::join, clause::where, clause::group, clause::having,
					clause::order, clause::limit, clause::offset>();
			} else {
				return execute<select_sql()>(select_parameters());
			}
		}

		/**
		 * @brief Execute a SELECT with LIMIT 1.
		 *
		 * Returns a resultset, not a row or a model object.
		 */
		[[nodiscard]] dpp::async<resultset> first() && requires (count<clause::limit> == 0) {
			return std::move(*this).template limit<1>().get();
		}

		/**
		 * @brief Execute SELECT COUNT(*) AS count.
		 *
		 * Existing WHERE and JOIN clauses are preserved.
		 */
		[[nodiscard]] dpp::async<resultset> count_rows() && requires (count<clause::projection> == 0) {
			return std::move(*this).select_count().get();
		}

		/**
		 * @brief Execute SELECT COUNT(*) AS count and return true if there are any rows.
		 *
		 * Existing WHERE and JOIN clauses are preserved.
		 */
		[[nodiscard]] dpp::task<bool> exists() && requires (count<clause::projection> == 0) {
			auto rs = co_await std::move(*this).count_rows();
			co_return !rs.empty() && std::stoull(rs[0].at("count")) > 0;
		}

		/**
		 * @brief Execute an UPDATE.
		 */
		[[nodiscard]] dpp::async<resultset> update() const {
			if constexpr (has_dynamic_parameters) {
				return execute_dynamic<update_sql(), clause::assignment, clause::where, clause::order, clause::limit>();
			} else {
				return execute<update_sql()>(collect<clause::assignment, clause::where, clause::order, clause::limit>());
			}
		}

		/**
		 * @brief Execute a DELETE.
		 */
		[[nodiscard]] dpp::async<resultset> remove() const {
			if constexpr (has_dynamic_parameters) {
				return execute_dynamic<delete_sql(), clause::where, clause::order, clause::limit>();
			} else {
				return execute<delete_sql()>(collect<clause::where, clause::order, clause::limit>());
			}
		}

		/**
		 * @brief Execute an INSERT.
		 */
		[[nodiscard]] dpp::async<resultset> insert() const {
			return execute<plain_insert_sql()>(collect<clause::assignment>());
		}

		/**
		 * @brief Execute an UPSERT with explicit duplicate assignments.
		 */
		[[nodiscard]] dpp::async<resultset> upsert() const {
			return execute<upsert_sql()>(collect<clause::assignment, clause::duplicate_assignment>());
		}

		/**
		 * @brief Execute an UPSERT reusing selected INSERT values.
		 */
		template <fixed_string First, fixed_string... Rest>
		[[nodiscard]] dpp::async<resultset> upsert() const {
			return execute<upsert_sql<First, Rest...>()>(collect<clause::assignment>());
		}
	};

	/**
	 * @brief Begin constructing a query against a named table.
	 *
	 * Table is a compile-time identifier, not a runtime SQL string.
	 *
	 * Example:
	 *
	 * auto rs = co_await db::table<"players">()
	 *     .where<"id">(player_id)
	 *     .get();
	 */
	template <fixed_string Table>
	[[nodiscard]] auto table() {
		static_assert(query_detail::valid_identifier<Table>(), "Invalid SQL table identifier");

		return query_builder<Table>{};
	}

	/**
	 * @brief Execute a named stored procedure asynchronously.
	 *
	 * The procedure name is validated at compile time.
	 * Arguments are normalised into the existing db::paramlist
	 * using the same conversion rules as the query builder.
	 *
	 * Execution is delegated directly to db::call_procedure().
	 * No SQL generation or additional database abstraction
	 * is required.
	 *
	 * @tparam Procedure Compile-time stored procedure name
	 * @tparam Args Types of the procedure arguments
	 * @param args Arguments in stored procedure parameter order
	 * @return Existing asynchronous database resultset
	 */
	template <fixed_string Procedure, typename... Args>
	[[nodiscard]] dpp::task<resultset> call(Args&&... args) {
		static_assert(query_detail::valid_identifier<Procedure>(), "Invalid stored procedure identifier");

		return db::call_procedure(std::string{Procedure.c_str()}, paramlist{query_detail::parameter(std::forward<Args>(args))...});
	}

}
