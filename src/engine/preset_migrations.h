/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "juce_engine.h"
#include "json/json.h"

#include <string>
#include <vector>

using json = nlohmann::json;

// Upgrades presets saved by older versions to the current format (S6/F3). Also hosts the
// version comparison and buffer re-encoding helpers that wavetable migrations use.
class PresetMigrations {
  public:
    // File-format version stamped into presets ("synth_version"), wavetables ("version")
    // and skins, and what loading compares them against. Frozen at the last upstream
    // format so the product version can change without re-running old migrations on
    // Modulith's own files (D-010). Preset format v2 adds an explicit "format" field.
    static constexpr const char* kFormatVersion = "1.0.6";
    static constexpr int kFormatVersionNumber = 0x10006; // same, as skins store it

    // Preset structure version (D-010, S8): 1 = classic fixed slots (no "format" key),
    // 2 = hybrid: effect rack as "modules" + "lanes", everything else v1-style.
    static constexpr int kPresetFormat = 2;

    // What a migration step reads and writes: the preset's settings, plus the
    // modulations, sample and wavetables taken out of them before the first step.
    struct State {
        json settings;
        json modulations;
        json sample;
        json wavetables;
    };

    struct Step {
        const char* version; // applies to presets older than this (plus any extra condition)
        const char* name;
        bool (*applies)(const std::string& preset_version, const json& settings);
        void (*apply)(State& state);
    };

    // Ordered oldest first.
    static const std::vector<Step>& steps();

    // Runs every applicable step on a full preset (with "synth_version" and "settings").
    static json migrate(json state);

    static void convertBufferToPcm(json& data, const std::string& field);
    static void convertPcmToFloatBuffer(json& data, const std::string& field);
    static int compareFeatureVersionStrings(String a, String b);
    static int compareVersionStrings(String a, String b);

  private:
    PresetMigrations() = delete;
};
