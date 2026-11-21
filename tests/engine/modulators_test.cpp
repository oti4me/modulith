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

// Dynamic modulators (S12): LFOs, envelopes and random LFOs beyond the classic sets.

#include <catch2/catch_test_macros.hpp>

#include "juce_engine.h"
#include "line_generator.h"
#include "patch_model.h"
#include "preset_serializer.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_oscillator.h"
#include "synth_voice_handler.h"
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
    for (int block = 0; block < 150; ++block) {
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

  void filtered(SynthBase& synth) {
    synth.getControls()["filter_1_on"]->set(1.0f);
    synth.getControls()["filter_1_cutoff"]->set(50.0f);
  }
} // namespace

TEST_CASE("Added modulators continue the classic numbering", "[modulators]") {
  HeadlessSynth synth;
  CHECK(synth.addModulator("lfo") == "lfo_9");
  CHECK(synth.addModulator("env") == "env_7");
  CHECK(synth.addModulator("random") == "random_5");
  CHECK(synth.addModulator("lfo") == "lfo_10");
  CHECK(synth.addModulator("nope").empty());
  CHECK(synth.getControls().count("lfo_9_frequency") == 1);
  CHECK(synth.getControls().count("env_7_attack") == 1);
  CHECK(synth.getEngine()->getModulationSource("lfo_9") != nullptr);
  CHECK(synth.getEngine()->getModulationSource("random_5") != nullptr);
  CHECK(synth.getLfoSource(8) != nullptr);
  CHECK(synth.getLfoSource(8) != synth.getLfoSource(9));
  CHECK(synth.getParameterRegistry().getDetails("env_7_attack").display_name.find("7") != std::string::npos);
  CHECK(PatchModel::fromSynth(&synth).find("env_7") != nullptr);
}

TEST_CASE("Each kind is capped", "[modulators]") {
  HeadlessSynth synth;
  int lfos = 0;
  while (!synth.addModulator("lfo").empty())
    lfos++;
  CHECK(lfos == SynthVoiceHandler::kMaxLfos - kNumLfos);
  int envelopes = 0;
  while (!synth.addModulator("env").empty())
    envelopes++;
  CHECK(envelopes == SynthVoiceHandler::kMaxEnvelopes - kNumEnvelopes);
  REQUIRE(synth.removeModulator("lfo_12"));
  CHECK(synth.addModulator("lfo") == "lfo_12");
}

TEST_CASE("Added modulators modulate; removing one restores the sound exactly", "[modulators]") {
  std::vector<float> unmodulated;
  {
    SeededSynth synth;
    filtered(synth);
    unmodulated = render(synth);
  }
  for (const char* kind : { "lfo", "env", "random" }) {
    SeededSynth synth;
    filtered(synth);
    std::string id = synth.addModulator(kind);
    REQUIRE(synth.connectModulation(id, "filter_1_cutoff"));
    synth.applyModulationChanges();
    synth.getControls()["modulation_1_amount"]->set(1.0f);
    if (std::string(kind) == "lfo")
      synth.getControls()[id + "_frequency"]->set(4.0f);
    CHECK(render(synth) != unmodulated);
  }
  {
    SeededSynth synth;
    filtered(synth);
    std::string id = synth.addModulator("lfo");
    REQUIRE(synth.connectModulation(id, "filter_1_cutoff"));
    synth.applyModulationChanges();
    REQUIRE(synth.removeModulator(id));
    synth.applyModulationChanges();
    CHECK(synth.getNumModulations("filter_1_cutoff") == 0);
    CHECK(synth.getEngine()->getModulationSource(id) == nullptr);
    CHECK(synth.getControls().count(id + "_frequency") == 0);
    CHECK(render(synth) == unmodulated);
  }
}

TEST_CASE("Presets keep added modulators and LFO shapes", "[modulators][preset]") {
  SeededSynth original;
  filtered(original);
  std::string lfo = original.addModulator("lfo");
  std::string envelope = original.addModulator("env");
  original.getLfoSource(8)->initSquare();
  original.getControls()[envelope + "_attack"]->set(0.3f);
  REQUIRE(original.connectModulation(lfo, "filter_1_cutoff"));
  original.applyModulationChanges();
  original.getControls()["modulation_1_amount"]->set(0.6f);
  json state = PresetSerializer::stateToJson(&original);
  CHECK(state["settings"]["lfos"].size() == 9);
  std::vector<float> expected = render(original);

  SeededSynth loaded;
  REQUIRE(loadJson(loaded, state));
  loaded.applyModulationChanges();
  CHECK(loaded.modulatorIds() == std::vector<std::string>{ lfo, envelope });
  CHECK(loaded.getControls()[envelope + "_attack"]->value() == 0.3f);
  CHECK(loaded.getNumModulations("filter_1_cutoff") == 1);
  CHECK(loaded.getLfoSource(8)->stateToJson() == original.getLfoSource(8)->stateToJson());
  CHECK(PresetSerializer::stateToJson(&loaded) == state);
  CHECK(render(loaded) == expected);

  loaded.loadInitPreset();
  CHECK(loaded.modulatorIds().empty());
}

TEST_CASE("A preset can list a higher-numbered modulator alone", "[modulators][preset]") {
  HeadlessSynth original;
  original.addModulator("lfo");
  std::string second = original.addModulator("lfo");
  REQUIRE(original.removeModulator("lfo_9"));
  json state = PresetSerializer::stateToJson(&original);

  HeadlessSynth loaded;
  REQUIRE(loadJson(loaded, state));
  CHECK(loaded.modulatorIds() == std::vector<std::string>{ second });
}
