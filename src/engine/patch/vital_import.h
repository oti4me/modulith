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

// Converts presets of the upstream synth (.vital files the user already has) into format 3
// patches. Conversion runs on the user's machine, from their own files; nothing upstream is
// shipped with Modulith (D-017).
//
// The upstream voice maps onto chains and a lane:
//   - Oscillators and the sampler are grouped by destination: a chain through Filter 1, one
//     through Filter 2, one straight to the effects, and one straight to the master ("direct
//     out"). Sources set to both filters run once, in a "Both Filters" chain with no output
//     that both filter chains take as input. Serial filter routing puts both filters in one
//     chain.
//   - Envelope 1, the upstream amplitude envelope, shapes every chain's output.
//   - The enabled effects become one lane, in the preset's effect order.
//   - LFOs, envelopes and random modulators that a modulation uses become modulators;
//     macros keep their names; modulations become routings (including routings that
//     modulate another routing's amount); wavetables, LFO shapes and the sample carry over.
//   - Parameters map by name: node parameter schemas are built from the same upstream table.
// Not carried over (reported in the notes): the amplitude curve and velocity tracking of the
// upstream amplitude stage, and modulation sources Modulith has no equivalent for.

#pragma once

#include "juce_engine.h"
#include "patch.h"

#include <functional>
#include <string>
#include <vector>

namespace modulith::patch {
  // Converts one upstream preset. `notes` lists what could not be carried over.
  bool importVitalPreset(const json& vital, Patch& patch, std::vector<std::string>* notes = nullptr,
                         std::string* error = nullptr);

  struct VitalImportSummary {
      int converted = 0;
      int skipped = 0; // up to date, or edited since it was imported
      std::vector<std::string> failures; // "<relative path>: <reason>"
  };

  // The upstream synth's user folder (~/Music/Vital), where its presets usually are.
  File defaultVitalFolder();

  // Converts every .vital file under `source` into `destination`, keeping subfolders (any
  // thread). Existing files are refreshed when an older importer wrote them and nobody has
  // saved them since; `replace_all` overwrites every existing file. `progress(done, total)`
  // returns false to stop.
  VitalImportSummary importVitalFolder(const File& source, const File& destination,
                                       const std::function<bool(int, int)>& progress = nullptr,
                                       bool replace_all = false);

  // Copies every wavetable under `source` into `destination` as .modtable files (any thread):
  // .vitaltable and .modtable files anywhere, and .wav files that sit in a folder whose path
  // names wavetables (so a pack's samples are not mistaken for them; a .wav is read as
  // 2048-sample frames). Subfolders are kept, without the "Wavetables" level itself. Files
  // already there are left alone unless `replace_all`.
  // Reads one .modtable or .vitaltable file (any age) as a current wavetable state, named
  // after the file.
  bool readWavetableFile(const File& file, json& state, std::string* error = nullptr);

  VitalImportSummary importWavetableFolder(const File& source, const File& destination, bool replace_all = false);
} // namespace modulith::patch
