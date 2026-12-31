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

#include <ssod/mysql_wire_codec.h>
#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdio>
#include <memory>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>

namespace db::mysql_wire {

/**
 * @brief Maximum reassembled MySQL message size accepted by this client
 */
constexpr size_t message_limit = 64 * 1024 * 1024;

/**
 * @brief Server supports protocol v4.1
 */
constexpr uint32_t protocol_41 = 0x200;

/**
 * @brief Client may select a database in the login response
 */
constexpr uint32_t connect_with_db = 8;

/**
 * @brief Server supports the protocol v4.1 authentication challenge
 */
constexpr uint32_t secure_connection = 0x8000;

/**
 * @brief Server supports pluggable authentication
 */
constexpr uint32_t plugin_auth = 0x80000;

/**
 * @brief Minimum capabilities required to log in
 */
constexpr uint32_t required_capabilities = protocol_41 | connect_with_db | secure_connection | plugin_auth;

/**
 * @brief Capabilities supported by the client, including multiple results
 * from text queries and prepared statements. Legacy EOF packets are retained.
 */
constexpr uint32_t capabilities = required_capabilities | CLIENT_LONG_PASSWORD | CLIENT_LONG_FLAG | CLIENT_TRANSACTIONS | CLIENT_MULTI_RESULTS | CLIENT_PS_MULTI_RESULTS;

std::string_view reader::take(size_t n) {
	if (n > data.size()) {
	       throw protocol_error("Truncated MySQL packet");
	}
	auto v = data.substr(0, n);
	data.remove_prefix(n);
	return v;
}

uint64_t reader::read_le(size_t n) {
	uint64_t v = 0;
	auto bytes = take(n);
	for (size_t i = 0; i < n; ++i) {
	       v |= static_cast<uint64_t>(static_cast<uint8_t>(bytes[i])) << (i * 8);
	}
	return v;
}

uint8_t reader::read_byte() {
	return read_le(1);
}

uint64_t reader::length(uint8_t first) {
	switch (first) {
	       case LENENC_UINT16:
		      return read_le(2);
	       case LENENC_UINT24:
		      return read_le(3);
	       case LENENC_UINT64:
		      return read_le(8);
	       case LENENC_NULL:
	       case LENENC_INVALID:
		      throw protocol_error("Invalid MySQL length");
	       default:
		      return first;
	}
}

uint64_t reader::length() {
	return length(read_byte());
}

std::string_view reader::read_string(uint8_t first) {
	auto n = length(first);
	if (n > data.size()) {
	       throw protocol_error("Truncated MySQL string");
	}
	return take(static_cast<size_t>(n));
}

std::string_view reader::read_string() {
	return read_string(read_byte());
}

std::string_view reader::read_null_terminated_string() {
	auto n = data.find('\0');
	if (n == data.npos) {
	       throw protocol_error("Missing MySQL string terminator");
	}
	auto v = take(n);
	take(1);
	return v;
}

void reader::end() const {
	if (!data.empty()) {
	       throw protocol_error("Unexpected data in MySQL packet");
	}
}

void le(std::string& s, uint64_t n, size_t width) {
	for (size_t i = 0; i < width; ++i) {
	       s.push_back(static_cast<char>(n & 255));
	       n >>= 8;
	}
}

void length(std::string& s, uint64_t n) {
	if (n < LENENC_NULL) {
	       le(s, n, 1);
	} else if (n <= 0xffff) {
	       s += static_cast<char>(LENENC_UINT16);
	       le(s, n, 2);
	} else if (n <= packet_limit) {
	       s += static_cast<char>(LENENC_UINT24);
	       le(s, n, 3);
	} else {
	       s += static_cast<char>(LENENC_UINT64);
	       le(s, n, 8);
	}
}

void string(std::string& s, std::string_view v) {
	length(s, v.size());
	s.append(v);
}

std::string framing::encode(std::string_view message) {
	if (message.size() > message_limit) {
	       throw protocol_error("MySQL message exceeds 64 MiB");
	}
	std::string output;
	for (;;) {
	       size_t n = std::min(message.size(), packet_limit);
	       le(output, n, 3);
	       output += static_cast<char>(sequence++);
	       output.append(message.substr(0, n));
	       message.remove_prefix(n);
	       if (n < packet_limit) {
		      return output;
	       }
	}
}

void framing::receive(std::string_view bytes, const std::function<bool(std::string_view)>& packet) {
	input.append(bytes);
	while (input.size() - offset >= PACKET_HEADER_SIZE) {
	       reader header{std::string_view(input).substr(offset, PACKET_HEADER_SIZE)};
	       size_t n = header.read_le(3);
	       if (input.size() - offset - PACKET_HEADER_SIZE < n) {
		      break;
	       }
	       if (header.read_byte() != sequence++) {
		      throw protocol_error("MySQL packet sequence mismatch");
	       }
	       if (n > message_limit - fragments.size()) {
		      throw protocol_error("MySQL message exceeds 64 MiB");
	       }
	       fragments.append(input.data() + offset + PACKET_HEADER_SIZE, n);
	       offset += n + PACKET_HEADER_SIZE;
	       if (n < packet_limit) {
		      // The handler may close the connection; do not access its old buffers then.
		      std::string message;
		      message.swap(fragments);
		      if (!packet(std::string_view(message))) {
			     return;
		      }
	       }
	}
	if (offset) {
	       input.erase(0, offset);
	       offset = 0;
	}
}

/**
 * @brief Hash bytes using the specified OpenSSL digest
 * @param method Digest algorithm
 * @param data Bytes to hash
 * @return Binary digest
 */
static std::string digest(const EVP_MD* method, std::string_view data) {
	unsigned char bytes[EVP_MAX_MD_SIZE];
	unsigned int n = 0;
	if (EVP_Digest(data.data(), data.size(), bytes, &n, method, nullptr) != 1) {
	       throw protocol_error("MySQL authentication hash failed");
	}
	return {reinterpret_cast<const char*>(bytes), n};
}

std::string scramble(std::string_view plugin, std::string_view password, std::string_view salt) {
	bool sha2 = plugin == "caching_sha2_password";
	if (!sha2 && plugin != "mysql_native_password") {
	       throw protocol_error("Unsupported MySQL authentication plugin: " + std::string(plugin));
	}
	if (password.empty()) {
	       return {};
	}
	if (salt.size() != AUTH_CHALLENGE_SIZE) {
	       throw protocol_error("Invalid MySQL authentication challenge");
	}
	auto method = sha2 ? EVP_sha256() : EVP_sha1();
	auto first = digest(method, password);
	auto second = digest(method, first);
	auto third = digest(method, sha2 ? second + std::string(salt) : std::string(salt) + second);
	for (size_t i = 0; i < first.size(); ++i) {
	       first[i] ^= third[i];
	}
	return first;
}

std::string encrypt_password(std::string_view password, std::string_view salt, std::string_view public_key) {
	if (salt.size() != AUTH_CHALLENGE_SIZE || public_key.empty() || public_key.size() > RSA_PUBLIC_KEY_LIMIT) {
	       throw protocol_error("Invalid MySQL RSA authentication data");
	}
	std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(public_key.data(), static_cast<int>(public_key.size())), BIO_free);
	std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(bio ? PEM_read_bio_PUBKEY(bio.get(), nullptr, nullptr, nullptr) : nullptr, EVP_PKEY_free);
	if (!key || EVP_PKEY_base_id(key.get()) != EVP_PKEY_RSA) {
	       throw protocol_error("Invalid MySQL RSA public key");
	}
	std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(EVP_PKEY_CTX_new(key.get(), nullptr), EVP_PKEY_CTX_free);
	if (!ctx || EVP_PKEY_encrypt_init(ctx.get()) <= 0 || EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_PKCS1_OAEP_PADDING) <= 0 || EVP_PKEY_CTX_set_rsa_oaep_md(ctx.get(), EVP_sha1()) <= 0 || EVP_PKEY_CTX_set_rsa_mgf1_md(ctx.get(), EVP_sha1()) <= 0) {
	       throw protocol_error("Cannot initialise MySQL RSA authentication");
	}
	std::string masked(password);
	masked += '\0';
	for (size_t i = 0; i < masked.size(); ++i) {
	       masked[i] ^= salt[i % salt.size()];
	}
	size_t size{};
	auto input = reinterpret_cast<const unsigned char*>(masked.data());
	if (EVP_PKEY_encrypt(ctx.get(), nullptr, &size, input, masked.size()) <= 0) {
	       throw protocol_error("Cannot size MySQL RSA authentication response");
	}
	std::string result(size, '\0');
	if (EVP_PKEY_encrypt(ctx.get(), reinterpret_cast<unsigned char*>(result.data()), &size, input, masked.size()) <= 0) {
	       throw protocol_error("MySQL RSA authentication failed");
	}
	result.resize(size);
	return result;
}

greeting handshake(std::string_view packet) {
	reader r{packet};
	if (r.read_byte() != PROTOCOL_VERSION) {
	       throw protocol_error("Unsupported MySQL protocol version");
	}
	auto version = r.read_null_terminated_string();
	r.take(4);
	greeting g;
	g.mariadb = version.find("MariaDB") != version.npos;
	g.salt = r.take(8);
	r.take(1);
	g.flags = r.read_le(2);
	r.take(3);
	g.flags |= static_cast<uint32_t>(r.read_le(2)) << 16;
	auto auth_length = r.read_byte();
	r.take(GREETING_RESERVED_SIZE);
	if ((g.flags & required_capabilities) != required_capabilities || auth_length < AUTH_CHALLENGE_SIZE) {
	       throw protocol_error("Required MySQL capabilities unavailable");
	}
	g.salt.append(r.take(12));
	// The 20-byte challenge is followed by its terminator.
	r.take(std::max<size_t>(13, auth_length - 8) - 12);
	auto plugin = r.data;
	if (auto end = plugin.find('\0'); end != plugin.npos) {
	       plugin = plugin.substr(0, end);
	}
	g.plugin = plugin;
	return g;
}

std::string login(const greeting& g, std::string_view user, std::string_view password, std::string_view database) {
	if (user.find('\0') != user.npos || database.find('\0') != database.npos || password.find('\0') != password.npos) {
	       throw protocol_error("NUL in MySQL connection settings");
	}
	std::string p;
	le(p, g.flags & capabilities, 4);
	le(p, message_limit, 4);
	p += static_cast<char>(g.mariadb ? COLLATION_UTF8MB4_GENERAL_CI : COLLATION_UTF8MB4_0900_AI_CI);
	p.append(LOGIN_RESERVED_SIZE, '\0');
	p.append(user);
	p += '\0';
	auto response = scramble(g.plugin, password, g.salt);
	p += static_cast<char>(response.size());
	p += response;
	p.append(database);
	p += '\0';
	p += g.plugin;
	p += '\0';
	return p;
}

std::string server_error(reader r) {
	r.take(1);
	auto code = r.read_le(2);
	if (!r.data.empty() && r.data.front() == '#') {
	       r.take(SQLSTATE_FIELD_SIZE); // SQLSTATE
	}
	return r.data.empty() ? "MySQL error " + std::to_string(code) : std::string(r.data);
}

status_packet ok(reader r) {
	if (r.read_byte() != PACKET_OK) {
	       throw protocol_error("Expected MySQL OK packet");
	}
	status_packet s;
	s.affected = r.length();
	s.insert_id = r.length();
	s.status = r.read_le(2);
	r.take(2); // warnings
	return s;
}

bool eof(std::string_view p) {
	return p.size() == EOF_PACKET_SIZE && static_cast<uint8_t>(p.front()) == PACKET_EOF;
}

uint16_t eof_status(reader r) {
	if (!eof(r.data)) {
	       throw protocol_error("Expected MySQL EOF packet");
	}
	r.take(3);
	return r.read_le(2);
}

column read_column(reader r) {
	for (int i = 0; i < 4; ++i) {
	       r.read_string();
	}
	column c;
	c.name = r.read_string();
	r.read_string();
	if (r.length() != COLUMN_FIXED_FIELDS_SIZE) {
	       throw protocol_error("Invalid MySQL column definition");
	}
	r.take(2);
	c.width = r.read_le(4);
	c.type = r.read_byte();
	c.flags = r.read_le(2);
	c.decimals = r.read_byte();
	r.take(2);
	r.end();
	return c;
}

/**
 * @brief Format a floating-point result with its declared decimal precision
 * @tparam T Floating-point type
 * @param v Value to format
 * @param decimals Decimal precision from the column metadata
 * @return String representation of the value
 */
template<typename T>
static std::string floating(T v, unsigned decimals) {
	char buf[512];
	auto result = decimals <= MAX_DECIMAL_PRECISION ? std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, decimals) : std::to_chars(buf, buf + sizeof(buf), v);
	if (result.ec != std::errc{}) {
	       throw protocol_error("Cannot format MySQL floating-point value");
	}
	return {buf, result.ptr};
}

/**
 * @brief Decode a binary DATE, TIME, DATETIME or TIMESTAMP field
 * @param r Row reader positioned at the field
 * @param c Column metadata, including temporal type and fractional precision
 * @return Formatted temporal value
 */
static std::string temporal(reader& r, const column& c) {
	auto n = r.read_byte();
	reader t{r.take(n)};
	unsigned year = 0;
	unsigned month = 0;
	unsigned day = 0;
	unsigned hour = 0;
	unsigned minute = 0;
	unsigned second = 0;
	unsigned micro = 0;
	bool negative = false;
	bool time = c.type == MYSQL_TYPE_TIME;
	bool date = c.type == MYSQL_TYPE_DATE || c.type == MYSQL_TYPE_NEWDATE;
	if (time) {
	       if (n != 0 && n != TIME_PAYLOAD_SIZE && n != TIME_FRACTIONAL_PAYLOAD_SIZE) {
		      throw protocol_error("Invalid MySQL TIME value");
	       }
	       if (n) {
		      negative = t.read_byte() != 0;
		      auto days = t.read_le(4);
		      if (days > MAX_TIME_DAYS) {
			     throw protocol_error("Invalid MySQL TIME days");
		      }
		      hour = static_cast<unsigned>(days * 24 + t.read_byte());
		      minute = t.read_byte();
		      second = t.read_byte();
		      if (n == TIME_FRACTIONAL_PAYLOAD_SIZE) {
			     micro = t.read_le(4);
		      }
	       }
	} else {
	       if ((date && n != 0 && n != DATE_PAYLOAD_SIZE) || (!date && n != 0 && n != DATE_PAYLOAD_SIZE && n != DATETIME_PAYLOAD_SIZE && n != DATETIME_FRACTIONAL_PAYLOAD_SIZE)) {
		      throw protocol_error("Invalid MySQL date/time value");
	       }
	       if (n) {
		      year = t.read_le(2);
		      month = t.read_byte();
		      day = t.read_byte();
		      if (n >= DATETIME_PAYLOAD_SIZE) {
			     hour = t.read_byte();
			     minute = t.read_byte();
			     second = t.read_byte();
		      }
		      if (n == DATETIME_FRACTIONAL_PAYLOAD_SIZE) {
			     micro = t.read_le(4);
		      }
	       }
	}
	char buf[80];
	if (time) {
	       std::snprintf(buf, sizeof(buf), "%s%02u:%02u:%02u", negative ? "-" : "", hour, minute, second);
	} else if (date) {
	       std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u", year, month, day);
	} else {
	       std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u", year, month, day, hour, minute, second);
	}
	std::string value(buf);
	if (!date && c.decimals && c.decimals <= MAX_FRACTIONAL_DIGITS) {
	       if (micro > MAX_FRACTIONAL_SECONDS) {
		      throw protocol_error("Invalid MySQL fractional seconds");
	       }
	       std::snprintf(buf, sizeof(buf), ".%06u", micro);
	       value.append(buf, c.decimals + 1);
	}
	return value;
}

/**
 * @brief Decode a single non-NULL binary protocol field into a string
 * @param r Row reader positioned at the field
 * @param c Column metadata used to select the decoding method
 * @return String representation of the value
 */
static std::string binary_value(reader& r, const column& c) {
	bool u = c.flags & unsigned_flag;
	switch (c.type) {
	       case MYSQL_TYPE_TINY: {
		      auto v = static_cast<uint8_t>(r.read_le(1));
		      return u ? std::to_string(v) : std::to_string(std::bit_cast<int8_t>(v));
	       }
	       case MYSQL_TYPE_SHORT:
	       case MYSQL_TYPE_YEAR: {
		      auto v = static_cast<uint16_t>(r.read_le(2));
		      return u || c.type == MYSQL_TYPE_YEAR ? std::to_string(v) : std::to_string(std::bit_cast<int16_t>(v));
	       }
	       case MYSQL_TYPE_LONG:
	       case MYSQL_TYPE_INT24: {
		      auto v = static_cast<uint32_t>(r.read_le(4));
		      return u ? std::to_string(v) : std::to_string(std::bit_cast<int32_t>(v));
	       }
	       case MYSQL_TYPE_LONGLONG: {
		      auto v = r.read_le(8);
		      return u ? std::to_string(v) : std::to_string(std::bit_cast<int64_t>(v));
	       }
	       case MYSQL_TYPE_FLOAT:
		      return floating(std::bit_cast<float>(static_cast<uint32_t>(r.read_le(4))), c.decimals);
	       case MYSQL_TYPE_DOUBLE:
		      return floating(std::bit_cast<double>(r.read_le(8)), c.decimals);
	       case MYSQL_TYPE_NULL:
		      return {};
	       case MYSQL_TYPE_TIMESTAMP:
	       case MYSQL_TYPE_DATE:
	       case MYSQL_TYPE_TIME:
	       case MYSQL_TYPE_DATETIME:
	       case MYSQL_TYPE_NEWDATE:
		      return temporal(r, c);
	       case MYSQL_TYPE_DECIMAL:
	       case MYSQL_TYPE_VARCHAR:
	       case MYSQL_TYPE_BIT:
	       case MYSQL_TYPE_JSON:
	       case MYSQL_TYPE_NEWDECIMAL:
	       case MYSQL_TYPE_ENUM:
	       case MYSQL_TYPE_SET:
	       case MYSQL_TYPE_TINY_BLOB:
	       case MYSQL_TYPE_MEDIUM_BLOB:
	       case MYSQL_TYPE_LONG_BLOB:
	       case MYSQL_TYPE_BLOB:
	       case MYSQL_TYPE_VAR_STRING:
	       case MYSQL_TYPE_STRING:
	       case MYSQL_TYPE_GEOMETRY:
		      return std::string(r.read_string());
	       default:
		      throw protocol_error("Unsupported MySQL column type " + std::to_string(c.type));
	}
}

void read_row(reader r, const std::vector<column>& columns, bool binary, const std::function<void(const column&, std::string)>& field) {
	if (binary) {
	       if (r.read_byte() != BINARY_ROW_HEADER) {
		      throw protocol_error("Invalid MySQL binary row");
	       }
	       auto bitmap = r.take((columns.size() + BINARY_NULL_BITMAP_OFFSET + 7) / 8);
	       for (size_t i = 0; i < columns.size(); ++i) {
		      bool null = static_cast<uint8_t>(bitmap[(i + BINARY_NULL_BITMAP_OFFSET) / 8]) & (1 << ((i + BINARY_NULL_BITMAP_OFFSET) % 8));
		      field(columns[i], null ? std::string{} : binary_value(r, columns[i]));
	       }
	} else {
	       for (const auto& c : columns) {
		      auto first = r.read_byte();
		      field(c, first == LENENC_NULL ? std::string{} : std::string(r.read_string(first)));
	       }
	}
	r.end();
}

std::string execute(uint32_t id, const std::vector<std::string>& values) {
	std::string p(1, static_cast<char>(COM_STMT_EXECUTE));
	le(p, id, 4);
	p += static_cast<char>(CURSOR_TYPE_NO_CURSOR);
	le(p, 1, 4);
	if (!values.empty()) {
	       p.append((values.size() + 7) / 8, '\0');
	       p += static_cast<char>(NEW_PARAMS_BOUND);
	       for (size_t i = 0; i < values.size(); ++i) {
		      p += static_cast<char>(MYSQL_TYPE_VAR_STRING);
		      p += '\0';
	       }
	       for (const auto& v : values) {
		      string(p, v);
	       }
	}
	return p;
}

}
