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

// Sampled instruments for the multisample generator, read from SFZ files: the regions' key
// and velocity ranges, tuning, levels, loops and round robin, with their audio.

#pragma once

#include "juce_engine.h"
#include "simple_generators.h"

#include <memory>
#include <string>

namespace modulith::patch {
  // Reads an SFZ file and the recordings it names. Returns null (and why) when nothing could
  // be loaded; `warning` says what was left out of an instrument that did load. Instruments
  // are cached while anything still plays them, so loading the same file again is free.
  std::shared_ptr<const MultisampleData> loadSfz(const juce::File& file, std::string* error = nullptr,
                                                 std::string* warning = nullptr);

  // The regions of an SFZ text, before any audio is read (for tests and the loader).
  struct SfzRegion {
      std::string sample; // relative to the SFZ file, with any default_path applied
      MultisampleData::Zone zone; // everything but the audio
      bool loop_stated = false;
  };
  std::vector<SfzRegion> parseSfz(const std::string& text);
} // namespace modulith::patch
