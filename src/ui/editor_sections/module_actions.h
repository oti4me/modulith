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

#pragma once

#include "juce_ui.h"
#include "synth_section.h"

#include <memory>
#include <string>

class SynthBase;

// Copy / paste / save / load of one module's settings (S13), shared by the effects list
// and the MODULES tab. Copy and paste use the system clipboard (so settings travel between
// patches and plugin instances); presets are .modulithmodule files in the user "Modules"
// folder.
class ModuleActions {
  public:
    enum {
      kCopy,
      kPaste,
      kSave,
      kLoad,
      kNumActions
    };
    static constexpr const char* kExtension = "modulithmodule";

    // Adds the four items with ids base .. base + 3.
    static void addMenuItems(PopupItems& options, int base);
    // Runs the action for a menu result; false if the result is not one of ours.
    static bool handle(int result, int base, SynthBase* synth, const std::string& id,
                       std::unique_ptr<FileChooser>& chooser);
};
