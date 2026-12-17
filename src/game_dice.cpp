#include <ssod/game_dice.h>
#include <openssl/rand.h>
#include <cstdint>
#include <dpp/misc-enum.h>

#include "ssod/ssod.h"

int d_random(int first, int last) {
	const uint64_t range = static_cast<int64_t>(last) - first + 1;
	const uint64_t limit = (uint64_t{1} << 32) / range * range;
	uint32_t value;

	do {
		if (RAND_bytes(reinterpret_cast<unsigned char*>(&value), sizeof(value)) != 1) {
			get_bot().log(dpp::ll_critical, "OpenSSL random number generation failed!");
			return first;
		}
	} while (value >= limit);

	return static_cast<int>(static_cast<int64_t>(first) + (value % range));
}

int dice() {
	return d_random(1, 6);
}

int d12() {
	return d_random(1, 12);
}

int twodice() {
	return dice() + dice();
}