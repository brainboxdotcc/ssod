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
#include <vector>
#include <map>
#include <string>
#include <variant>
#include <ssod/ssod.h>
#include <dpp/dpp.h>

/**
 * @brief Database abstraction layer
 * Non-blocking MySQL client, using the D++ socket engine and server-side prepared statements.
 */
namespace db {

	/**
	 * @brief Definition of a row in a result set
	 */
	struct row {
		std::map<std::string, std::string> fields;

		[[nodiscard]] inline std::string at(const std::string& index) const {
			auto it = fields.find(index);
			if (it != fields.end()) {
				return it->second;
			}
			return std::string();
		}

		template<typename T = long>
		[[nodiscard]] inline T number(const std::string& index) const {
			static_assert(std::is_same_v<T, long> || std::is_same_v<T, unsigned long> || std::is_same_v<T, bool>);
			if constexpr (std::is_unsigned_v<T>) {
				return std::strtoul(at(index).c_str(), nullptr, 10);
			} else {
				return std::strtol(at(index).c_str(), nullptr, 10);
			}
		}

		[[nodiscard]] inline bool boolean(const std::string& index) const {
			return number<bool>(index);
		}

		inline void emplace(const std::string& k, const std::string& v) {
			fields.emplace(k, v);
		}

		[[nodiscard]] inline auto begin() const {
			return fields.begin();
		}

		[[nodiscard]] inline auto end() const {
			return fields.end();
		}

		[[nodiscard]] inline bool empty() const {
			return fields.empty();
		}

		[[nodiscard]] inline size_t size() const {
			return fields.size();
		}

	};

	/**
	 * @brief Definition of a result set. Supports iteration and accessing its
	 * rows via operator[] and at(). You can also insert new rows with emplace_back
	 * and push_back().
	 */
	struct resultset {
		/**
		 * Row values
		 */
		std::vector<row> rows;
		/**
		 * Error message of last query or an empty string on success
		 */
		std::string error;
		/**
		 * Number of affected rows, if an UPDATE, DELETE, INSERT
		 */
		size_t affected_rows{};

		/**
		 * Last insert ID for INSERT
		 */
		size_t insert_id{0};

		/**
		 * Get a row by index
		 * @param index row to retrieve
		 * @return row, or an empty row if the index is invalid
		 */
		[[nodiscard]] inline const row& operator[](size_t index) const {
			static const row empty_row{};
			return index < rows.size() ? rows[index] : empty_row;
		}

		/**
		 * Get a row by index with range checking
		 * @param index row to retrieve
		 * @return row, or an empty row if the index is invalid
		 */
		[[nodiscard]] inline row at(size_t index) const {
			return (*this)[index];
		}

		/**
		 * Emplace a new row
		 * @param r row
		 */
		inline void emplace_back(const row& r) {
			rows.emplace_back(r);
		}

		/**
		 * Push back a new row
		 * @param r row
		 */
		inline void push_back(const row& r) {
			rows.push_back(r);
		}

		/**
		 * Get the start iterator of the container,
		 * for iteration
		 * @return beginning of container
		 */
		[[nodiscard]] inline auto begin() const {
			return rows.begin();
		}

		/**
		 * Get the end iterator of the container,
		 * for iteration
		 * @return end of container
		 */
		[[nodiscard]] inline auto end() const {
			return rows.end();
		}

		[[nodiscard]] inline bool empty() const {
			return rows.empty();
		}

		[[nodiscard]] inline size_t size() const {
			return rows.size();
		}
	};



	/**
	 * @brief Possible parameter types for SQL parameters
	 */
	using parameter_type = std::variant<float, std::string, uint64_t, int64_t, bool, int32_t, uint32_t, double>;

	/**
	 * @brief A list of database query parameters.
	 * These will be translated into prepared statement arguments.
	 */
	using paramlist = std::vector<parameter_type>;

	/**
	 * @brief Initialise database connection
	 * 
	 * @param bot creating D++ cluster
	 */
	void init (dpp::cluster& bot);

	/**
	 * @brief Disconnect from database and free query cache
	 * 
	 * @note Disconnection is scheduled on the D++ socket engine.
	 * @return true once disconnection has been requested
	 */
	bool close();

	/**
	 * @brief Submit a prepared query to the D++ socket engine.
	 * @param format SQL statement with ? placeholders
	 * @param parameters Bound query parameters
	 * @param callback Invoked on the D++ thread pool with the completed result
	 */
	void query_callback(const std::string& format, const paramlist& parameters, const std::function<void(const resultset)>& callback);

	/**
	 * @brief Execute a server-side prepared statement asynchronously with bound parameters.
	 * Completes its dpp::async on the D++ thread pool once the socket engine
	 * has received the full query result.
	 *
	 * @param format Format string, where each parameter should be indicated by a ? symbol
	 * @param parameters Parameters to prepare into the query in place of the ?'s
	 * @return dpp::async which you can co_await to get the result set.
	 *
	 * The parameters given are a vector of supported parameter types. You can instantiate this using "{}".
	 * The queries are cached as prepared statements and therefore do not need quote symbols
	 * to be placed around parameters in the query. These will be automatically added if required.
	 *
	 * For example:
	 *
	 * ```cpp
	 * 	auto rs = co_await db::co_query("SELECT * FROM bigtable WHERE bar = ?", { "baz" });
	 * ```
	 */
	dpp::async<resultset> co_query(const std::string &format, const paramlist &parameters = {});

	/**
	 * @brief Returns the size of the query cache
	 * 
	 * Prepared statement handles are stored in a std::map along with their metadata, so that
	 * they don't have to be re-prepared if they are executed repeatedly. This is a diagnostic
	 * and informational function which returns the size of that map.
	 * 
	 * @return size_t Cache size
	 */
	size_t cache_size();

	/**
	 * @brief Returns total number of queries executed since connection was established
	 * 
	 * @return size_t Query counter
	 */
	size_t query_count();

	/**
	 * @brief Generate a comma-separated list of SQL parameter placeholders.
	 * @param parameters Parameter list to generate placeholders for
	 * @return SQL placeholder list matching the number of parameters
	 */
	std::string placeholders(const paramlist& parameters);

	/**
	 * @brief Asynchronously execute a stored procedure.
	 * @param procedure Stored procedure name
	 * @param parameters Parameters to pass to the stored procedure
	 * @return Result of the stored procedure execution
	 * @throws std::invalid_argument If the procedure name is invalid
	 */
	dpp::task<resultset> call_procedure(std::string procedure, paramlist parameters);

};
