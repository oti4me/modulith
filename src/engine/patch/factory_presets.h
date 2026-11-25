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

// The synth's factory presets: ours, made here from our own generators, voices, tables and
// effects (no third-party sounds or patches). Written into the Presets folder under Factory as
// they are added (see installFactorySet), and the user's to change or delete from then on.

#pragma once

#include "juce_engine.h"
#include "patch.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace modulith::patch {
  struct SynthPreset {
      std::string folder; // "Electric Pianos", "Mallets & Bells", ...
      // What the audition plays: "keys", "bass", "lead", "pad" or "pluck".
      std::string phrase;
      Patch patch;
  };

  const std::vector<SynthPreset>& factorySynthPresets();

  // A plain patch playing one six-operator voice (no effects): for auditioning voices.
  Patch fm6VoicePatch(const std::array<uint8_t, 156>& voice, const std::string& name);

  // Writes any factory preset not written before under `root`/Factory. Returns how many.
  int installFactorySynthPresets(const juce::File& root);
} // namespace modulith::patch
