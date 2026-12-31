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
#include <ssod/database.h>

namespace db::mysql_wire {

/**
 * @brief Delay in seconds before attempting reconnection
 */
constexpr time_t reconnect_delay = 1;

/**
 * @brief Connection pool maintenance interval in seconds
 */
constexpr time_t maintenance_interval = 1;

/**
 * @brief Query duration in seconds above which a warning is logged
 */
constexpr double slow_query_threshold = 0.75;

/**
 * @brief Socket receive buffer size in bytes
 */
constexpr size_t read_buffer_size = 32 * 1024;

/**
 * @brief Maximum accepted result column count
 */
constexpr size_t max_result_columns = 65535;

/**
 * @brief Maximum TCP port number
 */
constexpr int max_tcp_port = 65535;

/**
 * @brief Default MySQL TCP port
 */
constexpr int default_mysql_port = 3306;

/**
 * @brief Initialise the asynchronous MySQL connection pool
 *
 * Registers its wake descriptor and periodic maintenance with the D++
 * socket engine. Connections authenticate when the reactor starts.
 *
 * @param bot Cluster owning the socket engine and callback work queue
 * @param count Number of independent MySQL sessions
 * @param user Database username
 * @param password Database password
 * @param database Database schema
 * @param host MySQL hostname or IP address for TCP connections
 * @param port MySQL TCP port (zero selects 3306)
 * @param socket Unix socket path, or empty to use TCP
 * @param mysql_init Initialisation query for MySQL sessions
 * @param mariadb_init Initialisation query for MariaDB sessions
 * @return True on successful pool initialisation
 */
bool start(dpp::cluster& bot, size_t count, const std::string& user, const std::string& password, const std::string& database, const std::string& host, int port, const std::string& socket, const std::string& mysql_init, const std::string& mariadb_init);

/**
 * @brief Queue a query for execution by the socket engine
 * @param sql SQL text with parameter placeholders
 * @param parameters Values to bind to the statement
 * @param callback Callback to invoke on the D++ thread pool after the
 * complete result has been received
 */
void submit(const std::string& sql, const paramlist& parameters, const std::function<void(const resultset)>& callback);

/**
 * @brief Request reactor-side pool shutdown
 */
void stop();

/**
 * @brief Obtain the total number of cached prepared statements
 * @return Total prepared statement count across the pool
 */
size_t cache_size();

/**
 * @brief Obtain the total number of queries started since initialisation
 * @return Query count across the pool
 */
size_t query_count();

}
