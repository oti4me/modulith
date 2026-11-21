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

// Effect lanes (S11): parallel effect chains beside the master chain.

#include <catch2/catch_test_macros.hpp>

#include "effect_rack.h"
#include "juce_engine.h"
#include "patch_model.h"
#include "preset_serializer.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_oscillator.h"
#include "utils.h"

#include <map>

using namespace modulith;

namespace {
  struct SeedReset {
      SeedReset() {
        RandomValues::instance();
        utils::RandomGenerator::next_seed_ = 0;
      }
  };
  struct SeededSynth : SeedReset, HeadlessSynth {
      void applyModulationChanges() { processModulationChanges(); }
  };

  std::vector<float> render(SynthBase& synth) {
    SoundEngine* engine = synth.getEngine();
    engine->setSampleRate(kDefaultSampleRate);
    engine->updateAllModulationSwitches();
    engine->noteOn(48, 0.8f, 0, 0);
    std::vector<float> left;
    const mono_float* output = reinterpret_cast<const mono_float*>(engine->output(0)->buffer);
    for (int block = 0; block < 200; ++block) {
      if (block == 120)
        engine->noteOff(48, 0.0f, 0, 0);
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

TEST_CASE("A lane has send, gain and mute controls", "[lanes]") {
  HeadlessSynth synth;
  std::string lane = synth.addLane();
  REQUIRE(lane == "lane_2");
  CHECK(synth.getControls().count("lane_2_send") == 1);
  CHECK(synth.getControls().count("lane_2_gain") == 1);
  CHECK(synth.getControls().count("lane_2_mute") == 1);
  CHECK(synth.laneIds() == std::vector<std::string>{ "lane_2" });
  CHECK(PatchModel::fromSynth(&synth).find("lane_2") != nullptr);
  CHECK(PatchModel::fromSynth(&synth).addressOf("lane_2_send") == "lane_2.send");
  int lanes = 1;
  while (!synth.addLane().empty())
    lanes++;
  CHECK(lanes == EffectRack::kMaxLanes);
}

TEST_CASE("Effect ids are unique across lanes", "[lanes]") {
  HeadlessSynth synth;
  std::string lane = synth.addLane();
  std::string in_lane = synth.addEffect(constants::kChorus, lane);
  CHECK(in_lane == "chorus_2"); // the master chain has "chorus"
  std::string in_master = synth.addEffect(constants::kChorus);
  CHECK(in_master == "chorus_3");
  CHECK(synth.laneOfEffect(in_lane) == lane);
  CHECK(synth.laneOfEffect(in_master) == "master");
  CHECK(synth.laneEffectIds(lane) == std::vector<std::string>{ in_lane });
  CHECK(synth.getControls().count(in_lane + "_dry_wet") == 1);
}

TEST_CASE("A lane adds its effects in parallel; muting it restores the dry sound", "[lanes]") {
  std::vector<float> plain;
  {
    SeededSynth synth;
    plain = render(synth);
  }
  {
    SeededSynth synth;
    std::string lane = synth.addLane();
    std::string reverb = synth.addEffect(constants::kReverb, lane);
    synth.getControls()[reverb + "_on"]->set(1.0f);
    synth.getControls()[reverb + "_dry_wet"]->set(1.0f);
    CHECK(render(synth) != plain);
  }
  {
    SeededSynth synth;
    std::string lane = synth.addLane();
    std::string reverb = synth.addEffect(constants::kReverb, lane);
    synth.getControls()[reverb + "_on"]->set(1.0f);
    synth.getControls()[lane + "_mute"]->set(1.0f);
    CHECK(render(synth) == plain);
  }
}

TEST_CASE("Removing a lane removes its effects and modulations into them", "[lanes]") {
  SeededSynth synth;
  std::string lane = synth.addLane();
  std::string delay = synth.addEffect(constants::kDelay, lane);
  REQUIRE(synth.connectModulation("lfo_1", delay + "_dry_wet"));
  synth.applyModulationChanges();
  REQUIRE(synth.removeLane(lane));
  synth.applyModulationChanges();
  CHECK(synth.getNumModulations(delay + "_dry_wet") == 0);
  CHECK(synth.getControls().count(delay + "_dry_wet") == 0);
  CHECK(synth.getControls().count(lane + "_send") == 0);
  CHECK(synth.laneIds().empty());
}

TEST_CASE("Presets keep lanes and their chains", "[lanes][preset]") {
  SeededSynth original;
  std::string lane = original.addLane();
  std::string reverb = original.addEffect(constants::kReverb, lane);
  std::string delay = original.addEffect(constants::kDelay, lane);
  original.getControls()[reverb + "_on"]->set(1.0f);
  original.getControls()[delay + "_on"]->set(1.0f);
  original.getControls()[lane + "_gain"]->set(0.5f);
  original.moveEffect(delay, 0);
  json state = PresetSerializer::stateToJson(&original);
  REQUIRE(state["lanes"].size() == 2);
  CHECK(state["lanes"][1]["id"] == lane);
  CHECK(state["lanes"][1]["chain"] == json::array({ delay, reverb }));
  std::vector<float> expected = render(original);

  SeededSynth loaded;
  REQUIRE(loadJson(loaded, state));
  CHECK(loaded.laneIds() == std::vector<std::string>{ lane });
  CHECK(loaded.laneEffectIds(lane) == std::vector<std::string>{ delay, reverb });
  CHECK(loaded.laneOfEffect(reverb) == lane);
  CHECK(loaded.getControls()[lane + "_gain"]->value() == 0.5f);
  CHECK(PresetSerializer::stateToJson(&loaded) == state);
  CHECK(render(loaded) == expected);

  // Classic layouts and Init have no lanes.
  json classic = state;
  PresetSerializer::flattenControls(classic);
  classic.erase("lanes");
  classic.erase("modules");
  REQUIRE(loadJson(loaded, classic));
  CHECK(loaded.laneIds().empty());
  loaded.addLane();
  loaded.loadInitPreset();
  CHECK(loaded.laneIds().empty());
}

TEST_CASE("Every metered effect instance has readouts, in any lane", "[lanes]") {
  HeadlessSynth synth;
  CHECK(synth.getStatusOutput("compressor_low_input") != nullptr);
  std::string compressor = synth.addEffect(constants::kCompressor);
  std::string lane = synth.addLane();
  std::string phaser = synth.addEffect(constants::kPhaser, lane);
  std::string chorus = synth.duplicateEffect("chorus");
  CHECK(synth.getStatusOutput(compressor + "_low_input") != nullptr);
  CHECK(synth.getStatusOutput(phaser + "_cutoff") != nullptr);
  CHECK(synth.getStatusOutput(chorus + "_delays1") != nullptr);
  REQUIRE(synth.removeEffect(compressor));
  CHECK(synth.getStatusOutput(compressor + "_low_input") == nullptr);
  REQUIRE(synth.removeLane(lane));
  CHECK(synth.getStatusOutput(phaser + "_cutoff") == nullptr);
  CHECK(synth.getStatusOutput("compressor_low_input") != nullptr);
}
