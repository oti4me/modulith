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

// Patch model, "<id>.<param>" addressing and full preset v2 (S9).

#include <catch2/catch_test_macros.hpp>

#include "juce_engine.h"
#include "module_registry.h"
#include "patch_model.h"
#include "preset_serializer.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_oscillator.h"
#include "utils.h"

#include <map>
#include <set>

using namespace modulith;

namespace {
  struct SeedReset {
      SeedReset() {
        RandomValues::instance();
        utils::RandomGenerator::next_seed_ = 0;
      }
  };
  struct SeededSynth : SeedReset, HeadlessSynth { };

  std::vector<float> render(SynthBase& synth) {
    SoundEngine* engine = synth.getEngine();
    engine->setSampleRate(kDefaultSampleRate);
    engine->updateAllModulationSwitches();
    engine->noteOn(52, 0.8f, 0, 0);
    std::vector<float> left;
    const mono_float* output = reinterpret_cast<const mono_float*>(engine->output(0)->buffer);
    for (int block = 0; block < 120; ++block) {
      engine->process(kMaxBufferSize);
      for (int i = 0; i < kMaxBufferSize; ++i)
        left.push_back(output[poly_float::kSize * i]);
    }
    return left;
  }

  bool loadJson(SynthBase& synth, const json& state) {
    std::map<std::string, String> save_info;
    synth.pauseProcessing(true);
    bool loaded = PresetSerializer::jsonToState(&synth, save_info, state);
    synth.pauseProcessing(false);
    return loaded;
  }
} // namespace

TEST_CASE("The registry describes every module type once", "[patch]") {
  const ModuleRegistry& registry = ModuleRegistry::instance();
  std::set<std::string> ids;
  for (const ModuleType& type : registry.types())
    CHECK(ids.insert(type.id).second);
  for (int i = 0; i < constants::kNumEffects; ++i) {
    const ModuleType* type = registry.effectType(static_cast<constants::Effect>(i));
    REQUIRE(type != nullptr);
    CHECK(type->dynamic);
    CHECK(type->create != nullptr);
  }
  CHECK(registry.find("gen.wavetable")->classic_instances == kNumOscillators);
  CHECK(registry.find("nope") == nullptr);
}

TEST_CASE("Every control has a unique <id>.<param> address", "[patch]") {
  HeadlessSynth synth;
  synth.addEffect(constants::kReverb);
  synth.addEffect(constants::kChorus);
  PatchModel patch = PatchModel::fromSynth(&synth);

  std::set<std::string> addresses;
  for (auto& control : synth.getControls()) {
    std::string address = patch.addressOf(control.first);
    CHECK(address.find('.') != std::string::npos);
    CHECK(addresses.insert(address).second);
    CHECK(PatchModel::controlFor(address) == control.first);
  }
  CHECK(patch.addressOf("osc_1_level") == "osc_1.level");
  CHECK(patch.addressOf("chorus_2_dry_wet") == "chorus_2.dry_wet");
  CHECK(patch.addressOf("chorus_dry_wet") == "chorus.dry_wet");
  CHECK(patch.addressOf("filter_fx_cutoff") == "filter_fx.cutoff");
  CHECK(patch.addressOf("filter_1_cutoff") == "filter_1.cutoff");
  CHECK(patch.addressOf("modulation_3_amount") == "modulation_3.amount");
  CHECK(patch.addressOf("volume") == "synth.volume");
  CHECK(patch.find("reverb_2") != nullptr);
  CHECK(patch.find("reverb_2")->name == "Reverb 2");
}

TEST_CASE("Presets store values with their modules", "[patch][preset]") {
  HeadlessSynth synth;
  synth.getControls()["osc_2_level"]->set(0.25f);
  synth.getControls()["volume"]->set(0.5f);
  json state = PresetSerializer::stateToJson(&synth);

  std::map<std::string, json> modules;
  for (const json& module : state["modules"])
    modules[module["id"]] = module;
  REQUIRE(modules.count("osc_2"));
  CHECK(modules["osc_2"]["type"] == "gen.wavetable");
  CHECK(modules["osc_2"]["params"]["level"] == 0.25f);
  CHECK(modules.count("lfo_8"));
  CHECK(modules.count("reverb"));
  CHECK(state["globals"]["volume"] == 0.5f);
  CHECK(state["settings"].count("osc_2_level") == 0);
  CHECK(state["settings"].count("modulations") == 1);

  json flat = state;
  PresetSerializer::flattenControls(flat);
  CHECK(flat["settings"]["osc_2_level"] == 0.25f);
  CHECK(flat["settings"]["volume"] == 0.5f);
  CHECK(flat.count("globals") == 0);
}

TEST_CASE("A v1 preset converts to full v2 and renders identically", "[patch][preset]") {
  SeededSynth original;
  original.getControls()["osc_1_unison_voices"]->set(4.0f);
  original.getControls()["filter_1_on"]->set(1.0f);
  original.getControls()["filter_1_cutoff"]->set(40.0f);
  original.getControls()["chorus_on"]->set(1.0f);
  json v1 = PresetSerializer::stateToJson(&original);
  PresetSerializer::flattenControls(v1);
  v1.erase("format");
  v1.erase("modules");
  v1.erase("lanes");
  v1.erase("automation_slots");
  std::vector<float> expected = render(original);

  SeededSynth from_v1;
  REQUIRE(loadJson(from_v1, v1));
  json v2 = PresetSerializer::stateToJson(&from_v1);
  CHECK(v2.count("globals") == 1);

  SeededSynth from_v2;
  REQUIRE(loadJson(from_v2, v2));
  CHECK(PresetSerializer::stateToJson(&from_v2) == v2);
  CHECK(render(from_v2) == expected);
}
