/* Copyright 2026 Modulith contributors
 *
 * Modulith is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Modulith is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Modulith.  If not, see <http://www.gnu.org/licenses/>.
 */

// Modulith's own six-operator voices: three banks of 32, written here (fm6_banks.cpp). They
// are what Twist's three six-operator models play, the FM6 generator's built-in banks, and
// the source of the factory presets built on six-operator FM.

#pragma once

#include "dx7.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace modulith::fm6 {
  constexpr int kFactoryBanks = 3;
  constexpr int kBankVoices = 32;

  // "Basses & Synths", "Keys, Plucks & Mallets", "Organs, Orchestra & Pads".
  const char* factoryBankName(int bank);
  // A voice in the engine's unpacked layout (operator switches all on).
  const std::array<uint8_t, kPatchSize>& factoryVoice(int bank, int index);
  // What the audition plays it: "bass", "lead", "keys", "pluck" or "pad".
  const char* factoryVoicePhrase(int bank, int index);
  // A bank as a bulk dump's 32 packed voices (4096 bytes).
  const uint8_t* factoryBankPacked(int bank);
  // A voice by its ten-character name (trailing spaces ignored), if one is called that.
  std::optional<std::array<uint8_t, kPatchSize>> factoryVoiceNamed(const std::string& name);
} // namespace modulith::fm6
