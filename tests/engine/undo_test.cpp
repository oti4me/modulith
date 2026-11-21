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

// Undo / redo of structural edits (S13).

#include <catch2/catch_test_macros.hpp>

#include "juce_engine.h"
#include "line_generator.h"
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
  struct SeededSynth : SeedReset, HeadlessSynth { };
  struct LoadingSynth : HeadlessSynth {
      bool loadState(const json& state) { return loadFromJson(state); } // the preset-load path
  };

  std::vector<float> render(SynthBase& synth) {
    SoundEngine* engine = synth.getEngine();
    engine->setSampleRate(kDefaultSampleRate);
    engine->updateAllModulationSwitches();
    engine->allSoundsOff();
    engine->noteOn(50, 0.8f, 0, 0);
    std::vector<float> left;
    const mono_float* output = reinterpret_cast<const mono_float*>(engine->output(0)->buffer);
    for (int block = 0; block < 60; ++block) {
      engine->process(kMaxBufferSize);
      for (int i = 0; i < kMaxBufferSize; ++i)
        left.push_back(output[poly_float::kSize * i]);
    }
    return left;
  }

  json structure(SynthBase& synth) {
    json state = PresetSerializer::stateToJson(&synth);
    return { state["modules"], state["lanes"] };
  }
} // namespace

TEST_CASE("Every kind of structural edit can be undone and redone", "[undo]") {
  HeadlessSynth synth;
  json initial = structure(synth);
  CHECK_FALSE(synth.canUndo());

  std::string reverb = synth.addEffect(constants::kReverb);
  std::string oscillator = synth.addOscillator();
  std::string lfo = synth.addModulator("lfo");
  std::string lane = synth.addLane();
  std::string delay = synth.addEffect(constants::kDelay, lane);
  REQUIRE(synth.moveEffect(reverb, 0));
  REQUIRE(synth.removeEffect("flanger"));
  json edited = structure(synth);

  int steps = 0;
  while (synth.undo())
    steps++;
  CHECK(steps == 7);
  CHECK(structure(synth) == initial);
  CHECK(synth.oscillatorIds().empty());
  CHECK(synth.modulatorIds().empty());
  CHECK(synth.laneIds().empty());

  while (synth.redo()) {
  }
  CHECK(structure(synth) == edited);
  CHECK(synth.laneOfEffect(delay) == lane);
  CHECK(synth.oscillatorIds() == std::vector<std::string>{ oscillator });
  CHECK(synth.modulatorIds() == std::vector<std::string>{ lfo });
}

TEST_CASE("Undo restores the patch exactly", "[undo]") {
  SeededSynth synth;
  synth.getControls()["filter_1_on"]->set(1.0f);
  json before = PresetSerializer::stateToJson(&synth);
  std::vector<float> before_audio = render(synth);
  std::string id = synth.addEffect(constants::kDistortion);
  synth.getControls()[id + "_on"]->set(1.0f);
  synth.getControls()[id + "_drive"]->set(20.0f);
  CHECK(render(synth) != before_audio);
  REQUIRE(synth.undo());
  CHECK(synth.getControls().count(id + "_drive") == 0);
  CHECK(PresetSerializer::stateToJson(&synth) == before);
}

TEST_CASE("Failed edits are not recorded; a new edit clears redo", "[undo]") {
  HeadlessSynth synth;
  CHECK_FALSE(synth.removeEffect("nope"));
  CHECK_FALSE(synth.removeOscillator("osc_1"));
  CHECK_FALSE(synth.canUndo());

  synth.addEffect(constants::kChorus);
  synth.addEffect(constants::kChorus);
  REQUIRE(synth.undo());
  CHECK(synth.canRedo());
  synth.addLane();
  CHECK_FALSE(synth.canRedo());
}

TEST_CASE("Loading a preset or Init clears the history; history is capped", "[undo]") {
  LoadingSynth synth;
  for (int i = 0; i < SynthBase::kMaxUndoSteps + 4; ++i)
    synth.addEffect(constants::kEq);
  int steps = 0;
  while (synth.undo())
    steps++;
  CHECK(steps == SynthBase::kMaxUndoSteps);

  synth.addOscillator();
  CHECK(synth.canUndo());
  json state = PresetSerializer::stateToJson(&synth);
  REQUIRE(synth.loadState(state));
  CHECK_FALSE(synth.canUndo());
  synth.addModulator("env");
  synth.loadInitPreset();
  CHECK_FALSE(synth.canUndo());
  CHECK_FALSE(synth.canRedo());
}

TEST_CASE("Module settings copy to another module of the same type", "[modules]") {
  HeadlessSynth synth;
  synth.getControls()["reverb_size"]->set(0.25f);
  synth.getControls()["reverb_decay_time"]->set(2.0f);
  std::string second = synth.addEffect(constants::kReverb);
  json copied = synth.moduleToJson("reverb");
  CHECK(copied["type"] == "fx.reverb");
  CHECK(copied["params"]["size"] == 0.25f);

  REQUIRE(synth.moduleFromJson(second, copied));
  CHECK(synth.getControls()[second + "_size"]->value() == 0.25f);
  CHECK(synth.getControls()[second + "_decay_time"]->value() == 2.0f);
  CHECK_FALSE(synth.moduleFromJson("chorus", copied)); // other type
  CHECK_FALSE(synth.moduleFromJson(second, json::object()));

  REQUIRE(synth.undo()); // the paste
  CHECK(synth.getControls()[second + "_size"]->value() != 0.25f);
}

TEST_CASE("Module settings carry LFO shapes", "[modules]") {
  HeadlessSynth synth;
  std::string lfo = synth.addModulator("lfo");
  synth.getLfoSource(0)->initSquare();
  synth.getControls()["lfo_1_frequency"]->set(3.0f);
  json copied = synth.moduleToJson("lfo_1");
  REQUIRE(copied.count("state"));
  REQUIRE(synth.moduleFromJson(lfo, copied));
  CHECK(synth.getLfoSource(8)->stateToJson() == synth.getLfoSource(0)->stateToJson());
  CHECK(synth.getControls()[lfo + "_frequency"]->value() == 3.0f);
}
