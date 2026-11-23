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


// Converts patches of Surge XT (.fxp files the person already has, e.g. its installed
// library) into format 3 patches. Conversion runs on their machine, from their own files;
// no Surge XT patch is shipped with Modulith.
//
// A Surge XT patch is two "scenes", each three oscillators, a mixer, two filters with a
// waveshaper between them and an amp envelope, then effects. It maps like this:
//   - A scene becomes a generator: its unmuted oscillators (and noise, and ring modulation
//     as an extra driven source) are the sources; the filters and the waveshaper are
//     inserts, in series; the amp envelope is the generator's own envelope.
//   - Oscillator types map to the nearest generator (Classic and Modern to Analog, Sine,
//     Wavetable and Window to the wavetable oscillator with the patch's own table, FM2 and
//     FM3 to FM, String, Twist, Alias, S&H Noise to Noise, Audio In to Input).
//   - The filter envelope, the LFOs a modulation uses (step sequencers and MSEGs as drawn
//     LFO shapes) and the macros become modulators; modulations become routings.
//   - Each scene's insert effects are a lane; each send effect in use is a lane the scenes
//     also feed; the global effects go on the master. Airwindows effects carry over one to
//     one; the rest map to the nearest effect where there is one.
// The engines differ, so the result is close in kind, not identical. What has no equivalent
// is dropped and listed in the notes (and in the patch's comments).

#pragma once

#include "juce_engine.h"
#include "patch.h"
#include "vital_import.h"

#include <functional>
#include <string>
#include <vector>

namespace modulith::patch {
  // Converts one Surge XT patch from the bytes of its .fxp file. `notes` lists what could
  // not be carried over.
  bool importSurgePatch(const void* data, size_t size, Patch& patch, std::vector<std::string>* notes = nullptr,
                        std::string* error = nullptr);

  // Where Surge XT keeps its factory and third-party patches on this machine (a folder that
  // may not exist).
  File defaultSurgeFolder();

  // Converts every .fxp file under `source` into `destination`, keeping subfolders (any
  // thread), with the same rules as importVitalFolder for files that are already there.
  VitalImportSummary importSurgeFolder(const File& source, const File& destination,
                                       const std::function<bool(int, int)>& progress = nullptr,
                                       bool replace_all = false);
} // namespace modulith::patch
