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

// The six-operator generator's voice patch as module state, and voices read from SysEx files
// (the 32-voice bulk dump and the single-voice dump of six-operator Yamaha-format synths).
//
// State: {"voice": [156 numbers]} in the engine's unpacked order (operator 6 first, see
// fm6/dx7.h). Anything missing, short or out of range is mended, never refused.

#pragma once

#include "fm6/dx7.h"
#include "json/json.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace modulith::patch {
  using json = nlohmann::json;
  using Fm6Voice = std::array<uint8_t, fm6::kPatchSize>;

  Fm6Voice fm6VoiceFromState(const json& state);
  json fm6VoiceToState(const Fm6Voice& voice);
  // The voice's ten-character name, trailing spaces trimmed.
  std::string fm6VoiceName(const Fm6Voice& voice);
  void setFm6VoiceName(Fm6Voice& voice, const std::string& name);

  struct Fm6SysexResult {
      std::vector<Fm6Voice> voices;
      int bad_checksums = 0; // messages read anyway though their checksum was wrong
      std::string error; // empty when at least one voice was found
  };
  // Every voice in `data`: any number of bulk (32-voice) and single-voice messages, or a bare
  // 4096-byte bulk block without its header.
  Fm6SysexResult readFm6Sysex(const std::vector<uint8_t>& data);
  // A single-voice dump message (163 bytes) for `voice`, on MIDI channel 1.
  std::vector<uint8_t> writeFm6SingleVoice(const Fm6Voice& voice);
} // namespace modulith::patch
