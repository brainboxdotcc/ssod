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
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace db::mysql_wire {

/**
 * @brief Maximum payload size of a single physical MySQL packet
 */
constexpr size_t packet_limit = 0xffffff;

/**
 * @brief Server status flag indicating another result follows
 */
constexpr uint16_t more_results = 8;

/**
 * @brief Column flag indicating that an integer is unsigned
 */
constexpr uint16_t unsigned_flag = 32;

/**
 * @brief Invalid or unsupported data received from a MySQL server
 */
struct protocol_error : std::runtime_error {
	using std::runtime_error::runtime_error;
};

/* Additional client capability flags */
constexpr uint32_t CLIENT_LONG_PASSWORD = 0x00000001;
constexpr uint32_t CLIENT_LONG_FLAG = 0x00000004;
constexpr uint32_t CLIENT_TRANSACTIONS = 0x00002000;
constexpr uint32_t CLIENT_MULTI_RESULTS = 0x00020000;
constexpr uint32_t CLIENT_PS_MULTI_RESULTS = 0x00040000;

/* Protocol version and packet markers */
constexpr uint8_t PROTOCOL_VERSION = 10;
constexpr uint8_t PACKET_OK = 0x00;
constexpr uint8_t PACKET_EOF = 0xfe;
constexpr uint8_t PACKET_ERR = 0xff;
constexpr uint8_t BINARY_ROW_HEADER = 0x00;

/* MySQL commands */
constexpr uint8_t COM_QUERY = 0x03;
constexpr uint8_t COM_PING = 0x0e;
constexpr uint8_t COM_STMT_PREPARE = 0x16;
constexpr uint8_t COM_STMT_EXECUTE = 0x17;

/* Authentication exchange */
constexpr uint8_t AUTH_SWITCH_REQUEST = 0xfe;
constexpr uint8_t AUTH_MORE_DATA = 0x01;
constexpr uint8_t AUTH_REQUEST_PUBLIC_KEY = 0x02;
constexpr uint8_t AUTH_FAST_SUCCESS = 0x03;
constexpr uint8_t AUTH_FULL_REQUIRED = 0x04;

/* Length-encoded integer prefixes */
constexpr uint8_t LENENC_NULL = 0xfb;
constexpr uint8_t LENENC_UINT16 = 0xfc;
constexpr uint8_t LENENC_UINT24 = 0xfd;
constexpr uint8_t LENENC_UINT64 = 0xfe;
constexpr uint8_t LENENC_INVALID = 0xff;

/* Connection collations */
constexpr uint8_t COLLATION_UTF8MB4_GENERAL_CI = 45;
constexpr uint8_t COLLATION_UTF8MB4_0900_AI_CI = 255;

/* Prepared statement execution */
constexpr uint8_t CURSOR_TYPE_NO_CURSOR = 0;
constexpr uint8_t NEW_PARAMS_BOUND = 1;

/* MySQL column types */
constexpr uint8_t MYSQL_TYPE_DECIMAL = 0;
constexpr uint8_t MYSQL_TYPE_TINY = 1;
constexpr uint8_t MYSQL_TYPE_SHORT = 2;
constexpr uint8_t MYSQL_TYPE_LONG = 3;
constexpr uint8_t MYSQL_TYPE_FLOAT = 4;
constexpr uint8_t MYSQL_TYPE_DOUBLE = 5;
constexpr uint8_t MYSQL_TYPE_NULL = 6;
constexpr uint8_t MYSQL_TYPE_TIMESTAMP = 7;
constexpr uint8_t MYSQL_TYPE_LONGLONG = 8;
constexpr uint8_t MYSQL_TYPE_INT24 = 9;
constexpr uint8_t MYSQL_TYPE_DATE = 10;
constexpr uint8_t MYSQL_TYPE_TIME = 11;
constexpr uint8_t MYSQL_TYPE_DATETIME = 12;
constexpr uint8_t MYSQL_TYPE_YEAR = 13;
constexpr uint8_t MYSQL_TYPE_NEWDATE = 14;
constexpr uint8_t MYSQL_TYPE_VARCHAR = 15;
constexpr uint8_t MYSQL_TYPE_BIT = 16;
constexpr uint8_t MYSQL_TYPE_JSON = 245;
constexpr uint8_t MYSQL_TYPE_NEWDECIMAL = 246;
constexpr uint8_t MYSQL_TYPE_ENUM = 247;
constexpr uint8_t MYSQL_TYPE_SET = 248;
constexpr uint8_t MYSQL_TYPE_TINY_BLOB = 249;
constexpr uint8_t MYSQL_TYPE_MEDIUM_BLOB = 250;
constexpr uint8_t MYSQL_TYPE_LONG_BLOB = 251;
constexpr uint8_t MYSQL_TYPE_BLOB = 252;
constexpr uint8_t MYSQL_TYPE_VAR_STRING = 253;
constexpr uint8_t MYSQL_TYPE_STRING = 254;
constexpr uint8_t MYSQL_TYPE_GEOMETRY = 255;

/* Protocol field sizes */
constexpr size_t PACKET_HEADER_SIZE = 4;
constexpr size_t EOF_PACKET_SIZE = 5;
constexpr size_t AUTH_CHALLENGE_SIZE = 20;
constexpr size_t GREETING_RESERVED_SIZE = 10;
constexpr size_t LOGIN_RESERVED_SIZE = 23;
constexpr size_t SQLSTATE_FIELD_SIZE = 6;
constexpr size_t COLUMN_FIXED_FIELDS_SIZE = 12;
constexpr size_t BINARY_NULL_BITMAP_OFFSET = 2;

/* Binary temporal payload sizes */
constexpr uint8_t DATE_PAYLOAD_SIZE = 4;
constexpr uint8_t DATETIME_PAYLOAD_SIZE = 7;
constexpr uint8_t DATETIME_FRACTIONAL_PAYLOAD_SIZE = 11;
constexpr uint8_t TIME_PAYLOAD_SIZE = 8;
constexpr uint8_t TIME_FRACTIONAL_PAYLOAD_SIZE = 12;

/* Validation and formatting limits */
constexpr size_t RSA_PUBLIC_KEY_LIMIT = 16384;
constexpr unsigned MAX_TIME_DAYS = 34;
constexpr unsigned MAX_DECIMAL_PRECISION = 30;
constexpr unsigned MAX_FRACTIONAL_DIGITS = 6;
constexpr unsigned MAX_FRACTIONAL_SECONDS = 999999;

/**
 * @brief Bounds-checked reader for the payload of a MySQL packet.
 *
 * The reader does not own the packet. Each read advances the view and
 * validates that the requested bytes are available before accessing them.
 */
struct reader {
	/**
	 * @brief Unconsumed portion of the payload
	 */
	std::string_view data;

	/**
	 * @brief Read the specified number of bytes
	 * @param n Number of bytes to consume
	 * @return View of the consumed bytes
	 * @throws protocol_error If the packet is truncated
	 */
	std::string_view take(size_t n);

	/**
	 * @brief Read a little-endian unsigned integer
	 * @param n Integer width in bytes, from one to eight
	 * @return Decoded integer
	 */
	uint64_t read_le(size_t n);

	/**
	 * @brief Read a single unsigned byte
	 * @return Decoded byte
	 */
	uint8_t read_byte();

	/**
	 * @brief Decode a MySQL length-encoded integer whose prefix has been read
	 * @param first Initial byte of the encoded integer
	 * @return Decoded length
	 */
	uint64_t length(uint8_t first);

	/**
	 * @brief Read a MySQL length-encoded integer
	 * @return Decoded length
	 */
	uint64_t length();

	/**
	 * @brief Read a length-encoded string whose prefix has been read
	 * @param first Initial byte of the encoded string length
	 * @return View of the string, including any embedded NUL bytes
	 */
	std::string_view read_string(uint8_t first);

	/**
	 * @brief Read a length-encoded string
	 * @return View of the string
	 */
	std::string_view read_string();

	/**
	 * @brief Read a NUL-terminated string, consuming its terminator
	 * @return View of the string without the terminator
	 */
	std::string_view read_null_terminated_string();

	/**
	 * @brief Verify that the entire expected payload has been consumed
	 * @throws protocol_error If any unexpected bytes remain
	 */
	void end() const;
};

/**
 * @brief Append an unsigned little-endian integer to a packet payload
 * @param s Destination payload
 * @param n Value to encode
 * @param width Integer width in bytes, from one to eight
 */
void le(std::string& s, uint64_t n, size_t width);

/**
 * @brief Append a MySQL length-encoded integer
 * @param s Destination payload
 * @param n Value to encode
 */
void length(std::string& s, uint64_t n);

/**
 * @brief Append a MySQL length-encoded string
 * @param s Destination payload
 * @param v String to encode
 */
void string(std::string& s, std::string_view v);

/**
 * @brief Encode and reassemble physical MySQL packets for a single connection.
 *
 * MySQL shares a sequence counter between both directions of an exchange.
 * A full-sized physical packet is followed by a continuation packet, which
 * may be empty if the message is an exact multiple of the physical limit.
 */
struct framing {
	/**
	 * @brief Expected sequence number, reset at the start of each new command
	 */
	uint8_t sequence{};

	/**
	 * @brief Unprocessed bytes received from the socket
	 */
	std::string input;

	/**
	 * @brief Payload fragments of the current logical message
	 */
	std::string fragments;

	/**
	 * @brief Read offset into the input buffer
	 */
	size_t offset{};

	/**
	 * @brief Encode a logical message as one or more physical packets
	 * @param message Unframed payload
	 * @return Framed bytes to send to the server
	 */
	std::string encode(std::string_view message);

	/**
	 * @brief Append received bytes and dispatch complete logical messages
	 * @param bytes Bytes received from the socket
	 * @param packet Handler for each complete message. Return false if the
	 * connection has been closed and this framing state must not be accessed.
	 * The message view is valid only during the callback.
	 */
	void receive(std::string_view bytes, const std::function<bool(std::string_view)>& packet);
};

/**
 * @brief Calculate an authentication response without sending the password
 * @param plugin MySQL authentication plugin name
 * @param password Database password
 * @param salt Server authentication challenge
 * @return Binary authentication response
 */
std::string scramble(std::string_view plugin, std::string_view password, std::string_view salt);

/**
 * @brief Encrypt the password for full caching_sha2_password authentication over TCP
 * @param password Database password
 * @param salt Server authentication challenge
 * @param public_key Server RSA public key in PEM format
 * @return RSA-OAEP encrypted, challenge-masked password
 */
std::string encrypt_password(std::string_view password, std::string_view salt, std::string_view public_key);

/**
 * @brief Initial server greeting, containing its authentication challenge
 */
struct greeting {
	/**
	 * @brief Capabilities advertised by the server
	 */
	uint32_t flags{};

	/**
	 * @brief True if the server identifies itself as MariaDB
	 */
	bool mariadb{};

	/**
	 * @brief Authentication plugin requested by the server
	 */
	std::string plugin;

	/**
	 * @brief Binary authentication challenge
	 */
	std::string salt;
};

/**
 * @brief Decode a MySQL protocol v10 greeting
 * @param packet Greeting payload
 * @return Server capabilities and authentication challenge
 */
greeting handshake(std::string_view packet);

/**
 * @brief Build the protocol v4.1 login response for the server greeting
 * @param g Decoded greeting
 * @param user Database username
 * @param password Database password
 * @param database Schema to select on connection
 * @return Unframed login payload
 */
std::string login(const greeting& g, std::string_view user, std::string_view password, std::string_view database);

/**
 * @brief Decode an ERR response
 * @param r Reader positioned at the start of the response
 * @return Error message returned by the server
 */
std::string server_error(reader r);

/**
 * @brief Status and counters from a MySQL OK packet
 */
struct status_packet {
	/**
	 * @brief Number of affected rows
	 */
	uint64_t affected{};

	/**
	 * @brief Last generated auto-increment value
	 */
	uint64_t insert_id{};

	/**
	 * @brief Server status flags
	 */
	uint16_t status{};
};

/**
 * @brief Decode an OK packet
 * @param r Reader positioned at the start of the response
 * @return Affected rows, insert ID and server status flags
 */
status_packet ok(reader r);

/**
 * @brief Identify the legacy EOF packet used to delimit result sets
 * @param p Unframed server response
 * @return True if the response is an EOF packet
 */
bool eof(std::string_view p);

/**
 * @brief Decode status flags from an EOF packet
 * @param r Reader positioned at the start of the response
 * @return Server status flags
 */
uint16_t eof_status(reader r);

/**
 * @brief Metadata for a result-set column
 */
struct column {
	/**
	 * @brief Column name or alias
	 */
	std::string name;

	/**
	 * @brief MySQL wire protocol field type
	 */
	uint8_t type{};

	/**
	 * @brief Column flags, including signedness
	 */
	uint16_t flags{};

	/**
	 * @brief Declared precision for fractional values
	 */
	uint8_t decimals{};

	/**
	 * @brief Declared maximum column width, not a buffer allocation size
	 */
	uint32_t width{};
};

/**
 * @brief Decode a protocol v4.1 column definition
 * @param r Reader positioned at the start of the column definition
 * @return Column metadata used by subsequent row decoding
 */
column read_column(reader r);

/**
 * @brief Decode a complete text or binary protocol row into string fields
 * @param r Reader positioned at the start of the row
 * @param columns Metadata for the result set in wire order
 * @param binary True to decode a prepared statement's binary row
 * @param field Callback receiving each column and its decoded value.
 * SQL NULL is represented by an empty string, as in the existing db::row API.
 */
void read_row(reader r, const std::vector<column>& columns, bool binary, const std::function<void(const column&, std::string)>& field);

/**
 * @brief Encode a COM_STMT_EXECUTE command using string-bound parameters
 * @param id Server-side prepared statement ID
 * @param values Bound parameter values in placeholder order
 * @return Unframed command payload
 */
std::string execute(uint32_t id, const std::vector<std::string>& values);

}
