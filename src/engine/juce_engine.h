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

// The JUCE modules the engine layer uses (S6/F4). Replaces the JuceHeader.h that
// juce_generate_juce_header() used to generate per target. UI code includes juce_ui.h.

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>

// Optional: render-to-image support in SynthBase when the target has the graphics module.
#if JUCE_MODULE_AVAILABLE_juce_graphics
#include <juce_graphics/juce_graphics.h>
#endif

#if JUCE_TARGET_HAS_BINARY_DATA
#include "BinaryData.h"
#endif

// The code still uses JUCE names unqualified. Qualify file by file (F4 follow-up), then
// remove this.
using namespace juce;

// Per-target product name and version (from CMake: modulith_configure_target()).
namespace ProjectInfo {
  const char* const projectName = MODULITH_PROJECT_NAME;
  const char* const companyName = "Modulith";
  const char* const versionString = MODULITH_VERSION_STRING;
  const int versionNumber = MODULITH_VERSION_NUMBER;
} // namespace ProjectInfo
