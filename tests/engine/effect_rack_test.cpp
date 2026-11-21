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

// FX rack structural edits through SynthBase (S8/M1 step 2): numbered instances, their
// parameters, and add / duplicate / move / remove; preset format v2 save/load (step 3).

#include <catch2/catch_test_macros.hpp>

#include "effect_rack.h"
#include "juce_engine.h"
#include "preset_migrations.h"
#include "preset_serializer.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_oscillator.h"
#include "synth_parameters.h"
#include "utils.h"

#include <map>
#include <vector>

using namespace modulith;

namespace {
  // Every synth built in one process otherwise gets different random seeds (unison phase,
  // noise), which would make renders differ for reasons unrelated to the rack. Base classes
  // are constructed in declaration order, so the seed is reset before HeadlessSynth.
  struct SeedReset {
      SeedReset() {
        RandomValues::instance();
        utils::RandomGenerator::next_seed_ = 0;
      }
  };
  struct SeededSynth : SeedReset, HeadlessSynth {
      // Modulation edits are queued for the audio callback; renderLeft() drives the engine
      // directly, so apply them by hand.
      void applyModulationChanges() { processModulationChanges(); }
  };

  std::vector<float> renderLeft(SynthBase& synth, int blocks = 200) {
    SoundEngine* engine = synth.getEngine();
    engine->setSampleRate(kDefaultSampleRate);
    engine->updateAllModulationSwitches();
    for (int i = 0; i < 40; ++i)
      engine->process(kMaxBufferSize);
    engine->noteOn(48, 0.8f, 0, 0);
    std::vector<float> left;
    const mono_float* output = reinterpret_cast<const mono_float*>(engine->output(0)->buffer);
    for (int block = 0; block < blocks; ++block) {
      engine->process(kMaxBufferSize);
      for (int i = 0; i < kMaxBufferSize; ++i)
        left.push_back(output[poly_float::kSize * i]);
    }
    return left;
  }

  std::vector<std::string> orderIds(SynthBase& synth) {
    EffectRack* rack = synth.getEngine()->getEffectRack();
    std::vector<std::string> ids;
    for (int index : rack->order())
      ids.push_back(rack->instances()[index].id);
    return ids;
  }

  int countControls(SynthBase& synth, const std::string& prefix) {
    int count = 0;
    for (auto& control : synth.getControls()) {
      if (control.first.compare(0, prefix.size(), prefix) == 0)
        count++;
    }
    return count;
  }
} // namespace

TEST_CASE("Instance parameter names resolve to the classic details", "[effects]") {
  std::string classic;
  int instance = 0;
  REQUIRE(ParameterRegistry::splitInstanceName("chorus_2_delay_1", classic, instance));
  CHECK(classic == "chorus_delay_1");
  CHECK(instance == 2);
  REQUIRE(ParameterRegistry::splitInstanceName("filter_fx_3_cutoff", classic, instance));
  CHECK(classic == "filter_fx_cutoff");
  CHECK_FALSE(ParameterRegistry::splitInstanceName("chorus_delay_1", classic, instance));
  CHECK_FALSE(ParameterRegistry::splitInstanceName("filter_1_cutoff", classic, instance));
  CHECK_FALSE(ParameterRegistry::splitInstanceName("chorus_1_mix", classic, instance));

  const ParameterRegistry& registry = ParameterRegistry::classic();
  CHECK(registry.isParameter("reverb_4_decay_time"));
  const ValueDetails& details = registry.getDetails("reverb_4_decay_time");
  CHECK(details.name == "reverb_4_decay_time");
  CHECK(details.max == registry.getDetails("reverb_decay_time").max);
  CHECK(details.default_value == registry.getDetails("reverb_decay_time").default_value);
  CHECK(&details == &registry.getDetails("reverb_4_decay_time")); // stable
}

TEST_CASE("Adding an effect creates a numbered instance with classic defaults", "[effects]") {
  HeadlessSynth synth;
  std::string id = synth.addEffect(constants::kChorus);
  CHECK(id == "chorus_2");
  CHECK(synth.addEffect(constants::kChorus) == "chorus_3");

  CHECK(countControls(synth, "chorus_2_") == countControls(synth, "chorus_") - 2 * countControls(synth, "chorus_2_"));
  for (auto& control : synth.getControls()) {
    if (control.first.compare(0, 9, "chorus_2_") != 0)
      continue;
    std::string classic = "chorus_" + control.first.substr(9);
    REQUIRE(synth.getControls().count(classic));
    CHECK(control.second->value() == ParameterRegistry::classic().getDetails(classic).default_value);
  }
  CHECK(synth.getControls()["chorus_2_on"]->value() == 0.0f);
  std::vector<std::string> expected = { "chorus",  "compressor", "delay",  "distortion", "eq",      "filter_fx",
                                        "flanger", "phaser",     "reverb", "chorus_2",   "chorus_3" };
  CHECK(orderIds(synth) == expected);
}

TEST_CASE("A second instance changes the sound; removing it restores it exactly", "[effects]") {
  std::vector<float> classic_only;
  {
    SeededSynth synth;
    synth.getControls()["chorus_on"]->set(1.0f);
    classic_only = renderLeft(synth);
  }
  {
    SeededSynth synth;
    synth.getControls()["chorus_on"]->set(1.0f);
    std::string id = synth.addEffect(constants::kChorus);
    synth.getControls()[id + "_on"]->set(1.0f);
    synth.getControls()[id + "_dry_wet"]->set(1.0f);
    CHECK(renderLeft(synth) != classic_only);
  }
  {
    SeededSynth synth;
    synth.getControls()["chorus_on"]->set(1.0f);
    std::string id = synth.addEffect(constants::kChorus);
    synth.getControls()[id + "_on"]->set(1.0f);
    REQUIRE(synth.removeEffect(id));
    CHECK(synth.getControls().count(id + "_on") == 0);
    CHECK(countControls(synth, id + "_") == 0);
    CHECK(renderLeft(synth) == classic_only);
  }
}

TEST_CASE("Duplicating copies settings and places the copy after the source", "[effects]") {
  HeadlessSynth synth;
  synth.getControls()["delay_on"]->set(1.0f);
  synth.getControls()["delay_feedback"]->set(0.77f);
  synth.getControls()["delay_style"]->set(2.0f);
  std::string id = synth.duplicateEffect("delay");
  CHECK(id == "delay_2");
  CHECK(synth.getControls()["delay_2_on"]->value() == 1.0f);
  CHECK(synth.getControls()["delay_2_feedback"]->value() == 0.77f);
  CHECK(synth.getControls()["delay_2_style"]->value() == 2.0f);
  std::vector<std::string> order = orderIds(synth);
  CHECK(order[2] == "delay");
  CHECK(order[3] == "delay_2");
}

TEST_CASE("Moving an effect reorders processing and changes the sound", "[effects]") {
  auto setUp = [](SynthBase& synth) {
    synth.getControls()["distortion_on"]->set(1.0f);
    synth.getControls()["distortion_drive"]->set(20.0f);
    synth.getControls()["reverb_on"]->set(1.0f);
  };
  SeededSynth before;
  setUp(before);
  std::vector<float> reverb_after = renderLeft(before);

  SeededSynth after;
  setUp(after);
  REQUIRE(after.moveEffect("reverb", 0));
  CHECK(orderIds(after).front() == "reverb");
  CHECK_FALSE(after.getEngine()->getEffectRack()->usesLegacyOrder());
  CHECK(renderLeft(after) != reverb_after);
}

TEST_CASE("Removing the classic instance hands its role to the next one", "[effects]") {
  HeadlessSynth synth;
  std::string id = synth.addEffect(constants::kReverb);
  REQUIRE(synth.connectModulation("lfo_1", "reverb_dry_wet"));
  REQUIRE(synth.getNumModulations("reverb_dry_wet") == 1);

  REQUIRE(synth.removeEffect("reverb"));
  CHECK(synth.getNumModulations("reverb_dry_wet") == 0);
  EffectRack* rack = synth.getEngine()->getEffectRack();
  CHECK(rack->getEffect(constants::kReverb) == rack->instances()[rack->findInstance(id)].module);
  CHECK_FALSE(synth.removeEffect("reverb"));
  CHECK(synth.moveEffect("missing", 0) == false);
}

namespace {
  bool loadJson(SynthBase& synth, const json& state) {
    std::map<std::string, String> save_info;
    synth.pauseProcessing(true);
    bool loaded = PresetSerializer::jsonToState(&synth, save_info, state);
    synth.pauseProcessing(false);
    return loaded;
  }

  void customRack(SynthBase& synth) {
    synth.getControls()["reverb_on"]->set(1.0f);
    std::string id = synth.addEffect(constants::kReverb);
    synth.getControls()[id + "_on"]->set(1.0f);
    synth.getControls()[id + "_size"]->set(0.9f);
    synth.moveEffect(id, 0);
    synth.removeEffect("flanger");
  }
} // namespace

TEST_CASE("Presets save the rack as format 2 modules and a lane", "[effects][preset]") {
  HeadlessSynth synth;
  customRack(synth);
  json state = PresetSerializer::stateToJson(&synth);
  CHECK(state["format"] == PresetMigrations::kPresetFormat);
  int effects = 0;
  for (const json& module : state["modules"])
    effects += module["type"].get<std::string>().compare(0, 3, "fx.") == 0 ? 1 : 0;
  REQUIRE(effects == 9);
  REQUIRE(state["lanes"].size() == 1);
  CHECK(state["lanes"][0]["id"] == "master");
  const json& chain = state["lanes"][0]["chain"];
  REQUIRE(chain.size() == 9);
  CHECK(chain[0] == "reverb_2");
  bool has_flanger = false;
  for (const json& module : state["modules"]) {
    has_flanger = has_flanger || module["id"] == "flanger";
    if (module["id"] == "reverb_2")
      CHECK(module["type"] == "fx.reverb");
  }
  CHECK_FALSE(has_flanger);
  // Full v2: values live with their module.
  for (const json& module : state["modules"]) {
    if (module["id"] == "reverb_2")
      CHECK(module["params"]["size"] == 0.9f);
  }
  CHECK(state["settings"].count("reverb_2_size") == 0);
}

TEST_CASE("A format 2 preset restores the rack and renders identically", "[effects][preset]") {
  SeededSynth original;
  customRack(original);
  json state = PresetSerializer::stateToJson(&original);
  std::vector<std::string> order = orderIds(original);
  std::vector<float> expected = renderLeft(original);

  SeededSynth loaded;
  REQUIRE(loadJson(loaded, state));
  CHECK(orderIds(loaded) == order);
  CHECK_FALSE(loaded.getEngine()->getEffectRack()->usesLegacyOrder());
  CHECK(loaded.getControls().count("flanger_on") == 0);
  CHECK(loaded.getControls()["reverb_2_size"]->value() == 0.9f);
  CHECK(PresetSerializer::stateToJson(&loaded) == state);
  CHECK(renderLeft(loaded) == expected);
}

TEST_CASE("Format 1 presets and Init give the classic rack", "[effects][preset]") {
  SeededSynth classic;
  classic.getControls()["reverb_on"]->set(1.0f);
  json v1 = PresetSerializer::stateToJson(&classic);
  PresetSerializer::flattenControls(v1);
  v1.erase("format");
  v1.erase("modules");
  v1.erase("lanes");
  std::vector<float> expected = renderLeft(classic);

  SeededSynth synth;
  customRack(synth);
  REQUIRE(loadJson(synth, v1));
  EffectRack* rack = synth.getEngine()->getEffectRack();
  CHECK(rack->instances().size() == constants::kNumEffects);
  CHECK(rack->usesLegacyOrder());
  CHECK(synth.getControls().count("reverb_2_on") == 0);
  CHECK(synth.getControls().count("flanger_on") == 1);
  CHECK(renderLeft(synth) == expected);

  customRack(synth);
  synth.loadInitPreset();
  CHECK(rack->instances().size() == constants::kNumEffects);
  CHECK(rack->usesLegacyOrder());
  CHECK(synth.getControls().count("reverb_2_on") == 0);
}

TEST_CASE("Presets from a newer format are rejected", "[effects][preset]") {
  HeadlessSynth synth;
  json state = PresetSerializer::stateToJson(&synth);
  state["format"] = PresetMigrations::kPresetFormat + 1;
  CHECK_FALSE(loadJson(synth, state));
}

TEST_CASE("Numbered instances can be modulated and change the sound", "[effects]") {
  auto setUp = [](SynthBase& synth) {
    std::string id = synth.addEffect(constants::kChorus);
    synth.getControls()[id + "_on"]->set(1.0f);
    synth.getControls()[id + "_dry_wet"]->set(0.0f);
    return id;
  };
  SeededSynth dry;
  setUp(dry);
  std::vector<float> unmodulated = renderLeft(dry);

  SeededSynth modulated;
  std::string id = setUp(modulated);
  REQUIRE(modulated.connectModulation("macro_control_1", id + "_dry_wet"));
  modulated.applyModulationChanges();
  CHECK(modulated.getNumModulations(id + "_dry_wet") == 1);
  modulated.getControls()["macro_control_1"]->set(1.0f);
  modulated.getControls()["modulation_1_amount"]->set(1.0f);
  CHECK(renderLeft(modulated) != unmodulated);

  REQUIRE(modulated.removeEffect(id));
  modulated.applyModulationChanges();
  CHECK(modulated.getNumModulations(id + "_dry_wet") == 0);
}

TEST_CASE("Host parameters follow the first instance of their effect type", "[effects][automation]") {
  HeadlessSynth synth;
  CHECK(synth.hostParameterTarget("chorus_dry_wet") == "chorus_dry_wet");
  CHECK(synth.hostParameterTarget("osc_1_level") == "osc_1_level");

  std::string second = synth.addEffect(constants::kChorus);
  std::string third = synth.addEffect(constants::kChorus);
  CHECK(synth.hostParameterTarget("chorus_dry_wet") == "chorus_dry_wet");

  // Classic instance removed: the first remaining chorus in rack order takes over.
  REQUIRE(synth.moveEffect(third, 0));
  REQUIRE(synth.removeEffect("chorus"));
  CHECK(synth.hostParameterTarget("chorus_dry_wet") == third + "_dry_wet");
  CHECK(synth.hostParameterTarget("chorus_on") == third + "_on");
  REQUIRE(synth.moveEffect(second, 0));
  CHECK(synth.hostParameterTarget("chorus_dry_wet") == second + "_dry_wet");

  // No chorus left: the parameter drives nothing.
  REQUIRE(synth.removeEffect(second));
  REQUIRE(synth.removeEffect(third));
  CHECK(synth.hostParameterTarget("chorus_dry_wet").empty());

  // Init restores the classic rack and the classic targets.
  synth.loadInitPreset();
  CHECK(synth.hostParameterTarget("chorus_dry_wet") == "chorus_dry_wet");
}

TEST_CASE("A legacy effect order is saved before any audio runs", "[effects][preset]") {
  HeadlessSynth synth;
  int order[constants::kNumEffects] = { 8, 3, 0, 1, 2, 4, 5, 6, 7 }; // reverb, distortion, chorus, ...
  synth.getControls()["effect_chain_order"]->set(utils::encodeOrderToFloat(order, constants::kNumEffects));
  REQUIRE(synth.getEngine()->getEffectRack()->usesLegacyOrder());

  std::vector<std::string> ids = synth.effectOrderIds();
  REQUIRE(ids.size() == constants::kNumEffects);
  CHECK(ids[0] == "reverb");
  CHECK(ids[1] == "distortion");
  CHECK(ids[2] == "chorus");

  json state = PresetSerializer::stateToJson(&synth);
  CHECK(state["lanes"][0]["chain"][0] == "reverb");
  CHECK(state["lanes"][0]["chain"][1] == "distortion");
}
