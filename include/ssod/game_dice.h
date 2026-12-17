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

/**
 * @brief Uniform distribution between first and last inclusive.
 *
 * Uses OpenSSL's cryptographically secure random number generator
 * with rejection sampling to eliminate modulo bias.
 *
 * There is no srand() here, this is pretty much as good as you'd
 * find in a casino inside a blackjack machine.
 * I take my randomness seriously.
 *
 * If random number generation fails, a critical error is logged
 * and the lowest permitted value is returned.
 *
 * @param first Lowest permitted number.
 * @param last Highest permitted number.
 * @return Random integer between first and last inclusive.
 */
int d_random(int first, int last);

/**
 * @brief Roll a single six-sided die (D6).
 *
 * @return Uniformly distributed integer between 1 and 6 inclusive.
 */
int dice();

/**
 * @brief Roll a single twelve-sided die (D12).
 *
 * @return Uniformly distributed integer between 1 and 12 inclusive.
 */
int d12();

/**
 * @brief Roll two independent six-sided dice (2D6).
 *
 * Unlike a single die, the combined result follows a triangular
 * probability distribution, with seven being the most likely outcome.
 *
 * @return Sum of both dice, between 2 and 12 inclusive.
 */
int twodice();