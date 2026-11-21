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

#include <map>
#include <string>

using json = nlohmann::json;

class SynthBase;

// Synth state <-> preset JSON (S6/F3, from upstream LoadSave). Loading runs
// PresetMigrations first for presets saved by older versions.
class PresetSerializer {
  public:
    enum PresetStyle {
      kBass,
      kLead,
      kKeys,
      kPad,
      kPercussion,
      kSequence,
      kExperimental,
      kSfx,
      kTemplate,
      kNumPresetStyles
    };

    static const int kMaxCommentLength = 500;

    static json stateToJson(SynthBase* synth, const CriticalSection& critical_section);
    static void loadControls(SynthBase* synth, const json& data);
    static void loadModulations(SynthBase* synth, const json& modulations);
    static void loadSample(SynthBase* synth, const json& sample);
    static void loadWavetables(SynthBase* synth, const json& wavetables);
    static void loadLfos(SynthBase* synth, const json& lfos);
    static void loadSaveState(std::map<std::string, String>& save_info, json data);
    static void initSaveInfo(std::map<std::string, String>& save_info);
    static bool jsonToState(SynthBase* synth, std::map<std::string, String>& save_info, json state);
    static String getAuthorFromFile(const File& file);
    static String getStyleFromFile(const File& file);
    static std::string getAuthor(json file);
    static std::string getLicense(json state);

  private:
    PresetSerializer() = delete;
};
