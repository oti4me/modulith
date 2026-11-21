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

// Dynamic generators (S10): wavetable oscillators beyond osc_1..3.

#include <catch2/catch_test_macros.hpp>

#include "juce_engine.h"
#include "patch_model.h"
#include "preset_serializer.h"
#include "producers_module.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_oscillator.h"
#include "synth_parameters.h"
#include "utils.h"

#include <map>

#ifdef __APPLE__
#include <mach/mach.h>
#endif

using namespace modulith;

namespace {
  struct SeedReset {
      SeedReset() {
        RandomValues::instance();
        utils::RandomGenerator::next_seed_ = 0;
      }
  };
  struct SeededSynth : SeedReset, HeadlessSynth { };

  std::vector<float> render(SynthBase& synth, int note = 48) {
    SoundEngine* engine = synth.getEngine();
    engine->setSampleRate(kDefaultSampleRate);
    engine->updateAllModulationSwitches();
    for (int i = 0; i < 8; ++i)
      engine->process(kMaxBufferSize);
    engine->noteOn(note, 0.8f, 0, 0);
    std::vector<float> left;
    const mono_float* output = reinterpret_cast<const mono_float*>(engine->output(0)->buffer);
    for (int block = 0; block < 100; ++block) {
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

  long residentBytes() {
#ifdef __APPLE__
    mach_task_basic_info info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
      return static_cast<long>(info.resident_size);
#endif
    return 0;
  }
} // namespace

TEST_CASE("Added oscillators have numbered parameters", "[generators]") {
  HeadlessSynth synth;
  std::string id = synth.addOscillator();
  REQUIRE(id == "osc_4");
  CHECK(synth.getControls().count("osc_4_level") == 1);
  CHECK(synth.getControls().count("osc_4_destination") == 1);
  CHECK(synth.getControls().count("osc_4_on") == 1);
  const ValueDetails& details = synth.getParameterRegistry().getDetails("osc_4_level");
  CHECK(details.name == "osc_4_level");
  CHECK(details.display_name.find("4") != std::string::npos);
  CHECK(details.default_value == synth.getParameterRegistry().getDetails("osc_1_level").default_value);
  CHECK(PatchModel::fromSynth(&synth).find("osc_4") != nullptr);
  CHECK(synth.oscillatorIds() == std::vector<std::string>{ "osc_4" });
}

TEST_CASE("An added oscillator sounds; removing it restores the sound exactly", "[generators]") {
  std::vector<float> classic;
  {
    SeededSynth synth;
    classic = render(synth);
  }
  {
    SeededSynth synth;
    std::string id = synth.addOscillator();
    synth.getControls()[id + "_on"]->set(1.0f);
    synth.getControls()[id + "_transpose"]->set(12.0f);
    CHECK(render(synth) != classic);
  }
  {
    SeededSynth synth;
    std::string id = synth.addOscillator();
    synth.getControls()[id + "_on"]->set(1.0f);
    REQUIRE(synth.removeOscillator(id));
    CHECK(synth.getControls().count(id + "_level") == 0);
    CHECK(synth.oscillatorIds().empty());
    CHECK(render(synth) == classic);
  }
}

TEST_CASE("Classic oscillators cannot be removed; slots are capped", "[generators]") {
  HeadlessSynth synth;
  CHECK_FALSE(synth.removeOscillator("osc_1"));
  CHECK_FALSE(synth.removeOscillator("osc_3"));
  int added = 0;
  while (!synth.addOscillator().empty())
    added++;
  CHECK(added == ProducersModule::kMaxOscillators - kNumOscillators);
  // A removed slot is reused.
  REQUIRE(synth.removeOscillator("osc_7"));
  CHECK(synth.addOscillator() == "osc_7");
}

TEST_CASE("An added oscillator can be frequency modulated by osc_1", "[generators]") {
  auto setUp = [](SynthBase& synth, bool fm) {
    synth.getControls()["osc_1_on"]->set(0.0f); // osc_1 runs as a modulator only
    std::string id = synth.addOscillator();
    synth.getControls()[id + "_on"]->set(1.0f);
    if (fm) {
      synth.getControls()[id + "_distortion_type"]->set(SynthOscillator::kFmOscillatorA);
      synth.getControls()[id + "_distortion_amount"]->set(0.8f);
    }
  };
  SeededSynth plain;
  setUp(plain, false);
  SeededSynth modulated;
  setUp(modulated, true);
  CHECK(render(modulated) != render(plain));
}

TEST_CASE("Presets keep added oscillators and their wavetables", "[generators][preset]") {
  SeededSynth original;
  std::string id = original.addOscillator();
  original.getControls()[id + "_on"]->set(1.0f);
  original.getControls()[id + "_level"]->set(0.4f);
  json state = PresetSerializer::stateToJson(&original);
  CHECK(state["settings"]["wavetables"].size() == 4);
  bool listed = false;
  for (const json& module : state["modules"]) {
    if (module["id"] == id) {
      listed = true;
      CHECK(module["type"] == "gen.wavetable");
      CHECK(module["params"]["level"] == 0.4f);
    }
  }
  CHECK(listed);
  std::vector<float> expected = render(original);

  SeededSynth loaded;
  REQUIRE(loadJson(loaded, state));
  CHECK(loaded.oscillatorIds() == std::vector<std::string>{ id });
  CHECK(loaded.getControls()[id + "_level"]->value() == 0.4f);
  CHECK(PresetSerializer::stateToJson(&loaded) == state);
  CHECK(render(loaded) == expected);

  // Init and classic presets drop added oscillators.
  loaded.loadInitPreset();
  CHECK(loaded.oscillatorIds().empty());
}

TEST_CASE("Memory per added oscillator", "[generators][!benchmark]") {
  HeadlessSynth synth;
  long before = residentBytes();
  for (int i = 0; i < 8; ++i)
    synth.addOscillator();
  render(synth); // voices clone the new oscillators on their next block
  long after = residentBytes();
  if (before > 0)
    WARN("resident memory per added oscillator: " << (after - before) / 8 / 1024 << " KiB");
  CHECK(synth.oscillatorIds().size() == 8);
}
