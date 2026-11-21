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

// Host automation slots (D-005) and the larger modulation bank (S9).

#include <catch2/catch_test_macros.hpp>

#include "juce_engine.h"
#include "preset_migrations.h"
#include "preset_serializer.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_parameters.h"

#include <map>

using namespace modulith;

namespace {
  struct CountingSynth : HeadlessSynth {
      int slot_changes = 0;
      void onAutomationSlotsChanged() override { slot_changes++; }
      void applyModulationChanges() { processModulationChanges(); }
  };

  bool loadJson(SynthBase& synth, const json& state) {
    std::map<std::string, String> save_info;
    synth.pauseProcessing(true);
    bool loaded = PresetSerializer::jsonToState(&synth, save_info, state);
    synth.pauseProcessing(false);
    return loaded;
  }
} // namespace

TEST_CASE("Automation slots are assigned, moved and cleared", "[automation]") {
  CountingSynth synth;
  CHECK(synth.firstFreeAutomationSlot() == 0);
  REQUIRE(synth.assignAutomationSlot(0, "filter_1_cutoff"));
  CHECK(synth.getAutomationSlot(0) == "filter_1_cutoff");
  CHECK(synth.findAutomationSlot("filter_1_cutoff") == 0);
  CHECK(synth.firstFreeAutomationSlot() == 1);
  CHECK(synth.slot_changes == 1);

  // One slot per control: assigning elsewhere moves it.
  REQUIRE(synth.assignAutomationSlot(5, "filter_1_cutoff"));
  CHECK(synth.getAutomationSlot(0).empty());
  CHECK(synth.findAutomationSlot("filter_1_cutoff") == 5);

  CHECK_FALSE(synth.assignAutomationSlot(1, "not_a_control"));
  CHECK_FALSE(synth.assignAutomationSlot(kNumAutomationSlots, "volume"));

  synth.clearAutomationSlot(5);
  CHECK(synth.findAutomationSlot("filter_1_cutoff") == -1);
}

TEST_CASE("Automation slots are saved in presets and restored", "[automation][preset]") {
  HeadlessSynth original;
  std::string reverb = original.addEffect(constants::kReverb);
  REQUIRE(original.assignAutomationSlot(3, reverb + "_dry_wet"));
  REQUIRE(original.assignAutomationSlot(10, "osc_1_level"));
  json state = PresetSerializer::stateToJson(&original);
  CHECK(state["automation_slots"]["3"] == reverb + ".dry_wet"); // addresses in presets
  CHECK(state["automation_slots"]["10"] == "osc_1.level");

  CountingSynth loaded;
  REQUIRE(loadJson(loaded, state));
  CHECK(loaded.getAutomationSlot(3) == reverb + "_dry_wet");
  CHECK(loaded.getAutomationSlot(10) == "osc_1_level");
  CHECK(PresetSerializer::stateToJson(&loaded) == state);

  // A preset without slots clears them.
  json plain = state;
  plain.erase("automation_slots");
  REQUIRE(loadJson(loaded, plain));
  CHECK(loaded.firstFreeAutomationSlot() == 0);
  CHECK(loaded.findAutomationSlot("osc_1_level") == -1);
}

TEST_CASE("Removing an effect clears slots assigned to it", "[automation][effects]") {
  CountingSynth synth;
  std::string chorus = synth.addEffect(constants::kChorus);
  REQUIRE(synth.assignAutomationSlot(0, chorus + "_dry_wet"));
  REQUIRE(synth.assignAutomationSlot(1, "chorus_dry_wet"));
  REQUIRE(synth.removeEffect(chorus));
  CHECK(synth.getAutomationSlot(0).empty());
  CHECK(synth.getAutomationSlot(1) == "chorus_dry_wet");

  synth.loadInitPreset();
  CHECK(synth.getAutomationSlot(1).empty());
}

TEST_CASE("More than 64 modulation connections work", "[modulation]") {
  CountingSynth synth;
  CHECK(kMaxModulationConnections > kClassicModulationConnections);
  // Destinations: every filter / osc / effect parameter with a modulation input.
  std::vector<std::string> destinations;
  for (auto& destination : synth.getEngine()->getMonoModulationDestinations()) {
    if (destination.first.compare(0, 11, "modulation_") != 0)
      destinations.push_back(destination.first);
  }
  REQUIRE(destinations.size() > 100);

  int connected = 0;
  for (int i = 0; i < 100; ++i)
    connected += synth.connectModulation("lfo_1", destinations[i]) ? 1 : 0;
  synth.applyModulationChanges();
  CHECK(connected == 100);
  CHECK(synth.getNumModulations(destinations[99]) == 1);

  // Saved and restored, beyond the classic 64 entries.
  json state = PresetSerializer::stateToJson(&synth);
  CHECK(state["settings"]["modulations"].size() == 100);
  CountingSynth loaded;
  REQUIRE(loadJson(loaded, state));
  loaded.applyModulationChanges();
  CHECK(loaded.getNumModulations(destinations[99]) == 1);
  CHECK(loaded.getNumModulations(destinations[64]) == 1);
}

TEST_CASE("Modulith-only parameters are not classic host parameters", "[automation]") {
  const ParameterRegistry& registry = ParameterRegistry::classic();
  CHECK(registry.getDetails("modulation_64_amount").version_added < kFirstModulithParameterVersion);
  CHECK(registry.getDetails("modulation_65_amount").version_added >= kFirstModulithParameterVersion);
  // Sorted after every classic parameter, so the classic host list keeps its order.
  int last_classic = -1;
  int first_modulith = registry.getNumParameters();
  for (int i = 0; i < registry.getNumParameters(); ++i) {
    if (registry.getDetails(i)->version_added < kFirstModulithParameterVersion)
      last_classic = i;
    else
      first_modulith = std::min(first_modulith, i);
  }
  CHECK(last_classic < first_modulith);
}
