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

// Modulith FX's factory presets: ours, made here from our own effects, tables and shapes.
// They are written into the FX Presets folder (under Factory) the first time the plugin opens,
// and are the user's to change or delete from then on.

#pragma once

#include "juce_engine.h"
#include "patch.h"

#include <string>
#include <vector>

namespace modulith::patch {
  struct FxPreset {
      std::string folder; // "Space", "Character", "Motion", "Parallel", "Master"
      Patch patch;
  };

  const std::vector<FxPreset>& factoryFxPresets();

  // Writes the factory presets under `root`/Factory unless that folder is already there (so
  // what the user deleted or changed stays so). Returns how many were written.
  int installFactoryFxPresets(const juce::File& root);
} // namespace modulith::patch
