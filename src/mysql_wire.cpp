/************************************************************************************
 * 
 * The Seven Spells Of Destruction
 *
 * Copyright 1993,2001,2023,2026 Craig Edwards <brain@ssod.org>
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

#include <ssod/mysql_wire.h>
#include <ssod/mysql_wire_codec.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <optional>
#include <type_traits>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace db::mysql_wire {

/**
 * @brief Timeout in seconds for connection establishment or transport inactivity
 */
constexpr time_t io_timeout = 30;

/**
 * @brief Maximum bytes processed for one connection per readiness turn
 */
constexpr size_t io_budget = 256 * 1024;

/**
 * @brief Return the current time from the monotonic clock
 * @return Monotonic time in seconds
 */
static time_t now() {
	timespec t{};
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec;
}

/**
 * @brief A submitted database query awaiting execution or completion
 */
struct request {
	/**
	 * @brief SQL statement with parameter placeholders
	 */
	std::string sql;
	/**
	 * @brief Values to bind to the statement placeholders
	 */
	paramlist parameters;
	/**
	 * @brief Application callback receiving the complete result on the D++ thread pool
	 */
	std::function<void(const resultset)> callback;
};

/**
 * @brief A cached server-side prepared statement, valid only for its owning session
 */
struct statement {
	/**
	 * @brief Statement identifier allocated by MySQL
	 */
	uint32_t id{};
	/**
	 * @brief Number of expected statement parameters
	 */
	uint16_t parameters{};
	/**
	 * @brief Number of result columns advertised during preparation
	 */
	uint16_t columns{};
};

/**
 * @brief Current protocol stage of a pooled MySQL connection
 */
enum class phase {
	disconnected, ///< No live transport; awaiting reconnection.
	connecting, ///< Non-blocking Unix socket connection in progress.
	greeting, ///< Awaiting the initial server handshake.
	authentication, ///< Authentication exchange in progress.
	authentication_key, ///< Awaiting the RSA public key for full TCP authentication.
	initialise, ///< Awaiting session initialisation command result.
	idle, ///< Session is ready for a query.
	ping, ///< Awaiting the response to the pre-query COM_PING.
	prepare, ///< Awaiting COM_STMT_PREPARE response.
	prepare_parameters, ///< Consuming parameter definitions.
	prepare_parameter_eof, ///< Awaiting EOF following parameter definitions.
	prepare_columns, ///< Consuming prepared statement column definitions.
	prepare_column_eof, ///< Awaiting EOF following prepared statement columns.
	result, ///< Awaiting a query result header or status packet.
	columns, ///< Consuming result-set column definitions.
	column_eof, ///< Awaiting EOF following result column definitions.
	rows, ///< Consuming result rows and their terminating EOF.
};

/**
 * @brief State of a single MySQL session, owned by the D++ socket engine thread
 */
struct connection {
	/**
	 * @brief Non-blocking Unix socket, or -1 when disconnected
	 */
	int fd{-1};
	/**
	 * @brief Current stage of the protocol exchange
	 */
	phase state{phase::disconnected};
	/**
	 * @brief Packet sequence and incoming message reassembly state
	 */
	framing wire;
	/**
	 * @brief Framed outbound bytes awaiting transmission
	 */
	std::string output;
	/**
	 * @brief Authentication plugin currently selected by the server
	 */
	std::string plugin;
	/**
	 * @brief Current authentication challenge, including any auth switch
	 */
	std::string salt;
	/**
	 * @brief True if this session is connected to a MariaDB server
	 */
	bool mariadb{};
	/**
	 * @brief Offset of the first unsent byte in the outbound buffer
	 */
	size_t sent{};
	/**
	 * @brief True if the socket requires another write-ready notification
	 */
	bool arm_write{};
	/**
	 * @brief True if reading yielded before reaching EAGAIN and requires continuation
	 */
	bool read_again{};
	/**
	 * @brief Monotonic deadline for connection or transport inactivity
	 */
	time_t deadline{};
	/**
	 * @brief Earliest monotonic time at which reconnection may be attempted
	 */
	time_t reconnect_at{};
	/**
	 * @brief Prepared statements cached by SQL text for this session
	 */
	std::map<std::string, statement> statements;
	/**
	 * @brief Statement metadata being received during preparation
	 */
	statement preparing;
	/**
	 * @brief Number of metadata packets still expected in the current stage
	 */
	size_t remaining{};
	/**
	 * @brief Column metadata for the current result set, in wire order
	 */
	std::vector<column> fields;
	/**
	 * @brief Query currently occupying the connection, if any
	 */
	std::optional<request> active;
	/**
	 * @brief Result being accumulated before callback dispatch
	 */
	resultset result;
	/**
	 * @brief True for prepared statement results, false for text protocol results
	 */
	bool binary{};
	/**
	 * @brief True whilst the first result is being collected; subsequent results are drained
	 */
	bool first_result{};
	/**
	 * @brief True if the first result included result-set column metadata
	 */
	bool had_rows{};
	/**
	 * @brief Time at which the current query began, for slow-query logging
	 */
	double started{};
};

/**
 * @brief Resolved socket address, either Unix domain, IPv4 or IPv6
 */
struct socket_address {
	/**
	 * @brief Socket address
	 */
	sockaddr_storage address{};
	/**
	 * @brief Address length for connect()
	 */
	socklen_t length{};
};

/**
 * @brief Asynchronous connection pool driven by the D++ socket engine
 * Only the submission queue, stop flag and diagnostic counters are shared
 * between threads. Connection state and the protocol exchanges belong to
 * the socket engine thread. Completed results are dispatched with queue_work().
 */
class pool {
	/**
	 * @brief D++ cluster owning the socket engine and callback work queue
	 */
	dpp::cluster& bot;
	/**
	 * @brief MySQL username
	 */
	std::string user;
	/**
	 * @brief MySQL password
	 */
	std::string password;
	/**
	 * @brief Schema selected during authentication
	 */
	std::string database;
	/**
	 * @brief Path to the MySQL Unix socket
	 */
	std::string socket_path;
	/**
	 * @brief Socket addresses resolved before starting the reactor
	 */
	std::vector<socket_address> addresses;
	/**
	 * @brief Next address to try on connection or reconnection
	 */
	size_t next_address{};
	/**
	 * @brief Session initialisation query for MySQL
	 */
	std::string mysql_init;
	/**
	 * @brief Session initialisation query for MariaDB
	 */
	std::string mariadb_init;
	/**
	 * @brief Fixed-size pool of independent MySQL sessions
	 */
	std::vector<connection> connections;
	/**
	 * @brief Eventfd used to wake the D++ socket engine from another thread
	 */
	int wake_fd{-1};
	/**
	 * @brief Protects submitted requests and the shutdown request
	 */
	std::mutex inbox_mutex;
	/**
	 * @brief Cross-thread submission queue, protected by inbox_mutex
	 */
	std::deque<request> inbox;
	/**
	 * @brief Requests awaiting a free session, owned by the socket engine thread
	 */
	std::deque<request> pending;
	/**
	 * @brief Descriptors held open until the current socket-engine event batch has finished
	 */
	std::vector<int> retired;
	/**
	 * @brief True once shutdown has been requested
	 */
	std::atomic<bool> stopping{false};
	/**
	 * @brief Number of cached prepared statements across all sessions
	 */
	std::atomic<size_t> statements{0};
	/**
	 * @brief Number of queries started since pool initialisation
	 */
	std::atomic<size_t> queries{0};
	/**
	 * @brief Round-robin starting index for assigning pending queries
	 */
	size_t next{};
	/**
	 * @brief True once reactor-side pool shutdown has been performed
	 */
	bool stopped{};

	/**
	 * @brief Signal the eventfd to arrange a socket-engine dispatch
	 */
	void wake() const;

	/**
	 * @brief Dispatch a completed query to the D++ thread pool
	 * @param q Completed request, containing its callback
	 * @param result Complete result set or error
	 */
	void complete(request q, resultset result) const;

	/**
	 * @brief Release a session after consuming the entire response and dispatch its callback
	 * @param c Session completing its active query
	 * @param error Error message, or empty on success
	 */
	void finish(connection& c, std::string error = {}) const;

	/**
	 * @brief Retire a failed session and arrange reconnection
	 * @param c Session losing its transport
	 * @param error Reason for disconnection
	 * @note Only a query still awaiting its pre-query ping may be requeued. A
	 * failed query whose execution might have started is never replayed.
	 */
	void disconnect(connection& c, std::string_view error) noexcept;

	/**
	 * @brief Report a reactor exception without allowing a logging exception to escape
	 * @param error Exception message
	 */
	void reactor_error(std::string_view error) const noexcept;

	/**
	 * @brief Transmit pending framed bytes without blocking
	 * @param c Session with queued outbound bytes
	 * @note On EAGAIN or reaching the I/O budget, request another write event.
	 */
	void flush(connection& c) const;

	/**
	 * @brief Frame an outgoing message and begin transmitting it
	 * @param c Destination session
	 * @param message Unframed MySQL payload
	 * @param command True to reset the packet sequence for a new command
	 */
	void send(connection& c, std::string_view message, bool command = true) const;

	/**
	 * @brief Validate and bind parameters, then issue COM_STMT_EXECUTE
	 * @param c Session with an active query
	 * @param st Cached statement belonging to that session
	 */
	void execute_statement(connection& c, const statement& st) const;

	/**
	 * @brief Cache a statement after its preparation metadata has been drained
	 * @param c Session which has finished preparing the statement
	 */
	void prepared(connection& c);

	/**
	 * @brief Start the assigned query after its connection health check
	 * @param c Session with the assigned query
	 */
	void begin_query(connection& c);

	/**
	 * @brief Advance to the next result or release the session
	 * @param c Session receiving the result
	 * @param status Server status flags from the result terminator
	 */
	void next_result(connection& c, uint16_t status) const;

	/**
	 * @brief Process a complete MySQL message according to the current protocol stage
	 * @param c Session receiving the message
	 * @param data Unframed logical message payload
	 */
	void packet(connection& c, std::string_view data);

	/**
	 * @brief Handle socket read readiness and reassemble incoming messages
	 * @param c Session whose socket is readable
	 * @param drain True to drain all final bytes following a socket error or hangup
	 */
	void readable(connection& c, bool drain = false);

	/**
	 * @brief Finish a non-blocking connect or continue an outstanding write
	 * @param c Session whose socket is writable
	 */
	void writable(connection& c);

	/**
	 * @brief Create and register a non-blocking Unix socket for a session
	 * @param c Disconnected session to establish
	 */
	void connect(connection& c);

	/**
	 * @brief Move cross-thread submissions into the reactor-owned pending queue
	 */
	void drain_inbox();

	/**
	 * @brief Continue deferred reads and assign queued queries to idle sessions
	 */
	void dispatch();

	/**
	 * @brief Perform periodic connection recovery, transport timeout checks and descriptor retirement
	 */
	void tick();

	/**
	 * @brief Close reactor-owned sessions and fail outstanding requests
	 */
	void shutdown();

public:
	/**
	 * @brief Construct the connection pool without opening sockets
	 * @param bot D++ cluster owning the socket engine
	 * @param count Maximum number of simultaneous sessions
	 * @param user MySQL username
	 * @param password MySQL password
	 * @param database Schema name
	 * @param path MySQL Unix socket path
	 * @param mysql_init Initialisation query for MySQL sessions
	 * @param mariadb_init Initialisation query for MariaDB sessions
	 */
	pool(dpp::cluster& bot, size_t count, const std::string& user, const std::string& password, const std::string& database, const std::string& path, const std::string& mysql_init, const std::string& mariadb_init);

	/**
	 * @brief Release descriptors remaining after the socket engine has stopped
	 */
	~pool();

	/**
	 * @brief Resolve the server address and register the eventfd and maintenance timer
	 * @param host TCP hostname or IP address
	 * @param port TCP port, or zero for the default
	 * @return True if initialisation succeeded
	 */
	bool start(const std::string& host, int port);

	/**
	 * @brief Submit a query from any thread and wake the socket engine
	 * @param q Query to enqueue
	 */
	void submit(request q);

	/**
	 * @brief Request asynchronous shutdown on the socket engine thread
	 */
	void stop();

	/**
	 * @brief Return the number of cached statement handles
	 * @return Total number of statement handles
	 */
	size_t cache_size() const;

	/**
	 * @brief Return the number of queries started
	 * @return Total query count
	 */
	size_t query_count() const;
};

void pool::wake() const {
	uint64_t one = 1;
	while (::write(wake_fd, &one, sizeof(one)) < 0 && errno == EINTR) {
	}
	// EAGAIN means the eventfd is already signalled.
}

void pool::complete(request q, resultset result) const {
	if (!result.error.empty()) {
		bot.log(dpp::ll_error, result.error + " (query: " + q.sql + ")");
	}
	if (q.callback) {
	       bot.queue_work(0, [&bot = bot, cb = std::move(q.callback), result = std::move(result)]() {
		      try {
			     cb(result);
		      } catch (const std::exception& e) {
			     bot.log(dpp::ll_warning, "Exception in SQL query callback: " + std::string(e.what()));
		      }
	       });
	}
}

void pool::finish(connection& c, std::string error) const {
	if (!c.active) {
	       throw protocol_error("Unexpected MySQL response without an active query");
	}
	auto q = std::move(*c.active);
	c.active.reset();
	if (!error.empty()) {
	       c.result = {};
	       c.result.error = std::move(error);
	}
	if (!c.binary && !c.had_rows && c.result.error.empty()) {
	       c.result.error = "CHECKSUM TABLE returned no result set";
	}
	if (dpp::utility::time_f() - c.started > slow_query_threshold) {
	       try {
		      bot.log(dpp::ll_warning, "Query took > 0.75 seconds: " + q.sql);
	       } catch (...) {
		      reactor_error("Exception logging slow SQL query");
	       }
	}
	c.state = phase::idle;
	complete(std::move(q), std::move(c.result));
	c.result = {};
	c.fields.clear();
	wake();
}

void pool::reactor_error(std::string_view error) const noexcept {
	bot.log(dpp::ll_error, "SQL: " + std::string(error));
}

void pool::disconnect(connection& c, std::string_view error) noexcept {
	if (c.state == phase::disconnected) {
	       return;
	}
	// Retire the transport before attempting to report the failure.
	statements -= c.statements.size();
	if (c.fd >= 0) {
	       try {
		      bot.socketengine->delete_socket(c.fd);
	       } catch (const std::exception& e) {
		      reactor_error(e.what());
	       } catch (...) {
		      reactor_error("Unknown exception deregistering MySQL socket");
	       }
	       ::shutdown(c.fd, SHUT_RDWR);
	       // Keep the descriptor reserved until the current engine event
	       // batch has finished. Otherwise a stale event could hit a new socket.
	       retired.push_back(c.fd);
	       c.fd = -1;
	}
	reactor_error(error);
	try {
	       if (c.active) {
		      // A ping has no side effects. Everything else fails rather than
		      // replaying an INSERT/UPDATE whose outcome might be unknown.
		      if (c.state == phase::ping && !stopping) {
			     pending.emplace_front(std::move(*c.active));
			     c.active.reset();
		      } else {
			     finish(c, std::string(error));
		      }
	       }
	} catch (const std::exception& e) {
	       reactor_error(e.what());
	} catch (...) {
	       reactor_error("Unknown exception completing a failed MySQL query");
	}
	c = {};
	c.reconnect_at = now() + reconnect_delay;
}

void pool::flush(connection& c) const {
	size_t budget = io_budget;
	while (c.sent < c.output.size() && budget) {
	       ssize_t n = ::send(c.fd, c.output.data() + c.sent, std::min(c.output.size() - c.sent, budget), MSG_NOSIGNAL);
	       if (n > 0) {
		      c.sent += static_cast<size_t>(n);
		      budget -= static_cast<size_t>(n);
		      c.deadline = now() + io_timeout;
	       } else if (n < 0 && errno == EINTR) {
		      continue;
	       } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
		      c.arm_write = true;
		      wake();
		      return;
	       } else {
		      throw protocol_error("MySQL socket write failed");
	       }
	}
	if (c.sent < c.output.size()) {
	       c.arm_write = true;
	       wake();
	       return;
	}
	c.output.clear();
	c.sent = 0;
	c.arm_write = false;
}

void pool::send(connection& c, std::string_view message, bool command) const {
	if (!c.output.empty()) {
	       throw protocol_error("Overlapping MySQL commands");
	}
	if (command) {
	       c.wire.sequence = 0;
	}
	c.output = c.wire.encode(message);
	c.deadline = now() + io_timeout;
	flush(c);
}

void pool::execute_statement(connection& c, const statement& st) const {
	if (c.active->parameters.size() != st.parameters) {
	       finish(c, "Incorrect number of parameters: " + c.active->sql + " (" + std::to_string(c.active->parameters.size()) + " vs " + std::to_string(st.parameters) + ")");
	       return;
	}
	std::vector<std::string> values;
	values.reserve(st.parameters);
	for (const auto& v : c.active->parameters) {
	       std::visit([&values](const auto& value) {
		      using T = std::decay_t<decltype(value)>;
		      if constexpr (std::is_same_v<T, std::string>) {
			     values.emplace_back(value);
		      } else {
			     values.emplace_back(std::to_string(value));
		      }
	       }, v);
	}
	c.state = phase::result;
	send(c, execute(st.id, values));
}

void pool::prepared(connection& c) {
	auto [it, inserted] = c.statements.emplace(c.active->sql, c.preparing);
	if (inserted) {
	       ++statements;
	       bot.log(dpp::ll_debug, "SQL: New cached prepared statement: " + c.active->sql);
	}
	execute_statement(c, it->second);
}

void pool::begin_query(connection& c) {
	++queries;
	c.started = dpp::utility::time_f();
	auto sql = dpp::ltrim(c.active->sql);
	if (dpp::lowercase(sql.substr(0, sql.find_first_of(" \t\r\n"))) == "checksum") {
	       if (!c.active->parameters.empty()) {
		      finish(c, "CHECKSUM TABLE does not accept parameters");
		      return;
	       }
	       c.binary = false;
	       c.state = phase::result;
	       send(c, static_cast<char>(COM_QUERY) + c.active->sql);
	} else {
	       c.binary = true;
	       auto it = c.statements.find(c.active->sql);
	       if (it != c.statements.end()) {
		      execute_statement(c, it->second);
	       } else {
		      c.state = phase::prepare;
		      send(c, static_cast<char>(COM_STMT_PREPARE) + c.active->sql);
	       }
	}
}

void pool::next_result(connection& c, uint16_t status) const {
	if (status & more_results) {
	       c.first_result = false;
	       c.fields.clear();
	       c.state = phase::result;
	} else {
	       finish(c);
	}
}

void pool::packet(connection& c, std::string_view data) {
	reader r{data};
	if (data.empty()) {
	       throw protocol_error("Empty MySQL response");
	}
	const uint8_t first = static_cast<uint8_t>(data.front());

	if (first == PACKET_ERR) {
	       auto error = server_error(r);
	       if (!c.active || c.state == phase::ping) {
		      disconnect(c, error);
	       } else {
		      // An ERR packet terminates a server response; the session
		      // remains usable. No need to reconnect on ordinary SQL errors.
		      finish(c, error);
	       }
	       return;
	}

	switch (c.state) {
	       case phase::greeting: {
		      auto g = handshake(data);
		      c.plugin = g.plugin;
		      c.salt = g.salt;
		      c.mariadb = g.mariadb;
		      c.state = phase::authentication;
		      send(c, login(g, user, password, database), false);
		      break;
	       }
	       case phase::authentication:
		      if (first == PACKET_OK) {
			     ok(r);
			     c.state = phase::initialise;
			     send(c, static_cast<char>(COM_QUERY) + (c.mariadb ? mariadb_init : mysql_init));
		      } else if (first == AUTH_SWITCH_REQUEST) {
			     r.take(1);
			     c.plugin = r.nul();
			     auto salt = r.data;
			     if (salt.size() == AUTH_CHALLENGE_SIZE + 1 && salt.back() == '\0') {
				    salt.remove_suffix(1);
			     }
			     c.salt = salt;
			     send(c, scramble(c.plugin, password, c.salt), false);
		      } else if (first == AUTH_MORE_DATA && data.size() == 2 && c.plugin == "caching_sha2_password") {
			     if (static_cast<uint8_t>(data[1]) == AUTH_FULL_REQUIRED) {
				    if (socket_path.empty()) {
					   c.state = phase::authentication_key;
					   send(c, std::string(1, static_cast<char>(AUTH_REQUEST_PUBLIC_KEY)), false); // Request RSA public key.
				    } else {
					   send(c, password + '\0', false);
				    }
			     } else if (static_cast<uint8_t>(data[1]) != AUTH_FAST_SUCCESS) {
				    throw protocol_error("Unknown caching_sha2_password response");
			     }
			     // Fast auth success (3) is followed by a separate OK.
		      } else {
			     throw protocol_error("Unsupported MySQL authentication exchange");
		      }
		      break;
	       case phase::authentication_key:
		      if (r.byte() != AUTH_MORE_DATA) {
			     throw protocol_error("Unexpected MySQL RSA public key response");
		      }
		      c.state = phase::authentication;
		      send(c, encrypt_password(password, c.salt, r.data), false);
		      break;
	       case phase::initialise:
		      ok(r);
		      c.state = phase::idle;
		      bot.log(dpp::ll_info, "SQL: Connected to database: " + database);
		      wake();
		      break;
	       case phase::ping:
		      ok(r);
		      begin_query(c);
		      break;
	       case phase::prepare:
		      if (r.byte() != PACKET_OK) {
			     throw protocol_error("Invalid COM_STMT_PREPARE response");
		      }
		      c.preparing.id = r.le(4);
		      c.preparing.columns = r.le(2);
		      c.preparing.parameters = r.le(2);
		      r.take(3); // reserved byte and warning count
		      r.end();
		      if (c.preparing.parameters) {
			     c.remaining = c.preparing.parameters;
			     c.state = phase::prepare_parameters;
		      } else if (c.preparing.columns) {
			     c.remaining = c.preparing.columns;
			     c.state = phase::prepare_columns;
		      } else {
			     prepared(c);
		      }
		      break;
	       case phase::prepare_parameters:
		      read_column(r);
		      if (--c.remaining == 0) {
			     c.state = phase::prepare_parameter_eof;
		      }
		      break;
	       case phase::prepare_parameter_eof:
		      eof_status(r);
		      if (c.preparing.columns) {
			     c.remaining = c.preparing.columns;
			     c.state = phase::prepare_columns;
		      } else {
			     prepared(c);
		      }
		      break;
	       case phase::prepare_columns:
		      read_column(r);
		      if (--c.remaining == 0) {
			     c.state = phase::prepare_column_eof;
		      }
		      break;
	       case phase::prepare_column_eof:
		      eof_status(r);
		      prepared(c);
		      break;
	       case phase::result:
		      if (first == PACKET_OK) {
			     auto s = ok(r);
			     if (c.first_result) {
				    c.result.affected_rows = s.affected;
				    c.result.insert_id = s.insert_id;
			     }
			     next_result(c, s.status);
		      } else {
			     auto n = r.length();
			     r.end();
			     if (!n || n > max_result_columns) {
				    throw protocol_error("Invalid MySQL result column count");
			     }
			     c.remaining = static_cast<size_t>(n);
			     c.fields.clear();
			     c.fields.reserve(c.remaining);
			     c.state = phase::columns;
			     if (c.first_result) {
				    c.had_rows = true;
			     }
		      }
		      break;
	       case phase::columns:
		      c.fields.emplace_back(read_column(r));
		      if (--c.remaining == 0) {
			     c.state = phase::column_eof;
		      }
		      break;
	       case phase::column_eof:
		      eof_status(r);
		      c.state = phase::rows;
		      break;
	       case phase::rows:
		      if (eof(data)) {
			     next_result(c, eof_status(r));
		      } else {
			     db::row row;
			     read_row(r, c.fields, c.binary, [&](const column& col, std::string value) {
				    if (c.first_result) {
					   row.fields.emplace(col.name, std::move(value));
				    }
			     });
			     if (c.first_result) {
				    c.result.rows.emplace_back(std::move(row));
			     }
		      }
		      break;
	       default:
		      throw protocol_error("Unexpected MySQL packet");
	}
}

void pool::readable(connection& c, bool drain) {
	if (c.state == phase::disconnected) {
	       return;
	}
	c.read_again = false;
	try {
	       char buffer[read_buffer_size];
	       size_t received = 0;
	       for (;;) {
		      ssize_t n = ::recv(c.fd, buffer, sizeof(buffer), 0);
		      if (n > 0) {
			     c.deadline = now() + io_timeout;
			     received += static_cast<size_t>(n);
			     c.wire.receive(std::string_view(buffer, n), [&](std::string_view p) {
				    packet(c, p);
				    return c.state != phase::disconnected;
			     });
			     if (c.state == phase::disconnected) {
				    return;
			     }
			     if (!drain && received >= io_budget) {
				    // EPOLLET requires draining to EAGAIN. If we yield
				    // earlier, arrange another read ourselves.
				    c.read_again = true;
				    wake();
				    return;
			     }
		      } else if (n == 0) {
			     throw protocol_error("MySQL socket closed");
		      } else if (errno == EINTR) {
			     continue;
		      } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
			     return;
		      } else {
			     throw protocol_error(std::string("MySQL socket read failed: ") + std::strerror(errno));
		      }
	       }
	} catch (const std::exception& e) {
	       disconnect(c, e.what());
	} catch (...) {
	       disconnect(c, "Unknown exception reading MySQL socket");
	}
}

void pool::writable(connection& c) {
	if (c.state == phase::disconnected) {
	       return;
	}
	try {
	       if (c.state == phase::connecting) {
		      int error{};
		      socklen_t len = sizeof(error);
		      if (getsockopt(c.fd, SOL_SOCKET, SO_ERROR, &error, &len) < 0 || error) {
			     throw protocol_error("MySQL socket connect failed");
		      }
		      c.state = phase::greeting;
	       }
	       flush(c);
	} catch (const std::exception& e) {
	       disconnect(c, e.what());
	} catch (...) {
	       disconnect(c, "Unknown exception writing MySQL socket");
	}
}

void pool::connect(connection& c) try {
	c.reconnect_at = now() + reconnect_delay;
	const auto& address = addresses[next_address++ % addresses.size()];
	int fd = ::socket(address.address.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (fd < 0) {
	       bot.log(dpp::ll_error, "SQL: Cannot create MySQL socket");
	       return;
	}
	int rc = ::connect(fd, reinterpret_cast<const sockaddr*>(&address.address), address.length);
	if (rc < 0 && errno != EINPROGRESS) {
	       int error = errno;
	       ::close(fd);
	       bot.log(dpp::ll_error, "SQL: MySQL socket connect failed: " + std::string(std::strerror(error)));
	       return;
	}
	c.fd = fd;
	c.state = rc == 0 ? phase::greeting : phase::connecting;
	c.deadline = now() + io_timeout;
	uint8_t flags = dpp::WANT_READ | dpp::WANT_ERROR;
	if (rc < 0) {
	       flags |= dpp::WANT_WRITE;
	}
	if (!bot.socketengine->register_socket(dpp::socket_events(fd, flags,
	       [this, &c](dpp::socket, const dpp::socket_events&) {
		      readable(c);
	       },
	       [this, &c](dpp::socket, const dpp::socket_events&) {
		      writable(c);
	       },
	       [this, &c](dpp::socket, const dpp::socket_events&, int) {
		      // D++ reports HUP before READ. Consume any final response first.
		      readable(c, true);
		      disconnect(c, "MySQL socket disconnected");
	       }))) {
	       disconnect(c, "Cannot register MySQL socket with D++");
	}
} catch (const std::exception& e) {
	if (c.state == phase::disconnected) {
	       reactor_error(e.what());
	} else {
	       disconnect(c, e.what());
	}
} catch (...) {
	if (c.state == phase::disconnected) {
	       reactor_error("Unknown exception connecting MySQL socket");
	} else {
	       disconnect(c, "Unknown exception connecting MySQL socket");
	}
}

void pool::drain_inbox() {
	std::deque<request> incoming;
	{
	       std::lock_guard lock(inbox_mutex);
	       incoming.swap(inbox);
	}
	while (!incoming.empty()) {
	       pending.emplace_back(std::move(incoming.front()));
	       incoming.pop_front();
	}
}

void pool::dispatch() try {
	drain_inbox();
	if (stopping) {
	       shutdown();
	       return;
	}
	for (auto& c : connections) {
	       if (c.read_again) {
		      readable(c);
	       }
	}
	const size_t start = next++ % connections.size();
	for (size_t i = 0; i < connections.size(); ++i) {
	       auto& c = connections[(start + i) % connections.size()];
	       if (c.state == phase::idle && !pending.empty()) {
		      c.active.emplace(std::move(pending.front()));
		      pending.pop_front();
		      c.result = {};
		      c.first_result = true;
		      c.had_rows = false;
		      c.started = dpp::utility::time_f();
		      c.state = phase::ping;
		      try {
			     send(c, std::string(1, static_cast<char>(COM_PING)));
		      } catch (const std::exception& e) {
			     disconnect(c, e.what());
		      } catch (...) {
			     disconnect(c, "Unknown exception dispatching MySQL query");
		      }
	       }
	}
	// Do this outside the individual socket callbacks: D++ updates its
	// stored std::function objects when changing the requested flags.
	for (auto& c : connections) {
	       if (c.arm_write && c.fd >= 0) {
		      c.arm_write = false;
		      try {
			     bot.socketengine->inplace_modify_fd(c.fd, dpp::WANT_WRITE);
		      } catch (const std::exception& e) {
			     disconnect(c, e.what());
		      } catch (...) {
			     disconnect(c, "Unknown exception arming MySQL socket");
		      }
	       }
	}
} catch (const std::exception& e) {
	reactor_error(e.what());
} catch (...) {
	reactor_error("Unknown exception dispatching MySQL requests");
}

void pool::tick() try {
	for (auto fd : retired) {
	       ::close(fd);
	}
	retired.clear();
	if (!stopping) {
	       for (auto& c : connections) {
		      if (c.state == phase::disconnected) {
			     if (c.reconnect_at <= now()) {
				    connect(c);
			     }
		      } else if (c.state != phase::idle && c.deadline <= now()) {
			     disconnect(c, "MySQL transport timeout");
		      }
	       }
	}
	dispatch();
} catch (const std::exception& e) {
	reactor_error(e.what());
} catch (...) {
	reactor_error("Unknown exception in MySQL maintenance timer");
}

void pool::shutdown() {
	if (!stopped) {
	       stopped = true;
	       for (auto& c : connections) {
		      disconnect(c, "MySQL connection pool closed");
	       }
	}
	// stop() and submit() share the inbox lock. Collect anything submitted
	// between the first drain and the stop request.
	drain_inbox();
	while (!pending.empty()) {
	       resultset result;
	       result.error = "MySQL connection pool closed";
	       complete(std::move(pending.front()), std::move(result));
	       pending.pop_front();
	}
}

pool::pool(dpp::cluster& bot, size_t count, const std::string& user, const std::string& password, const std::string& database, const std::string& path, const std::string& mysql_init, const std::string& mariadb_init)
	: bot(bot), user(user), password(password), database(database), socket_path(path), mysql_init(mysql_init), mariadb_init(mariadb_init), connections(count) {
	retired.reserve(count);
}

pool::~pool() {
	// The cluster has stopped its engine by process teardown.
	for (auto& c : connections) {
	       if (c.fd >= 0) {
		      ::close(c.fd);
	       }
	}
	for (auto fd : retired) {
	       ::close(fd);
	}
	if (wake_fd >= 0) {
	       ::close(wake_fd);
	}
}

bool pool::start(const std::string& host, int port) {
	if (connections.empty()) {
	       return false;
	}
	if (!socket_path.empty()) {
	       sockaddr_un address{};
	       if (socket_path.size() >= sizeof(address.sun_path) || socket_path.find('\0') != std::string::npos) {
		      return false;
	       }
	       address.sun_family = AF_UNIX;
	       std::memcpy(address.sun_path, socket_path.c_str(), socket_path.size() + 1);
	       socket_address resolved;
	       std::memcpy(&resolved.address, &address, sizeof(address));
	       resolved.length = sizeof(address);
	       addresses.emplace_back(resolved);
	} else {
	       if (port < 0 || port > max_tcp_port || host.find('\0') != std::string::npos) {
		      return false;
	       }
	       // Resolve before bot.start(), never on the socket engine thread.
	       addrinfo hints{};
	       hints.ai_family = AF_UNSPEC;
	       hints.ai_socktype = SOCK_STREAM;
	       hints.ai_protocol = IPPROTO_TCP;
	       addrinfo* result{};
	       int error = getaddrinfo(host.empty() ? "localhost" : host.c_str(), std::to_string(port ? port : default_mysql_port).c_str(), &hints, &result);
	       if (error != 0) {
		      bot.log(dpp::ll_error, "SQL: Cannot resolve MySQL hostname: " + std::string(gai_strerror(error)));
		      return false;
	       }
	       std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> list(result, freeaddrinfo);
	       for (auto* entry = list.get(); entry; entry = entry->ai_next) {
		      if (entry->ai_addrlen <= sizeof(sockaddr_storage)) {
			     socket_address resolved;
			     std::memcpy(&resolved.address, entry->ai_addr, entry->ai_addrlen);
			     resolved.length = entry->ai_addrlen;
			     addresses.emplace_back(resolved);
		      }
	       }
	       if (addresses.empty()) {
		      return false;
	       }
	}
	wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
	if (wake_fd < 0) {
	       return false;
	}
	if (!bot.socketengine->register_socket(dpp::socket_events(wake_fd, dpp::WANT_READ | dpp::WANT_ERROR,
	       [this](dpp::socket, const dpp::socket_events&) {
		      uint64_t count;
		      for (;;) {
			     auto n = ::read(wake_fd, &count, sizeof(count));
			     if (n != sizeof(count) && !(n < 0 && errno == EINTR)) {
				    break;
			     }
		      }
		      dispatch();
	       },
	       {},
	       [this](dpp::socket, const dpp::socket_events&, int) {
		      reactor_error("MySQL eventfd error");
	       }))) {
	       bot.socketengine->delete_socket(wake_fd);
	       return false;
	}
	bot.start_timer([this](dpp::timer) {
	       tick();
	}, maintenance_interval);
	wake();
	return true;
}

void pool::submit(request q) {
	{
	       std::lock_guard lock(inbox_mutex);
	       if (!stopping) {
		      inbox.emplace_back(std::move(q));
		      wake();
		      return;
	       }
	}
	resultset result;
	result.error = "MySQL connection pool closed";
	complete(std::move(q), std::move(result));
}

void pool::stop() {
	{
	       std::lock_guard lock(inbox_mutex);
	       stopping = true;
	}
	wake();
}

size_t pool::cache_size() const {
	return statements.load();
}

size_t pool::query_count() const {
	return queries.load();
}

/**
 * @brief Database pool, initialised once before bot.start() and retained until process teardown
 */
static std::unique_ptr<pool> instance;

bool start(dpp::cluster& bot, size_t count, const std::string& user, const std::string& password, const std::string& database, const std::string& host, int port, const std::string& socket, const std::string& mysql_init, const std::string& mariadb_init) {
	if (instance) {
	       return false;
	}
	auto p = std::make_unique<pool>(bot, count, user, password, database, socket, mysql_init, mariadb_init);
	if (!p->start(host, port)) {
	       return false;
	}
	instance = std::move(p);
	return true;
}

void submit(const std::string& sql, const paramlist& parameters, const std::function<void(const resultset)>& callback) {
	instance->submit({sql, parameters, callback});
}

void stop() {
	if (instance) {
	       instance->stop();
	}
}

size_t cache_size() {
	return instance ? instance->cache_size() : 0;
}

size_t query_count() {
	return instance ? instance->query_count() : 0;
}

}
