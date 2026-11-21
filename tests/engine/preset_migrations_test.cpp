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

// PresetMigrations (S6/F3): the step table must behave exactly like the monolithic
// upstream migration it replaced (kept verbatim in legacy_migration.cpp), and selected
// steps have hand-checked expectations.

#include <catch2/catch_test_macros.hpp>

#include "juce_engine.h"
#include "legacy_migration.h"
#include "preset_migrations.h"
#include "preset_serializer.h"
#include "synth_base.h"

#include <random>
#include <set>
#include <sstream>

namespace {
  // Settings keys the legacy migration reads by literal name (extracted from
  // legacy_migration.cpp), so generated presets reach its branches.
  const char* const kLegacyKeys[] = { "chorus_cutoff",
                                      "chorus_damping",
                                      "chorus_spread",
                                      "chorus_tempo",
                                      "compressor_enabled_bands",
                                      "compressor_high_band",
                                      "compressor_low_band",
                                      "decay_time",
                                      "delay_aux_frequency",
                                      "delay_aux_sync",
                                      "delay_aux_tempo",
                                      "delay_frequency",
                                      "delay_style",
                                      "delay_sync",
                                      "delay_tempo",
                                      "effect_chain_order",
                                      "filter_1_blend",
                                      "filter_1_model",
                                      "filter_1_osc1_input",
                                      "filter_1_osc2_input",
                                      "filter_1_sample_input",
                                      "filter_1_style",
                                      "filter_1_sub_input",
                                      "filter_2_blend",
                                      "filter_2_model",
                                      "filter_2_osc1_input",
                                      "filter_2_osc2_input",
                                      "filter_2_sample_input",
                                      "filter_2_style",
                                      "filter_2_sub_input",
                                      "filter_fx_model",
                                      "filter_fx_style",
                                      "flanger_center",
                                      "flanger_tempo",
                                      "osc_1_destination",
                                      "osc_1_distortion_amount",
                                      "osc_1_distortion_type",
                                      "osc_1_filter_routing",
                                      "osc_1_level",
                                      "osc_1_midi_track",
                                      "osc_1_spectral_morph_amount",
                                      "osc_1_spectral_morph_type",
                                      "osc_1_transpose",
                                      "osc_2_destination",
                                      "osc_2_distortion_amount",
                                      "osc_2_distortion_type",
                                      "osc_2_filter_routing",
                                      "osc_2_level",
                                      "osc_2_midi_track",
                                      "osc_2_spectral_morph_amount",
                                      "osc_2_spectral_morph_type",
                                      "osc_2_transpose",
                                      "osc_3_destination",
                                      "osc_3_level",
                                      "osc_3_on",
                                      "osc_3_pan",
                                      "osc_3_phase",
                                      "osc_3_random_phase",
                                      "osc_3_spectral_morph_type",
                                      "osc_3_transpose",
                                      "osc_3_transpose_quantize",
                                      "osc_3_tune",
                                      "osc_3_wave_frame",
                                      "phaser_tempo",
                                      "portamento_force",
                                      "portamento_time",
                                      "portamento_type",
                                      "random_1_frequency",
                                      "random_1_stereo",
                                      "random_1_sync",
                                      "reverb_damping",
                                      "reverb_feedback",
                                      "reverb_high_shelf_gain",
                                      "reverb_pre_high_cutoff",
                                      "sample_destination",
                                      "sample_filter_routing",
                                      "sample_keytrack",
                                      "sample_level",
                                      "sample_transpose",
                                      "stereo_mode",
                                      "stereo_routing",
                                      "sub_direct_out",
                                      "sub_filter_routing",
                                      "sub_level",
                                      "sub_octave",
                                      "sub_on",
                                      "sub_pan",
                                      "sub_transpose",
                                      "sub_transpose_quantize",
                                      "sub_tune",
                                      "sub_waveform" };

  const char* const kModulationSources[] = { "lfo_1",           "lfo_2",    "env_1", "env_2", "random_1",
                                             "macro_control_1", "velocity", "note",  "perlin" };
  const char* const kModulationDestinations[] = {
    "filter_1_blend", "filter_2_blend",          "filter_1_cutoff",   "osc_1_level",
    "osc_3_level",    "phaser_center",           "reverb_decay_time", "decay_time",
    "sub_level",      "osc_1_distortion_amount", "delay_frequency"
  };

  json initState() {
    static json state = [] {
      HeadlessSynth synth;
      json flat = PresetSerializer::stateToJson(&synth);
      PresetSerializer::flattenControls(flat); // old presets are flat
      flat.erase("modules");
      flat.erase("lanes");
      flat.erase("format");
      flat.erase("automation_slots");
      return flat;
    }();
    return state;
  }

  json randomValue(std::mt19937& random) {
    if (random() % 2)
      return static_cast<int>(random() % 10);
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(random);
  }

  json makeOldPreset(std::mt19937& random, const std::string& version) {
    json state = initState();
    state["synth_version"] = version;
    json& settings = state["settings"];

    // Real old presets carry every key of their version; leave keys out only where a
    // migration step is gated on their presence and the version no longer needs them.
    for (const char* key : kLegacyKeys)
      settings[key] = randomValue(random);
    if (PresetMigrations::compareVersionStrings(version, "0.2.0") >= 0 && random() % 2)
      settings.erase("sub_octave");
    if (PresetMigrations::compareVersionStrings(version, "0.5.0") >= 0 && random() % 2)
      settings.erase("sub_on");
    for (auto it = settings.begin(); it != settings.end(); ++it) {
      if (it.value().is_number() && random() % 5 == 0)
        it.value() = randomValue(random);
    }

    json& modulations = settings["modulations"];
    int routes = static_cast<int>(random() % 8);
    for (int i = 0; i < routes && i < static_cast<int>(modulations.size()); ++i) {
      modulations[i]["source"] = kModulationSources[random() % std::size(kModulationSources)];
      modulations[i]["destination"] = kModulationDestinations[random() % std::size(kModulationDestinations)];
    }
    if (random() % 3 == 0)
      settings["wave_tables"] = settings["wavetables"];
    return state;
  }

  struct Outcome {
      bool threw = false;
      int error_id = 0;
      json result;
  };

  template <typename Function>
  Outcome run(Function&& function, const json& state) {
    Outcome outcome;
    try {
      outcome.result = function(state);
    }
    catch (const json::exception& e) {
      outcome.threw = true;
      outcome.error_id = e.id;
    }
    return outcome;
  }

  std::string versionBelow(const std::string& version) {
    StringArray parts = StringArray::fromTokens(String(version), ".", "");
    int patch = parts[2].getIntValue();
    if (patch > 0)
      return (parts[0] + "." + parts[1] + "." + String(patch - 1)).toStdString();
    return (parts[0] + "." + String(parts[1].getIntValue() - 1) + ".9").toStdString();
  }

  const PresetMigrations::Step& step(const std::string& name) {
    for (const PresetMigrations::Step& candidate : PresetMigrations::steps()) {
      if (name == candidate.name)
        return candidate;
    }
    FAIL("no migration step named " << name);
    return PresetMigrations::steps().front();
  }

  PresetMigrations::State stateWith(json settings) {
    PresetMigrations::State state;
    state.settings = std::move(settings);
    state.modulations = state.settings.value("modulations", json::array());
    state.sample = state.settings.value("sample", json::object());
    state.wavetables = state.settings.value("wavetables", json::array());
    return state;
  }
} // namespace

TEST_CASE("Migration steps are ordered, named uniquely and older than this version", "[migrations]") {
  std::set<std::string> names;
  const auto& steps = PresetMigrations::steps();
  REQUIRE(steps.size() == 31);
  for (size_t i = 0; i < steps.size(); ++i) {
    CHECK(names.insert(steps[i].name).second);
    CHECK(PresetMigrations::compareVersionStrings(steps[i].version, PresetMigrations::kFormatVersion) < 0);
    if (i > 0)
      CHECK(PresetMigrations::compareVersionStrings(steps[i - 1].version, steps[i].version) <= 0);
  }
}

TEST_CASE("Presets are stamped with the frozen format version, not the product version", "[migrations]") {
  CHECK(std::string(PresetMigrations::kFormatVersion) == "1.0.6");
  CHECK(PresetMigrations::kFormatVersionNumber == 0x10006);
  CHECK(initState()["synth_version"] == PresetMigrations::kFormatVersion);
}

TEST_CASE("A current-version preset passes through unchanged", "[migrations]") {
  json state = initState();
  CHECK(PresetMigrations::migrate(state) == state);
}

TEST_CASE("Step table matches the legacy migration on generated presets", "[migrations]") {
  std::vector<std::string> versions = { "0.0.1", "0.1.0", PresetMigrations::kFormatVersion };
  for (const PresetMigrations::Step& step : PresetMigrations::steps()) {
    versions.push_back(step.version);
    versions.push_back(versionBelow(step.version));
  }

  std::mt19937 random(2026);
  int runs = 0;
  int legacy_throws = 0;
  for (const std::string& version : versions) {
    for (int seed = 0; seed < 8; ++seed) {
      json preset = makeOldPreset(random, version);
      Outcome legacy = run(legacy::legacyUpdateFromOldVersion, preset);
      Outcome current = run(PresetMigrations::migrate, preset);
      INFO("version " << version << ", preset " << seed);
      REQUIRE(current.threw == legacy.threw);
      if (legacy.threw) {
        legacy_throws++;
        CHECK(current.error_id == legacy.error_id);
      }
      else if (current.result != legacy.result) {
        json patch = json::diff(legacy.result, current.result);
        FAIL("differs from legacy: " << patch.dump().substr(0, 2000));
      }
      runs++;
    }
  }
  INFO(runs << " presets, " << legacy_throws << " rejected identically by both");
  CHECK(runs == static_cast<int>(versions.size()) * 8);
  CHECK(legacy_throws < runs / 10); // generated presets must exercise real migrations
}

TEST_CASE("0.2.0 swaps sub waveforms 4/5 and filter styles 2/3, maps routing", "[migrations][0.2.0]") {
  json settings = { { "sub_waveform", 4 },         { "sub_octave", -1 },           { "osc_1_filter_routing", 1 },
                    { "osc_2_filter_routing", 0 }, { "sample_filter_routing", 1 }, { "sub_filter_routing", 0 },
                    { "filter_1_style", 2 },       { "filter_2_style", 3 } };
  PresetMigrations::State state = stateWith(settings);
  const auto& migration = step("migrate_0_2_0");
  REQUIRE(migration.applies("0.1.9", state.settings));
  REQUIRE(migration.applies("0.9.0", state.settings)); // any version with sub_octave
  migration.apply(state);
  CHECK(state.settings["sub_waveform"] == 5);
  CHECK(state.settings["sub_transpose"] == -12);
  CHECK(state.settings["filter_1_osc1_input"] == 0);
  CHECK(state.settings["filter_2_osc1_input"] == 1);
  CHECK(state.settings["filter_1_osc2_input"] == 1);
  CHECK(state.settings["filter_1_style"] == 3);
  CHECK(state.settings["filter_2_style"] == 2);
}

TEST_CASE("0.2.4 turns portamento type into force and an off time", "[migrations][0.2.4]") {
  PresetMigrations::State off = stateWith({ { "portamento_type", 0 } });
  step("migrate_0_2_4").apply(off);
  CHECK(off.settings["portamento_force"] == 0);
  CHECK(off.settings["portamento_time"] == -10.0f);

  PresetMigrations::State forced = stateWith({ { "portamento_type", 2 }, { "portamento_time", 1.0f } });
  step("migrate_0_2_4").apply(forced);
  CHECK(forced.settings["portamento_force"] == 1);
  CHECK(forced.settings["portamento_time"] == 1.0f);
}

TEST_CASE("0.5.8 enables chorus damping", "[migrations][0.5.8]") {
  PresetMigrations::State state = stateWith(json::object());
  const auto& migration = step("migrate_0_5_8");
  CHECK(migration.applies("0.5.7", state.settings));
  CHECK_FALSE(migration.applies("0.5.8", state.settings));
  migration.apply(state);
  CHECK(state.settings["chorus_damping"] == 1.0f);
}

TEST_CASE("0.7.6 moves spectral morph type 10 to 7", "[migrations][0.7.6]") {
  PresetMigrations::State state =
      stateWith({ { "osc_1_spectral_morph_type", 10.0f }, { "osc_2_spectral_morph_type", 3.0f } });
  step("migrate_0_7_6_b").apply(state);
  CHECK(state.settings["osc_1_spectral_morph_type"] == 7.0f);
  CHECK(state.settings["osc_2_spectral_morph_type"] == 3.0f);
  CHECK(state.settings.count("osc_3_spectral_morph_type") == 0);
}

TEST_CASE("0.8.1 resets LFO smooth mode (upstream counts LFOs from 0)", "[migrations][0.8.1]") {
  PresetMigrations::State state = stateWith(json::object());
  step("migrate_0_8_1").apply(state);
  CHECK(state.settings["lfo_0_smooth_mode"] == 0.0f); // upstream off-by-one, preserved
  CHECK(state.settings.count("lfo_7_smooth_mode") == 1);
  CHECK(state.settings.count("lfo_8_smooth_mode") == 0);
}

TEST_CASE("0.9.0 clears blend and its modulation for filter model 4", "[migrations][0.9.0]") {
  json modulations = json::array({ { { "source", "lfo_1" }, { "destination", "filter_1_blend" } },
                                   { { "source", "lfo_2" }, { "destination", "filter_1_cutoff" } } });
  PresetMigrations::State state = stateWith({ { "filter_1_model", 4 },
                                              { "filter_1_blend", 0.7f },
                                              { "filter_1_style", 2 },
                                              { "filter_2_model", 1 },
                                              { "filter_2_blend", 0.4f },
                                              { "modulation_1_amount", 0.5f },
                                              { "modulation_2_amount", 0.5f },
                                              { "modulations", modulations } });
  step("migrate_0_9_0").apply(state);
  CHECK(state.settings["filter_1_blend"] == 0.0f);
  CHECK(state.settings["filter_1_style"] == 0.0f);
  CHECK(state.settings["modulation_1_amount"] == 0.0f);
  CHECK(state.settings["modulation_2_amount"] == 0.5f);
  CHECK(state.settings["filter_2_blend"] == 0.4f);
}
