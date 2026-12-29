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

// Engine v2 patch model (E4): format 3 JSON, validation, building into the engine, the
// edit commands with undo, and live edits while notes play.

#include <catch2/catch_approx.hpp>
#include "surge_import.h"
#include "synth_parameters.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "graph_engine.h"
#include "node_library.h"
#include "patch.h"
#include "patch_builder.h"
#include "patch_editor.h"
#include "sample_source.h"
#include "simple_generators.h"
#include "utils.h"
#include "line_generator.h"
#include "wavetable.h"
#include "wavetable_creator.h"

#include <algorithm>
#include <iostream>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <set>
#include <vector>

using namespace modulith;
using namespace modulith::patch;

namespace {
  constexpr int kSampleRate = 48000;
  constexpr int kBlock = 128;

  struct Host {
      graph::GraphEngine engine;
      std::unique_ptr<PatchBuilder> builder;
      std::unique_ptr<PatchEditor> editor;

      Host() {
        engine.setSampleRate(kSampleRate);
        engine.setOversample(1);
        builder = std::make_unique<PatchBuilder>(engine);
        editor = std::make_unique<PatchEditor>(*builder);
        Patch init = initPatch();
        init.voice.oversampling = 1;
        REQUIRE(editor->load(init));
      }

      std::vector<float> render(int blocks) {
        std::vector<float> left;
        for (int b = 0; b < blocks; ++b) {
          engine.process(kBlock);
          for (int i = 0; i < kBlock; ++i)
            left.push_back(engine.output().buffer[i][0]);
        }
        editor->idle();
        return left;
      }
  };

  float rms(const std::vector<float>& samples, size_t from = 0) {
    double sum = 0.0;
    for (size_t i = from; i < samples.size(); ++i)
      sum += samples[i] * samples[i];
    return static_cast<float>(std::sqrt(sum / std::max<size_t>(1, samples.size() - from)));
  }

  bool finite(const std::vector<float>& samples) {
    for (float sample : samples) {
      if (!std::isfinite(sample))
        return false;
    }
    return true;
  }

  float maxStep(const std::vector<float>& samples) {
    float largest = 0.0f;
    for (size_t i = 1; i < samples.size(); ++i)
      largest = std::max(largest, std::abs(samples[i] - samples[i - 1]));
    return largest;
  }
} // namespace

TEST_CASE("patch v3: the init patch is valid and plays", "[patch3]") {
  Patch init = initPatch();
  std::string error;
  CHECK(validate(init, &error));
  INFO(error);

  Host host;
  host.engine.voices().noteOn(60, 1.0f, 0, 0);
  std::vector<float> held = host.render(60);
  CHECK(finite(held));
  CHECK(rms(held, 2000) > 0.05f);
  host.engine.voices().noteOff(60, 0.5f, 0, 0);
  host.render(200);
  CHECK(host.engine.numActiveVoices() == 0);
}

TEST_CASE("patch v3: JSON round-trips exactly and rejects other formats", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string chain = editor.addChain("gen.wavetable");
  REQUIRE(!chain.empty());
  std::string filter = editor.addInsert(chain, "filter.ladder");
  REQUIRE(editor.setParam(filter, "cutoff", 70.0f));
  std::string lane = editor.addLane();
  REQUIRE(editor.setChainLanes(chain, { lane }));
  REQUIRE(!editor.addEffect(lane, "fx.reverb").empty());
  std::string lfo = editor.addModulator("mod.lfo");
  REQUIRE(!editor.addRouting(lfo, filter + ".cutoff", 0.3f).empty());
  REQUIRE(editor.setAutomationSlot(3, filter + ".cutoff"));

  json saved = editor.saveJson();
  Patch loaded;
  std::string error;
  REQUIRE(fromJson(saved, loaded, &error));
  CHECK(toJson(loaded) == saved);

  json old = saved;
  old["format"] = 2;
  CHECK_FALSE(fromJson(old, loaded, &error));
  CHECK_FALSE(fromJson(json::parse(R"({"osc_1_level": 0.5})"), loaded, &error));
}

TEST_CASE("patch v3: validation rejects broken structure", "[patch3]") {
  Patch patch = initPatch();
  std::string error;

  Patch loop = patch;
  Lane b = loop.lanes[0];
  b.id = "lane99";
  b.fader.id = "lane99";
  b.output = loop.lanes[0].id;
  loop.lanes[0].output = "lane99";
  loop.lanes.push_back(b);
  CHECK_FALSE(validate(loop, &error));

  Patch bad_target = patch;
  bad_target.routings[0].target = bad_target.chains[0].id + ".nonsense";
  CHECK_FALSE(validate(bad_target, &error));

  Patch reverb_insert = patch;
  Module reverb = makeModule(reverb_insert, "fx.reverb");
  reverb_insert.chains[0].inserts.push_back(reverb);
  CHECK_FALSE(validate(reverb_insert, &error));

  Patch filter_in_lane = patch;
  Module filter = makeModule(filter_in_lane, "filter.analog");
  filter_in_lane.lanes[0].effects.push_back(filter);
  CHECK_FALSE(validate(filter_in_lane, &error));
}

TEST_CASE("patch v3: edits rebuild, undo and redo restore the exact patch", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  json start = editor.saveJson();

  std::string chain = editor.addChain();
  std::string osc = editor.patch().findChain(chain)->sources[0].id;
  std::string second = editor.addSource(chain, "gen.wavetable");
  REQUIRE(editor.setFmSource(second, 0, osc));
  std::string drive = editor.addInsert(chain, "insert.distortion");
  std::string lane = editor.addLane();
  REQUIRE(editor.setChainLanes(chain, { lane, kMasterId }));
  std::string delay = editor.addEffect(lane, "fx.delay");
  std::string env = editor.addModulator("mod.envelope");
  std::string amp = editor.addRouting(env, chain + ".gain", 0.5f);
  REQUIRE(editor.setParam(chain, "gain", 0.0f));
  REQUIRE(!amp.empty());
  json edited = editor.saveJson();

  host.engine.voices().noteOn(57, 1.0f, 0, 0);
  std::vector<float> out = host.render(80);
  CHECK(finite(out));
  CHECK(rms(out, 2000) > 0.05f);

  int steps = 0;
  while (editor.undo())
    steps++;
  CHECK(steps == 10);
  CHECK(editor.saveJson() == start);
  while (editor.redo())
    ;
  CHECK(editor.saveJson() == edited);
  CHECK(finite(host.render(20)));
}

TEST_CASE("patch v3: removing a module removes what points at it", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string chain = editor.patch().chains[0].id;
  std::string osc = editor.patch().chains[0].sources[0].id;
  std::string second = editor.addSource(chain, "gen.wavetable");
  REQUIRE(editor.setFmSource(second, 0, osc));
  std::string filter = editor.addInsert(chain, "filter.analog");
  std::string lfo = editor.addModulator("mod.lfo");
  std::string to_filter = editor.addRouting(lfo, filter + ".cutoff", 0.4f);
  std::string depth = editor.addRouting("macro1", to_filter + ".amount", 0.5f);
  REQUIRE(editor.setAutomationSlot(0, filter + ".cutoff"));

  REQUIRE(editor.removeModule(filter));
  const Patch& patch = editor.patch();
  CHECK(patch.findRouting(to_filter) == nullptr);
  CHECK(patch.findRouting(depth) == nullptr);
  CHECK(patch.automation_slots[0].empty());

  REQUIRE(editor.removeModule(osc));
  CHECK(patch.findChain(chain)->sources.size() == 1);
  CHECK(patch.findChain(chain)->sources[0].fm_a.empty());
}

TEST_CASE("patch v3: value edits reach the engine without a rebuild", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string osc = editor.patch().chains[0].sources[0].id;
  const graph::Program* before = host.engine.latestProgram();
  REQUIRE(editor.setParam(osc, "transpose", 12.0f));
  CHECK(host.engine.latestProgram() == before);
  graph::Node* node = host.builder->node(osc);
  REQUIRE(node);
  CHECK(node->param(node->findParam("transpose")).get() == 12.0f);

  editor.beginGesture();
  for (int i = 0; i < 10; ++i)
    editor.setParam(osc, "transpose", static_cast<float>(i));
  editor.endGesture();
  REQUIRE(editor.undo());
  CHECK(editor.patch().findModule(osc)->params.at("transpose") == 12.0f);
}

TEST_CASE("patch v3: editing while a note plays crossfades instead of clicking", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string chain = editor.patch().chains[0].id;
  host.engine.voices().noteOn(48, 1.0f, 0, 0);
  std::vector<float> steady = host.render(40);
  float normal_step = maxStep(std::vector<float>(steady.begin() + 2000, steady.end()));

  std::string filter = editor.addInsert(chain, "filter.digital");
  std::vector<float> after_add = host.render(10);
  REQUIRE(editor.setEnabled(filter, false));
  std::vector<float> after_bypass = host.render(10);
  REQUIRE(editor.removeModule(filter));
  std::vector<float> after_remove = host.render(10);

  for (const auto* block : { &after_add, &after_bypass, &after_remove }) {
    CHECK(finite(*block));
    CHECK(maxStep(*block) <= normal_step * 1.5f + 1e-3f);
  }
  CHECK(host.engine.numActiveVoices() == 1);
}

#include "engine_host.h"
#include "note_sequencer.h"
#include "tuning.h"

TEST_CASE("patch v3: the engine host plays MIDI in any block size and maps host parameters", "[patch3]") {
  EngineHost host;
  Patch init = initPatch();
  init.voice.oversampling = 1;
  REQUIRE(host.editor().load(init));
  host.prepare(kSampleRate);
  host.idle();

  AudioBuffer<float> buffer(2, 512);
  MidiBuffer midi;
  midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 100);
  buffer.clear();
  host.processBlock(buffer, midi);
  midi.clear();
  for (int i = 0; i < 20; ++i)
    host.processBlock(buffer, midi);
  CHECK(buffer.getRMSLevel(0, 0, 512) > 0.05f);
  CHECK(buffer.getRMSLevel(1, 0, 512) > 0.05f);

  // Master volume at 0 silences the output (after the gain's 5 Hz smoothing).
  host.setHostParameter(EngineHost::kMasterVolumeParameter, 0.0f);
  for (int i = 0; i < 40; ++i)
    host.processBlock(buffer, midi);
  CHECK(buffer.getRMSLevel(0, 0, 512) < 1e-3f);
  host.setHostParameter(EngineHost::kMasterVolumeParameter, 0.5f);

  // It is the output level, not the patch's: half the value halves what comes out, the
  // master's own level is left alone, and loading a patch does not move it.
  float master_gain = host.editor().patch().master.fader.params.count("gain") ? host.editor().patch().master.fader.params.at("gain") : 1.0f;
  for (int i = 0; i < 4; ++i)
    host.processBlock(buffer, midi);
  float unity = buffer.getRMSLevel(0, 0, 512);
  host.setHostParameter(EngineHost::kMasterVolumeParameter, 0.25f);
  host.idle();
  for (int i = 0; i < 2; ++i)
    host.processBlock(buffer, midi);
  CHECK(std::abs(buffer.getRMSLevel(0, 0, 512) - unity * 0.5f) < unity * 0.05f);
  float after = host.editor().patch().master.fader.params.count("gain") ? host.editor().patch().master.fader.params.at("gain") : 1.0f;
  CHECK(after == master_gain);
  REQUIRE(host.editor().load(init));
  host.idle();
  CHECK(host.hostParameter(EngineHost::kMasterVolumeParameter) == 0.25f);
  host.setHostParameter(EngineHost::kMasterVolumeParameter, 0.5f);
  REQUIRE(host.editor().load(init));
  host.idle();
  midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 100);
  host.processBlock(buffer, midi);
  midi.clear();
  for (int i = 0; i < 20; ++i)
    host.processBlock(buffer, midi);

  // An automation slot drives the parameter it is assigned to.
  std::string osc = host.editor().patch().chains[0].sources[0].id;
  REQUIRE(host.editor().setAutomationSlot(5, osc + ".transpose"));
  host.idle();
  CHECK(host.hostParameterName(EngineHost::kFirstSlotParameter + 5).find("transpose") != std::string::npos);
  host.setHostParameter(EngineHost::kFirstSlotParameter + 5, 1.0f);
  graph::Node* node = host.builder().node(osc);
  CHECK(node->param(node->findParam("transpose")).get() == node->type().params[node->findParam("transpose")].max);

  // Macros.
  host.setHostParameter(EngineHost::kFirstMacroParameter + 2, 0.75f);
  CHECK(host.builder().node("macro3")->param(0).get() == 0.75f);
  CHECK(host.hostParameterName(EngineHost::kFirstMacroParameter) == "Macro 1");
}

TEST_CASE("patch v3: the editor's keyboard plays notes through the engine host", "[patch3]") {
  // Issue #8: keys clicked on the editor's keyboard go down and up like MIDI notes.
  EngineHost host;
  Patch init = initPatch();
  init.voice.oversampling = 1;
  REQUIRE(host.editor().load(init));
  host.prepare(kSampleRate);
  host.idle();

  AudioBuffer<float> buffer(2, 512);
  MidiBuffer midi;
  host.processBlock(buffer, midi);
  CHECK(buffer.getRMSLevel(0, 0, 512) < 1e-6f);

  host.playKey(60, 1.0f, true);
  for (int i = 0; i < 20; ++i)
    host.processBlock(buffer, midi);
  CHECK(host.keyHeld(60));
  CHECK(buffer.getRMSLevel(0, 0, 512) > 0.05f);

  host.playKey(60, 0.0f, false);
  for (int i = 0; i < 200; ++i)
    host.processBlock(buffer, midi);
  CHECK_FALSE(host.keyHeld(60));
  CHECK(buffer.getRMSLevel(0, 0, 512) < 1e-4f);

  // Out-of-range keys are ignored.
  host.playKey(-1, 1.0f, true);
  host.playKey(128, 1.0f, true);
  host.processBlock(buffer, midi);
  CHECK(buffer.getRMSLevel(0, 0, 512) < 1e-4f);
}

TEST_CASE("patch v3: module settings paste between modules of the same type", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string chain = editor.patch().chains[0].id;
  std::string first = editor.addInsert(chain, "filter.ladder");
  std::string second = editor.addInsert(chain, "filter.ladder");
  std::string other = editor.addInsert(chain, "filter.comb");
  REQUIRE(editor.setParam(first, "cutoff", 33.0f));
  REQUIRE(editor.setParam(first, "resonance", 0.8f));

  json copied = moduleToJson(*editor.patch().findModule(first));
  Module source;
  REQUIRE(moduleFromJson(copied, source));
  REQUIRE(editor.pasteSettings(second, source));
  CHECK(editor.patch().findModule(second)->params.at("cutoff") == 33.0f);
  CHECK(editor.patch().findModule(second)->name != source.name + "x");
  CHECK_FALSE(editor.pasteSettings(other, source));

  REQUIRE(editor.undo());
  CHECK(editor.patch().findModule(second)->params.count("cutoff") == 0);
}

TEST_CASE("patch v3: tuning and MPE are part of the patch and reach the engine", "[patch3]") {
  // 24 equal steps per octave: a semitone key plays a quarter tone.
  StringArray scala;
  scala.add("! quarter tones");
  scala.add("24-TET");
  scala.add("24");
  for (int i = 1; i <= 24; ++i)
    scala.add(String(50.0 * i, 1));
  Tuning quarter;
  quarter.loadScalaFile(scala);
  REQUIRE_FALSE(quarter.isDefault());

  EngineHost host;
  Patch patch = initPatch();
  patch.voice.oversampling = 1;
  patch.voice.mpe = true;
  patch.voice.tuning = quarter.stateToJson();
  REQUIRE(host.editor().load(patch));
  host.prepare(kSampleRate);
  host.idle();

  // Both survive a save and load.
  Patch loaded;
  REQUIRE(fromJson(toJson(host.editor().patch()), loaded));
  CHECK(loaded.voice.mpe);
  CHECK(loaded.voice.tuning == patch.voice.tuning);

  host.engine().voices().noteOn(61, 1.0f, 0, 1);
  CHECK_THAT(host.engine().voices().lastActiveNote(), Catch::Matchers::WithinAbs(60.5f, 1e-3f));
  host.engine().voices().allNotesOff(0);

  // Back to 12-TET.
  patch::VoiceSettings voice = host.editor().patch().voice;
  voice.tuning = json();
  REQUIRE(host.editor().setVoice(voice));
  host.engine().voices().noteOn(62, 1.0f, 0, 1);
  CHECK_THAT(host.engine().voices().lastActiveNote(), Catch::Matchers::WithinAbs(62.0f, 1e-3f));
}

TEST_CASE("patch v3: tempo-synced phases follow the song position", "[patch3]") {
  // The phaser's sweep is placed by song time (upstream correctToTime): restating the same
  // position changes nothing, a jump moves the sweep.
  auto render = [](double jump) {
    Host host;
    REQUIRE_FALSE(host.editor->addEffect(kMasterId, "fx.phaser").empty());
    REQUIRE(host.editor->setParam(host.editor->patch().chains[0].sources[0].id, "random_phase", 0.0f));
    host.engine.voices().noteOn(48, 1.0f, 0, 0);
    host.render(20);
    CHECK_THAT(host.engine.songPosition(), Catch::Matchers::WithinAbs(20.0 * kBlock / kSampleRate, 1e-9));
    host.engine.setSongPosition(host.engine.songPosition() + jump);
    return host.render(20);
  };
  std::vector<float> steady = render(0.0);
  std::vector<float> same = render(0.0);
  std::vector<float> jumped = render(0.37);
  CHECK(steady == same);
  float difference = 0.0f;
  for (size_t i = 0; i < steady.size(); ++i)
    difference = std::max(difference, std::abs(steady[i] - jumped[i]));
  CHECK(difference > 0.01f);
}

TEST_CASE("patch v3: a global LFO in Sync mode takes its phase from the song position", "[patch3]") {
  // A 1 Hz global LFO on the master gain. It gets no notes, so only the song position can
  // place it (issue #7): jumping by whole cycles changes nothing, by half a cycle it does.
  auto render = [](double jump) {
    Host host;
    PatchEditor& editor = *host.editor;
    REQUIRE(editor.setParam(editor.patch().chains[0].sources[0].id, "random_phase", 0.0f));
    std::string lfo = editor.addModulator("mod.lfo.global");
    REQUIRE_FALSE(lfo.empty());
    REQUIRE(editor.setParam(lfo, "sync", 0.0f));      // seconds, not tempo
    REQUIRE(editor.setParam(lfo, "frequency", 0.0f)); // 2^0 = 1 Hz
    REQUIRE(editor.setParam(lfo, "sync_type", 1.0f)); // Sync
    REQUIRE_FALSE(editor.addRouting(lfo, std::string(kMasterId) + ".gain", 1.0f).empty());
    host.engine.voices().noteOn(48, 1.0f, 0, 0);
    host.render(40);
    host.engine.setSongPosition(10.0 + jump);
    std::vector<float> after = host.render(80);
    return after;
  };
  auto difference = [](const std::vector<float>& a, const std::vector<float>& b) {
    float largest = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
      largest = std::max(largest, std::abs(a[i] - b[i]));
    return largest;
  };
  std::vector<float> at_ten = render(0.0);
  CHECK(difference(at_ten, render(3.0)) < 1e-3f);
  CHECK(difference(at_ten, render(0.5)) > 0.01f);
}

TEST_CASE("patch v3: MIDI learn maps a controller to a parameter", "[patch3]") {
  EngineHost host;
  Patch init = initPatch();
  init.voice.oversampling = 1;
  REQUIRE(host.editor().load(init));
  host.prepare(kSampleRate);
  host.idle();
  std::string osc = host.editor().patch().chains[0].sources[0].id;
  std::string target = osc + ".transpose";
  graph::Node* node = host.builder().node(osc);
  int param = node->findParam("transpose");
  const graph::ParamSpec& spec = node->type().params[param];

  AudioBuffer<float> buffer(2, 256);
  auto send = [&](int cc, int value) {
    MidiBuffer midi;
    midi.addEvent(MidiMessage::controllerEvent(1, cc, value), 0);
    host.processBlock(buffer, midi);
  };

  // Learning: the next controller moved is mapped.
  host.startMidiLearn(target);
  CHECK(host.midiLearning());
  send(21, 64);
  CHECK_FALSE(host.midiLearning());
  host.idle();
  CHECK(host.editor().midiMappingFor(target) == 21);
  REQUIRE(host.editor().patch().midi_map.size() == 1);

  // The controller drives the parameter over its range, and the patch keeps the value.
  send(21, 127);
  CHECK(node->param(param).get() == spec.max);
  send(21, 0);
  CHECK(node->param(param).get() == spec.min);
  host.idle();
  CHECK(host.editor().patch().findModule(osc)->params.at("transpose") == spec.min);

  // Other controllers do nothing; the mapping saves, and goes with the module.
  send(22, 127);
  CHECK(node->param(param).get() == spec.min);
  Patch loaded;
  REQUIRE(fromJson(toJson(host.editor().patch()), loaded));
  CHECK(loaded.midi_map == host.editor().patch().midi_map);
  REQUIRE(host.editor().removeModule(osc));
  CHECK(host.editor().patch().midi_map.empty());
}

#include "preset_library.h"

TEST_CASE("patch v3: the preset library reads, searches and filters patches", "[patch3]") {
  TemporaryFile temp_root;
  File root = temp_root.getFile();
  REQUIRE(root.createDirectory());
  auto write = [&](const String& path, const std::string& name, std::vector<std::string> tags,
                   const std::string& author = "") {
    Patch patch = initPatch();
    patch.name = name;
    patch.author = author;
    patch.tags = std::move(tags);
    File file = root.getChildFile(path);
    file.getParentDirectory().createDirectory();
    REQUIRE(file.replaceWithText(toJson(patch).dump()));
  };
  write("Basses/Sub One.modulith", "Sub One", { "Bass", "Dark" }, "ana");
  write("Basses/Reese.modulith", "Reese", { "bass", "Wide" });
  write("Pads/Warm/Glass Pad.modulith", "Glass Pad", { "Pad" }, "ana");
  write("Loose Lead.modulith", "Loose Lead", {});
  REQUIRE(root.getChildFile("not a patch.modulith").replaceWithText("{\"format\": 1}"));

  PresetLibrary library(root);
  std::vector<PresetInfo> presets = library.scan();
  REQUIRE(presets.size() == 4);
  CHECK(presets[0].name == "Loose Lead"); // root folder first, then by folder and name
  CHECK(presets[1].folder == "Basses");
  CHECK(presets[1].name == "Reese");
  CHECK(presets[3].folder == "Pads/Warm");

  auto names = [](const std::vector<PresetInfo>& found) {
    std::vector<std::string> result;
    for (const PresetInfo& preset : found)
      result.push_back(preset.name);
    return result;
  };
  CHECK(names(PresetLibrary::filter(presets, { "ana", {}, "" })) == std::vector<std::string>{ "Sub One", "Glass Pad" });
  CHECK(names(PresetLibrary::filter(presets, { "", { "BASS" }, "" })) == std::vector<std::string>{ "Reese", "Sub One" });
  CHECK(names(PresetLibrary::filter(presets, { "", { "bass", "dark" }, "" })) == std::vector<std::string>{ "Sub One" });
  CHECK(names(PresetLibrary::filter(presets, { "", {}, "Pads" })) == std::vector<std::string>{ "Glass Pad" });
  CHECK(names(PresetLibrary::filter(presets, { "warm glass", {}, "" })) == std::vector<std::string>{ "Glass Pad" });

  std::vector<std::pair<std::string, int>> tags = PresetLibrary::tagCounts(presets);
  REQUIRE(tags.size() == 4);
  CHECK(tags[0].first == "bass"); // Reese is read first
  CHECK(tags[0].second == 2);

  std::vector<std::string> folders = library.folders();
  CHECK(folders == std::vector<std::string>{ "", "Basses", "Pads", "Pads/Warm" });

  // A changed file is read again; others come from the cache.
  write("Basses/Reese.modulith", "Reese 2", { "bass" });
  root.getChildFile("Basses/Reese.modulith").setLastModificationTime(Time::getCurrentTime() + RelativeTime::seconds(5));
  CHECK(names(library.scan())[1] == "Reese 2");
  root.deleteRecursively();
}

TEST_CASE("patch v3: patch info and tags are one undoable edit", "[patch3]") {
  Host host;
  REQUIRE(host.editor->setInfo("Bright Keys", "me", "a note", { "Keys", "Bright" }));
  CHECK(host.editor->patch().tags == std::vector<std::string>{ "Keys", "Bright" });
  Patch loaded;
  REQUIRE(fromJson(toJson(host.editor->patch()), loaded));
  CHECK(loaded.tags == host.editor->patch().tags);
  CHECK(loaded.author == "me");
  REQUIRE(host.editor->undo());
  CHECK(host.editor->patch().tags.empty());
  CHECK(host.editor->patch().name == "Init");
}

TEST_CASE("patch v3: module state edits apply without a rebuild and group into one undo step", "[patch3]") {
  Host host;
  std::string osc = host.editor->patch().chains[0].sources[0].id;
  const graph::Program* program = host.engine.latestProgram();
  json saw = host.editor->patch().findModule(osc)->state;

  LineGenerator line;
  line.initTriangle();
  line.render();
  Wavetable wavetable(kNumOscillatorWaveFrames);
  WavetableCreator creator(&wavetable);
  creator.initFromLineGenerator(&line);
  json triangle = creator.stateToJson();

  host.editor->beginGesture();
  REQUIRE(host.editor->setState(osc, json()));
  REQUIRE(host.editor->setState(osc, triangle));
  host.editor->endGesture();
  CHECK(host.engine.latestProgram() == program); // no new program compiled
  CHECK(host.editor->patch().findModule(osc)->state == triangle);
  CHECK(host.builder->wavetableCreator(osc)->stateToJson() == triangle);

  REQUIRE(host.editor->undo());
  CHECK(host.editor->patch().findModule(osc)->state == saw);
  CHECK_FALSE(host.editor->canUndo());
}

TEST_CASE("patch v3: nodes nothing listens to are compiled but not run", "[patch3]") {
  Host host;
  auto active = [&](const std::string& id) {
    const graph::Node* node = host.builder->node(id);
    const graph::Program* program = host.engine.latestProgram();
    for (graph::Phase phase : { graph::Phase::kGlobal, graph::Phase::kVoice, graph::Phase::kPost }) {
      for (const graph::Step& step : program->phase(phase)) {
        if (step.node == node)
          return step.active;
      }
    }
    FAIL("no step for " << id);
    return false;
  };
  std::string osc = host.editor->patch().chains[0].sources[0].id;
  std::string env = host.editor->patch().modulators[0].id;
  CHECK(active(osc));
  CHECK(active(env)); // shapes the chain fader

  std::string lfo = host.editor->addModulator("mod.lfo");
  REQUIRE_FALSE(lfo.empty());
  CHECK_FALSE(active(lfo));
  std::string routing = host.editor->addRouting(lfo, osc + ".transpose", 0.2f);
  REQUIRE_FALSE(routing.empty());
  CHECK(active(lfo));

  // A chain sent nowhere stops running, and so does what only it reads.
  std::string chain = host.editor->patch().chains[0].id;
  REQUIRE(host.editor->setChainLanes(chain, {}));
  host.render(10); // the send fades out first
  host.editor->idle();
  CHECK_FALSE(active(osc));
  CHECK_FALSE(active(lfo));
  CHECK(active(env)); // a voice-lifetime envelope keeps running
}

TEST_CASE("patch v3: the voice pass renders the same on one thread or four", "[patch3]") {
  auto render = [](int workers) {
    // Upstream kernels seed their random generators from one process-wide counter; start
    // both renders from the same seed.
    utils::RandomGenerator::next_seed_ = 0;
    EngineHost host(workers);
    host.engine().setParallelThreshold(0.0); // use the workers every block
    Patch patch = initPatch();
    patch.voice.oversampling = 1;
    patch.voice.polyphony = 16;
    REQUIRE(host.editor().load(patch));
    PatchEditor& editor = host.editor();
    std::string chain = editor.patch().chains[0].id;
    std::string osc = editor.patch().chains[0].sources[0].id;
    std::string filter = editor.addInsert(chain, "filter.ladder");
    std::string second = editor.addChain("gen.wavetable");
    std::string osc2 = editor.patch().chains[1].sources[0].id;
    REQUIRE(editor.setFmSource(osc2, 0, osc));
    std::string lfo = editor.addModulator("mod.lfo");
    std::string rnd = editor.addModulator("mod.random");
    REQUIRE_FALSE(editor.addRouting(lfo, filter + ".cutoff", 0.4f).empty());
    REQUIRE_FALSE(editor.addRouting(rnd, osc2 + ".pan", 0.3f).empty());
    REQUIRE_FALSE(editor.addRouting("voice.velocity", osc + ".wave_frame", 0.5f).empty());
    REQUIRE_FALSE(editor.addEffect(kMasterId, "fx.chorus").empty());
    host.prepare(kSampleRate);
    host.idle();

    std::vector<float> out;
    AudioBuffer<float> buffer(2, 256);
    for (int block = 0; block < 120; ++block) {
      MidiBuffer midi;
      if (block < 8)
        midi.addEvent(MidiMessage::noteOn(1, 48 + block * 3, 0.5f + block * 0.05f), block * 7);
      if (block == 60)
        for (int n = 0; n < 8; n += 2)
          midi.addEvent(MidiMessage::noteOff(1, 48 + n * 3), 0);
      if (block == 40) // an edit mid-note: crossfades in every context
        REQUIRE_FALSE(editor.addInsert(second, "insert.distortion").empty());
      if (block == 41)
        host.idle();
      host.processBlock(buffer, midi);
      for (int i = 0; i < 256; ++i)
        out.push_back(buffer.getSample(0, i));
    }
    CHECK(host.engine().numActiveVoices() > 0);
    return out;
  };
  render(0); // builds upstream's one-time static tables (some take a seed on first use)
  std::vector<float> single = render(0);
  std::vector<float> threaded = render(3);
  CHECK(rms(single) > 0.01f);
  REQUIRE(single.size() == threaded.size());
  int different = 0;
  size_t first = single.size();
  for (size_t i = 0; i < single.size(); ++i) {
    if (single[i] != threaded[i] && first == single.size())
      first = i;
    different += single[i] != threaded[i];
  }
  INFO("first difference at sample " << first << ": " << (first < single.size() ? single[first] : 0.0f) << " vs "
                                     << (first < single.size() ? threaded[first] : 0.0f));
  CHECK(different == 0);
}

#include "vital_import.h"

TEST_CASE("patch v3: upstream presets convert into chains, a lane and routings", "[patch3]") {
  // A synthetic upstream preset: osc 1 to Filter 1, osc 2 to both filters (FM from osc 1),
  // osc 3 straight to the effects; reverb before chorus; an LFO on osc 1's wave frame whose
  // amount macro 1 modulates.
  json settings = {
    { "osc_1_on", 1.0 },        { "osc_1_destination", 0.0 },     { "osc_1_transpose", 12.0 },
    { "osc_2_on", 1.0 },        { "osc_2_destination", 2.0 },     { "osc_2_distortion_type", 7.0 },
    { "osc_3_on", 1.0 },        { "osc_3_destination", 3.0 },     { "filter_1_on", 1.0 },
    { "filter_1_model", 2.0 },  { "filter_1_cutoff", 40.0 },      { "filter_2_on", 1.0 },
    { "reverb_on", 1.0 },       { "chorus_on", 1.0 },             { "polyphony", 12.0 },
    { "oversampling", 2.0 },    { "macro_control_1", 0.25 },      { "modulation_1_amount", 0.5 },
    { "modulation_1_bipolar", 1.0 }, { "modulation_2_amount", 0.3 },
  };
  // Reverb (index 8) first, then chorus (0): find the order code by search.
  for (int code = 0; code < 362880; ++code) {
    int order[9];
    for (int i = 0; i < 9; ++i)
      order[i] = i;
    int c = code;
    for (int i = 0; i < 9; ++i) {
      int remaining = 9 - i, index = remaining - 1, inversions = c % remaining;
      c /= remaining;
      int placement = order[index - inversions];
      for (int j = index - inversions; j < index; ++j)
        order[j] = order[j + 1];
      order[index] = placement;
    }
    if (order[0] == 8 && order[1] == 0) {
      settings["effect_chain_order"] = code;
      break;
    }
  }
  settings["modulations"] = json::array({ { { "source", "lfo_1" }, { "destination", "osc_1_wave_frame" } },
                                          { { "source", "macro_control_1" }, { "destination", "modulation_1_amount" } } });
  json vital = { { "preset_name", "Test" }, { "author", "someone" }, { "preset_style", "Lead" },
                 { "macro1", "BRIGHT" }, { "settings", settings }, { "synth_version", "1.5.5" } };

  Patch patch;
  std::vector<std::string> notes;
  std::string error;
  REQUIRE(importVitalPreset(vital, patch, &notes, &error));
  INFO(error);
  CHECK(patch.tags == std::vector<std::string>{ "Lead" });
  CHECK(patch.voice.polyphony == 12);
  CHECK(patch.voice.oversampling == 4);
  CHECK(patch.macros[0].name == "BRIGHT");

  // osc 2 runs once, in a chain with no output that feeds both filter chains; Filter 1 also
  // has osc 1; osc 3 goes straight to the effects.
  REQUIRE(patch.chains.size() == 4);
  const Chain& both = patch.chains[0];
  const Chain& first = patch.chains[1];
  const Chain& second = patch.chains[2];
  CHECK(both.name == "Both Filters");
  CHECK(both.lanes.empty());
  CHECK(both.inserts.empty());
  REQUIRE(both.sources.size() == 1);
  CHECK(first.name == "Filter 1");
  CHECK(first.inputs == std::vector<std::string>{ both.id });
  REQUIRE(first.sources.size() == 1);
  REQUIRE(first.inserts.size() == 1);
  CHECK(first.inserts[0].type == "filter.ladder");
  CHECK(first.inserts[0].params.at("cutoff") == 40.0f);
  CHECK(first.sources[0].params.at("transpose") == 12.0f);
  CHECK(both.sources[0].fm_a == first.sources[0].id); // FM from osc 1
  CHECK(second.name == "Filter 2");
  CHECK(second.sources.empty());
  CHECK(second.inputs == std::vector<std::string>{ both.id });
  CHECK(patch.chains[3].name == "Effects In");
  CHECK(patch.chains[3].inserts.empty());
  int oscillators = 0;
  for (const Module* module : patch.allModules())
    oscillators += module->type == "gen.wavetable";
  CHECK(oscillators == 3);

  REQUIRE(patch.lanes.size() == 1);
  REQUIRE(patch.lanes[0].effects.size() == 2);
  CHECK(patch.lanes[0].effects[0].type == "fx.reverb");
  CHECK(patch.lanes[0].effects[1].type == "fx.chorus");

  // Envelope 1 on each chain's output, the LFO routing, and the macro on its amount.
  int envelope_routings = 0;
  const Routing* lfo_routing = nullptr;
  const Routing* macro_routing = nullptr;
  for (const Routing& routing : patch.routings) {
    if (routing.target.find(".gain") != std::string::npos)
      envelope_routings++;
    if (routing.target == patch.chains[1].sources[0].id + ".wave_frame")
      lfo_routing = &routing;
    if (routing.source == "macro1")
      macro_routing = &routing;
  }
  CHECK(envelope_routings == 3);
  REQUIRE(lfo_routing);
  CHECK(lfo_routing->amount == 0.5f);
  CHECK(lfo_routing->bipolar);
  REQUIRE(macro_routing);
  CHECK(macro_routing->target == lfo_routing->id + ".amount");

  // It plays.
  Host host;
  REQUIRE(host.editor->load(patch));
  host.engine.voices().noteOn(60, 1.0f, 0, 0);
  std::vector<float> out = host.render(60);
  CHECK(finite(out));
  CHECK(rms(out, 2000) > 0.001f);
}

TEST_CASE("patch v3: a chain can take another chain's sources as input", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string first = editor.patch().chains[0].id;
  std::string second = editor.addChain("gen.wavetable");
  REQUIRE_FALSE(second.empty());
  std::string filter = editor.addInsert(second, "filter.analog");
  REQUIRE(editor.setChainInputs(second, { first }));
  // The input chain's oscillator now also runs through the second chain's filter: the
  // second chain sums its own oscillator and the first chain's before the filter.
  host.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK(rms(host.render(60), 2000) > 0.05f);

  // Loops are refused, removing the input chain clears the reference, and it saves.
  CHECK_FALSE(editor.setChainInputs(first, { second }));
  Patch loaded;
  REQUIRE(fromJson(toJson(editor.patch()), loaded));
  CHECK(loaded.findChain(second)->inputs == std::vector<std::string>{ first });
  REQUIRE(editor.removeChain(first));
  CHECK(editor.patch().findChain(second)->inputs.empty());
}

TEST_CASE("patch v3: clearing a lane's effects is one undoable step and drops their routings", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string lane = editor.patch().lanes[0].id;
  std::string chorus = editor.addEffect(lane, "fx.chorus");
  std::string reverb = editor.addEffect(lane, "fx.reverb");
  REQUIRE_FALSE(editor.addEffect(kMasterId, "fx.delay").empty());
  std::string lfo = editor.addModulator("mod.lfo.global");
  REQUIRE_FALSE(editor.addRouting(lfo, chorus + ".dry_wet", 0.3f).empty());
  size_t routings = editor.patch().routings.size();

  REQUIRE(editor.clearEffects(lane));
  CHECK(editor.patch().findLane(lane)->effects.empty());
  CHECK(editor.patch().routings.size() == routings - 1);
  CHECK(editor.patch().master.effects.size() == 1); // other containers untouched
  REQUIRE(editor.undo());
  CHECK(editor.patch().findLane(lane)->effects.size() == 2);
  CHECK(editor.patch().routings.size() == routings);

  REQUIRE(editor.clearEffects(kMasterId));
  CHECK(editor.patch().master.effects.empty());
  CHECK_FALSE(editor.clearEffects("nope"));
}

TEST_CASE("patch v3: a generator's inserts, or every generator, can be removed in one step", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string chain = editor.patch().chains[0].id;
  REQUIRE_FALSE(editor.addInsert(chain, "filter.ladder").empty());
  REQUIRE_FALSE(editor.addInsert(chain, "insert.distortion").empty());
  REQUIRE_FALSE(editor.addChain("gen.wavetable").empty());

  REQUIRE(editor.clearInserts(chain));
  CHECK(editor.patch().findChain(chain)->inserts.empty());
  CHECK(editor.patch().findChain(chain)->sources.size() == 1);
  REQUIRE(editor.undo());
  CHECK(editor.patch().findChain(chain)->inserts.size() == 2);

  REQUIRE(editor.clearChains());
  CHECK(editor.patch().chains.empty());
  host.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK(finite(host.render(20))); // an empty patch still runs (silently)
  REQUIRE(editor.undo());
  CHECK(editor.patch().chains.size() == 2);
}

TEST_CASE("patch v3: every modulator can be removed in one step", "[patch3]") {
  Host host;
  PatchEditor& editor = *host.editor;
  std::string osc = editor.patch().chains[0].sources[0].id;
  std::string lfo = editor.addModulator("mod.lfo");
  REQUIRE_FALSE(editor.addRouting(lfo, osc + ".transpose", 0.2f).empty());
  size_t modulators = editor.patch().modulators.size();
  size_t routings = editor.patch().routings.size();
  REQUIRE(modulators >= 2); // the init envelope and the LFO

  REQUIRE(editor.clearModulators());
  CHECK(editor.patch().modulators.empty());
  CHECK(editor.patch().routings.empty()); // both came from modulators
  host.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK(finite(host.render(20)));
  REQUIRE(editor.undo());
  CHECK(editor.patch().modulators.size() == modulators);
  CHECK(editor.patch().routings.size() == routings);
}

TEST_CASE("patch v3: velocity tracking scales a voice by the square of its blend to velocity", "[patch3]") {
  // The level of a note played at half velocity, for a tracking amount.
  auto level = [](float track) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    init.voice.velocity_track = track;
    REQUIRE(host.editor().load(init));
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 512);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 60, 0.5f), 0);
    buffer.clear();
    host.processBlock(buffer, midi);
    midi.clear();
    for (int i = 0; i < 4; ++i)
      host.processBlock(buffer, midi);
    // The level over many blocks, not one: the unison voices' random phases make a single
    // short block read a little high or low (enough to fail on some CPUs).
    double sum = 0.0;
    constexpr int kBlocks = 32;
    for (int i = 0; i < kBlocks; ++i) {
      host.processBlock(buffer, midi);
      float rms = buffer.getRMSLevel(0, 0, 512);
      sum += static_cast<double>(rms) * rms;
    }
    return static_cast<float>(std::sqrt(sum / kBlocks));
  };
  float untracked = level(0.0f);
  REQUIRE(untracked > 0.01f);
  // Full tracking: gain is velocity squared.
  float velocity = MidiMessage::noteOn(1, 60, 0.5f).getFloatVelocity();
  float expected = untracked * velocity * velocity;
  CHECK(std::abs(level(1.0f) - expected) < expected * 0.05f);
  // Reversed: softer notes come out louder than untracked.
  CHECK(level(-1.0f) > untracked * 1.5f);

  // It is part of the patch.
  Patch patch = initPatch();
  patch.voice.velocity_track = 0.75f;
  Patch loaded;
  std::string error;
  REQUIRE(fromJson(toJson(patch), loaded, &error));
  CHECK(std::abs(loaded.voice.velocity_track - 0.75f) < 1e-6f);
}

namespace {
  // Plays one note on a patch whose only source is a generator of `type`, set up by
  // `configure`, and returns the left channel after the attack.
  std::vector<float> playGenerator(const std::string& type,
                                   const std::function<void(PatchEditor&, const std::string&)>& configure, int note = 69,
                                   int blocks = 200) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    std::string chain = host.editor().patch().chains[0].id;
    std::string old = host.editor().patch().chains[0].sources[0].id;
    std::string id = host.editor().addSource(chain, type);
    REQUIRE(!id.empty());
    REQUIRE(host.editor().removeModule(old));
    if (configure)
      configure(host.editor(), id);
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, note, 1.0f), 0);
    std::vector<float> left;
    for (int b = 0; b < blocks; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      if (b >= 20) // past the attack
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(0, i));
    }
    return left;
  }

  int risingCrossings(const std::vector<float>& samples) {
    int count = 0;
    for (size_t i = 1; i < samples.size(); ++i)
      count += samples[i - 1] <= 0.0f && samples[i] > 0.0f ? 1 : 0;
    return count;
  }

  // How bright a signal is: the level of its sample-to-sample change against its own level.
  float brightness(const std::vector<float>& samples) {
    double change = 0.0, level = 0.0;
    for (size_t i = 1; i < samples.size(); ++i) {
      change += (samples[i] - samples[i - 1]) * (samples[i] - samples[i - 1]);
      level += samples[i] * samples[i];
    }
    return static_cast<float>(std::sqrt(change / std::max(level, 1e-12)));
  }
} // namespace

TEST_CASE("patch v3: the classic oscillator plays every shape in tune, with sync, sub and unison", "[patch3]") {
  // A sine at A4: 440 cycles a second.
  std::vector<float> sine = playGenerator("gen.analog", [](PatchEditor& editor, const std::string& id) {
    REQUIRE(editor.setParam(id, "shape", 4.0f));
  });
  REQUIRE(rms(sine) > 0.01f);
  double seconds = static_cast<double>(sine.size()) / kSampleRate;
  CHECK(std::abs(risingCrossings(sine) / seconds - 440.0) < 3.0);

  // Every shape sounds, stays finite and stays in range.
  for (int shape = 0; shape < 5; ++shape) {
    std::vector<float> out = playGenerator("gen.analog", [shape](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setParam(id, "shape", static_cast<float>(shape)));
    });
    CHECK(finite(out));
    CHECK(rms(out) > 0.01f);
    CHECK(*std::max_element(out.begin(), out.end()) < 4.0f);
  }

  // A saw is brighter than a sine; sync makes the saw brighter still.
  auto saw = [](float sync) {
    return playGenerator("gen.analog", [sync](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setParam(id, "shape", 0.0f));
      REQUIRE(editor.setParam(id, "sync", sync));
    });
  };
  std::vector<float> plain = saw(0.0f);
  CHECK(brightness(plain) > brightness(sine) * 2.0f);
  std::vector<float> synced = saw(0.5f);
  CHECK(finite(synced));
  CHECK(brightness(synced) > brightness(plain) * 1.2f);
  // Sync leaves the pitch alone: the wave still repeats 440 times a second (checked on the
  // sine, whose restarts add one clean cycle boundary per period).

  // The sub adds level an octave down: with it, the sine's cycle count halves (the sub
  // dominates) and the level rises.
  std::vector<float> with_sub = playGenerator("gen.analog", [](PatchEditor& editor, const std::string& id) {
    REQUIRE(editor.setParam(id, "shape", 4.0f));
    REQUIRE(editor.setParam(id, "sub_level", 1.0f));
    REQUIRE(editor.setParam(id, "sub_shape", 1.0f)); // sine
  });
  CHECK(rms(with_sub) > rms(sine) * 1.2f);

  // Unison: seven detuned voices beat against each other, so the level moves over time
  // where one voice holds steady.
  std::vector<float> unison = playGenerator(
      "gen.analog",
      [](PatchEditor& editor, const std::string& id) {
        REQUIRE(editor.setParam(id, "shape", 4.0f));
        REQUIRE(editor.setParam(id, "unison_voices", 7.0f));
        REQUIRE(editor.setParam(id, "unison_detune", 0.5f));
      },
      69, 400);
  CHECK(finite(unison));
  auto wobble = [](const std::vector<float>& samples) {
    float low = 1e9f, high = 0.0f;
    for (size_t start = 0; start + 4800 <= samples.size(); start += 4800) {
      std::vector<float> window(samples.begin() + static_cast<long>(start), samples.begin() + static_cast<long>(start) + 4800);
      float level = rms(window);
      low = std::min(low, level);
      high = std::max(high, level);
    }
    return high / std::max(low, 1e-6f);
  };
  CHECK(wobble(unison) > wobble(sine) * 1.2f);
}

TEST_CASE("patch v3: the noise generator makes coloured and keytracked noise", "[patch3]") {
  auto noise = [](float type, float colour, int note = 69) {
    return playGenerator(
        "gen.noise",
        [type, colour](PatchEditor& editor, const std::string& id) {
          REQUIRE(editor.setParam(id, "type", type));
          REQUIRE(editor.setParam(id, "colour", colour));
        },
        note);
  };
  std::vector<float> white = noise(0.0f, 0.0f);
  REQUIRE(finite(white));
  REQUIRE(rms(white) > 0.01f);
  // Colour tilts it: darker below zero, brighter above.
  std::vector<float> dark = noise(0.0f, -1.0f);
  std::vector<float> bright = noise(0.0f, 1.0f);
  CHECK(finite(dark));
  CHECK(finite(bright));
  CHECK(brightness(dark) < brightness(white) * 0.7f);
  CHECK(brightness(bright) > brightness(white) * 1.1f);

  // The keytracked kinds move at the note's rate: far less sample-to-sample change than
  // white noise, and more of it on a higher note.
  std::vector<float> stepped_low = noise(1.0f, 0.0f, 45);
  std::vector<float> stepped_high = noise(1.0f, 0.0f, 81);
  CHECK(rms(stepped_low) > 0.01f);
  CHECK(brightness(stepped_low) < brightness(white) * 0.5f);
  CHECK(brightness(stepped_high) > brightness(stepped_low) * 1.5f);
  std::vector<float> smooth = noise(2.0f, 0.0f, 45);
  CHECK(rms(smooth) > 0.01f);
  CHECK(brightness(smooth) < brightness(stepped_low));
}

TEST_CASE("patch v3: the new generators are part of the patch like any other", "[patch3]") {
  Patch patch = initPatch();
  PatchBuilder* none = nullptr;
  (void)none;
  EngineHost host(0);
  REQUIRE(host.editor().load(patch));
  std::string chain = host.editor().patch().chains[0].id;
  std::string analog = host.editor().addSource(chain, "gen.analog");
  std::string noise = host.editor().addSource(chain, "gen.noise");
  REQUIRE(!analog.empty());
  REQUIRE(!noise.empty());
  REQUIRE(host.editor().setParam(analog, "width", 0.25f));
  // They save, load, and take a routing.
  REQUIRE(!host.editor().addRouting(host.editor().patch().macros[0].id, analog + ".width", 0.5f).empty());
  Patch loaded;
  std::string error;
  REQUIRE(fromJson(host.editor().saveJson(), loaded, &error));
  REQUIRE(loaded.findModule(analog) != nullptr);
  CHECK(loaded.findModule(analog)->type == "gen.analog");
  CHECK(loaded.findModule(noise)->type == "gen.noise");
  // And undo takes them away again.
  host.editor().undo();
  host.editor().undo();
  host.editor().undo();
  host.editor().undo();
  CHECK(host.editor().patch().findModule(analog) == nullptr);
}

namespace {
  // The pitch of a steady or ringing tone: the lag (in the range around `expected` hertz)
  // at which it best matches itself.
  double pitchOf(const std::vector<float>& samples, double expected) {
    int low = static_cast<int>(kSampleRate / (expected * 1.5));
    int high = static_cast<int>(kSampleRate / (expected / 1.5));
    size_t length = std::min<size_t>(samples.size() - static_cast<size_t>(high) - 2, 16000);
    double mean = 0.0;
    for (float sample : samples)
      mean += sample;
    mean /= static_cast<double>(samples.size());
    double best = -1e30, best_lag = low;
    for (int lag = low; lag <= high; ++lag) {
      double sum = 0.0;
      for (size_t i = 0; i < length; ++i)
        sum += (samples[i] - mean) * (samples[i + static_cast<size_t>(lag)] - mean);
      if (sum > best) {
        best = sum;
        best_lag = lag;
      }
    }
    return kSampleRate / best_lag;
  }

  using Setup = std::function<void(PatchEditor&, const std::string&)>;
  Setup with(std::vector<std::pair<std::string, float>> values) {
    return [values](PatchEditor& editor, const std::string& id) {
      for (const auto& [name, value] : values)
        REQUIRE(editor.setParam(id, name, value));
    };
  }
} // namespace

TEST_CASE("patch v3: the string generator rings in tune and answers its controls", "[patch3]") {
  std::vector<float> pluck = playGenerator("gen.string", with({ { "decay", 0.9f } }), 57, 120);
  REQUIRE(finite(pluck));
  REQUIRE(rms(pluck) > 0.005f);
  CHECK(std::abs(pitchOf(pluck, 220.0) - 220.0) < 220.0 * 0.02); // A3, within 2%

  // A short decay dies away; a long one is still ringing.
  auto tail = [](float decay) {
    std::vector<float> out = playGenerator("gen.string", with({ { "decay", decay } }), 57, 220);
    std::vector<float> end(out.end() - 4800, out.end());
    return rms(end);
  };
  CHECK(tail(0.2f) < tail(0.9f) * 0.2f);
  // More damping, darker.
  std::vector<float> bright = playGenerator("gen.string", with({ { "damping", 0.05f }, { "decay", 0.9f } }), 57, 60);
  std::vector<float> dull = playGenerator("gen.string", with({ { "damping", 0.9f }, { "decay", 0.9f } }), 57, 60);
  CHECK(brightness(dull) < brightness(bright) * 0.6f);
  // Every exciter makes sound, and the bow keeps it going.
  for (int exciter = 0; exciter < 4; ++exciter) {
    std::vector<float> out =
        playGenerator("gen.string", with({ { "exciter_type", static_cast<float>(exciter) }, { "decay", 0.8f } }), 57, 120);
    CHECK(finite(out));
    CHECK(rms(out) > 0.002f);
    CHECK(*std::max_element(out.begin(), out.end()) < 6.0f);
  }
}

TEST_CASE("patch v3: the FM generator is a sine until modulated, in every wiring", "[patch3]") {
  std::vector<float> plain = playGenerator("gen.fm", with({ { "m1_amount", 0.0f } }));
  REQUIRE(rms(plain) > 0.01f);
  double seconds = static_cast<double>(plain.size()) / kSampleRate;
  CHECK(std::abs(risingCrossings(plain) / seconds - 440.0) < 3.0);
  for (int wiring = 0; wiring < 3; ++wiring) {
    std::vector<float> out = playGenerator(
        "gen.fm", with({ { "algorithm", static_cast<float>(wiring) }, { "m1_amount", 0.6f }, { "m2_amount", 0.5f },
                         { "m3_amount", 0.4f }, { "feedback", 0.5f } }));
    CHECK(finite(out));
    CHECK(rms(out) > 0.01f);
    CHECK(brightness(out) > brightness(plain) * 1.5f); // modulation adds partials
    CHECK(*std::max_element(out.begin(), out.end()) < 2.0f);
  }
}

TEST_CASE("patch v3: the sine and alias generators play their shapes in tune", "[patch3]") {
  std::vector<float> sine = playGenerator("gen.sine", nullptr);
  REQUIRE(rms(sine) > 0.01f);
  double seconds = static_cast<double>(sine.size()) / kSampleRate;
  CHECK(std::abs(risingCrossings(sine) / seconds - 440.0) < 3.0);
  for (int shape = 0; shape < 6; ++shape) {
    std::vector<float> out =
        playGenerator("gen.sine", with({ { "shape", static_cast<float>(shape) }, { "feedback", 0.4f } }));
    CHECK(finite(out));
    CHECK(rms(out) > 0.005f);
    // A rectified sine repeats twice a cycle: it sounds an octave up.
    double expected = shape == 2 ? 880.0 : 440.0;
    CHECK(std::abs(pitchOf(out, expected) - expected) < expected * 0.02);
  }
  // High cut darkens; unison widens the level's movement without breaking it.
  std::vector<float> saw_like = playGenerator("gen.sine", with({ { "shape", 4.0f }, { "feedback", 0.8f } }));
  std::vector<float> cut =
      playGenerator("gen.sine", with({ { "shape", 4.0f }, { "feedback", 0.8f }, { "high_cut", 0.4f } }));
  CHECK(brightness(cut) < brightness(saw_like) * 0.8f);
  CHECK(finite(playGenerator("gen.sine", with({ { "unison_voices", 7.0f }, { "unison_detune", 0.5f } }))));

  for (int shape = 0; shape < 5; ++shape) {
    std::vector<float> out = playGenerator("gen.alias", with({ { "shape", static_cast<float>(shape) } }));
    CHECK(finite(out));
    CHECK(rms(out) > 0.005f);
    if (shape < 4) {
      CAPTURE(shape);
      CHECK(std::abs(pitchOf(out, 440.0) - 440.0) < 440.0 * 0.02);
    }
  }
  // The mangling adds grit to a sine.
  std::vector<float> clean = playGenerator("gen.alias", with({ { "shape", 3.0f } }));
  std::vector<float> mangled =
      playGenerator("gen.alias", with({ { "shape", 3.0f }, { "wrap", 0.6f }, { "bitcrush", 0.7f }, { "mask", 0.3f } }));
  CHECK(finite(mangled));
  CHECK(brightness(mangled) > brightness(clean) * 2.0f);
}

TEST_CASE("patch v3: the modal generator rings every body in tune and dies away", "[patch3]") {
  for (int body = 0; body < 6; ++body) {
    std::vector<float> out =
        playGenerator("gen.modal", with({ { "body", static_cast<float>(body) }, { "decay", 0.8f } }), 57, 120);
    CHECK(finite(out));
    CHECK(rms(out) > 0.001f);
    CHECK(*std::max_element(out.begin(), out.end()) < 6.0f);
  }
  // A string body rings at the note (its modes are whole multiples).
  std::vector<float> string = playGenerator(
      "gen.modal", with({ { "body", 0.0f }, { "decay", 0.9f }, { "damping", 0.1f }, { "noise", 0.0f } }), 57, 120);
  CHECK(std::abs(pitchOf(string, 220.0) - 220.0) < 220.0 * 0.02);
  // Decay sets how long it rings; sustain keeps it sounding.
  auto tail = [](float decay, float sustain) {
    std::vector<float> out = playGenerator("gen.modal", with({ { "decay", decay }, { "sustain", sustain } }), 57, 220);
    std::vector<float> end(out.end() - 4800, out.end());
    return rms(end);
  };
  CHECK(tail(0.2f, 0.0f) < tail(0.9f, 0.0f) * 0.2f);
  CHECK(tail(0.2f, 1.0f) > tail(0.2f, 0.0f) * 5.0f);
}

namespace {
  // A sampler's settings with a sample made by `fill` (phase 0..1 along it), `seconds` long.
  Setup sampled(const std::function<float(float)>& fill, float seconds, std::vector<std::pair<std::string, float>> values) {
    return [=](PatchEditor& editor, const std::string& id) {
      int length = static_cast<int>(seconds * kSampleRate);
      std::vector<float> data(static_cast<size_t>(length));
      for (int i = 0; i < length; ++i)
        data[static_cast<size_t>(i)] = fill(static_cast<float>(i) / length);
      modulith::Sample sample;
      sample.loadSample(data.data(), length, static_cast<int>(kSampleRate));
      REQUIRE(editor.setState(id, sample.stateToJson()));
      for (const auto& [name, value] : values)
        REQUIRE(editor.setParam(id, name, value));
    };
  }

  float largestStep(const std::vector<float>& samples) {
    float largest = 0.0f;
    for (size_t i = 1; i < samples.size(); ++i)
      largest = std::max(largest, std::abs(samples[i] - samples[i - 1]));
    return largest;
  }
} // namespace

TEST_CASE("patch v3: the sampler loops, bounces, reverses and plays once, in tune with its root", "[patch3]") {
  // Half a second of a 240 Hz sine: a whole number of cycles, so it loops cleanly.
  auto sine = [](float t) { return 0.8f * std::sin(6.2831853f * 120.0f * t); };
  auto tail = [](const std::vector<float>& out) {
    std::vector<float> end(out.end() - 4800, out.end());
    return rms(end);
  };

  // Without keytrack every key plays it as recorded; with it, the root key does.
  std::vector<float> plain = playGenerator("gen.sampler", sampled(sine, 0.5f, {}), 72);
  REQUIRE(finite(plain));
  REQUIRE(rms(plain) > 0.05f);
  CHECK(std::abs(pitchOf(plain, 240.0) - 240.0) < 240.0 * 0.02);
  std::vector<float> at_root = playGenerator("gen.sampler", sampled(sine, 0.5f, { { "keytrack", 1.0f } }), 60);
  CHECK(std::abs(pitchOf(at_root, 240.0) - 240.0) < 240.0 * 0.02);
  std::vector<float> octave = playGenerator("gen.sampler", sampled(sine, 0.5f, { { "keytrack", 1.0f } }), 72);
  CHECK(std::abs(pitchOf(octave, 480.0) - 480.0) < 480.0 * 0.02);
  std::vector<float> moved =
      playGenerator("gen.sampler", sampled(sine, 0.5f, { { "keytrack", 1.0f }, { "root", 72.0f } }), 72);
  CHECK(std::abs(pitchOf(moved, 240.0) - 240.0) < 240.0 * 0.02);

  // One shot and reverse end; loop and ping-pong keep going. (200 blocks is over a second.)
  CHECK(tail(playGenerator("gen.sampler", sampled(sine, 0.5f, { { "mode", 0.0f } }))) < 1e-4f);
  CHECK(tail(playGenerator("gen.sampler", sampled(sine, 0.5f, { { "mode", 3.0f } }))) < 1e-4f);
  CHECK(tail(playGenerator("gen.sampler", sampled(sine, 0.5f, { { "mode", 1.0f } }))) > 0.05f);
  CHECK(tail(playGenerator("gen.sampler", sampled(sine, 0.5f, { { "mode", 2.0f } }))) > 0.05f);
  CHECK(rms(playGenerator("gen.sampler", sampled(sine, 0.5f, { { "mode", 3.0f } }), 69, 60)) > 0.05f);

  // The loop points choose what repeats: silence first, then the sine.
  auto late = [&](float t) { return t < 0.5f ? 0.0f : sine(t); };
  CHECK(tail(playGenerator("gen.sampler", sampled(late, 0.5f, { { "loop_start", 0.5f } }))) > 0.05f);
  CHECK(tail(playGenerator("gen.sampler", sampled(late, 0.5f, { { "loop_end", 0.45f } }))) < 1e-4f);
  // Start skips the silence in a one shot.
  std::vector<float> skipped =
      playGenerator("gen.sampler", sampled(late, 0.5f, { { "mode", 0.0f }, { "start", 0.5f } }), 69, 40);
  CHECK(rms(skipped) > 0.05f);

  // A ramp jumps where its loop joins; the crossfade smooths the jump away.
  auto ramp = [](float t) { return 2.0f * t - 1.0f; };
  std::vector<float> jump = playGenerator("gen.sampler", sampled(ramp, 0.25f, { { "loop_start", 0.5f } }));
  std::vector<float> faded =
      playGenerator("gen.sampler", sampled(ramp, 0.25f, { { "loop_start", 0.5f }, { "crossfade", 1.0f } }));
  CHECK(largestStep(jump) > 0.3f);
  CHECK(largestStep(faded) < largestStep(jump) * 0.1f);
  // Ping-pong turns round instead of jumping.
  CHECK(largestStep(playGenerator("gen.sampler", sampled(ramp, 0.25f, { { "loop_start", 0.5f }, { "mode", 2.0f } }))) <
        0.05f);

  // Unison and the other switches play without breaking.
  std::vector<float> wide = playGenerator(
      "gen.sampler", sampled(sine, 0.5f, { { "unison_voices", 6.0f }, { "unison_detune", 0.6f }, { "snap", 1.0f },
                                           { "random_phase", 1.0f }, { "loop_start", 0.2f }, { "loop_end", 0.7f } }));
  CHECK(finite(wide));
  CHECK(rms(wide) > 0.02f);
  CHECK(*std::max_element(wide.begin(), wide.end()) < 4.0f);
}

TEST_CASE("patch v3: a sampler saved with loop and bounce switches gets its play mode", "[patch3]") {
  auto mode = [](std::map<std::string, float> params) {
    modulith::patch::Module module;
    module.type = "gen.sampler";
    module.params = std::move(params);
    modulith::patch::upgradeSampler(module);
    CHECK(module.params.count("loop") == 0);
    CHECK(module.params.count("bounce") == 0);
    return module.params.count("mode") ? module.params.at("mode") : 1.0f;
  };
  CHECK(mode({ { "loop", 0.0f } }) == 0.0f);
  CHECK(mode({ { "loop", 1.0f } }) == 1.0f);
  CHECK(mode({ { "bounce", 1.0f } }) == 2.0f);
  CHECK(mode({ { "loop", 0.0f }, { "mode", 3.0f } }) == 3.0f);
  CHECK(mode({}) == 1.0f);
}

namespace {
  // A generator of `type` driven by a silent sine an octave up; returns what is heard.
  std::vector<float> playDriven(const std::string& type, int target, float amount, bool amount_as_value_edit = false) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    PatchEditor& editor = host.editor();
    std::string chain = editor.patch().chains[0].id;
    std::string old = editor.patch().chains[0].sources[0].id;
    std::string carrier = editor.addSource(chain, type);
    std::string driver = editor.addSource(chain, "gen.sine");
    REQUIRE(editor.removeModule(old));
    REQUIRE(editor.setParam(driver, "level", 0.0f));
    REQUIRE(editor.setParam(driver, "transpose", 12.0f));
    if (target >= 0) {
      modulith::patch::Drive drive{ driver, target, amount_as_value_edit ? 0.0f : amount };
      REQUIRE(editor.setDrives(carrier, { drive }));
      if (amount_as_value_edit) {
        drive.amount = amount;
        REQUIRE(editor.setDrives(carrier, { drive }));
      }
    }
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 57, 1.0f), 0);
    std::vector<float> left;
    for (int b = 0; b < 120; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      if (b >= 20)
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(0, i));
    }
    return left;
  }
} // namespace

TEST_CASE("patch v3: one generator drives another's phase, pitch or level", "[patch3]") {
  for (const char* type : { "gen.sine", "gen.fm", "gen.alias", "gen.wavetable" }) {
    CAPTURE(type);
    std::vector<float> plain = playDriven(type, -1, 0.0f);
    REQUIRE(rms(plain) > 0.01f);
    for (int target : { 0, 1 }) {
      CAPTURE(target);
      std::vector<float> driven = playDriven(type, target, 0.7f);
      CHECK(finite(driven));
      CHECK(rms(driven) > 0.01f);
      CHECK(brightness(driven) > brightness(plain) * 1.2f); // FM adds partials
      // No amount, no change.
      CHECK(std::abs(brightness(playDriven(type, target, 0.0f)) - brightness(plain)) < brightness(plain) * 0.02f);
    }
  }
  // Pitch only for the classic oscillator and the sampler; level for everything.
  CHECK(brightness(playDriven("gen.analog", 1, 0.7f)) != brightness(playDriven("gen.analog", -1, 0.0f)));
  for (const char* type : { "gen.sine", "gen.analog", "gen.noise", "gen.string" }) {
    CAPTURE(type);
    std::vector<float> plain = playDriven(type, -1, 0.0f);
    std::vector<float> ring = playDriven(type, 2, 1.0f);
    CHECK(finite(ring));
    CHECK(rms(ring) > 0.0005f);
    CHECK(std::abs(rms(ring) - rms(plain)) > rms(plain) * 0.05f); // fully ring modulated: not the same signal
  }
  // Moving only the amount reaches the running graph.
  std::vector<float> edited = playDriven("gen.sine", 0, 0.7f, true);
  CHECK(brightness(edited) > brightness(playDriven("gen.sine", -1, 0.0f)) * 1.2f);
}

TEST_CASE("patch v3: drives are saved, checked and dropped with their source", "[patch3]") {
  EngineHost host(0);
  REQUIRE(host.editor().load(initPatch()));
  PatchEditor& editor = host.editor();
  std::string chain = editor.patch().chains[0].id;
  std::string sine = editor.addSource(chain, "gen.sine");
  std::string noise = editor.addSource(chain, "gen.noise");
  REQUIRE(editor.setDrives(sine, { { noise, 0, 0.25f }, { noise, 2, 0.5f } }));
  // Noise has no phase to drive, and nothing drives itself.
  CHECK_FALSE(editor.setDrives(noise, { { sine, 0, 0.5f } }));
  CHECK_FALSE(editor.setDrives(sine, { { sine, 2, 0.5f } }));
  CHECK(editor.setDrives(noise, { { sine, 2, 0.5f } })); // a loop is allowed: it reads the last block

  Patch loaded;
  std::string error;
  REQUIRE(modulith::patch::fromJson(modulith::patch::toJson(editor.patch()), loaded, &error));
  const modulith::patch::Module* saved = loaded.findModule(sine);
  REQUIRE(saved);
  REQUIRE(saved->drives.size() == 2);
  CHECK(saved->drives[0].source == noise);
  CHECK(saved->drives[0].target == 0);
  CHECK(saved->drives[0].amount == 0.25f);
  CHECK(saved->drives[1].target == 2);

  REQUIRE(editor.removeModule(noise));
  CHECK(editor.patch().findModule(sine)->drives.empty());
}

TEST_CASE("patch v3: the granular generator plays grains of its sample in tune", "[patch3]") {
  auto sine = [](float t) { return 0.8f * std::sin(6.2831853f * 120.0f * t); }; // 240 Hz over half a second
  // Long grains of a sine are that sine; the root key plays it as recorded.
  std::vector<float> at_root =
      playGenerator("gen.grain", sampled(sine, 0.5f, { { "size", 0.9f }, { "spray", 0.0f }, { "pan_random", 0.0f } }), 60);
  REQUIRE(finite(at_root));
  REQUIRE(rms(at_root) > 0.02f);
  CHECK(std::abs(pitchOf(at_root, 240.0) - 240.0) < 240.0 * 0.03);
  std::vector<float> octave =
      playGenerator("gen.grain", sampled(sine, 0.5f, { { "size", 0.9f }, { "spray", 0.0f }, { "pan_random", 0.0f } }), 72);
  CHECK(std::abs(pitchOf(octave, 480.0) - 480.0) < 480.0 * 0.03);

  // Sparse short grains leave gaps; dense ones fill them.
  auto level = [&](float density) {
    return rms(playGenerator("gen.grain", sampled(sine, 0.5f, { { "size", 0.2f }, { "density", density } }), 60));
  };
  CHECK(level(0.9f) > level(0.2f) * 1.5f);

  // The position chooses the material: silence in the first half, the sine in the second.
  auto late = [&](float t) { return t < 0.5f ? 0.0f : sine(t); };
  CHECK(rms(playGenerator("gen.grain", sampled(late, 0.5f, { { "position", 0.2f }, { "spray", 0.0f } }), 60)) < 1e-4f);
  CHECK(rms(playGenerator("gen.grain", sampled(late, 0.5f, { { "position", 0.75f }, { "spray", 0.0f } }), 60)) > 0.02f);
  // Unfrozen, the position travels on into the sine.
  CHECK(rms(playGenerator("gen.grain",
                          sampled(late, 0.5f, { { "position", 0.2f }, { "spray", 0.0f }, { "freeze", 0.0f } }), 60)) >
        0.02f);

  // Every shape and switch plays without breaking, and the level holds as grains pile up.
  for (float shape : { 0.0f, 0.3f, 0.5f, 1.0f }) {
    for (float sync : { 0.0f, 1.0f }) {
      CAPTURE(shape, sync);
      std::vector<float> out = playGenerator(
          "gen.grain", sampled(sine, 0.5f, { { "shape", shape }, { "reverse", 1.0f }, { "tempo_sync", sync },
                                             { "pitch_random", 0.5f }, { "grains", 48.0f }, { "density", 1.0f } }),
          60);
      CHECK(finite(out));
      CHECK(rms(out) > 0.005f);
      CHECK(*std::max_element(out.begin(), out.end()) < 4.0f);
    }
  }
  // Each grain may stray in length, level and direction; the level one makes the cloud quieter.
  std::vector<float> even = playGenerator("gen.grain", sampled(sine, 0.5f, { { "pan_random", 0.0f } }), 60);
  std::vector<float> uneven =
      playGenerator("gen.grain", sampled(sine, 0.5f, { { "pan_random", 0.0f }, { "level_random", 1.0f } }), 60);
  CHECK(rms(uneven) < rms(even) * 0.9f);
  std::vector<float> stray = playGenerator(
      "gen.grain", sampled(sine, 0.5f, { { "size_random", 1.0f }, { "direction_random", 0.5f }, { "level_random", 0.5f } }),
      60);
  CHECK(finite(stray));
  CHECK(rms(stray) > 0.01f);
  CHECK(*std::max_element(stray.begin(), stray.end()) < 4.0f);
  // Scan sets how fast, and which way, the position travels: from the sine half back into
  // the silent half, or not at all.
  auto ending = [&](float scan) {
    std::vector<float> out = playGenerator(
        "gen.grain", sampled(late, 0.5f, { { "position", 0.6f }, { "spray", 0.0f }, { "freeze", 0.0f },
                                           { "scan", scan }, { "size", 0.2f } }),
        60, 50); // a quarter of a second in all: not long enough to wrap round the sample
    return rms(std::vector<float>(out.end() - 2400, out.end()));
  };
  CHECK(ending(0.0f) > 0.02f); // stays in the sine
  CHECK(ending(-1.0f) < 0.005f); // has gone back into the silence
  CHECK(ending(0.25f) > 0.02f); // creeps forward, still in the sine

  // A per-grain low-pass darkens; resonance and a straying cutoff stay in bounds.
  auto buzz = [](float t) {
    float value = 0.0f;
    for (int k = 1; k <= 24; ++k)
      value += std::sin(6.2831853f * 120.0f * k * t) / k;
    return value * 0.4f;
  };
  std::vector<float> open = playGenerator("gen.grain", sampled(buzz, 0.5f, {}), 60);
  std::vector<float> closed = playGenerator("gen.grain", sampled(buzz, 0.5f, { { "filter", 0.3f } }), 60);
  CHECK(brightness(closed) < brightness(open) * 0.6f);
  std::vector<float> ringing = playGenerator(
      "gen.grain", sampled(buzz, 0.5f, { { "filter", 0.5f }, { "resonance", 1.0f }, { "filter_random", 1.0f } }), 60);
  CHECK(finite(ringing));
  CHECK(rms(ringing) > 0.005f);
  CHECK(*std::max_element(ringing.begin(), ringing.end()) < 6.0f);
  // Unison streams detune the cloud: a steady sine becomes a beating one, still at its pitch.
  std::vector<float> streams = playGenerator(
      "gen.grain", sampled(sine, 0.5f, { { "size", 0.9f }, { "spray", 0.0f }, { "unison_voices", 6.0f },
                                         { "unison_detune", 0.5f }, { "grains", 96.0f } }),
      60);
  CHECK(finite(streams));
  CHECK(rms(streams) > 0.02f);
  CHECK(std::abs(pitchOf(streams, 240.0) - 240.0) < 240.0 * 0.05);
  CHECK(*std::max_element(streams.begin(), streams.end()) < 4.0f);
  // Size sync takes the grain's length from the tempo (120 at rest): a 64th note is far
  // shorter than the size knob's own shortest half-way setting, so the same density leaves gaps.
  float timed = rms(playGenerator("gen.grain", sampled(sine, 0.5f, { { "size", 0.0f }, { "size_sync", 1.0f },
                                                                       { "density", 0.3f }, { "grains", 4.0f } }), 60));
  CHECK(timed > 0.001f);
  CHECK(finite(playGenerator("gen.grain", sampled(sine, 0.5f, { { "size", 1.0f }, { "size_sync", 1.0f } }), 60)));

  // Grains arrive at random moments: the cloud has no beat of its own. A regular train of
  // short grains would repeat exactly; this one does not.
  std::vector<float> cloud = playGenerator(
      "gen.grain", sampled(sine, 0.5f, { { "size", 0.25f }, { "density", 0.6f }, { "spray", 0.0f },
                                         { "pan_random", 0.0f }, { "grains", 8.0f } }),
      60);
  auto level_in = [&](size_t from) {
    return rms(std::vector<float>(cloud.begin() + static_cast<long>(from), cloud.begin() + static_cast<long>(from + 2400)));
  };
  float lowest = 1e9f, highest = 0.0f;
  for (size_t from = 0; from + 2400 <= cloud.size(); from += 2400) {
    lowest = std::min(lowest, level_in(from));
    highest = std::max(highest, level_in(from));
  }
  CHECK(highest > lowest * 1.15f);
  // The envelope's ends are silent and its middle full, whatever the shape.
  for (float shape : { 0.0f, 0.5f, 1.0f }) {
    CHECK(modulith::GrainGenerator::window(shape, 0.0f) == 0.0f);
    CHECK(std::abs(modulith::GrainGenerator::window(shape, 0.5f) - 1.0f) < 1e-4f);
    CHECK(modulith::GrainGenerator::window(shape, 1.0f) < 1e-4f);
  }
  CHECK(modulith::GrainGenerator::window(0.0f, 0.1f) > modulith::GrainGenerator::window(0.5f, 0.1f)); // squarer
  CHECK(modulith::GrainGenerator::window(1.0f, 0.1f) < modulith::GrainGenerator::window(0.5f, 0.1f)); // smoother
}

TEST_CASE("patch v3: the harmonic generator sums its drawn partials", "[patch3]") {
  std::vector<float> saw = playGenerator("gen.harmonic", nullptr);
  REQUIRE(finite(saw));
  REQUIRE(rms(saw) > 0.05f);
  CHECK(std::abs(pitchOf(saw, 440.0) - 440.0) < 440.0 * 0.02);
  CHECK(*std::max_element(saw.begin(), saw.end()) < 3.5f);

  // One drawn partial is a sine; a second set to morph to adds its own.
  auto drawn = [](std::vector<float> a, std::vector<float> b, std::vector<std::pair<std::string, float>> values) {
    return [=](PatchEditor& editor, const std::string& id) {
      json state;
      state["a"] = a;
      state["b"] = b;
      REQUIRE(editor.setState(id, state));
      for (const auto& [name, value] : values)
        REQUIRE(editor.setParam(id, name, value));
    };
  };
  std::vector<float> sine = playGenerator("gen.harmonic", drawn({ 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, {}));
  double seconds = static_cast<double>(sine.size()) / kSampleRate;
  CHECK(std::abs(risingCrossings(sine) / seconds - 440.0) < 3.0);
  CHECK(brightness(sine) < brightness(saw) * 0.5f);
  std::vector<float> fourth =
      playGenerator("gen.harmonic", drawn({ 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { { "morph", 1.0f } }));
  CHECK(std::abs(risingCrossings(fourth) / seconds - 1760.0) < 12.0);

  // Fewer partials and a downward tilt are darker; the balance and stretch change the tone.
  CHECK(brightness(playGenerator("gen.harmonic", with({ { "partials", 0.0f } }))) < brightness(saw) * 0.9f);
  CHECK(brightness(playGenerator("gen.harmonic", with({ { "tilt", -0.8f } }))) < brightness(saw) * 0.6f);
  CHECK(brightness(playGenerator("gen.harmonic", with({ { "tilt", 0.5f } }))) > brightness(saw) * 1.2f);
  for (auto values : { std::pair<std::string, float>{ "odd_even", -1.0f }, { "odd_even", 1.0f }, { "stretch", 1.0f },
                       { "stretch", -1.0f } }) {
    std::vector<float> out = playGenerator("gen.harmonic", with({ values }));
    CHECK(finite(out));
    CHECK(rms(out) > 0.05f);
    CHECK(std::abs(brightness(out) - brightness(saw)) > brightness(saw) * 0.02f);
  }
}

#include "multisample.h"

TEST_CASE("patch v3: SFZ text becomes regions", "[patch3]") {
  std::vector<modulith::patch::SfzRegion> regions = modulith::patch::parseSfz(R"(
    // a comment
    <control> default_path=Samples\
    <global> volume=-6 loop_mode=no_loop
    <group> lokey=c2 hikey=b3 pitch_keycenter=c3 hivel=63
    <region> sample=soft low.wav tune=50
    <region> sample=loud low.wav lovel=64 hivel=127 loop_mode=loop_continuous loop_start=10 loop_end=900
    <group> key=f#4 seq_length=2
    <region> sample=one.wav seq_position=1
    <region> sample=two.wav seq_position=2 pan=-100
  )");
  REQUIRE(regions.size() == 4);
  CHECK(regions[0].sample == "Samples/soft low.wav");
  CHECK(regions[0].zone.low_key == 36);
  CHECK(regions[0].zone.high_key == 59);
  CHECK(regions[0].zone.high_velocity == 63);
  CHECK(regions[0].zone.root == 47.5f); // c3 = 48, tuned up half a semitone
  CHECK(std::abs(regions[0].zone.gain - 0.501f) < 0.01f);
  CHECK_FALSE(regions[0].zone.loop);
  CHECK(regions[1].zone.low_velocity == 64);
  CHECK(regions[1].zone.high_velocity == 127);
  CHECK(regions[1].zone.loop);
  CHECK(regions[1].zone.loop_start == 10);
  CHECK(regions[1].zone.loop_end == 900);
  CHECK(regions[2].zone.low_key == 66);
  CHECK(regions[2].zone.high_key == 66);
  CHECK(regions[2].zone.root == 66.0f);
  CHECK(regions[2].zone.high_velocity == 127); // the first group's limit does not carry over
  CHECK(regions[3].zone.sequence_length == 2);
  CHECK(regions[3].zone.sequence_position == 2);
  CHECK(regions[3].zone.pan == -1.0f);
}

TEST_CASE("patch v3: the multisample generator plays an SFZ instrument across keys", "[patch3]") {
  // Two one-second recordings and the SFZ file that maps them, in a scratch folder.
  juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("modulith_sfz_test_" + juce::String(juce::Random::getSystemRandom().nextInt(1 << 30)));
  REQUIRE(folder.createDirectory());
  auto write = [&](const char* name, float hertz) {
    juce::AudioBuffer<float> audio(1, kSampleRate);
    for (int i = 0; i < kSampleRate; ++i)
      audio.setSample(0, i, 0.8f * std::sin(6.2831853f * hertz * i / kSampleRate));
    juce::File file = folder.getChildFile(name);
    std::unique_ptr<juce::FileOutputStream> stream = file.createOutputStream();
    REQUIRE(stream);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), kSampleRate, 1, 16, {}, 0));
    REQUIRE(writer);
    REQUIRE(writer->writeFromAudioSampleBuffer(audio, 0, kSampleRate));
  };
  write("low.wav", 240.0f);
  write("high.wav", 500.0f);
  juce::File sfz = folder.getChildFile("Test Keys.sfz");
  REQUIRE(sfz.replaceWithText("<region> sample=low.wav lokey=0 hikey=65 pitch_keycenter=60\n"
                              "<region> sample=high.wav lokey=66 hikey=127 pitch_keycenter=72\n"));

  std::string error;
  std::shared_ptr<const modulith::MultisampleData> instrument = modulith::patch::loadSfz(sfz, &error);
  REQUIRE(instrument);
  CHECK(instrument->name == "Test Keys");
  REQUIRE(instrument->zones.size() == 2);
  CHECK(instrument->zones[0].length == kSampleRate);
  CHECK(modulith::patch::loadSfz(sfz) == instrument); // cached while in use

  auto mapped = [&](std::vector<std::pair<std::string, float>> values) {
    return [&, values](PatchEditor& editor, const std::string& id) {
      json state;
      state["sfz"] = sfz.getFullPathName().toStdString();
      REQUIRE(editor.setState(id, state));
      for (const auto& [name, value] : values)
        REQUIRE(editor.setParam(id, name, value));
    };
  };
  // Each key plays its region's recording, moved from that region's root.
  std::vector<float> root = playGenerator("gen.multi", mapped({}), 60, 60);
  REQUIRE(finite(root));
  REQUIRE(rms(root) > 0.05f);
  CHECK(std::abs(pitchOf(root, 240.0) - 240.0) < 240.0 * 0.02);
  double up_two = 240.0 * std::pow(2.0, 2.0 / 12.0);
  CHECK(std::abs(pitchOf(playGenerator("gen.multi", mapped({}), 62, 60), up_two) - up_two) < up_two * 0.02);
  CHECK(std::abs(pitchOf(playGenerator("gen.multi", mapped({}), 72, 60), 500.0) - 500.0) < 500.0 * 0.02);
  // A one-second recording, not looped, is over after a second; start skips into it.
  std::vector<float> whole = playGenerator("gen.multi", mapped({}), 60, 260);
  CHECK(rms(std::vector<float>(whole.end() - 4800, whole.end())) < 1e-4f);
  std::vector<float> skipped = playGenerator("gen.multi", mapped({ { "start", 1.0f } }), 60, 130);
  CHECK(rms(std::vector<float>(skipped.end() - 4800, skipped.end())) < 1e-4f); // half skipped: done sooner
  // Without an instrument it is silent, not broken.
  CHECK(rms(playGenerator("gen.multi", nullptr, 60, 40)) < 1e-6f);

  CHECK(folder.deleteRecursively());
}

TEST_CASE("patch v3: the spectral generator plays a sample's spectrum at the note's pitch", "[patch3]") {
  // A bright 240 Hz tone: the note sets the pitch, the recording only the tone.
  auto bright = [](float t) {
    float value = 0.0f;
    for (int k = 1; k <= 20; ++k)
      value += std::sin(6.2831853f * 120.0f * k * t) / k;
    return value * 0.4f;
  };
  std::vector<float> played = playGenerator("gen.spectral", sampled(bright, 0.5f, {}), 69);
  REQUIRE(finite(played));
  REQUIRE(rms(played) > 0.02f);
  CHECK(std::abs(pitchOf(played, 440.0) - 440.0) < 440.0 * 0.02);
  CHECK(*std::max_element(played.begin(), played.end()) < 4.0f);

  // One harmonic is a sine; moving the formants up brightens the same spectrum.
  std::vector<float> one = playGenerator("gen.spectral", sampled(bright, 0.5f, { { "harmonics", 1.0f } }), 69);
  CHECK(brightness(one) < brightness(played) * 0.6f);
  auto dull = [](float t) { return 0.6f * std::sin(6.2831853f * 120.0f * t) + 0.1f * std::sin(6.2831853f * 240.0f * t); };
  std::vector<float> plain = playGenerator("gen.spectral", sampled(dull, 0.5f, { { "freeze", 1.0f } }), 45);
  std::vector<float> lifted =
      playGenerator("gen.spectral", sampled(dull, 0.5f, { { "freeze", 1.0f }, { "formant", 1.0f } }), 45);
  CHECK(brightness(lifted) > brightness(plain) * 1.15f);

  // Time is its own thing: frozen in the silent half it stays silent; moving, it reaches the tone.
  auto late = [&](float t) { return t < 0.5f ? 0.0f : bright(t); };
  CHECK(rms(playGenerator("gen.spectral", sampled(late, 0.5f, { { "position", 0.2f }, { "freeze", 1.0f } }), 69)) <
        1e-3f);
  CHECK(rms(playGenerator("gen.spectral", sampled(late, 0.5f, { { "position", 0.8f }, { "freeze", 1.0f } }), 69)) >
        0.02f);
  std::vector<float> moving = playGenerator("gen.spectral", sampled(late, 0.5f, { { "position", 0.2f } }), 69, 80);
  CHECK(rms(std::vector<float>(moving.end() - 4800, moving.end())) > 0.02f);
  // Not looped, it ends with the recording; noise and smear keep it finite.
  std::vector<float> once = playGenerator("gen.spectral", sampled(bright, 0.5f, { { "loop", 0.0f } }), 69, 200);
  CHECK(rms(std::vector<float>(once.end() - 4800, once.end())) < 1e-3f);
  std::vector<float> rough = playGenerator(
      "gen.spectral", sampled(bright, 0.5f, { { "noise", 1.0f }, { "smear", 1.0f }, { "speed", -1.5f } }), 69);
  CHECK(finite(rough));
  CHECK(rms(rough) > 0.01f);
}

TEST_CASE("patch v3: the audio input generator plays what comes into the plugin while a note is held", "[patch3]") {
  auto play = [](bool feed, std::vector<std::pair<std::string, float>> values, bool note = true) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    PatchEditor& editor = host.editor();
    std::string chain = editor.patch().chains[0].id;
    std::string old = editor.patch().chains[0].sources[0].id;
    std::string id = editor.addSource(chain, "gen.input");
    REQUIRE(editor.removeModule(old));
    for (const auto& [name, value] : values)
      REQUIRE(editor.setParam(id, name, value));
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    if (note)
      midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<float> left;
    int phase = 0;
    for (int b = 0; b < 100; ++b) {
      // A 300 Hz tone on the left only.
      for (int i = 0; i < 256; ++i, ++phase) {
        buffer.setSample(0, i, 0.5f * std::sin(6.2831853f * 300.0f * phase / kSampleRate));
        buffer.setSample(1, i, 0.0f);
      }
      host.processBlock(buffer, midi, feed);
      midi.clear();
      if (b >= 20)
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(1, i)); // the right output
    }
    return left;
  };
  // Stereo keeps the tone on the left: the right output is silent. "Left" puts it on both.
  CHECK(rms(play(true, {})) < 1e-4f);
  std::vector<float> both = play(true, { { "channel", 1.0f } });
  REQUIRE(finite(both));
  REQUIRE(rms(both) > 0.01f);
  CHECK(std::abs(pitchOf(both, 300.0) - 300.0) < 300.0 * 0.02);
  CHECK(rms(play(true, { { "channel", 2.0f } })) < 1e-4f); // the right input is empty
  // Gain scales it; the cuts take it away; no input or no note, no sound.
  CHECK(rms(play(true, { { "channel", 1.0f }, { "gain", 2.0f } })) > rms(both) * 1.8f);
  CHECK(rms(play(true, { { "channel", 1.0f }, { "high_cut", 0.1f } })) < rms(both) * 0.3f);
  CHECK(rms(play(true, { { "channel", 1.0f }, { "low_cut", 0.9f } })) < rms(both) * 0.3f);
  CHECK(rms(play(false, { { "channel", 1.0f } })) < 1e-6f);
  CHECK(rms(play(true, { { "channel", 1.0f } }, false)) < 1e-6f);
}

TEST_CASE("patch v3: the twist generator plays its models in tune at any sample rate", "[patch3]") {
  for (int model = 0; model < 24; ++model) {
    CAPTURE(model);
    std::vector<float> out = playGenerator("gen.twist", with({ { "model", static_cast<float>(model) } }), 57, 60);
    CHECK(finite(out));
    CHECK(rms(out) > 0.0005f);
    CHECK(*std::max_element(out.begin(), out.end()) < 2.0f);
  }
  // The plain waveform model at A3; the controls and the second output change the sound.
  std::vector<float> plain = playGenerator("gen.twist", nullptr, 57);
  CHECK(std::abs(pitchOf(plain, 220.0) - 220.0) < 220.0 * 0.02);
  for (const char* name : { "harmonics", "timbre", "morph" }) {
    CAPTURE(name);
    std::vector<float> low = playGenerator("gen.twist", with({ { name, 0.1f } }), 57);
    std::vector<float> high = playGenerator("gen.twist", with({ { name, 0.9f } }), 57);
    CHECK(std::abs(brightness(low) - brightness(high)) > 0.02f * brightness(low));
  }
  std::vector<float> aux = playGenerator("gen.twist", with({ { "aux_mix", 1.0f } }), 57);
  CHECK(rms(aux) > 0.01f);
  CHECK(std::abs(brightness(aux) - brightness(plain)) > 0.02f * brightness(plain));
  // Struck models die away; held ones do not.
  auto tail = [](float model) {
    std::vector<float> out = playGenerator("gen.twist", with({ { "model", model } }), 57, 400);
    return rms(std::vector<float>(out.end() - 4800, out.end()));
  };
  CHECK(tail(13.0f) < 0.002f); // a kick, two seconds on
  CHECK(tail(0.0f) > 0.02f);

  // The models run at 48 kHz inside: at another rate the pitch must still be right.
  EngineHost host(0);
  Patch init = initPatch();
  init.voice.oversampling = 1;
  REQUIRE(host.editor().load(init));
  std::string chain = host.editor().patch().chains[0].id;
  std::string old = host.editor().patch().chains[0].sources[0].id;
  REQUIRE(!host.editor().addSource(chain, "gen.twist").empty());
  REQUIRE(host.editor().removeModule(old));
  host.prepare(44100);
  host.idle();
  AudioBuffer<float> buffer(2, 256);
  MidiBuffer midi;
  midi.addEvent(MidiMessage::noteOn(1, 57, 1.0f), 0);
  std::vector<float> slower;
  for (int b = 0; b < 200; ++b) {
    buffer.clear();
    host.processBlock(buffer, midi);
    midi.clear();
    if (b >= 20)
      for (int i = 0; i < 256; ++i)
        slower.push_back(buffer.getSample(0, i));
  }
  // pitchOf counts in 48 kHz samples: 220 Hz at 44.1 kHz reads as 220 * 48000 / 44100.
  double reads_as = 220.0 * 48000.0 / 44100.0;
  CHECK(std::abs(pitchOf(slower, reads_as) - reads_as) < reads_as * 0.02);
}

TEST_CASE("patch v3: grains stay inside a loop and are cut from several samples", "[patch3]") {
  auto sine = [](float t) { return 0.8f * std::sin(6.2831853f * 120.0f * t); }; // 240 Hz over half a second
  auto late = [&](float t) { return t < 0.5f ? 0.0f : sine(t); };
  auto tail = [](const std::vector<float>& out) { return rms(std::vector<float>(out.end() - 4800, out.end())); };

  // A loop over the sine half: wherever the position points, and however long it travels,
  // grains come from inside it. A loop over the silent half is silent.
  std::vector<float> inside = playGenerator(
      "gen.grain", sampled(late, 0.5f, { { "loop", 1.0f }, { "loop_start", 0.55f }, { "loop_end", 0.95f },
                                         { "position", 0.1f }, { "freeze", 0.0f }, { "scan", 2.0f } }),
      60, 300);
  REQUIRE(finite(inside));
  CHECK(tail(inside) > 0.02f);
  CHECK(rms(std::vector<float>(inside.begin(), inside.begin() + 4800)) > 0.02f);
  std::vector<float> outside = playGenerator(
      "gen.grain", sampled(late, 0.5f, { { "loop", 1.0f }, { "loop_start", 0.05f }, { "loop_end", 0.4f },
                                         { "position", 0.8f }, { "freeze", 0.0f }, { "spray", 1.0f } }),
      60, 300);
  CHECK(rms(outside) < 1e-3f);
  // Without the loop the same travel passes through the silence.
  std::vector<float> free_run = playGenerator(
      "gen.grain", sampled(late, 0.5f, { { "position", 0.1f }, { "freeze", 0.0f }, { "scan", 2.0f }, { "spray", 0.0f },
                                         { "size", 0.2f } }),
      60, 300);
  float quietest = 1e9f;
  for (size_t from = 0; from + 2400 <= free_run.size(); from += 2400)
    quietest = std::min(quietest, rms(std::vector<float>(free_run.begin() + static_cast<long>(from),
                                                         free_run.begin() + static_cast<long>(from + 2400))));
  CHECK(quietest < 0.005f);
  // Grains longer than the loop go round it, both ways, without breaking.
  for (float reverse : { 0.0f, 1.0f }) {
    std::vector<float> round = playGenerator(
        "gen.grain", sampled(sine, 0.5f, { { "loop", 1.0f }, { "loop_start", 0.5f }, { "loop_end", 0.52f },
                                           { "size", 0.9f }, { "reverse", reverse }, { "spray", 0.0f } }),
        60);
    CHECK(finite(round));
    CHECK(rms(round) > 0.02f);
    CHECK(*std::max_element(round.begin(), round.end()) < 4.0f);
  }

  // A second sample an octave up in the next slot: grains are cut from the first only, or
  // from both.
  auto two = [&](float mode) {
    return [=](PatchEditor& editor, const std::string& id) {
      auto make = [](float cycles) {
        int length = kSampleRate / 2;
        std::vector<float> data(static_cast<size_t>(length));
        for (int i = 0; i < length; ++i)
          data[static_cast<size_t>(i)] = 0.8f * std::sin(6.2831853f * cycles * i / length);
        modulith::Sample sample;
        sample.loadSample(data.data(), length, kSampleRate);
        return sample.stateToJson();
      };
      json state = make(120.0f);
      state["more"] = json::array({ json(), make(240.0f) }); // slot 2 empty, slot 3 filled
      REQUIRE(editor.setState(id, state));
      for (auto [name, value] : std::vector<std::pair<std::string, float>>{
               { "sample_mode", mode }, { "size", 0.9f }, { "spray", 0.0f }, { "pan_random", 0.0f } })
        REQUIRE(editor.setParam(id, name, value));
    };
  };
  std::vector<float> first_only = playGenerator("gen.grain", two(0.0f), 60);
  REQUIRE(rms(first_only) > 0.02f);
  CHECK(std::abs(pitchOf(first_only, 240.0) - 240.0) < 240.0 * 0.03);
  for (float mode : { 1.0f, 2.0f }) {
    CAPTURE(mode);
    std::vector<float> both = playGenerator("gen.grain", two(mode), 60);
    CHECK(finite(both));
    CHECK(rms(both) > 0.02f);
    CHECK(brightness(both) > brightness(first_only) * 1.2f); // the octave is in there too
  }
}

TEST_CASE("patch v3: a generator's own amp envelope is off by default, shapes its level and holds the voice", "[patch3]") {
  // Off, hidden from the saved patch, and there for every generator.
  Patch init = initPatch();
  REQUIRE(init.chains.size() == 1);
  CHECK(init.chains[0].envelope.id == ampId(init.chains[0].id));
  CHECK(!init.chains[0].envelope.enabled);
  CHECK(toJson(init).dump().find("mix.amp") == std::string::npos);
  {
    EngineHost host(0);
    REQUIRE(host.editor().load(init));
    std::string added = host.editor().addChain("gen.analog");
    REQUIRE(!added.empty());
    const Chain* chain = host.editor().patch().findChain(added);
    REQUIRE(chain);
    CHECK(chain->envelope.type == "mix.amp");
    CHECK(!chain->envelope.enabled);
  }

  // A held note, then a release, on a generator at a fixed level (the init routing removed).
  // Returns the level while held (late, after any decay) and shortly after the key goes up.
  auto play = [](const std::function<void(PatchEditor&, const std::string& amp)>& configure) {
    EngineHost host(0);
    Patch patch = initPatch();
    patch.voice.oversampling = 1;
    patch.routings.clear();
    patch.chains[0].output.params["gain"] = 1.0f;
    REQUIRE(host.editor().load(patch));
    if (configure)
      configure(host.editor(), host.editor().patch().chains[0].envelope.id);
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<float> held, after;
    for (int b = 0; b < 260; ++b) {
      if (b == 200)
        midi.addEvent(MidiMessage::noteOff(1, 60), 0);
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      for (int i = 0; i < 256; ++i) {
        if (b >= 150 && b < 200)
          held.push_back(buffer.getSample(0, i));
        if (b >= 215 && b < 240)
          after.push_back(buffer.getSample(0, i));
      }
    }
    return std::make_pair(rms(held), rms(after));
  };

  // Off: the note sounds while held and is cut when the key goes up.
  auto off = play(nullptr);
  CHECK(off.first > 0.05f);
  CHECK(off.second < 0.001f);

  // On with a long release: the same level while held, and the voice rings on after the key.
  auto ringing = play([](PatchEditor& editor, const std::string& amp) {
    REQUIRE(editor.setEnabled(amp, true));
    REQUIRE(editor.setParam(amp, "sustain", 1.0f));
    REQUIRE(editor.setParam(amp, "release", 1.5f));
  });
  CHECK(ringing.first > off.first * 0.8f);
  CHECK(ringing.second > 0.01f);

  // On with no sustain and a short decay: silent by the time the note has been held a while.
  auto plucked = play([](PatchEditor& editor, const std::string& amp) {
    REQUIRE(editor.setEnabled(amp, true));
    REQUIRE(editor.setParam(amp, "sustain", 0.0f));
    REQUIRE(editor.setParam(amp, "decay", 0.5f));
  });
  CHECK(plucked.first < off.first * 0.05f);

  // Saved once it is on, and it comes back the same.
  Patch on = initPatch();
  on.chains[0].envelope.enabled = true;
  on.chains[0].envelope.params["release"] = 1.25f;
  Patch loaded;
  REQUIRE(fromJson(toJson(on), loaded));
  CHECK(loaded.chains[0].envelope.enabled);
  CHECK(loaded.chains[0].envelope.params.at("release") == 1.25f);
  CHECK(loaded.chains[0].envelope.id == ampId(loaded.chains[0].id));
}

TEST_CASE("patch v3: every Airwindows effect runs, with its own controls, and the choice is saved", "[patch3]") {
  const std::vector<modulith::graph::AirwindowsInfo>& all = modulith::graph::airwindowsAlgorithms();
  REQUIRE(all.size() >= 70);
  // No effect has more controls than the module offers.
  for (const modulith::graph::AirwindowsInfo& info : all) {
    CHECK(static_cast<int>(info.params.size()) <= modulith::graph::kAirwindowsControls);
    CHECK(info.params.size() == info.defaults.size());
    CHECK(!info.name.empty());
  }

  // A new one starts on the default effect with that effect's own values.
  Patch fresh = initPatch();
  Module made = makeModule(fresh, "fx.airwindows");
  CHECK(made.params.at("algorithm") == static_cast<float>(modulith::graph::kAirwindowsDefault));
  const modulith::graph::AirwindowsInfo& first = all[modulith::graph::kAirwindowsDefault];
  REQUIRE(!first.defaults.empty());
  CHECK(made.params.at("control_1") == first.defaults[0]);

  // Each effect in turn, on the lane of a held saw: sound comes out finite and in range,
  // and with Mix at zero the lane is untouched.
  auto play = [](int algorithm, float mix) {
    EngineHost host(0);
    Patch patch = initPatch();
    patch.voice.oversampling = 1;
    REQUIRE(host.editor().load(patch));
    std::string lane = host.editor().patch().lanes[0].id;
    std::string id = host.editor().addEffect(lane, "fx.airwindows");
    REQUIRE(!id.empty());
    REQUIRE(host.editor().setAirwindows(id, algorithm));
    REQUIRE(host.editor().setParam(id, "mix", mix));
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 57, 1.0f), 0);
    std::vector<float> left;
    for (int b = 0; b < 60; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      if (b >= 20)
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(0, i));
    }
    return left;
  };
  std::vector<float> dry = play(modulith::graph::kAirwindowsDefault, 0.0f);
  REQUIRE(rms(dry) > 0.01f);
  int changed = 0;
  for (int algorithm = 0; algorithm < static_cast<int>(all.size()); ++algorithm) {
    INFO("Airwindows effect " << algorithm << ": " << all[static_cast<size_t>(algorithm)].name);
    std::vector<float> wet = play(algorithm, 1.0f);
    CHECK(finite(wet));
    float peak = 0.0f;
    double difference = 0.0;
    for (size_t i = 0; i < wet.size(); ++i) {
      peak = std::max(peak, std::abs(wet[i]));
      difference += std::abs(wet[i] - dry[i]);
    }
    CHECK(peak < 8.0f);
    if (all[static_cast<size_t>(algorithm)].order >= 0)
      changed += difference / wet.size() > 1e-4 ? 1 : 0;
  }
  // Nearly all of them change the sound at their starting values (a few start neutral).
  CHECK(changed > static_cast<int>(all.size()) * 3 / 4);

  // The effect's own way of showing a value.
  CHECK(!modulith::graph::airwindowsDisplay(modulith::graph::kAirwindowsDefault, 0, 0.5f).empty());

  // Saved and loaded with its effect and controls.
  EngineHost host(0);
  REQUIRE(host.editor().load(initPatch()));
  std::string id = host.editor().addEffect(host.editor().patch().lanes[0].id, "fx.airwindows");
  REQUIRE(host.editor().setAirwindows(id, 3));
  Patch loaded;
  REQUIRE(fromJson(toJson(host.editor().patch()), loaded));
  REQUIRE(loaded.findModule(id));
  CHECK(loaded.findModule(id)->params.at("algorithm") == 3.0f);
}

// Not run by default: converts and plays whatever Surge XT library is installed on this
// machine and prints what failed, how loud the results are and what was dropped.
//   modulith_engine_tests "zz surge survey"
TEST_CASE("zz surge survey", "[.dump]") {
  juce::File root = modulith::patch::defaultSurgeFolder();
  juce::Array<juce::File> files = root.findChildFiles(juce::File::findFiles, true, "*.fxp");
  files.sort();
  std::map<std::string, int> failures, notes;
  int ok = 0, silent = 0, loud = 0, bad = 0, rendered = 0;
  std::vector<float> peaks;
  int index = 0;
  for (const juce::File& file : files) {
    ++index;
    juce::MemoryBlock bytes;
    file.loadFileAsData(bytes);
    Patch patch;
    std::vector<std::string> list;
    std::string error;
    if (!importSurgePatch(bytes.getData(), bytes.getSize(), patch, &list, &error)) {
      failures[error.substr(0, 70)]++;
      if (failures[error.substr(0, 70)] == 1) std::printf("FAIL %s: %s\n", file.getFileName().toRawUTF8(), error.c_str());
      continue;
    }
    ++ok;
    for (const std::string& n : list) notes[n]++;
    Patch again;
    try { (void)toJson(patch).dump(2); } catch (const std::exception& e) { failures[std::string("cannot be written: ") + e.what()]++; continue; }
    if (!fromJson(toJson(patch), again)) { failures["does not load back"]++; continue; }
    if (index % 12 != 0) continue;
    EngineHost host(0);
    patch.voice.oversampling = 1;
    if (!host.editor().load(patch)) { failures["editor refuses: " + host.editor().lastError().substr(0, 50)]++; continue; }
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 60, 0.8f), 0);
    midi.addEvent(MidiMessage::noteOn(1, 67, 0.8f), 0);
    float peak = 0.0f; bool finite_all = true;
    for (int b = 0; b < 170; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      for (int i = 0; i < 256; ++i) { float v = buffer.getSample(0, i); if (!std::isfinite(v)) finite_all = false; peak = std::max(peak, std::abs(v)); }
    }
    ++rendered;
    if (!finite_all) { ++bad; std::printf("NONFINITE %s\n", file.getFullPathName().toRawUTF8()); }
    else if (peak < 0.003f) { ++silent; if (silent <= 12) std::printf("SILENT %s\n", file.getRelativePathFrom(root).toRawUTF8()); }
    else if (peak > 2.0f) { ++loud; if (loud <= 8) std::printf("LOUD %.1f %s\n", peak, file.getRelativePathFrom(root).toRawUTF8()); }
    peaks.push_back(peak);
  }
  std::sort(peaks.begin(), peaks.end());
  std::printf("files %d converted %d rendered %d silent %d loud %d nonfinite %d\n", files.size(), ok, rendered, silent, loud, bad);
  if (!peaks.empty()) std::printf("peak p10 %.3f median %.3f p90 %.3f max %.3f\n", peaks[peaks.size()/10], peaks[peaks.size()/2], peaks[peaks.size()*9/10], peaks.back());
  for (auto& [k, v] : failures) std::printf("failure x%d: %s\n", v, k.c_str());
  std::vector<std::pair<int, std::string>> sorted;
  for (auto& [k, v] : notes) sorted.push_back({ v, k });
  std::sort(sorted.rbegin(), sorted.rend());
  for (auto& [v, k] : sorted) std::printf("note x%d: %s\n", v, k.c_str());
}

TEST_CASE("patch v3: a Surge XT patch converts to a generator with filters, envelopes, modulation and effects", "[patch3]") {
  // A patch written here in Surge XT's format (none of its own patches is used): a saw
  // through a 24 dB low-pass opened by the filter envelope, with the mod wheel bringing in
  // vibrato from LFO 1, a second scene left out (single mode), a delay and an Airwindows
  // effect on the scene, a global rotary speaker, and one effect type we have nothing for.
  std::string xml = R"(<?xml version="1.0" encoding="UTF-8"?><patch revision="20">
<meta name="Test Lead" category="Leads" comment="made for the test" author="Tester" license="CC0"/>
<parameters>
<volume type="2" value="0"/><scenemode type="0" value="0"/><scene_active type="0" value="0"/><polylimit type="0" value="12"/>
<fx1_type type="0" value="1"/><fx1_p0 type="2" value="-2"/><fx1_p1 type="2" value="-1"/><fx1_p2 type="2" value="0.4"/><fx1_p10 type="2" value="0.3"/>
<fx2_type type="0" value="14"/><fx2_p0 type="0" value="49"/><fx2_p1 type="2" value="0.25"/><fx2_p5 type="2" value="0.6"/>
<fx7_type type="0" value="10"/><fx8_type type="0" value="4"/><fx8_p0 type="2" value="1.5"/><fx8_p7 type="2" value="0.8"/>
<a_octave type="0" value="0"/><a_pitch type="2" value="0"/><a_portamento type="2" value="-8"/><a_polymode type="0" value="0"/>
<a_osc1_type type="0" value="0"/><a_osc1_octave type="0" value="-1"/>
<a_osc1_pitch type="2" value="0"><modrouting source="17" depth="0.5"/></a_osc1_pitch>
<a_osc1_param0 type="2" value="0"/><a_osc1_param1 type="2" value="0.5"/><a_osc1_param5 type="2" value="0.2"/><a_osc1_param6 type="0" value="3"/>
<a_osc2_type type="0" value="1"/><a_osc3_type type="0" value="0"/>
<a_level_o1 type="2" value="1"/><a_mute_o1 type="0" value="0"/><a_mute_o2 type="0" value="1"/><a_mute_o3 type="0" value="1"/>
<a_mute_ring12 type="0" value="1"/><a_mute_ring23 type="0" value="1"/><a_mute_noise type="0" value="1"/>
<a_volume type="2" value="0.89"/><a_pan type="2" value="0"/><a_vca_level type="2" value="0"/><a_fb_config type="0" value="0"/>
<a_ws_type type="0" value="0"/>
<a_filter1_type type="0" value="2"/><a_filter1_subtype type="0" value="0"/><a_filter1_cutoff type="2" value="-9"/>
<a_filter1_resonance type="2" value="0.3"/><a_filter1_envmod type="2" value="24"/><a_filter1_keytrack type="2" value="0.5"/>
<a_filter2_type type="0" value="0"/>
<a_env1_attack type="2" value="-8"/><a_env1_decay type="2" value="-1"/><a_env1_sustain type="2" value="0.7"/><a_env1_release type="2" value="-2"/>
<a_env2_attack type="2" value="-6"/><a_env2_decay type="2" value="0"/><a_env2_sustain type="2" value="0.2"/><a_env2_release type="2" value="-2"/>
<a_lfo0_shape type="0" value="0"/><a_lfo0_rate type="2" value="2.5"/><a_lfo0_unipolar type="0" value="0"/>
<a_lfo0_magnitude type="2" value="0"><modrouting source="6" depth="1"/></a_lfo0_magnitude>
</parameters>
<customcontroller><entry i="0" bipolar="0" v="0.25" label="Brightness"/></customcontroller>
</patch>)";

  Patch patch;
  std::vector<std::string> notes;
  std::string error;
  REQUIRE(importSurgePatch(xml.data(), xml.size(), patch, &notes, &error));
  CHECK(patch.name == "Test Lead");
  CHECK(patch.author == "Tester");
  CHECK(patch.comments.find("Licence: CC0") != std::string::npos);

  // One generator: an Analog saw an octave down with three voices, then the low-pass.
  REQUIRE(patch.chains.size() == 1);
  const Chain& chain = patch.chains[0];
  REQUIRE(chain.sources.size() == 1);
  CHECK(chain.sources[0].type == "gen.analog");
  CHECK(chain.sources[0].params.at("transpose") == -12.0f);
  CHECK(chain.sources[0].params.at("unison_voices") == 3.0f);
  REQUIRE(chain.inserts.size() == 1);
  // The filter section is a Filter Block, in Surge XT's own terms: its 24 dB low-pass (type
  // 2), nine semitones under 440 Hz, and no second filter.
  CHECK(chain.inserts[0].type == "insert.filters");
  CHECK(chain.inserts[0].params.at("type_1") == 2.0f);
  CHECK(chain.inserts[0].params.at("cutoff_1") == -9.0f);
  CHECK(chain.inserts[0].params.at("resonance_1") == Catch::Approx(0.3f));
  CHECK(chain.inserts[0].params.at("type_2") == 0.0f);

  // The amp envelope is the generator's own, on, with Surge's times (2^-1 s decay).
  CHECK(chain.envelope.enabled);
  CHECK(chain.envelope.params.at("decay") == Catch::Approx(std::pow(0.5f, 0.25f)));
  CHECK(chain.envelope.params.at("sustain") == Catch::Approx(0.7f));

  // Effects: the scene's delay and Airwindows effect on its lane; the rotary speaker is noted.
  REQUIRE(patch.lanes.size() == 1);
  REQUIRE(patch.lanes[0].effects.size() == 2);
  CHECK(patch.lanes[0].effects[0].type == "fx.delay");
  CHECK(patch.lanes[0].effects[1].type == "fx.airwindows");
  CHECK(patch.lanes[0].effects[1].params.at("algorithm") == 49.0f);
  CHECK(patch.lanes[0].effects[1].params.at("control_1") == Catch::Approx(0.25f));
  CHECK(chain.lanes == std::vector<std::string>{ patch.lanes[0].id });
  // The global Vocoder has nothing to become and is noted; the Rotary Speaker lands on ours.
  CHECK(std::any_of(notes.begin(), notes.end(), [](const std::string& n) { return n.find("Vocoder") != std::string::npos; }));
  REQUIRE(patch.master.effects.size() == 1);
  CHECK(patch.master.effects[0].type == "fx.rotary");
  CHECK(patch.master.effects[0].params.at("rate") == Catch::Approx(1.5f));
  CHECK(patch.master.effects[0].params.at("mix") == Catch::Approx(0.8f));

  // Modulators: the filter envelope and the LFO. Routings: the envelope opens the cutoff by
  // 24 of its 130 semitones; the LFO moves the tuning at a depth of zero; the mod wheel
  // moves that routing's amount.
  auto modulator = [&](const std::string& type) -> const Module* {
    for (const Module& m : patch.modulators)
      if (m.type == type)
        return &m;
    return nullptr;
  };
  const Module* filter_env = modulator("mod.envelope");
  const Module* lfo = modulator("mod.lfo");
  REQUIRE(filter_env);
  REQUIRE(lfo);
  CHECK(lfo->params.at("frequency") == Catch::Approx(2.5f));
  const Routing* opens = nullptr;
  const Routing* vibrato = nullptr;
  const Routing* wheel = nullptr;
  for (const Routing& routing : patch.routings) {
    if (routing.source == filter_env->id)
      opens = &routing;
    if (routing.source == lfo->id)
      vibrato = &routing;
    if (routing.source == "voice.mod_wheel")
      wheel = &routing;
  }
  REQUIRE(opens);
  CHECK(opens->target == chain.inserts[0].id + ".cutoff_1");
  CHECK(opens->amount == Catch::Approx(24.0f / 130.0f));
  REQUIRE(vibrato);
  CHECK(vibrato->target == chain.sources[0].id + ".tune");
  CHECK(vibrato->amount == Catch::Approx(0.0f).margin(1e-6));
  REQUIRE(wheel);
  CHECK(wheel->target == vibrato->id + ".amount");
  // Half a semitone each way at full wheel: 0.5 of tune's range of 2, twice for a bipolar LFO,
  // then half because an amount's own range is 2.
  CHECK(wheel->amount == Catch::Approx(0.25f));

  CHECK(patch.macros[0].name == "Brightness");
  CHECK(patch.voice.polyphony == 12);

  // It loads, saves and plays.
  Patch again;
  REQUIRE(fromJson(toJson(patch), again));
  EngineHost host(0);
  patch.voice.oversampling = 1;
  REQUIRE(host.editor().load(patch));
  host.prepare(kSampleRate);
  host.idle();
  AudioBuffer<float> buffer(2, 256);
  MidiBuffer midi;
  midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  std::vector<float> out;
  for (int b = 0; b < 60; ++b) {
    buffer.clear();
    host.processBlock(buffer, midi);
    midi.clear();
    for (int i = 0; i < 256; ++i)
      out.push_back(buffer.getSample(0, i));
  }
  CHECK(finite(out));
  CHECK(rms(out) > 0.002f);

  // Old patches hold text in other encodings: a name with a Latin-1 byte still converts,
  // and the result can be written out (a JSON writer throws on bytes that are not UTF-8).
  std::string odd = xml;
  odd.replace(odd.find("Test Lead"), 9, "\xb5" "computer");
  odd.replace(odd.find("Brightness"), 10, "Caf\xe9");
  Patch from_odd;
  REQUIRE(importSurgePatch(odd.data(), odd.size(), from_odd, nullptr, &error));
  CHECK(from_odd.name == "\xc2\xb5" "computer");
  CHECK_NOTHROW(toJson(from_odd).dump(2));

  // Not a patch at all.
  std::string junk = "hello";
  CHECK(!importSurgePatch(junk.data(), junk.size(), patch, nullptr, &error));
}

// Not run by default: the folder import itself, on the installed Surge XT library, into
// the folder named by MODULITH_SURGE_OUT.
TEST_CASE("zz surge folder import", "[.dump]") {
  const char* out = std::getenv("MODULITH_SURGE_OUT");
  REQUIRE(out != nullptr);
  VitalImportSummary summary = importSurgeFolder(defaultSurgeFolder(), juce::File(out));
  std::printf("converted %d skipped %d failed %d\n", summary.converted, summary.skipped, static_cast<int>(summary.failures.size()));
  for (const std::string& failure : summary.failures)
    std::printf("  %s\n", failure.c_str());
  // And again: everything is up to date.
  VitalImportSummary again = importSurgeFolder(defaultSurgeFolder(), juce::File(out));
  std::printf("second run: converted %d skipped %d\n", again.converted, again.skipped);
}

TEST_CASE("patch v3: the further lane effects each change the sound and stay in range", "[patch3]") {
  // Each on the lane of a held saw, moved off its defaults where its defaults do nothing.
  auto play = [](const std::string& type, const std::vector<std::pair<std::string, float>>& settings) {
    EngineHost host(0);
    Patch patch = initPatch();
    patch.voice.oversampling = 1;
    REQUIRE(host.editor().load(patch));
    if (!type.empty()) {
      std::string id = host.editor().addEffect(host.editor().patch().lanes[0].id, type);
      REQUIRE(!id.empty());
      for (const auto& [name, value] : settings)
        REQUIRE(host.editor().setParam(id, name, value));
    }
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 57, 1.0f), 0);
    std::vector<float> left;
    for (int b = 0; b < 80; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      if (b >= 20)
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(0, i));
    }
    return left;
  };
  std::vector<float> dry = play("", {});
  REQUIRE(rms(dry) > 0.01f);
  const std::vector<std::pair<std::string, std::vector<std::pair<std::string, float>>>> cases = {
    { "fx.parametric", { { "gain_2", 12.0f } } },
    { "fx.graphic", { { "band_5", 12.0f }, { "band_9", -12.0f } } },
    { "fx.conditioner", { { "threshold", -18.0f }, { "bass", 6.0f } } },
    { "fx.shifter", { { "shift", 120.0f } } },
    { "fx.rotary", {} },
    { "fx.ringmod", {} },
    { "fx.midside", { { "mid", -12.0f } } },
    { "fx.combs", {} },
    { "fx.resonator", {} },
  };
  REQUIRE(cases.size() == modulith::graph::extraEffects().size());
  for (const auto& [type, settings] : cases) {
    INFO(type);
    std::vector<float> wet = play(type, settings);
    CHECK(finite(wet));
    float peak = 0.0f;
    double difference = 0.0;
    for (size_t i = 0; i < wet.size(); ++i) {
      peak = std::max(peak, std::abs(wet[i]));
      difference += std::abs(wet[i] - dry[i]);
    }
    CHECK(peak < 6.0f);
    CHECK(rms(wet) > 0.0005f);
    CHECK(difference / wet.size() > 1e-4);
  }
  // The conditioner's limiter holds a pushed signal at full scale.
  std::vector<float> limited = play("fx.conditioner", { { "threshold", -36.0f } });
  CHECK(*std::max_element(limited.begin(), limited.end()) <= 1.0001f);
}

TEST_CASE("patch v3: the Filter Block runs every filter type, layout and shaper, and filters as set", "[patch3]") {
  // A held saw through a Filter Block set up by `settings`.
  auto play = [](const std::vector<std::pair<std::string, float>>& settings, int note = 57) {
    EngineHost host(0);
    Patch patch = initPatch();
    patch.voice.oversampling = 1;
    REQUIRE(host.editor().load(patch));
    std::string chain = host.editor().patch().chains[0].id;
    std::string old = host.editor().patch().chains[0].sources[0].id;
    std::string saw = host.editor().addSource(chain, "gen.analog");
    REQUIRE(host.editor().removeModule(old));
    std::string id = host.editor().addInsert(chain, "insert.filters");
    REQUIRE(!id.empty());
    for (const auto& [name, value] : settings)
      REQUIRE(host.editor().setParam(id, name, value));
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, note, 1.0f), 0);
    midi.addEvent(MidiMessage::noteOn(1, note + 7, 1.0f), 0); // two voices share the quad units
    std::vector<float> left;
    for (int b = 0; b < 60; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      if (b >= 20)
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(0, i));
    }
    return left;
  };

  // Wide open by default: the saw comes through; closed down, it is duller and quieter.
  std::vector<float> open = play({});
  REQUIRE(rms(open) > 0.01f);
  std::vector<float> closed = play({ { "cutoff_1", -36.0f } });
  CHECK(finite(closed));
  CHECK(rms(closed) < rms(open) * 0.5f);
  // Key tracking moves the cutoff with the note. A note three octaves over a 110 Hz cutoff
  // is all but filtered away; with full tracking the cutoff comes up 21 semitones with it
  // and much more gets through.
  std::vector<float> fixed = play({ { "cutoff_1", -24.0f } }, 81);
  std::vector<float> tracked = play({ { "cutoff_1", -24.0f }, { "keytrack_1", 1.0f } }, 81);
  CHECK(rms(tracked) > rms(fixed) * 2.5f);

  // Every filter type, at its first and last variant, stays finite and in range.
  const modulith::graph::NodeType* type = modulith::graph::findNodeType("insert.filters");
  REQUIRE(type);
  int types = 0;
  for (const modulith::graph::ParamSpec& spec : type->params)
    if (spec.name == "type_1")
      types = static_cast<int>(spec.max) + 1;
  REQUIRE(types >= 36);
  for (int t = 1; t < types; ++t) {
    for (int variant : { 0, std::max(0, modulith::graph::filterBlockVariants(t) - 1) }) {
      INFO("filter type " << t << " variant " << variant);
      std::vector<float> out = play({ { "type_1", static_cast<float>(t) }, { "subtype_1", static_cast<float>(variant) },
                                      { "cutoff_1", 0.0f }, { "resonance_1", 0.5f } });
      CHECK(finite(out));
      CHECK(*std::max_element(out.begin(), out.end()) < 20.0f);
    }
  }
  // Every layout with both filters, a shaper and feedback.
  for (int config = 0; config < 8; ++config) {
    INFO("layout " << config);
    std::vector<float> out = play({ { "config", static_cast<float>(config) }, { "type_1", 2.0f }, { "cutoff_1", 10.0f },
                                    { "resonance_1", 0.4f }, { "type_2", 4.0f }, { "cutoff_2", -20.0f },
                                    { "shaper", 1.0f }, { "drive", 6.0f }, { "feedback", 0.5f } });
    CHECK(finite(out));
    CHECK(rms(out) > 0.0005f);
    CHECK(*std::max_element(out.begin(), out.end()) < 20.0f);
  }
  // Every shaper.
  int shapers = 0;
  for (const modulith::graph::ParamSpec& spec : type->params)
    if (spec.name == "shaper")
      shapers = static_cast<int>(spec.max) + 1;
  for (int shaper = 1; shaper < shapers; ++shaper) {
    INFO("shaper " << shaper);
    std::vector<float> out = play({ { "type_1", 0.0f }, { "shaper", static_cast<float>(shaper) }, { "drive", 12.0f } });
    CHECK(finite(out));
    CHECK(*std::max_element(out.begin(), out.end()) < 20.0f);
  }
}

TEST_CASE("Filter response: measured from each model's own filter", "[filter]") {
  using namespace modulith;
  using graph::FilterModel;
  constexpr int kPoints = 96;
  auto db = [](float gain) { return 20.0f * std::log10(std::max(gain, 1e-5f)); };
  auto at = [&](const std::vector<float>& gains, float frequency) {
    float t = std::log(frequency / 20.0f) / std::log(1000.0f);
    return db(gains[static_cast<size_t>(std::lround(t * (kPoints - 1)))]);
  };
  auto measure = [&](FilterModel model, graph::FilterSettings settings) {
    std::vector<float> gains(kPoints);
    graph::filterResponse(model, settings, gains.data(), kPoints);
    for (float gain : gains)
      REQUIRE(std::isfinite(gain));
    return gains;
  };
  graph::FilterSettings settings;
  settings.cutoff = 72.0f; // about 523 Hz
  settings.resonance = 0.3f;

  // Low-pass: flat below the cutoff, falling above it, and the 24dB style falling faster.
  for (FilterModel model : { FilterModel::kAnalog, FilterModel::kDirty, FilterModel::kLadder, FilterModel::kDigital }) {
    settings.style = 0.0f;
    std::vector<float> two_pole = measure(model, settings);
    INFO("model " << static_cast<int>(model) << ": 60 Hz " << at(two_pole, 60.0f) << " dB, 5 kHz " << at(two_pole, 5000.0f));
    CHECK(std::abs(at(two_pole, 60.0f)) < 6.0f);
    CHECK(at(two_pole, 5000.0f) < -24.0f);
    settings.style = 1.0f;
    std::vector<float> four_pole = measure(model, settings);
    CHECK(at(four_pole, 5000.0f) < at(two_pole, 5000.0f) - 10.0f);
  }
  // High-pass end of the blend: the other way round.
  settings.style = 0.0f;
  settings.blend = 2.0f;
  std::vector<float> high = measure(FilterModel::kDigital, settings);
  CHECK(at(high, 60.0f) < -24.0f);
  CHECK(std::abs(at(high, 8000.0f)) < 6.0f);
  settings.blend = 0.0f;

  // The comb is a row of peaks: many more turns than a low-pass.
  auto turns = [](const std::vector<float>& gains) {
    int count = 0;
    for (size_t i = 2; i < gains.size(); ++i)
      count += (gains[i] - gains[i - 1]) * (gains[i - 1] - gains[i - 2]) < 0.0f ? 1 : 0;
    return count;
  };
  settings.resonance = 0.7f;
  settings.style = 1.0f;
  CHECK(turns(measure(FilterModel::kComb, settings)) > 6);
  // Formant and phaser answer with something that is neither silent nor flat.
  for (FilterModel model : { FilterModel::kFormant, FilterModel::kPhaser, FilterModel::kDiode }) {
    settings.style = 0.0f;
    std::vector<float> gains = measure(model, settings);
    auto range = std::minmax_element(gains.begin(), gains.end());
    INFO("model " << static_cast<int>(model) << ": " << db(*range.first) << " to " << db(*range.second) << " dB");
    CHECK(*range.second > 0.05f);
    CHECK(db(*range.second) - db(*range.first) > 3.0f);
  }
  // Every model has its styles, and its type ids find it.
  graph::FilterModel found = FilterModel::kAnalog;
  CHECK(graph::filterModelOf("fx.filter.comb", &found));
  CHECK(found == FilterModel::kComb);
  CHECK(graph::filterStyles(FilterModel::kComb).size() == 6);
  CHECK(graph::filterStyles(FilterModel::kPhaser).size() == 2);
  CHECK_FALSE(graph::filterModelOf("fx.chorus", nullptr));
}

TEST_CASE("A new generator is wired to the first envelope, as the init patch's is", "[patch]") {
  using namespace modulith;
  graph::GraphEngine engine;
  patch::PatchBuilder builder(engine);
  patch::PatchEditor editor(builder);
  REQUIRE(editor.reset());
  std::string envelope = editor.patch().modulators[0].id;
  std::string added = editor.addChain("gen.wavetable");
  REQUIRE_FALSE(added.empty());
  const patch::Chain* chain = editor.patch().findChain(added);
  REQUIRE(chain);
  CHECK(chain->output.params.at("gain") == 0.0f);
  int routed = 0;
  for (const patch::Routing& routing : editor.patch().routings)
    if (routing.source == envelope && routing.target == added + ".gain" && routing.amount == 0.5f)
      routed++;
  CHECK(routed == 1);
  // Removing the generator takes its routing with it.
  REQUIRE(editor.removeChain(added));
  for (const patch::Routing& routing : editor.patch().routings)
    CHECK(routing.target != added + ".gain");
  // With no envelope in the patch, the level stays up so the generator is heard.
  REQUIRE(editor.removeModule(envelope));
  std::string bare = editor.addChain("gen.wavetable");
  const patch::Chain* open = editor.patch().findChain(bare);
  REQUIRE(open);
  CHECK(open->output.params.count("gain") == 0);
}

TEST_CASE("Limiter: nothing leaves above the ceiling, and its delay is reported", "[limiter]") {
  for (float lookahead : { 0.0f, 1.0f, 2.0f }) {
    Host host;
    PatchEditor& editor = *host.editor;
    std::string limiter = editor.addEffect(std::string(kMasterId), "fx.limiter");
    REQUIRE_FALSE(limiter.empty());
    // A loud chord, pushed 18 dB into a -6 dB ceiling.
    REQUIRE(editor.setParam(limiter, "threshold", -18.0f));
    REQUIRE(editor.setParam(limiter, "ceiling", -6.0f));
    REQUIRE(editor.setParam(limiter, "lookahead", lookahead));
    for (int note : { 48, 55, 60, 64 })
      host.engine.voices().noteOn(note, 1.0f, 0, 0);
    std::vector<float> out = host.render(200);
    REQUIRE(finite(out));
    float ceiling = std::pow(10.0f, -6.0f / 20.0f);
    float peak = 0.0f;
    for (float sample : out)
      peak = std::max(peak, std::abs(sample));
    INFO("look-ahead " << lookahead << ": peak " << peak << ", ceiling " << ceiling);
    CHECK(peak <= ceiling * 1.0001f);
    // It is limiting, not silencing: the output sits near the ceiling.
    CHECK(peak > ceiling * 0.8f);
    CHECK(outputLatencyMs(editor.patch()) == Catch::Approx(graph::limiterLookaheadMs(lookahead)));
  }
  // Left alone, it passes the signal unchanged apart from its delay.
  Host plain, limited;
  std::string limiter = limited.editor->addEffect(std::string(kMasterId), "fx.limiter");
  REQUIRE(limited.editor->setParam(limiter, "ceiling", 0.0f));
  REQUIRE(limited.editor->setParam(limiter, "lookahead", 0.0f));
  // Each oscillator draws its own random start phase: none, so the two are the same sound
  // whatever ran before (the seeds come from a count every generator made adds to).
  for (Host* host : { &plain, &limited })
    REQUIRE(host->editor->setParam(host->editor->patch().chains[0].sources[0].id, "random_phase", 0.0f));
  plain.engine.voices().noteOn(60, 0.5f, 0, 0);
  limited.engine.voices().noteOn(60, 0.5f, 0, 0);
  std::vector<float> a = plain.render(40), b = limited.render(40);
  float difference = 0.0f;
  for (size_t i = 0; i < a.size(); ++i)
    difference = std::max(difference, std::abs(a[i] - b[i]));
  CHECK(difference < 1e-4f);
  // A limiter in a lane adds to one on the master; one switched off adds nothing.
  Host chain;
  PatchEditor& editor = *chain.editor;
  std::string lane = editor.patch().lanes[0].id;
  std::string in_lane = editor.addEffect(lane, "fx.limiter");
  editor.addEffect(std::string(kMasterId), "fx.limiter");
  CHECK(outputLatencyMs(editor.patch()) == Catch::Approx(10.0));
  REQUIRE(editor.setEnabled(in_lane, false));
  CHECK(outputLatencyMs(editor.patch()) == Catch::Approx(5.0));
}

TEST_CASE("Step modulator: its values in time with the tempo, each lane at its own length", "[steps]") {
  Host host;
  PatchEditor& editor = *host.editor;
  host.engine.setBeatsPerSecond(2.0f); // 120 bpm: a sixteenth is 6000 samples
  std::string chain = editor.patch().chains[0].id;
  // The generator's level from the lane alone: on for one step, off for the next.
  Patch before = editor.patch();
  for (const Routing& routing : before.routings)
    REQUIRE(editor.removeRouting(routing.id));
  std::string lane = editor.addModulator("mod.steps");
  REQUIRE_FALSE(lane.empty());
  CHECK(editor.patch().findModule(lane)->name == "Seq 1");
  REQUIRE(editor.setParam(lane, "steps", 2.0f));
  REQUIRE(editor.setParam(lane, "step_1", 1.0f));
  REQUIRE(editor.setParam(lane, "step_2", 0.0f));
  REQUIRE_FALSE(editor.addRouting(lane, chain + ".gain", 0.5f).empty());
  host.engine.voices().noteOn(60, 1.0f, 0, 0);
  std::vector<float> out = host.render(200); // 25600 samples: four steps and a bit
  REQUIRE(finite(out));
  auto level = [&](size_t from, size_t to) {
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
      sum += out[i] * out[i];
    return std::sqrt(sum / (to - from));
  };
  double on_1 = level(1500, 5500), off_1 = level(7500, 11500), on_2 = level(13500, 17500), off_2 = level(19500, 23500);
  INFO("on " << on_1 << ", off " << off_1 << ", on " << on_2 << ", off " << off_2);
  CHECK(on_1 > 0.05);
  CHECK(on_2 > 0.05);
  CHECK(off_1 < on_1 * 0.05);
  CHECK(off_2 < on_2 * 0.05);
  // A step is as long as its rate says.
  CHECK(graph::sequenceRateBeats(2.0f) == Catch::Approx(0.25));
  CHECK(graph::sequenceRateBeats(8.0f) == Catch::Approx(4.0));
  // It saves and loads like any other modulator.
  Patch again;
  REQUIRE(fromJson(toJson(editor.patch()), again));
  REQUIRE(again.findModule(lane));
  CHECK(again.findModule(lane)->params.at("step_2") == 0.0f);
}

namespace {
  // A host with the sequencer on, and what its voices are playing.
  struct SequencerRig {
      EngineHost host;
      AudioBuffer<float> buffer{ 2, 500 };
      MidiBuffer midi;

      explicit SequencerRig(const Sequencer& sequencer) {
        Patch init = initPatch();
        init.voice.oversampling = 1;
        init.sequencer = sequencer;
        REQUIRE(host.editor().load(init));
        host.prepare(kSampleRate);
        // A step is 6000 samples (twelve blocks of 500) whatever the rate: a sixteenth at 120
        // beats a minute, a quarter at 480.
        host.setBpm(120.0 * graph::sequenceRateBeats(static_cast<float>(sequencer.rate)) / 0.25);
        host.idle();
        // One block first: the engine takes the patch's polyphony as it runs.
        buffer.clear();
        host.processBlock(buffer, midi);
      }
      std::vector<int> notes() {
        std::vector<int> playing;
        for (graph::Voice* voice : host.engine().voices().activeVoices())
          if (voice->keyState() == graph::Voice::kHeld || voice->keyState() == graph::Voice::kTriggering)
            playing.push_back(voice->state().midi_note);
        std::sort(playing.begin(), playing.end());
        return playing;
      }
      // Runs `blocks` blocks and returns what was sounding at the end of each.
      std::vector<std::vector<int>> run(int blocks) {
        std::vector<std::vector<int>> seen;
        for (int block = 0; block < blocks; ++block) {
          buffer.clear();
          host.processBlock(buffer, midi);
          midi.clear();
          seen.push_back(notes());
        }
        return seen;
      }
      void set(const Sequencer& sequencer) {
        REQUIRE(host.editor().setSequencer(sequencer));
        host.idle();
      }
  };

  // Four steps at a sixteenth, major: the root, silence, the fifth up, silence.
  Sequencer fourSteps() {
    Sequencer sequencer;
    sequencer.enabled = true;
    sequencer.scale = 0;
    sequencer.rate = 2;
    SequencePattern& pattern = sequencer.current();
    pattern.length = 4;
    for (SequenceStep& step : pattern.steps)
      step.notes = 0;
    pattern.steps[0].notes = 1u;
    pattern.steps[2].notes = 1u << 4;
    return sequencer;
  }
} // namespace

TEST_CASE("Note sequencer: a held key plays the pattern in time, in the scale, and stops clean", "[sequencer]") {
  // What step plays when, on its own.
  CHECK(NoteSequencer::patternStep(0, 4, 5) == 1);
  CHECK(NoteSequencer::patternStep(1, 4, 5) == 2);
  CHECK(NoteSequencer::patternStep(2, 4, 4) == 2); // 0 1 2 3 2 1 0 1 ...
  CHECK(NoteSequencer::patternStep(2, 4, 6) == 0);
  CHECK(NoteSequencer::patternStep(0, 4, -1) == 3); // before the start of the song
  for (long long count = -40; count < 40; ++count) {
    int random = NoteSequencer::patternStep(3, 5, count);
    CHECK((random >= 0 && random < 5));
  }
  CHECK(NoteSequencer::stepStart(1.0f, 2) == Catch::Approx(2.0));
  CHECK(NoteSequencer::stepStart(1.0f, 3) == Catch::Approx(3.0 + 1.0 / 3.0));
  CHECK(sequenceRowSemitones(1, 2) == 3); // minor: the third note is three semitones up
  CHECK(sequenceRowSemitones(1, 7) == 12);

  SequencerRig rig(fourSteps());
  rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  auto seen = rig.run(60); // 30000 samples: five steps
  // Step 1 (from 0): the key itself. Step 2 (from 6000): nothing new. Step 3 (from 12000): a fifth up.
  CHECK(seen[2] == std::vector<int>{ 60 });
  CHECK(seen[9].empty()); // its half-step gate is over, and step 2 is empty
  CHECK(seen[26] == std::vector<int>{ 67 });
  CHECK(seen[33].empty());
  CHECK(seen[50] == std::vector<int>{ 60 }); // the pattern has come round
  CHECK(rig.host.sequencerStep() >= 0);
  CHECK(rig.host.sequencerRunning());

  // Released: no more steps, and nothing left sounding.
  rig.midi.addEvent(MidiMessage::noteOff(1, 60), 0);
  rig.run(40);
  CHECK(rig.notes().empty());
  CHECK(rig.host.sequencerStep() == -1);
  CHECK_FALSE(rig.host.sequencerRunning());

  // Switched off, a key plays the voice directly again.
  Sequencer off = rig.host.editor().patch().sequencer;
  off.enabled = false;
  rig.set(off);
  rig.midi.addEvent(MidiMessage::noteOn(1, 72, 1.0f), 0);
  rig.run(1);
  CHECK(rig.notes() == std::vector<int>{ 72 });

  // Switched on while that key is down: it is let go, and its release (when it comes)
  // does not confuse the sequencer.
  rig.set(fourSteps());
  rig.run(2);
  CHECK(rig.notes().empty());
  rig.midi.addEvent(MidiMessage::noteOff(1, 72), 0);
  rig.run(2);
  CHECK(rig.notes().empty());
  CHECK_FALSE(rig.host.sequencerRunning());

  // The pattern saves and loads; untouched, it is not written.
  Patch with = initPatch(), again;
  with.sequencer = fourSteps();
  with.sequencer.pattern = 2;
  with.sequencer.patterns[2].steps[5].notes = 1u << 7;
  with.sequencer.patterns[2].row_length[kSequenceVelocity] = 3;
  with.sequencer.mode = 1;
  with.sequencer.arp_style = 4;
  with.sequencer.arp_octaves = 3;
  REQUIRE(fromJson(toJson(with), again));
  CHECK(again.sequencer == with.sequencer);
  CHECK(toJson(initPatch()).count("sequencer") == 0);
  // The first form it was saved in (one pattern, written straight in the sequencer) still loads.
  json old = toJson(with);
  old["sequencer"].erase("patterns");
  old["sequencer"]["length"] = 4;
  old["sequencer"]["steps"] = json::array();
  for (int step = 0; step < 16; ++step)
    old["sequencer"]["steps"].push_back({ step == 0 ? 1 : 0, 0, 0.8, 0.5, 1, 1.0 });
  Patch from_old;
  REQUIRE(fromJson(old, from_old));
  CHECK(from_old.sequencer.patterns[0].length == 4);
  CHECK(from_old.sequencer.patterns[0].steps[0].notes == 1u);
  CHECK(from_old.sequencer.patterns[0].steps[1].notes == 0u);
}

TEST_CASE("Note sequencer: keys, latch, patterns, rows of their own length", "[sequencer]") {
  // The newest key leads; letting it go falls back to the one still held.
  {
    Sequencer every = fourSteps();
    for (SequenceStep& step : every.current().steps)
      step.notes = 1u;
    SequencerRig rig(every);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    rig.run(13); // into the second step
    CHECK(rig.notes() == std::vector<int>{ 60 });
    rig.midi.addEvent(MidiMessage::noteOn(1, 65, 1.0f), 0);
    rig.run(12);
    CHECK(rig.notes() == std::vector<int>{ 65 });
    rig.midi.addEvent(MidiMessage::noteOff(1, 65), 0);
    rig.run(12);
    CHECK(rig.notes() == std::vector<int>{ 60 });
    // Fixed: any key plays it from the root, as written.
    Sequencer fixed = every;
    fixed.keys = 1;
    fixed.root = 48;
    rig.set(fixed);
    rig.run(12);
    CHECK(rig.notes() == std::vector<int>{ 48 });
    // All notes off: nothing sounds and nothing more is played.
    rig.midi.addEvent(MidiMessage::allNotesOff(1), 0);
    rig.run(14);
    CHECK(rig.notes().empty());
    CHECK_FALSE(rig.host.sequencerRunning());
  }
  // Latch: it plays on after the key is let go, follows the next key, and stops when told.
  {
    Sequencer latched = fourSteps();
    for (SequenceStep& step : latched.current().steps)
      step.notes = 1u;
    latched.keys = 2;
    SequencerRig rig(latched);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    rig.run(2);
    rig.midi.addEvent(MidiMessage::noteOff(1, 60), 0);
    rig.run(24);
    CHECK(rig.host.sequencerRunning());
    CHECK(rig.notes() == std::vector<int>{ 60 });
    rig.midi.addEvent(MidiMessage::noteOn(1, 62, 1.0f), 0);
    rig.midi.addEvent(MidiMessage::noteOff(1, 62), 250);
    rig.run(13);
    CHECK(rig.notes() == std::vector<int>{ 62 });
    rig.host.stopSequencer();
    rig.run(3);
    CHECK(rig.notes().empty());
    CHECK_FALSE(rig.host.sequencerRunning());
    // Latched again, then the latch itself is taken off with no key down: it ends.
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    rig.midi.addEvent(MidiMessage::noteOff(1, 60), 250);
    rig.run(14);
    CHECK(rig.host.sequencerRunning());
    latched.keys = 0;
    rig.set(latched);
    rig.run(3);
    CHECK_FALSE(rig.host.sequencerRunning());
    CHECK(rig.notes().empty());
  }
  // Another pattern: what plays changes with it.
  {
    Sequencer two = fourSteps();
    for (SequenceStep& step : two.current().steps)
      step.notes = 1u;
    for (SequenceStep& step : two.patterns[1].steps)
      step.notes = 1u << 2; // the third of the scale
    SequencerRig rig(two);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    rig.run(3);
    CHECK(rig.notes() == std::vector<int>{ 60 });
    two.pattern = 1;
    rig.set(two);
    rig.run(12);
    CHECK(rig.notes() == std::vector<int>{ 64 });
  }
  // A row with a length of its own goes round against the notes: octave over two steps,
  // notes over four.
  {
    Sequencer rows = fourSteps();
    SequencePattern& pattern = rows.current();
    for (SequenceStep& step : pattern.steps)
      step.notes = 1u;
    pattern.row_length[kSequenceOctave] = 2;
    pattern.steps[1].octave = 1;
    SequencerRig rig(rows);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<int> firsts;
    for (int step = 0; step < 4; ++step) {
      auto seen = rig.run(12);
      firsts.push_back(seen[2].empty() ? -1 : seen[2][0]);
    }
    CHECK(firsts == std::vector<int>{ 60, 72, 60, 72 });
    CHECK(rows.rowLength(kSequenceOctave) == 2);
    CHECK(rows.rowLength(kSequenceVelocity) == 4);
  }
  // A repeat plays the step's note more than once; a tie holds it into the next step.
  {
    Sequencer shaped = fourSteps();
    SequencePattern& pattern = shaped.current();
    pattern.steps[0].repeat = 2;
    pattern.steps[0].gate = 0.5f;
    pattern.steps[2].gate = 1.5f;
    SequencerRig rig(shaped);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    auto seen = rig.run(48);
    // Two hits in the first step: sounding, a gap, sounding again.
    CHECK(seen[1] == std::vector<int>{ 60 });
    CHECK(seen[4].empty());
    CHECK(seen[7] == std::vector<int>{ 60 });
    // The third step's note is still sounding half way through the fourth.
    CHECK(seen[40] == std::vector<int>{ 67 });
    CHECK(seen[46].empty());
  }
  // Chance at nothing: the step is never played.
  {
    Sequencer never = fourSteps();
    for (SequenceStep& step : never.current().steps)
      step.chance = 0.0f;
    SequencerRig rig(never);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    for (const auto& playing : rig.run(60))
      CHECK(playing.empty());
  }
}

TEST_CASE("Arpeggiator: the keys held, in order, over octaves", "[sequencer]") {
  auto arpeggio = [](int style, int octaves) {
    Sequencer sequencer;
    sequencer.enabled = true;
    sequencer.mode = 1;
    sequencer.arp_style = style;
    sequencer.arp_octaves = octaves;
    return sequencer;
  };
  // What each of `steps` steps plays, with C, E and G held (E played last).
  auto played = [&](const Sequencer& sequencer, int steps) {
    SequencerRig rig(sequencer);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    rig.midi.addEvent(MidiMessage::noteOn(1, 67, 1.0f), 0);
    rig.midi.addEvent(MidiMessage::noteOn(1, 64, 1.0f), 0);
    std::vector<std::vector<int>> out;
    for (int step = 0; step < steps; ++step)
      out.push_back(rig.run(12)[2]);
    return out;
  };
  using Steps = std::vector<std::vector<int>>;
  CHECK(played(arpeggio(0, 1), 4) == Steps{ { 60 }, { 64 }, { 67 }, { 60 } });
  CHECK(played(arpeggio(1, 1), 4) == Steps{ { 67 }, { 64 }, { 60 }, { 67 } });
  CHECK(played(arpeggio(2, 1), 5) == Steps{ { 60 }, { 64 }, { 67 }, { 64 }, { 60 } });
  CHECK(played(arpeggio(4, 1), 4) == Steps{ { 60 }, { 67 }, { 64 }, { 60 } }); // as played
  CHECK(played(arpeggio(0, 2), 7) == Steps{ { 60 }, { 64 }, { 67 }, { 72 }, { 76 }, { 79 }, { 60 } });
  CHECK(played(arpeggio(5, 2), 3) == Steps{ { 60, 64, 67 }, { 72, 76, 79 }, { 60, 64, 67 } }); // the chord
  for (const std::vector<int>& step : played(arpeggio(3, 1), 8)) { // random: always one of the keys
    REQUIRE(step.size() == 1);
    CHECK((step[0] == 60 || step[0] == 64 || step[0] == 67));
  }
  // The rows still apply: an octave on every second step.
  Sequencer lifted = arpeggio(0, 1);
  lifted.current().row_length[kSequenceOctave] = 2;
  lifted.current().steps[1].octave = 1;
  CHECK(played(lifted, 4) == Steps{ { 60 }, { 76 }, { 67 }, { 72 } });

  // One key let go: the arpeggio goes on with the rest. All let go: it stops.
  SequencerRig rig(arpeggio(0, 1));
  rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  rig.midi.addEvent(MidiMessage::noteOn(1, 64, 1.0f), 0);
  rig.run(12);
  rig.midi.addEvent(MidiMessage::noteOff(1, 60), 0);
  for (int step = 0; step < 3; ++step)
    CHECK(rig.run(12)[2] == std::vector<int>{ 64 });
  rig.midi.addEvent(MidiMessage::noteOff(1, 64), 0);
  rig.run(14);
  CHECK(rig.notes().empty());
  CHECK_FALSE(rig.host.sequencerRunning());

  // Latched: the chord goes on after the keys are let go, and a new chord replaces it.
  Sequencer latched = arpeggio(0, 1);
  latched.keys = 2;
  SequencerRig hold(latched);
  hold.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  hold.midi.addEvent(MidiMessage::noteOn(1, 64, 1.0f), 0);
  hold.midi.addEvent(MidiMessage::noteOff(1, 60), 300);
  hold.midi.addEvent(MidiMessage::noteOff(1, 64), 300);
  hold.run(12);
  std::vector<int> heard;
  for (int step = 0; step < 4; ++step)
    heard.push_back(hold.run(12)[2].at(0));
  CHECK(std::count(heard.begin(), heard.end(), 60) == 2);
  CHECK(std::count(heard.begin(), heard.end(), 64) == 2);
  hold.midi.addEvent(MidiMessage::noteOn(1, 72, 1.0f), 0);
  hold.midi.addEvent(MidiMessage::noteOff(1, 72), 300);
  hold.run(12);
  for (int step = 0; step < 3; ++step)
    CHECK(hold.run(12)[2] == std::vector<int>{ 72 });
}

TEST_CASE("Note sequencer: with the transport, and across a jump in the song", "[sequencer]") {
  Sequencer every = fourSteps();
  SequencePattern& pattern = every.current();
  // A different note on each step, so the step played can be told.
  for (int step = 0; step < 4; ++step)
    pattern.steps[static_cast<size_t>(step)].notes = 1u << step;
  SequencerRig rig(every);
  rig.host.setTransportPlaying(true);
  // The song is at the third sixteenth of a bar (0.5 beats = 0.25 s): a key played there
  // gets the third step, not the first.
  double seconds = 0.25;
  auto block = [&] {
    rig.host.setSongPosition(seconds);
    seconds += 500.0 / kSampleRate;
    return rig.run(1)[0];
  };
  rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  block();
  CHECK(block() == std::vector<int>{ 64 }); // major: the third note of the scale is E
  for (int i = 0; i < 11; ++i)
    block();
  CHECK(block() == std::vector<int>{ 65 }); // the fourth step
  // The song jumps back to the start (a loop): nothing hangs, and it picks up there.
  seconds = 0.0;
  block();
  CHECK(block() == std::vector<int>{ 60 });
  // The transport stops with the key still down: it starts again from its first step.
  rig.host.setTransportPlaying(false);
  rig.run(1);
  CHECK(rig.run(1)[0] == std::vector<int>{ 60 });
  CHECK(rig.host.sequencerRunning());
  // The rate is changed while it plays: it goes on, at the new length of step.
  Sequencer faster = every;
  faster.rate = 0; // thirty-seconds
  rig.set(faster);
  std::set<int> heard;
  for (const auto& playing : rig.run(30))
    for (int note : playing)
      heard.insert(note);
  CHECK(heard.size() >= 3);
}



TEST_CASE("Sequencer to MIDI: one pass of the pattern as notes", "[sequencer]") {
  Sequencer sequencer = fourSteps(); // the root, a rest, the fifth, a rest: major, sixteenths
  sequencer.root = 48;
  SequencePattern& pattern = sequencer.current();
  pattern.steps[0].repeat = 2;
  pattern.steps[2].gate = 1.5f;
  pattern.steps[2].octave = 1;
  pattern.steps[2].velocity = 0.25f;
  RenderedSequence out = renderSequence(sequencer);
  CHECK(out.beats == Catch::Approx(1.0)); // four sixteenths
  REQUIRE(out.notes.size() == 3);
  // The first step, hit twice.
  CHECK(out.notes[0].note == 48);
  CHECK(out.notes[0].on == Catch::Approx(0.0));
  CHECK(out.notes[1].note == 48);
  CHECK(out.notes[1].on == Catch::Approx(0.125));
  // The third: a fifth and an octave up, tied over, quiet.
  CHECK(out.notes[2].note == 48 + 7 + 12);
  CHECK(out.notes[2].on == Catch::Approx(0.5));
  CHECK(out.notes[2].length == Catch::Approx(0.375));
  CHECK(out.notes[2].velocity == Catch::Approx(0.25f));
  // Swing moves the off-beat steps; chance is not rolled.
  for (SequenceStep& step : pattern.steps) {
    step.notes = 1u;
    step.chance = 0.0f;
  }
  sequencer.swing = 1.0f;
  out = renderSequence(sequencer);
  REQUIRE(out.notes.size() == 5);
  CHECK(out.notes[2].on == Catch::Approx(0.25 * (1.0 + 1.0 / 3.0)));
  // A pendulum goes there and back: six steps of the four.
  sequencer.direction = 2;
  CHECK(renderSequence(sequencer).beats == Catch::Approx(1.5));
  // The arpeggiator, with no keys held: the root's chord, up, over the octaves.
  Sequencer arp;
  arp.mode = 1;
  arp.root = 60;
  arp.scale = 0;
  arp.arp_octaves = 2;
  arp.current().length = 6;
  out = renderSequence(arp);
  REQUIRE(out.notes.size() == 6);
  std::vector<int> notes;
  for (const SequenceNote& note : out.notes)
    notes.push_back(note.note);
  CHECK(notes == std::vector<int>{ 60, 64, 67, 72, 76, 79 });
}

TEST_CASE("Chords: named by their place, voiced to move smoothly", "[sequencer][chords]") {
  Sequencer sequencer; // C minor; a new pattern's chords are i, VI, III, VII
  sequencer.voicing = 0; // close: the chord's own notes only
  const SequencePattern& pattern = sequencer.current();
  REQUIRE(pattern.chords[0].length == 4);
  CHECK(sequenceChordNumeral(sequencer, pattern.chords[0]) == "i");
  CHECK(sequenceChordNumeral(sequencer, pattern.chords[4]) == "VI");
  CHECK(sequenceChordNumeral(sequencer, pattern.chords[8]) == "III");
  CHECK(sequenceChordNumeral(sequencer, pattern.chords[12]) == "VII");
  CHECK(sequenceChordName(sequencer, pattern.chords[0]) == "Cm");
  CHECK(sequenceChordName(sequencer, pattern.chords[4]) == "Ab");
  CHECK(sequenceChordName(sequencer, pattern.chords[8]) == "Eb");
  CHECK(sequenceChordName(sequencer, pattern.chords[12]) == "Bb");
  SequenceChord second{ 4, 1, -1, -1 }; // the second note of a minor scale: diminished
  CHECK(sequenceChordNumeral(sequencer, second) == "ii\xc2\xb0");
  CHECK(sequenceChordName(sequencer, second) == "Ddim");
  SequenceChord seventh{ 4, 0, 1, -1 };
  CHECK(sequenceChordName(sequencer, seventh) == "Cm7");
  CHECK(sequenceChordNumeral(sequencer, seventh) == "i7");
  Sequencer major = sequencer;
  major.scale = 0;
  CHECK(sequenceChordName(major, SequenceChord{ 4, 0, 1, -1 }) == "Cmaj7");
  CHECK(sequenceChordName(major, SequenceChord{ 4, 4, 1, -1 }) == "G7");
  CHECK(sequenceChordName(major, SequenceChord{ 4, 3, 3, -1 }) == "Fsus2");
  // A root further up: the names follow.
  major.root = 62;
  CHECK(sequenceChordName(major, SequenceChord{ 4, 0, 0, -1 }) == "D");

  std::array<ChordVoicing, kSequenceSteps> voiced;
  sequenceChordVoicings(sequencer, voiced);
  auto notes = [&](int step) {
    const ChordVoicing& voicing = voiced[static_cast<size_t>(step)];
    return std::vector<int>(voicing.notes.begin(), voicing.notes.begin() + voicing.count);
  };
  auto middle = [&](int step) {
    double sum = 0.0;
    for (int note : notes(step))
      sum += note;
    return sum / notes(step).size();
  };
  CHECK(notes(0) == std::vector<int>{ 0, 3, 7 }); // the first chord: root position
  CHECK(notes(3) == notes(0)); // it lasts its four steps
  CHECK(voiced[5].start == 4);
  // Every chord has its own three notes (by pitch class), and no chord is far from the last.
  auto classes = [&](int step) {
    std::set<int> out;
    for (int note : notes(step))
      out.insert(((note % 12) + 12) % 12);
    return out;
  };
  CHECK(classes(4) == std::set<int>{ 8, 0, 3 }); // Ab C Eb
  CHECK(classes(8) == std::set<int>{ 3, 7, 10 }); // Eb G Bb
  CHECK(classes(12) == std::set<int>{ 10, 2, 5 }); // Bb D F
  for (int step : { 4, 8, 12 })
    CHECK(std::abs(middle(step) - middle(step - 4)) <= 4.0);
  CHECK(notes(4) == std::vector<int>{ 0, 3, 8 }); // C and Eb stay where they were; only G moves, up to Ab
  // Told its inversion, a chord takes it.
  Sequencer fixed = sequencer;
  fixed.current().chords[4].inversion = 0;
  sequenceChordVoicings(fixed, voiced);
  CHECK(notes(4) == std::vector<int>{ 8, 12, 15 });
  fixed.current().chords[4].inversion = 1;
  sequenceChordVoicings(fixed, voiced);
  CHECK(notes(4) == std::vector<int>{ 12, 15, 20 });
  // With the root underneath, and wide.
  fixed.voicing = 1;
  sequenceChordVoicings(fixed, voiced);
  CHECK(notes(0) == std::vector<int>{ -12, 0, 3, 7 });
  fixed.voicing = 2;
  sequenceChordVoicings(fixed, voiced);
  CHECK(notes(0) == std::vector<int>{ -12, -9, 0, 7 });
  // A chord gives way where the next starts, and a gap plays nothing.
  Sequencer cut = sequencer;
  cut.current().chords[0].length = 8;
  cut.current().chords[12].length = 0;
  sequenceChordVoicings(cut, voiced);
  CHECK(voiced[3].start == 0);
  CHECK(voiced[4].start == 4);
  CHECK(voiced[13].count == 0);
  // In a chromatic scale: any of the twelve notes, in the quality its chord has in a major
  // key unless it chooses its own.
  Sequencer chromatic = sequencer;
  chromatic.scale = static_cast<int>(sequenceScales().size()) - 1;
  REQUIRE(sequenceChromatic(chromatic));
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 2, 0, -1 }) == "Dm");
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 7, 0, -1 }) == "G");
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 11, 0, -1 }) == "Bdim");
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 3, 0, -1 }) == "Eb"); // a note between: major
  CHECK(sequenceChordNumeral(chromatic, SequenceChord{ 4, 3, 0, -1 }) == "bIII");
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 2, 0, -1, 0 }) == "D"); // chosen: major
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 9, 0, -1, 3 }) == "Aaug");
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 7, 1, -1 }) == "G7");
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 2, 1, -1 }) == "Dm7");
  CHECK(sequenceChordName(chromatic, SequenceChord{ 4, 11, 1, -1 }) == "Bdim7");
  CHECK(sequenceChordQuality(chromatic, SequenceChord{ 4, 9, 0, -1 }) == 1);
  CHECK(sequenceChordQuality(sequencer, SequenceChord{ 4, 1, 0, -1 }) == 2); // minor scale: ii is diminished
  CHECK(sequenceChordSuggestions(chromatic, 7).front() == 0); // V -> I, as semitones
  CHECK(sequenceChordSuggestions(chromatic, 0).front() == 5); // I -> IV
  // A chord on the tenth note, played in a seven-note scale, takes the third note of it.
  CHECK(sequenceChordName(sequencer, SequenceChord{ 4, 9, 0, -1 }) == sequenceChordName(sequencer, SequenceChord{ 4, 2, 0, -1 }));

  // Saved and loaded, chords and all.
  Patch with = initPatch(), again;
  with.sequencer = sequencer;
  with.sequencer.mode = 2;
  with.sequencer.chord_play = 1;
  with.sequencer.strum = 0.03f;
  with.sequencer.humanise = 0.4f;
  with.sequencer.colour = 1;
  with.sequencer.current().chords[4] = { 2, 3, 4, 1, 2 };
  with.sequencer.current().chords[6] = { 2, 4, -1, -1 };
  REQUIRE(fromJson(toJson(with), again));
  CHECK(again.sequencer == with.sequencer);
  // A pattern saved before there were chords gets a new pattern's.
  json old = toJson(with);
  old["sequencer"]["patterns"][0].erase("chords");
  Patch from_old;
  REQUIRE(fromJson(old, from_old));
  CHECK(from_old.sequencer.patterns[0].chords == defaultSequenceChords());
}

TEST_CASE("Chords: played as blocks, strums and arpeggios", "[sequencer][chords]") {
  Sequencer chords;
  chords.enabled = true;
  chords.rate = 2; // sixteenths: the MIDI below is counted in them
  chords.mode = 2;
  chords.voicing = 0;
  // A block: struck where it starts, held most of its four steps, then the next chord.
  {
    SequencerRig rig(chords);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    auto seen = rig.run(64);
    CHECK(seen[2] == std::vector<int>{ 60, 63, 67 }); // C minor on the key held
    CHECK(seen[38] == std::vector<int>{ 60, 63, 67 }); // still, in its fourth step
    CHECK(seen[46].empty()); // let go half way through that step
    REQUIRE(seen[50].size() == 3); // the next chord: Ab, in the inversion nearest
    std::set<int> classes;
    for (int note : seen[50])
      classes.insert(note % 12);
    CHECK(classes == std::set<int>{ 8, 0, 3 });
  }
  // Fixed: any key plays it from the root.
  {
    Sequencer fixed = chords;
    fixed.keys = 1;
    fixed.root = 48;
    SequencerRig rig(fixed);
    rig.midi.addEvent(MidiMessage::noteOn(1, 72, 1.0f), 0);
    CHECK(rig.run(3)[2] == std::vector<int>{ 48, 51, 55 });
  }
  // A strum: the notes come one after another, lowest first.
  {
    Sequencer strummed = chords;
    strummed.chord_play = 1;
    strummed.strum = 0.04f; // 1920 samples apart: about four blocks
    SequencerRig rig(strummed);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    auto seen = rig.run(12);
    CHECK(seen[1] == std::vector<int>{ 60 });
    CHECK(seen[5] == std::vector<int>{ 60, 63 });
    CHECK(seen[10] == std::vector<int>{ 60, 63, 67 });
  }
  // An arpeggio: the chord's notes a step at a time, starting again with each chord.
  {
    Sequencer arpeggio = chords;
    arpeggio.chord_play = 2;
    SequencerRig rig(arpeggio);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<int> heard;
    for (int step = 0; step < 5; ++step) {
      auto seen = rig.run(12);
      REQUIRE(seen[2].size() == 1);
      heard.push_back(seen[2][0]);
    }
    CHECK(std::vector<int>(heard.begin(), heard.begin() + 4) == std::vector<int>{ 60, 63, 67, 60 });
    CHECK(heard[4] % 12 != 7); // the fifth step is the next chord's lowest note (Ab major has no G)
  }
  // A repeat strikes the chord again within its length; no chance, no chord.
  {
    Sequencer twice = chords;
    twice.current().steps[0].repeat = 2;
    SequencerRig rig(twice);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    auto seen = rig.run(48);
    CHECK(seen[2].size() == 3);
    CHECK(seen[20].empty()); // between the two strikes (the first ends half a step early)
    CHECK(seen[26].size() == 3); // struck again at the half
    Sequencer never = chords;
    for (SequenceStep& step : never.current().steps)
      step.chance = 0.0f;
    SequencerRig silent(never);
    silent.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    for (const auto& playing : silent.run(60))
      CHECK(playing.empty());
  }
  // Humanised, it still plays every note of the chord, a little later.
  {
    Sequencer loose = chords;
    loose.humanise = 1.0f;
    SequencerRig rig(loose);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    CHECK(rig.run(6)[5] == std::vector<int>{ 60, 63, 67 });
  }
  // To MIDI: four chords, each its four steps less half a step, as voiced.
  {
    RenderedSequence out = renderSequence(chords);
    CHECK(out.beats == Catch::Approx(4.0));
    REQUIRE(out.notes.size() == 12);
    CHECK(out.notes[0].on == Catch::Approx(0.0));
    CHECK(out.notes[0].length == Catch::Approx(0.875));
    CHECK(out.notes[3].on == Catch::Approx(1.0));
    Sequencer strummed = chords;
    strummed.chord_play = 1;
    out = renderSequence(strummed);
    CHECK(out.notes[1].on > out.notes[0].on);
    Sequencer arpeggio = chords;
    arpeggio.chord_play = 2;
    CHECK(renderSequence(arpeggio).notes.size() == 16);
  }
}

TEST_CASE("Key detection: the key that fits what was played", "[sequencer][chords]") {
  EngineHost host;
  host.prepare(kSampleRate);
  AudioBuffer<float> buffer(2, 256);
  auto play = [&](std::initializer_list<int> notes) {
    host.listenForKey();
    for (int note : notes) {
      MidiBuffer midi;
      midi.addEvent(MidiMessage::noteOn(1, note, 0.8f), 0);
      midi.addEvent(MidiMessage::noteOff(1, note), 200);
      buffer.clear();
      host.processBlock(buffer, midi);
    }
  };
  int root = -1;
  bool minor = false;
  host.listenForKey();
  CHECK_FALSE(host.detectedKey(root, minor)); // nothing played
  play({ 60, 64 });
  CHECK_FALSE(host.detectedKey(root, minor)); // too little to say
  play({ 60, 62, 64, 65, 67, 69, 71, 72, 67, 64, 60 });
  REQUIRE(host.detectedKey(root, minor));
  CHECK(root == 0);
  CHECK_FALSE(minor);
  play({ 57, 60, 64, 69, 67, 65, 64, 62, 60, 59, 57, 64, 57 }); // the same notes, around A
  REQUIRE(host.detectedKey(root, minor));
  CHECK(root == 9);
  CHECK(minor);
  play({ 62, 66, 69, 62, 64, 66, 67, 69, 71, 73, 74 }); // D major, with its F sharp and C sharp
  REQUIRE(host.detectedKey(root, minor));
  CHECK(root == 2);
  CHECK_FALSE(minor);
}

TEST_CASE("Chords: what often comes next", "[sequencer][chords]") {
  Sequencer minor; // C minor
  CHECK(sequenceChordSuggestions(minor, 0).front() == 5); // i -> VI
  CHECK(sequenceChordSuggestions(minor, 6).front() == 0); // VII -> i
  Sequencer major = minor;
  major.scale = 0;
  CHECK(sequenceChordSuggestions(major, 4).front() == 0); // V -> I
  CHECK(sequenceChordSuggestions(major, 0).front() == 3); // I -> IV
  for (int degree = 0; degree < 7; ++degree)
    for (int next : sequenceChordSuggestions(major, degree))
      CHECK((next >= 0 && next < 7 && next != degree));
  CHECK(sequenceNoteName(70) == "Bb");
  CHECK(sequenceNoteName(-2) == "Bb");
}

TEST_CASE("Chords to MIDI: strums at the tempo, humanised as played", "[sequencer][chords]") {
  Sequencer strummed;
  strummed.mode = 2;
  strummed.voicing = 0;
  strummed.chord_play = 1;
  strummed.strum = 0.05f; // 50 ms between a strum's notes
  // At 120 bpm that is a tenth of a beat; at 60 bpm, a twentieth.
  RenderedSequence fast = renderSequence(strummed, 2.0);
  RenderedSequence slow = renderSequence(strummed, 1.0);
  CHECK(fast.notes[1].on - fast.notes[0].on == Catch::Approx(0.1));
  CHECK(slow.notes[1].on - slow.notes[0].on == Catch::Approx(0.05));
  // Humanised: the notes move from where they would be, a little, the same way for a seed.
  Sequencer loose = strummed;
  loose.chord_play = 0;
  loose.humanise = 1.0f;
  RenderedSequence tight = renderSequence(strummed, 2.0);
  Sequencer block = strummed;
  block.chord_play = 0;
  RenderedSequence straight = renderSequence(block, 2.0);
  RenderedSequence moved = renderSequence(loose, 2.0, 7);
  RenderedSequence again = renderSequence(loose, 2.0, 7);
  RenderedSequence other = renderSequence(loose, 2.0, 8);
  REQUIRE(moved.notes.size() == straight.notes.size());
  bool any_late = false, any_softer = false, differs = false;
  for (size_t i = 0; i < moved.notes.size(); ++i) {
    double late = moved.notes[i].on - straight.notes[i].on;
    CHECK(late >= 0.0);
    CHECK(late <= 0.02 * 2.0 + 1e-9); // up to 20 ms
    any_late = any_late || late > 1e-6;
    any_softer = any_softer || std::abs(moved.notes[i].velocity - straight.notes[i].velocity) > 1e-4f;
    CHECK(moved.notes[i].on == again.notes[i].on);
    differs = differs || std::abs(moved.notes[i].on - other.notes[i].on) > 1e-9;
  }
  CHECK(any_late);
  CHECK(any_softer);
  CHECK(differs);
  (void)tight;
}

TEST_CASE("Sequencer directions: free random, random walk, scatter random", "[sequencer]") {
  constexpr int kLength = 8;
  // Free random: any step, the same one each time the song passes the same place.
  std::set<int> seen;
  for (long long count = 0; count < 200; ++count) {
    int step = NoteSequencer::patternStep(3, kLength, count);
    REQUIRE((step >= 0 && step < kLength));
    CHECK(step == NoteSequencer::patternStep(3, kLength, count));
    seen.insert(step);
  }
  CHECK(seen.size() == kLength);
  // Random walk: a step on or a step back each time, within the steps; it goes both ways.
  int ups = 0, downs = 0;
  for (long long count = 1; count < 4 * kLength; ++count) {
    int before = NoteSequencer::patternStep(4, kLength, count - 1), now = NoteSequencer::patternStep(4, kLength, count);
    REQUIRE((now >= 0 && now < kLength));
    CHECK(std::abs(now - before) == 1);
    ups += now > before ? 1 : 0;
    downs += now < before ? 1 : 0;
  }
  CHECK(ups > 0);
  CHECK(downs > 0);
  CHECK(NoteSequencer::patternStep(4, kLength, 4 * kLength) == 0); // sets out again
  CHECK(NoteSequencer::patternStep(4, 1, 7) == 0);
  // Scatter random: every step once in each pass, and not the same order every pass.
  bool orders_differ = false;
  std::vector<int> first;
  for (long long pass = -2; pass < 6; ++pass) {
    std::vector<int> order;
    for (int i = 0; i < kLength; ++i)
      order.push_back(NoteSequencer::patternStep(5, kLength, pass * kLength + i));
    std::vector<int> sorted = order;
    std::sort(sorted.begin(), sorted.end());
    for (int i = 0; i < kLength; ++i)
      CHECK(sorted[static_cast<size_t>(i)] == i);
    if (first.empty())
      first = order;
    else
      orders_differ = orders_differ || order != first;
  }
  CHECK(orders_differ);
  // The MIDI file writes the random order (one pass), not forward.
  Sequencer scattered;
  scattered.direction = 5;
  scattered.current().length = 4;
  for (int i = 0; i < 4; ++i)
    scattered.current().steps[static_cast<size_t>(i)].notes = 1u << i;
  RenderedSequence out = renderSequence(scattered);
  REQUIRE(out.notes.size() == 4);
  std::set<int> notes;
  for (const SequenceNote& note : out.notes)
    notes.insert(note.note);
  CHECK(notes.size() == 4);
  // Saved and loaded.
  Patch with = initPatch(), again;
  with.sequencer.direction = 4;
  REQUIRE(fromJson(toJson(with), again));
  CHECK(again.sequencer.direction == 4);
}

TEST_CASE("Sequencer run by the transport: plays from the playhead with no key held", "[sequencer][chords]") {
  // Plays from the song position, as the transport moves (twelve 500-sample blocks a step).
  auto withTransport = [](SequencerRig& rig, int blocks, double& seconds) {
    std::vector<std::vector<int>> seen;
    for (int i = 0; i < blocks; ++i) {
      rig.host.setSongPosition(seconds);
      seconds += 500.0 / kSampleRate;
      seen.push_back(rig.run(1)[0]);
    }
    return seen;
  };
  Sequencer chords;
  chords.enabled = true;
  chords.mode = 2;
  chords.voicing = 0;
  chords.root = 48;
  chords.transport = true;
  {
    SequencerRig rig(chords);
    rig.host.setTransportPlaying(true);
    double seconds = 0.0;
    auto seen = withTransport(rig, 52, seconds);
    CHECK(seen[2] == std::vector<int>{ 48, 51, 55 }); // C minor from the root, no key held
    CHECK(rig.host.sequencerRunning());
    std::set<int> second;
    for (int note : seen[50])
      second.insert(note % 12);
    CHECK(second == std::set<int>{ 8, 0, 3 }); // then Ab
    // A key held transposes it (Keys: Transpose); let go, back to the root.
    rig.midi.addEvent(MidiMessage::noteOn(1, 55, 1.0f), 0);
    seen = withTransport(rig, 48, seconds);
    std::set<int> lifted;
    for (int note : seen[46])
      lifted.insert(note % 12);
    CHECK(lifted == std::set<int>{ 10, 2, 5 }); // the third chord (III) from G: Bb D F
    rig.midi.addEvent(MidiMessage::noteOff(1, 55), 0);
    seen = withTransport(rig, 14, seconds);
    CHECK(rig.host.sequencerRunning()); // the transport still runs it
    // The transport stops: so does it, and nothing is left sounding.
    rig.host.setTransportPlaying(false);
    rig.run(3);
    CHECK(rig.notes().empty());
    CHECK_FALSE(rig.host.sequencerRunning());
  }
  // Not set to: the transport alone plays nothing.
  {
    Sequencer keys = chords;
    keys.transport = false;
    SequencerRig rig(keys);
    rig.host.setTransportPlaying(true);
    double seconds = 0.0;
    for (const auto& playing : withTransport(rig, 30, seconds))
      CHECK(playing.empty());
  }
  // The step pattern and the arpeggiator run from it too (the arpeggiator on the root's chord).
  {
    Sequencer steps;
    steps.enabled = true;
    steps.transport = true;
    steps.root = 60;
    SequencerRig rig(steps);
    rig.host.setTransportPlaying(true);
    double seconds = 0.0;
    CHECK(withTransport(rig, 3, seconds)[2] == std::vector<int>{ 60 });
    Sequencer arp = steps;
    arp.mode = 1;
    arp.scale = 0;
    SequencerRig arpeggio(arp);
    arpeggio.host.setTransportPlaying(true);
    seconds = 0.0;
    std::vector<int> heard;
    for (int step = 0; step < 3; ++step)
      heard.push_back(withTransport(arpeggio, 12, seconds)[2].at(0));
    CHECK(heard == std::vector<int>{ 60, 64, 67 });
  }
  // Saved and loaded.
  Patch with = initPatch(), again;
  with.sequencer = chords;
  REQUIRE(fromJson(toJson(with), again));
  CHECK(again.sequencer.transport);
}

TEST_CASE("Chords mode saved before Trigger existed plays from the transport", "[sequencer][chords]") {
  Patch with = initPatch();
  with.sequencer.mode = 2;
  with.sequencer.transport = true;
  json saved = toJson(with);
  saved["sequencer"].erase("transport");
  Patch loaded;
  REQUIRE(fromJson(saved, loaded));
  CHECK(loaded.sequencer.transport);
  with.sequencer.mode = 0;
  with.sequencer.root = 62; // something to save
  saved = toJson(with);
  saved["sequencer"].erase("transport");
  REQUIRE(fromJson(saved, loaded));
  CHECK(loaded.sequencer.transport); // every mode plays from the transport unless told otherwise
}

TEST_CASE("Sequencer plays on through a change of preset", "[sequencer][chords]") {
  Sequencer chords;
  chords.enabled = true;
  chords.mode = 2;
  chords.transport = true;
  chords.root = 48;
  SequencerRig rig(chords);
  rig.host.setTransportPlaying(true);
  double seconds = 0.0;
  auto play = [&](int blocks) {
    float loudest = 0.0f;
    for (int i = 0; i < blocks; ++i) {
      rig.host.setSongPosition(seconds);
      seconds += 500.0 / kSampleRate;
      rig.run(1);
      loudest = std::max(loudest, rig.buffer.getRMSLevel(0, 0, 500));
    }
    return loudest;
  };
  CHECK(play(20) > 0.01f);
  // Another preset, saved without a sequencer (and another sound): the progression plays on.
  Patch other = initPatch();
  other.voice.oversampling = 1;
  other.chains[0].sources[0].params["wave_frame"] = 0.7f;
  REQUIRE(rig.host.editor().loadPresetJson(toJson(other)));
  rig.host.idle();
  CHECK(rig.host.editor().patch().sequencer == chords);
  CHECK(play(30) > 0.01f); // sounding through the rest of the chord and into the next
  CHECK(rig.host.sequencerRunning());
  // With the sequencer off, a preset's own sequencer comes in.
  Sequencer off = chords;
  off.enabled = false;
  REQUIRE(rig.host.editor().setSequencer(off));
  Patch arp = initPatch();
  arp.sequencer.enabled = true;
  arp.sequencer.mode = 1;
  REQUIRE(rig.host.editor().loadPresetJson(toJson(arp)));
  CHECK(rig.host.editor().patch().sequencer.mode == 1);
}

TEST_CASE("Chords: notes placed by hand", "[sequencer][chords]") {
  Sequencer sequencer; // the defaults: a quarter a step, from the transport
  CHECK(sequencer.rate == 6);
  CHECK(graph::sequenceRateBeats(static_cast<float>(sequencer.rate)) == Catch::Approx(1.0));
  CHECK(sequencer.transport);
  sequencer.mode = 2;
  sequencer.voicing = 0;
  // The second chord (VI, Ab) with its notes placed by hand: an open Ab with the C on top.
  SequenceChord& placed = sequencer.current().chords[4];
  placed.notes = { 8, 15, 24 };
  placed.note_count = 3;
  std::array<ChordVoicing, kSequenceSteps> voiced;
  sequenceChordVoicings(sequencer, voiced);
  auto notes = [&](int step) {
    const ChordVoicing& voicing = voiced[static_cast<size_t>(step)];
    return std::vector<int>(voicing.notes.begin(), voicing.notes.begin() + voicing.count);
  };
  CHECK(notes(4) == std::vector<int>{ 8, 15, 24 });
  CHECK(notes(7) == std::vector<int>{ 8, 15, 24 }); // for its length
  CHECK(sequenceChordName(sequencer, placed) == "Ab"); // still named as the chord it is
  // The voicing around it still moves smoothly from what was placed.
  double middle = 0.0;
  for (int note : notes(8))
    middle += note;
  middle /= notes(8).size();
  CHECK(std::abs(middle - (8 + 15 + 24) / 3.0) <= 6.0);
  // Played as they are, from the key held.
  Sequencer playing = sequencer;
  playing.enabled = true;
  playing.transport = false;
  SequencerRig rig(playing);
  rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  rig.run(4 * 12); // the first chord
  auto seen = rig.run(3);
  CHECK(seen[2] == std::vector<int>{ 68, 75, 84 });
  // Saved and loaded, notes and all; a chord without placed notes writes none.
  Patch with = initPatch(), again;
  with.sequencer = sequencer;
  REQUIRE(fromJson(toJson(with), again));
  CHECK(again.sequencer == with.sequencer);
  CHECK(toJson(with)["sequencer"]["patterns"][0]["chords"][0][6].empty());
}

TEST_CASE("Sequencer follows the host's time signature", "[sequencer]") {
  CHECK(graph::sequenceRateBeats(8.0f, 3.0) == Catch::Approx(3.0)); // a bar of 3/4
  CHECK(graph::sequenceRateBeats(9.0f, 3.0) == Catch::Approx(6.0));
  CHECK(graph::sequenceRateBeats(6.0f, 3.0) == Catch::Approx(1.0)); // a quarter is a quarter
  {
    EngineHost host;
    host.setTimeSignature(3, 4);
    CHECK(host.engine().beatsPerBar() == Catch::Approx(3.0f));
    CHECK(host.meterNumerator() == 3);
    CHECK(host.meterDenominator() == 4);
    host.setTimeSignature(6, 8);
    CHECK(host.engine().beatsPerBar() == Catch::Approx(3.0f));
    host.setTimeSignature(7, 8);
    CHECK(host.engine().beatsPerBar() == Catch::Approx(3.5f));
    host.setTimeSignature(4, 3); // not a time signature: taken as quarters
    CHECK(host.engine().beatsPerBar() == Catch::Approx(4.0f));
  }
  // A step a bar, in 3/4 at 120: a step is 1.5 seconds (144 blocks of 500), not two.
  Sequencer bars = fourSteps();
  bars.rate = 8;
  bars.transport = false;
  SequencerRig rig(bars);
  rig.host.setBpm(120.0);
  rig.host.setTimeSignature(3, 4);
  rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  auto seen = rig.run(292);
  CHECK(seen[2] == std::vector<int>{ 60 });
  CHECK(seen[146].empty()); // the second step: a rest
  CHECK(seen[290] == std::vector<int>{ 67 }); // the third, at three seconds (in 4/4 it would be at four)
  // The tempo changes while it plays: the steps follow at once.
  rig.host.setBpm(240.0);
  std::set<int> heard;
  for (const auto& playing : rig.run(150))
    for (int note : playing)
      heard.insert(note);
  CHECK(heard.count(60) == 1); // round to the first step again within 150 blocks (a bar is 0.75 s now)
  // The MIDI file counts the bars in the meter.
  CHECK(renderSequence(bars, 2.0, 1, 3.0).beats == Catch::Approx(12.0));
  CHECK(renderSequence(bars, 2.0, 1, 4.0).beats == Catch::Approx(16.0));
}

TEST_CASE("The editor's keyboard: keys held, and the notes the sequencer sounds", "[sequencer]") {
  // Sequencer off: a key down is held until it is let go (or all notes off).
  Sequencer off;
  {
    SequencerRig rig(off);
    CHECK_FALSE(rig.host.keyHeld(60));
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
    rig.midi.addEvent(MidiMessage::noteOn(1, 64, 1.0f), 10);
    rig.run(1);
    CHECK(rig.host.keyHeld(60));
    CHECK(rig.host.keyHeld(64));
    CHECK_FALSE(rig.host.keyHeld(62));
    CHECK_FALSE(rig.host.sequencerSounding(60)); // the sequencer is off: it sounds nothing
    rig.midi.addEvent(MidiMessage::noteOff(1, 60), 0);
    rig.run(1);
    CHECK_FALSE(rig.host.keyHeld(60));
    CHECK(rig.host.keyHeld(64));
    rig.midi.addEvent(MidiMessage::allNotesOff(1), 0);
    rig.run(1);
    CHECK_FALSE(rig.host.keyHeld(64));
    CHECK_FALSE(rig.host.keyHeld(-1));
    CHECK_FALSE(rig.host.keyHeld(128));
  }
  // Sequencer on: the key held is the key, and what the pattern plays is what it sounds.
  Sequencer on;
  on.enabled = true;
  on.transport = false;
  {
    SequencerRig rig(on);
    rig.midi.addEvent(MidiMessage::noteOn(1, 62, 1.0f), 0);
    rig.run(1);
    CHECK(rig.host.keyHeld(62));
    CHECK(rig.host.sequencerSounding(62)); // the first step, the root, transposed to the key
    rig.midi.addEvent(MidiMessage::noteOff(1, 62), 0);
    rig.run(24);
    CHECK_FALSE(rig.host.keyHeld(62));
    CHECK_FALSE(rig.host.sequencerSounding(62)); // let go, it ends
  }
  // The song position the host gave, for the readout.
  {
    SequencerRig rig(off);
    rig.host.setTransportPlaying(true);
    rig.host.setSongPosition(1.5);
    CHECK(rig.host.transportPlaying());
    CHECK(rig.host.songPosition() == Catch::Approx(1.5));
  }
}

TEST_CASE("Chords: smooth voice leading, or each chord in root position", "[sequencer][chords]") {
  Sequencer seq;
  seq.mode = 2;
  seq.root = 60;
  seq.scale = 0; // major
  auto& chords = seq.current().chords;
  chords = {};
  chords[0] = { 4, 0, -1, -1 }; // I
  chords[4] = { 4, 3, -1, -1 }; // IV
  chords[8] = { 4, 4, -1, -1 }; // V
  std::array<ChordVoicing, kSequenceSteps> led, plain;
  sequenceChordVoicings(seq, led);
  seq.smooth = false;
  sequenceChordVoicings(seq, plain);
  // Not led: each chord's lowest note is its root (F for IV, G for V).
  CHECK(((plain[4].notes[0] % 12) + 12) % 12 == 5);
  CHECK(((plain[8].notes[0] % 12) + 12) % 12 == 7);
  // Led: IV moves less from I than in root position (an inversion, near C).
  auto middle = [](const ChordVoicing& v) {
    double sum = 0.0;
    for (int i = 0; i < v.count; ++i)
      sum += v.notes[static_cast<size_t>(i)];
    return sum / v.count;
  };
  CHECK(std::abs(middle(led[4]) - middle(led[0])) <= std::abs(middle(plain[4]) - middle(plain[0])));
  CHECK(led[0].notes == plain[0].notes); // the first chord is the same either way
  // Saved with the patch.
  Patch patch = initPatch();
  patch.sequencer = seq;
  Patch back;
  REQUIRE(fromJson(toJson(patch), back));
  CHECK_FALSE(back.sequencer.smooth);
  patch.sequencer.smooth = true;
  patch.sequencer.root = 62;
  REQUIRE(fromJson(toJson(patch), back));
  CHECK(back.sequencer.smooth);
}

TEST_CASE("Arpeggiator: the keys it goes by, for the editor; new each pass is saved", "[sequencer]") {
  Sequencer arp;
  arp.enabled = true;
  arp.mode = 1;
  arp.transport = false;
  {
    SequencerRig rig(arp);
    std::array<int, 16> keys = {};
    CHECK(rig.host.sequencerArpKeys(keys) == 0);
    rig.midi.addEvent(MidiMessage::noteOn(1, 64, 1.0f), 0);
    rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 1);
    rig.midi.addEvent(MidiMessage::noteOn(1, 67, 1.0f), 2);
    rig.run(1);
    REQUIRE(rig.host.sequencerArpKeys(keys) == 3);
    CHECK(keys[0] == 64); // in the order they went down
    CHECK(keys[1] == 60);
    CHECK(keys[2] == 67);
    rig.run(24); // two steps on
    CHECK(rig.host.sequencerArpOffset() >= 0);
    rig.midi.addEvent(MidiMessage::allNotesOff(1), 0);
    rig.run(1);
    CHECK(rig.host.sequencerArpKeys(keys) == 0);
  }
  // Run by the transport with no key held: the key's chord.
  arp.transport = true;
  arp.root = 48;
  arp.scale = 1; // minor
  {
    SequencerRig rig(arp);
    rig.host.setTransportPlaying(true);
    rig.host.setSongPosition(0.0);
    rig.run(2);
    std::array<int, 16> keys = {};
    REQUIRE(rig.host.sequencerArpKeys(keys) == 3);
    CHECK(keys[0] == 48);
    CHECK(keys[1] == 51);
    CHECK(keys[2] == 55);
  }
  Patch patch = initPatch();
  patch.sequencer = arp;
  patch.sequencer.fresh = true;
  Patch back;
  REQUIRE(fromJson(toJson(patch), back));
  CHECK(back.sequencer.fresh);
}

TEST_CASE("Chords: each note's own velocity", "[sequencer][chords]") {
  Sequencer seq;
  seq.enabled = true;
  seq.mode = 2;
  seq.root = 60;
  seq.scale = 0;
  seq.voicing = 0;
  seq.humanise = 0.0f;
  auto& chords = seq.current().chords;
  chords = {};
  chords[0] = { 16, 0, -1, 0 }; // C major, root position, the whole pattern
  for (SequenceStep& step : seq.current().steps)
    step.velocity = 0.8f;
  chords[0].levels[2] = 0.5f; // the top note, G, half as loud
  RenderedSequence pass = renderSequence(seq, 2.0, 1);
  std::map<int, float> loudness;
  for (const SequenceNote& note : pass.notes)
    loudness[note.note] = note.velocity;
  REQUIRE(loudness.count(60) == 1);
  REQUIRE(loudness.count(67) == 1);
  CHECK(loudness[60] == Catch::Approx(0.8f));
  CHECK(loudness[64] == Catch::Approx(0.8f));
  CHECK(loudness[67] == Catch::Approx(0.4f));
  // Saved, and read back; a chord at full level writes none.
  Patch patch = initPatch();
  patch.sequencer = seq;
  Patch back;
  REQUIRE(fromJson(toJson(patch), back));
  CHECK(back.sequencer.current().chords[0].levels[2] == Catch::Approx(0.5f));
  CHECK(back.sequencer.current().chords[0].levels[0] == Catch::Approx(1.0f));
  patch.sequencer.current().chords[0].levels[2] = 1.0f;
  CHECK(toJson(patch)["sequencer"]["patterns"][0]["chords"][0].size() == 7);
}

TEST_CASE("patch v3: a drive reaches every voice, not only the first context's", "[patch3]") {
  // Voice pairs are shared among the voice contexts, each running its own twin of a poly
  // node; the drive's rows must reach them all. Play one note after another (each on the next
  // voice) and every one must be driven alike.
  auto play = [](bool driven) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    PatchEditor& editor = host.editor();
    std::string chain = editor.patch().chains[0].id;
    std::string old = editor.patch().chains[0].sources[0].id;
    std::string carrier = editor.addSource(chain, "gen.sine");
    std::string driver = editor.addSource(chain, "gen.sine");
    REQUIRE(editor.removeModule(old));
    REQUIRE(editor.setParam(driver, "level", 0.0f));
    if (driven)
      REQUIRE(editor.setDrives(carrier, { { driver, 0, 0.5f } }));
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    std::vector<float> each;
    for (int note = 0; note < 10; ++note) {
      midi.addEvent(MidiMessage::noteOn(1, 57, 1.0f), 0);
      std::vector<float> left;
      for (int b = 0; b < 60; ++b) {
        buffer.clear();
        host.processBlock(buffer, midi);
        midi.clear();
        if (b >= 10)
          for (int i = 0; i < 256; ++i)
            left.push_back(buffer.getSample(0, i));
      }
      midi.addEvent(MidiMessage::noteOff(1, 57), 0);
      for (int b = 0; b < 60; ++b) {
        buffer.clear();
        host.processBlock(buffer, midi);
        midi.clear();
      }
      each.push_back(brightness(left));
    }
    return each;
  };
  std::vector<float> plain = play(false);
  std::vector<float> driven = play(true);
  for (size_t note = 0; note < driven.size(); ++note) {
    CAPTURE(note);
    CHECK(driven[note] > plain[note] * 1.2f);
    CHECK(std::abs(driven[note] - driven[0]) < driven[0] * 0.05f);
  }
}

namespace {
  // Notes played with `setup`, all at once (a chord) or one after another; what is heard, left
  // plus half the right, for each go.
  using VoiceSetup = std::function<void(PatchEditor&, const std::string& chain, const std::string& source)>;
  std::vector<std::vector<float>> playNotes(const VoiceSetup& setup, const std::vector<int>& keys, bool together,
                                            int held = 30) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    PatchEditor& editor = host.editor();
    std::string chain = editor.patch().chains[0].id;
    std::string old = editor.patch().chains[0].sources[0].id;
    std::string source = editor.addSource(chain, "gen.sine");
    REQUIRE(editor.removeModule(old));
    setup(editor, chain, source);
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    std::vector<std::vector<float>> heard;
    size_t goes = together ? 1 : keys.size();
    for (size_t go = 0; go < goes; ++go) {
      for (size_t k = 0; k < keys.size(); ++k)
        if (together || k == go)
          midi.addEvent(MidiMessage::noteOn(1, keys[k], 0.8f), 0);
      std::vector<float> out;
      for (int b = 0; b < held; ++b) {
        buffer.clear();
        host.processBlock(buffer, midi);
        midi.clear();
        for (int i = 0; i < 256; ++i)
          out.push_back(buffer.getSample(0, i) + 0.5f * buffer.getSample(1, i));
      }
      heard.push_back(std::move(out));
      for (int key : keys)
        midi.addEvent(MidiMessage::noteOff(1, key), 0);
      for (int b = 0; b < 120; ++b) {
        buffer.clear();
        host.processBlock(buffer, midi);
        midi.clear();
      }
    }
    return heard;
  }
} // namespace

TEST_CASE("patch v3: the distortion insert keeps each voice of a pair its own", "[patch3]") {
  // Per voice, two notes together are each note alone, added: the second voice of a pair is
  // not the first one's audio (the stereo effect's packing of two frames into one).
  for (int type = 0; type < 6; ++type) {
    CAPTURE(type);
    VoiceSetup setup = [type](PatchEditor& editor, const std::string& chain, const std::string&) {
      std::string distortion = editor.addInsert(chain, "insert.distortion");
      REQUIRE(editor.setParam(distortion, "type", static_cast<float>(type)));
      REQUIRE(editor.setParam(distortion, "drive", 12.0f));
    };
    std::vector<float> low = playNotes(setup, { 57 }, true)[0];
    std::vector<float> high = playNotes(setup, { 64 }, true)[0];
    std::vector<float> both = playNotes(setup, { 57, 64 }, true)[0];
    REQUIRE(rms(both) > 0.1f);
    std::vector<float> rest(both.size());
    for (size_t i = 0; i < both.size(); ++i)
      rest[i] = both[i] - low[i] - high[i];
    CHECK(rms(rest) < rms(both) * 1e-3f);
  }
}

TEST_CASE("patch v3: a modal generator's first note on a voice is no louder than the next", "[patch3]") {
  // The noise burst's level was worked out before a new note set its length: a voice's
  // first note burst about thirty times too loud.
  std::vector<std::vector<float>> notes = playNotes(
      [](PatchEditor& editor, const std::string& chain, const std::string& source) {
        REQUIRE(!editor.addSource(chain, "gen.modal").empty());
        REQUIRE(editor.removeModule(source));
      },
      std::vector<int>(8, 57), false, 40);
  float quietest = 1e9f, loudest = 0.0f;
  for (const std::vector<float>& note : notes) {
    quietest = std::min(quietest, rms(note));
    loudest = std::max(loudest, rms(note));
  }
  REQUIRE(quietest > 0.01f);
  CHECK(loudest < quietest * 1.6f);
}

TEST_CASE("patch v3: multisample round robin takes turns across voices", "[patch3]") {
  // Three recordings of one key taking turns: each note after the last plays the next one,
  // whichever voice (and voice pair, and context) it lands on.
  juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("modulith_rr_test_" + juce::String(juce::Random::getSystemRandom().nextInt(1 << 30)));
  REQUIRE(folder.createDirectory());
  const float hertz[] = { 200.0f, 300.0f, 450.0f };
  for (int r = 0; r < 3; ++r) {
    juce::AudioBuffer<float> audio(1, kSampleRate);
    for (int i = 0; i < kSampleRate; ++i)
      audio.setSample(0, i, 0.8f * std::sin(6.2831853f * hertz[r] * i / kSampleRate));
    std::unique_ptr<juce::FileOutputStream> stream = folder.getChildFile("rr" + juce::String(r) + ".wav").createOutputStream();
    REQUIRE(stream);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), kSampleRate, 1, 16, {}, 0));
    REQUIRE(writer);
    REQUIRE(writer->writeFromAudioSampleBuffer(audio, 0, kSampleRate));
  }
  juce::File sfz = folder.getChildFile("Turns.sfz");
  REQUIRE(sfz.replaceWithText("<group> seq_length=3 pitch_keycenter=60\n"
                              "<region> sample=rr0.wav seq_position=1\n"
                              "<region> sample=rr1.wav seq_position=2\n"
                              "<region> sample=rr2.wav seq_position=3\n"));
  std::vector<std::vector<float>> notes = playNotes(
      [&](PatchEditor& editor, const std::string& chain, const std::string& source) {
        std::string multi = editor.addSource(chain, "gen.multi");
        REQUIRE(editor.removeModule(source));
        json state;
        state["sfz"] = sfz.getFullPathName().toStdString();
        REQUIRE(editor.setState(multi, state));
      },
      std::vector<int>(9, 60), false);
  for (size_t n = 0; n < notes.size(); ++n) {
    CAPTURE(n);
    // The pitch, from the crossings of zero (after the start).
    const std::vector<float>& note = notes[n];
    int crossings = 0;
    for (size_t i = 2049; i < note.size(); ++i)
      crossings += (note[i - 1] <= 0.0f) != (note[i] <= 0.0f);
    double heard = crossings * 0.5 * kSampleRate / static_cast<double>(note.size() - 2049);
    double expected = hertz[n % 3];
    CHECK(std::abs(heard - expected) < expected * 0.05);
  }
  CHECK(folder.deleteRecursively());
}

// ---------------------------------------------------------------- chord editing (the advanced roll)
#include "chord_edit.h"
#include "note_sequencer.h"

namespace {
  // Chords mode in C major from middle C, root position, no chords yet.
  Sequencer chordSequencer(int scale = 0) {
    Sequencer seq;
    seq.enabled = true;
    seq.mode = 2;
    seq.root = 60;
    seq.scale = scale;
    seq.voicing = 0;
    seq.humanise = 0.0f;
    seq.smooth = false;
    seq.current().chords = {};
    seq.current().length = 16;
    return seq;
  }
  // A chord at `start` of `length` steps with these notes placed by hand.
  void placeChord(Sequencer& seq, int start, int length, std::vector<int> notes) {
    seq.current().chords[static_cast<size_t>(start)] = { length, 0, -1, 0 };
    std::vector<ChordNote> list;
    for (int note : notes)
      list.push_back({ note });
    setChordNoteList(seq, start, list);
  }
  std::vector<int> chordNotesAt(const Sequencer& seq, int start) {
    std::vector<int> out;
    for (const ChordNote& n : chordNoteList(seq, start))
      out.push_back(n.note);
    return out;
  }
  const ChordNote* noteOf(const std::vector<ChordNote>& list, int note) {
    for (const ChordNote& n : list)
      if (n.note == note)
        return &n;
    return nullptr;
  }
} // namespace

TEST_CASE("Chord editing: notes placed by hand are sorted, merged, capped and kept in the chord", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 7, 0, 4, 4 });
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 0, 4, 7 });
  CHECK(seq.current().chords[0].note_count == 3);
  // At most eight: the lowest kept.
  placeChord(seq, 4, 4, { 0, 2, 4, 5, 7, 9, 11, 12, 14 });
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 0, 2, 4, 5, 7, 9, 11, 12 });
  // Timing kept inside the chord: a start past it to its last quarter step, a length past it to the end.
  setChordNoteList(seq, 0, { { 0, 1.0f, 10.0f, 10.0f, 1.0f }, { 4 } });
  CHECK(chordNoteList(seq, 0)[0].start == Catch::Approx(4.0f - kShortestChordNote));
  CHECK(chordNoteList(seq, 0)[0].length == 0.0f);
  // None: the chord goes.
  setChordNoteList(seq, 0, {});
  CHECK(seq.current().chords[0].length == 0);
  // A chord gives way where the next starts.
  seq = chordSequencer();
  placeChord(seq, 0, 8, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 5, 9, 12 });
  CHECK(chordSpan(seq, 0) == 4);
  CHECK(chordSpan(seq, 4) == 4);
  CHECK(chordSpan(seq, 2) == 0);
  CHECK(chordStarts(seq) == std::vector<int>{ 0, 4 });
  // A chord left to work out its notes is edited as it sounds.
  seq = chordSequencer();
  seq.current().chords[0] = { 4, 0, -1, 0 };
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 0, 4, 7 });
  CHECK(allChordNotes(seq).size() == 3);
  // Picked notes that no longer exist drop out.
  CHECK(validNotes(seq, { { 0, 4 }, { 0, 5 }, { 3, 0 }, { 0, 4 } }) == NoteSelection{ { 0, 4 } });
  // A box picks what it covers.
  placeChord(seq, 8, 4, { 2, 5, 9 });
  CHECK(notesInBox(seq, 0.0f, 16.0f, 4, 5) == NoteSelection{ { 0, 4 }, { 8, 5 } });
  CHECK(notesInBox(seq, 9.0f, 3.0f, 0, 23).size() == 6); // the box drawn either way
}

TEST_CASE("Chord editing: transposing by scale step, semitone and octave", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  NoteSelection moved;
  REQUIRE(transposeNotes(seq, { { 0, 0 }, { 0, 4 } }, Transpose::kScaleStep, 1, moved));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 2, 5, 7 });
  CHECK(moved == NoteSelection{ { 0, 2 }, { 0, 5 } });
  // A note off the scale steps to the scale's next.
  placeChord(seq, 4, 4, { 1 });
  REQUIRE(transposeNotes(seq, { { 4, 1 } }, Transpose::kScaleStep, 1, moved));
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 2 });
  placeChord(seq, 4, 4, { 1 });
  REQUIRE(transposeNotes(seq, { { 4, 1 } }, Transpose::kScaleStep, -1, moved));
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 0 });
  REQUIRE(transposeNotes(seq, { { 4, 0 } }, Transpose::kSemitone, 1, moved));
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 1 });
  REQUIRE(transposeNotes(seq, { { 4, 1 } }, Transpose::kOctave, 1, moved));
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 13 });
  // At the roll's edge nothing moves, not even the notes that could.
  placeChord(seq, 8, 4, { 0, kChordNoteHighest });
  CHECK_FALSE(transposeNotes(seq, { { 8, 0 }, { 8, kChordNoteHighest } }, Transpose::kOctave, 1, moved));
  CHECK(chordNotesAt(seq, 8) == std::vector<int>{ 0, kChordNoteHighest });
  // Onto a note the chord has: the two become one.
  placeChord(seq, 12, 4, { 0, 2 });
  REQUIRE(transposeNotes(seq, { { 12, 0 } }, Transpose::kScaleStep, 1, moved));
  CHECK(chordNotesAt(seq, 12) == std::vector<int>{ 2 });
  CHECK(moved == NoteSelection{ { 12, 2 } });
  // Nothing picked, or no direction: nothing.
  CHECK_FALSE(transposeNotes(seq, {}, Transpose::kOctave, 1, moved));
  CHECK_FALSE(transposeNotes(seq, { { 12, 2 } }, Transpose::kOctave, 0, moved));
  // A chromatic scale steps a semitone.
  Sequencer chromatic = chordSequencer(10);
  placeChord(chromatic, 0, 4, { 0 });
  REQUIRE(transposeNotes(chromatic, { { 0, 0 } }, Transpose::kScaleStep, 1, moved));
  CHECK(chordNotesAt(chromatic, 0) == std::vector<int>{ 1 });
  // A note keeps its level and timing as it moves.
  setChordNoteList(seq, 0, { { 2, 0.5f, 1.0f, 2.0f, 0.75f } });
  REQUIRE(transposeNotes(seq, { { 0, 2 } }, Transpose::kOctave, 1, moved));
  ChordNote kept = chordNoteList(seq, 0)[0];
  CHECK(kept == ChordNote{ 14, 0.5f, 1.0f, 2.0f, 0.75f });
}

TEST_CASE("Chord editing: dragging, copying, deleting, pasting and duplicating", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  NoteSelection out;
  // A drag of three semitones, snapped: a tie goes down.
  REQUIRE(shiftNotes(seq, { { 0, 0 } }, 3, true, out));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 2, 4, 7 });
  REQUIRE(shiftNotes(seq, { { 0, 2 } }, -1, false, out));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 1, 4, 7 });
  CHECK_FALSE(shiftNotes(seq, { { 0, 7 } }, 30, false, out));
  // Alt-drag: a copy, the original stays.
  REQUIRE(copyNotesBy(seq, { { 0, 1 } }, 12, out));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 1, 4, 7, 13 });
  CHECK(out == NoteSelection{ { 0, 13 } });
  // Deleting: some notes; all of them takes the chord.
  deleteNotes(seq, { { 0, 1 }, { 0, 13 } });
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 4, 7 });
  deleteNotes(seq, { { 0, 4 }, { 0, 7 } });
  CHECK(seq.current().chords[0].length == 0);

  // Copy and paste: a chord's picked notes into the chord chosen and those after it.
  seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 2, 5, 9 });
  placeChord(seq, 8, 4, { 4, 7, 11 });
  ChordClipboard clip = copyNotes(seq, { { 0, 0 }, { 4, 9 } });
  REQUIRE(clip.size() == 2);
  NoteSelection pasted = pasteNotes(seq, clip, 8);
  CHECK(chordNotesAt(seq, 8) == std::vector<int>{ 0, 4, 7, 11 });
  CHECK(pasted == NoteSelection{ { 8, 0 } }); // no chord after it for the second
  pasted = pasteNotes(seq, clip, 4);
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 0, 2, 5, 9 });
  CHECK(chordNotesAt(seq, 8) == std::vector<int>{ 0, 4, 7, 9, 11 });
  CHECK(pasteNotes(seq, {}, 0).empty());
  CHECK(pasteNotes(seq, clip, 15).empty()); // no chord there or after

  // Duplicate: right after, replacing what was there, the pattern lengthened to hold it.
  seq = chordSequencer();
  seq.current().length = 8;
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 2, 5, 9 });
  CHECK(duplicateChords(seq, { 0 }) == std::vector<int>{ 4 });
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 0, 4, 7 });
  CHECK(seq.current().length == 8);
  CHECK(duplicateChords(seq, { 0, 4 }) == std::vector<int>{ 8, 12 });
  CHECK(seq.current().length == 16);
  CHECK(duplicateChords(seq, { 12 }).empty()); // at the end: no room
  CHECK(duplicateChords(seq, { 3 }).empty()); // no chord there
}

TEST_CASE("Chord editing: inversions, fitting to the scale and the notes' levels", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  REQUIRE(invertChords(seq, { 0 }, 1));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 4, 7, 12 });
  REQUIRE(invertChords(seq, { 0 }, -1));
  REQUIRE(invertChords(seq, { 0 }, -1));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ -5, 0, 4 });
  placeChord(seq, 4, 4, { 20, 22 });
  CHECK_FALSE(invertChords(seq, { 4 }, 1)); // would leave the roll
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 20, 22 });

  placeChord(seq, 8, 4, { 1, 4, 6 });
  REQUIRE(fitToScale(seq, { { 8, 1 }, { 8, 4 }, { 8, 6 } }));
  CHECK(chordNotesAt(seq, 8) == std::vector<int>{ 0, 4, 5 });
  placeChord(seq, 8, 4, { 0, 1 });
  REQUIRE(fitToScale(seq, { { 8, 1 } }));
  CHECK(chordNotesAt(seq, 8) == std::vector<int>{ 0 });
  CHECK_FALSE(fitToScale(seq, { { 8, 0 } })); // already in it

  placeChord(seq, 0, 4, { 0, 4, 7 });
  setNoteLevels(seq, { { 0, 0 }, { 0, 4 }, { 0, 7 } }, 1.0f, 0.2f);
  std::vector<ChordNote> levelled = chordNoteList(seq, 0);
  CHECK(levelled[0].level == Catch::Approx(0.2f));
  CHECK(levelled[1].level == Catch::Approx(0.6f));
  CHECK(levelled[2].level == Catch::Approx(1.0f));
  Sequencer before = seq;
  offsetNoteLevels(seq, before, { { 0, 0 }, { 0, 7 } }, 0.5f);
  CHECK(chordNoteList(seq, 0)[0].level == Catch::Approx(0.7f));
  CHECK(chordNoteList(seq, 0)[1].level == Catch::Approx(0.6f));
  CHECK(chordNoteList(seq, 0)[2].level == Catch::Approx(1.0f)); // held at full
  setNoteLevels(seq, { { 0, 4 } }, 0.3f);
  CHECK(chordNoteList(seq, 0)[1].level == Catch::Approx(0.3f));
}

TEST_CASE("Chord editing: voicings, voice leading and chord tones", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  auto voiced = [&](Voicing voicing) {
    placeChord(seq, 0, 4, { 0, 4, 7, 11 });
    voiceChords(seq, { 0 }, voicing);
    return chordNotesAt(seq, 0);
  };
  CHECK(voiced(Voicing::kClose) == std::vector<int>{ 0, 4, 7, 11 });
  CHECK(voiced(Voicing::kDrop2) == std::vector<int>{ -5, 0, 4, 11 });
  CHECK(voiced(Voicing::kDrop3) == std::vector<int>{ -8, 0, 7, 11 });
  CHECK(voiced(Voicing::kDrop24) == std::vector<int>{ -12, -5, 4, 11 });
  CHECK(voiced(Voicing::kOpen) == std::vector<int>{ 0, 7, 16, 23 });
  CHECK(voiced(Voicing::kSpread) == std::vector<int>{ -12, 7, 16, 23 });
  // Close again from an open voicing.
  placeChord(seq, 0, 4, { 0, 7, 16, 23 });
  REQUIRE(voiceChords(seq, { 0 }, Voicing::kClose));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 0, 4, 7, 11 });
  // Too few notes for a drop: left alone. A voicing that would leave the roll moves by octaves.
  placeChord(seq, 0, 4, { 0, 4 });
  CHECK_FALSE(voiceChords(seq, { 0 }, Voicing::kDrop2));
  placeChord(seq, 0, 4, { 12, 16, 19, 23 });
  voiceChords(seq, { 0 }, Voicing::kOpen);
  for (int note : chordNotesAt(seq, 0))
    CHECK((note >= kChordNoteLowest && note <= kChordNoteHighest));
  CHECK(chordNotesAt(seq, 0).size() == 4);

  // Voice leading: A minor after C moves least as C E A.
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 9, 12, 16 });
  REQUIRE(voiceLeadChords(seq, { 0, 4 }));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 0, 4, 7 }); // the first leads
  CHECK(chordNotesAt(seq, 4) == std::vector<int>{ 0, 4, 9 });
  CHECK_FALSE(voiceLeadChords(seq, { 4 })); // already as near as it gets

  // Chord tones, from the scale.
  auto toned = [&](std::vector<int> notes, ChordTone tone) {
    placeChord(seq, 0, 4, notes);
    setChordTone(seq, { 0 }, tone);
    return chordNotesAt(seq, 0);
  };
  CHECK(toned({ 0, 4, 7 }, ChordTone::kSeventh) == std::vector<int>{ 0, 4, 7, 11 });
  CHECK(toned({ 0, 4, 7 }, ChordTone::kNinth) == std::vector<int>{ 0, 4, 7, 14 });
  CHECK(toned({ 0, 4, 7 }, ChordTone::kSixth) == std::vector<int>{ 0, 4, 7, 9 });
  CHECK(toned({ 0, 4, 7 }, ChordTone::kSus2) == std::vector<int>{ 0, 2, 7 });
  CHECK(toned({ 0, 4, 7 }, ChordTone::kSus4) == std::vector<int>{ 0, 5, 7 });
  CHECK(toned({ 0, 4, 7, 11, 14 }, ChordTone::kTriad) == std::vector<int>{ 0, 4, 7 });
  CHECK(toned({ 0, 4, 7, 11 }, ChordTone::kSeventh) == std::vector<int>{ 0, 4, 7, 11 }); // already there
  // A minor key's seventh on its tonic is minor.
  Sequencer minor = chordSequencer(1);
  placeChord(minor, 0, 4, { 0, 3, 7 });
  REQUIRE(setChordTone(minor, { 0 }, ChordTone::kSeventh));
  CHECK(chordNotesAt(minor, 0) == std::vector<int>{ 0, 3, 7, 10 });
  // A full chord takes no more.
  placeChord(seq, 0, 4, { 0, 2, 4, 5, 7, 9, 12, 14 });
  CHECK_FALSE(setChordTone(seq, { 0 }, ChordTone::kSeventh));
}

TEST_CASE("Chord editing: intervals, substitutions, a new scale and names from notes", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 0 });
  NoteSelection added;
  REQUIRE(addInterval(seq, { { 0, 0 } }, Interval::kOctaveUp, added));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 0, 12 });
  REQUIRE(addInterval(seq, { { 0, 0 } }, Interval::kThirdUp, added));
  REQUIRE(addInterval(seq, { { 0, 0 } }, Interval::kFifthUp, added));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 0, 4, 7, 12 });
  placeChord(seq, 4, 4, { -5 });
  CHECK_FALSE(addInterval(seq, { { 4, -5 } }, Interval::kOctaveDown, added)); // off the roll
  placeChord(seq, 4, 4, { 0, 2, 4, 5, 7, 9, 11, 12 });
  CHECK_FALSE(addInterval(seq, { { 4, 12 } }, Interval::kOctaveUp, added)); // full

  // What C could be swapped for, before G.
  seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 7, 11, 14 });
  std::vector<ChordSubstitute> swaps = chordSubstitutes(seq, 0);
  std::set<std::string> names;
  for (const ChordSubstitute& swap : swaps) {
    names.insert(swap.name);
    REQUIRE_FALSE(swap.notes.empty());
    std::set<int> classes;
    for (int note : swap.notes) {
      CHECK((note >= kChordNoteLowest && note <= kChordNoteHighest));
      classes.insert(((note % 12) + 12) % 12);
    }
    CHECK(classes != std::set<int>{ 0, 4, 7 }); // never the chord itself
  }
  for (const char* wanted : { "Am", "Em", "Cm", "D7", "Ab7", "Fm", "Ab", "Bb", "Csus2", "Csus4" })
    CHECK(names.count(wanted) == 1);
  for (const ChordSubstitute& swap : swaps)
    if (swap.name == "Am") {
      applySubstitute(seq, 0, swap);
      std::set<int> classes;
      for (int note : chordNotesAt(seq, 0))
        classes.insert(((note % 12) + 12) % 12);
      CHECK(classes == std::set<int>{ 9, 0, 4 });
      CHECK(seq.current().chords[0].degree == 5);
      CHECK(placedChordName(seq, seq.current().chords[0]).rfind("Am", 0) == 0);
    }
  CHECK(chordSubstitutes(seq, 3).empty());

  // Minor to major: notes placed by hand keep their places in the scale.
  Sequencer minor = chordSequencer(1);
  placeChord(minor, 0, 4, { 3, 8, 10 });
  minor.scale = 0;
  refitPlacedNotes(minor, 1);
  CHECK(chordNotesAt(minor, 0) == std::vector<int>{ 4, 9, 11 });
  // Out of a chromatic scale: each to the nearest note.
  Sequencer chromatic = chordSequencer(10);
  placeChord(chromatic, 0, 4, { 1, 6 });
  chromatic.scale = 0;
  refitPlacedNotes(chromatic, 10);
  CHECK(chordNotesAt(chromatic, 0) == std::vector<int>{ 0, 5 });

  // Names and numerals from the notes.
  auto named = [&](std::vector<int> notes) {
    placeChord(seq, 0, 4, notes);
    return placedChordName(seq, seq.current().chords[0]);
  };
  auto numeral = [&](std::vector<int> notes) {
    placeChord(seq, 0, 4, notes);
    return placedChordNumeral(seq, seq.current().chords[0]);
  };
  CHECK(named({ 0, 4, 7 }) == "C");
  CHECK(named({ 4, 7, 12 }) == "C/E");
  CHECK(named({ 9, 12, 16 }) == "Am");
  CHECK(named({ 0, 4, 7, 9 }) == "C6"); // over C: C6, not Am7
  CHECK(named({ 9, 12, 16, 19 }) == "Am7");
  CHECK(named({ 0, 4, 7, 10 }) == "C7");
  CHECK(named({ 0, 4, 10 }) == "C7"); // the fifth left out
  CHECK(named({ 11, 14, 17 }) == "Bdim");
  CHECK(named({ 0, 1, 2 }) == "C Db D");
  CHECK(numeral({ 9, 12, 16 }) == "vi");
  CHECK(numeral({ 11, 14, 17 }) == "vii\xc2\xb0");
  CHECK(numeral({ 8, 12, 15 }) == "bVI");
  CHECK(numeral({ 0, 4, 7, 11 }) == "Imaj7");
  CHECK(numeral({ 2, 5, 9, 12 }) == "ii7");
  CHECK(numeral({ 9, 12, 16, 19 }) == "vi7");
  // Left to work out its notes: the degree's name.
  seq.current().chords[0] = { 4, 4, -1, 0 };
  CHECK(placedChordName(seq, seq.current().chords[0]) == sequenceChordName(seq, seq.current().chords[0]));
}

TEST_CASE("Chord editing: each note's start and length", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  REQUIRE(moveNoteStarts(seq, { { 0, 4 } }, 1.0f));
  std::vector<ChordNote> list = chordNoteList(seq, 0);
  CHECK(noteOf(list, 4)->start == Catch::Approx(1.0f));
  CHECK(noteOf(list, 4)->length == 0.0f); // still to the end
  REQUIRE(moveNoteStarts(seq, { { 0, 4 } }, -0.5f));
  list = chordNoteList(seq, 0);
  CHECK(noteOf(list, 4)->start == Catch::Approx(0.5f));
  CHECK(noteOf(list, 4)->length == Catch::Approx(3.0f)); // earlier, it keeps its length
  REQUIRE(moveNoteStarts(seq, { { 0, 0 } }, 10.0f));
  CHECK(noteOf(chordNoteList(seq, 0), 0)->start == Catch::Approx(4.0f - kShortestChordNote));
  CHECK_FALSE(moveNoteStarts(seq, { { 0, 0 } }, 1.0f)); // already at the end
  REQUIRE(resizeNotes(seq, { { 0, 7 } }, -1.0f));
  CHECK(noteOf(chordNoteList(seq, 0), 7)->length == Catch::Approx(3.0f));
  REQUIRE(resizeNotes(seq, { { 0, 7 } }, 5.0f));
  CHECK(noteOf(chordNoteList(seq, 0), 7)->length == 0.0f); // to the end again
  REQUIRE(resizeNotes(seq, { { 0, 7 } }, -10.0f));
  CHECK(noteOf(chordNoteList(seq, 0), 7)->length == Catch::Approx(kShortestChordNote));

  // A drag of one picked note moves the others with it, from where they were.
  placeChord(seq, 0, 4, { 0, 4, 7 });
  Sequencer before = seq;
  REQUIRE(setNoteTiming(seq, before, { { 0, 0 }, { 0, 4 } }, { 0, 0 }, 1.0f, 0.0f));
  list = chordNoteList(seq, 0);
  CHECK(noteOf(list, 0)->start == Catch::Approx(1.0f));
  CHECK(noteOf(list, 4)->start == Catch::Approx(1.0f));
  CHECK(noteOf(list, 7)->start == 0.0f);
  // A note not picked is dragged on its own.
  seq = before;
  REQUIRE(setNoteTiming(seq, before, { { 0, 0 } }, { 0, 7 }, 0.0f, -2.0f));
  list = chordNoteList(seq, 0);
  CHECK(noteOf(list, 7)->length == Catch::Approx(2.0f));
  CHECK(noteOf(list, 0)->length == 0.0f);
}

TEST_CASE("Chord editing: strums, humanising, splitting, joining and legato", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 2, 5, 9 });
  REQUIRE(strumChords(seq, { 0 }, Strum::kUp, 0.5f));
  std::vector<ChordNote> list = chordNoteList(seq, 0);
  CHECK(list[0].start == 0.0f);
  CHECK(list[1].start == Catch::Approx(0.5f));
  CHECK(list[2].start == Catch::Approx(1.0f));
  REQUIRE(strumChords(seq, { 0 }, Strum::kDown, 0.5f));
  list = chordNoteList(seq, 0);
  CHECK(list[0].start == Catch::Approx(1.0f));
  CHECK(list[2].start == 0.0f);
  REQUIRE(strumChords(seq, { 0 }, Strum::kUp, 3.0f)); // fitted inside the chord
  CHECK(chordNoteList(seq, 0)[2].start == Catch::Approx(4.0f - kShortestChordNote));
  REQUIRE(strumChords(seq, { 0, 4 }, Strum::kAlternate, 0.25f));
  CHECK(chordNoteList(seq, 0)[2].start == Catch::Approx(0.5f)); // up
  CHECK(chordNoteList(seq, 4)[0].start == Catch::Approx(0.5f)); // then down
  REQUIRE(strumChords(seq, { 0 }, Strum::kUp, 0.0f));
  for (const ChordNote& n : chordNoteList(seq, 0))
    CHECK(n.start == 0.0f);

  // Humanised: the same every time for a seed, inside the chord, levels kept sensible.
  Sequencer a = seq, b = seq, c = seq;
  REQUIRE(humaniseChords(a, { 0, 4 }, 1.0f, 7));
  REQUIRE(humaniseChords(b, { 0, 4 }, 1.0f, 7));
  REQUIRE(humaniseChords(c, { 0, 4 }, 1.0f, 8));
  CHECK(a == b);
  CHECK_FALSE(a == c);
  for (int start : { 0, 4 })
    for (const ChordNote& n : chordNoteList(a, start)) {
      CHECK((n.start >= 0.0f && n.start <= 4.0f - kShortestChordNote));
      CHECK((n.level >= 0.05f && n.level <= 1.0f));
    }
  CHECK_FALSE(humaniseChords(a, { 0 }, 0.0f, 7));
  REQUIRE(resetTiming(a, { 0, 4 }));
  for (const ChordNote& n : chordNoteList(a, 0))
    CHECK((n.start == 0.0f && n.length == 0.0f));
  CHECK_FALSE(resetTiming(a, { 0, 4 }));

  // Split at the middle, joined again.
  seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 1, { 2 });
  CHECK(splitChord(seq, 0) == 2);
  CHECK(chordSpan(seq, 0) == 2);
  CHECK(chordSpan(seq, 2) == 2);
  CHECK(chordNotesAt(seq, 2) == std::vector<int>{ 0, 4, 7 });
  CHECK(splitChord(seq, 4) == -1); // a step long
  REQUIRE(joinChords(seq, { 0 }));
  CHECK(chordSpan(seq, 0) == 4);
  CHECK(seq.current().chords[2].length == 0);
  // Several picked: each run of neighbours becomes one.
  seq = chordSequencer();
  for (int start : { 0, 4, 8, 12 })
    placeChord(seq, start, 4, { start / 2 });
  REQUIRE(joinChords(seq, { 0, 4, 12 }));
  CHECK(chordSpan(seq, 0) == 8);
  CHECK(chordSpan(seq, 8) == 4);
  CHECK(chordSpan(seq, 12) == 4);
  CHECK_FALSE(joinChords(seq, { 12 })); // nothing after the last
  // Legato: each to the next, the last to the pattern's end; notes to their chord's end.
  seq = chordSequencer();
  placeChord(seq, 0, 2, { 0, 4, 7 });
  placeChord(seq, 8, 2, { 2, 5 });
  setChordNoteList(seq, 0, { { 0, 1.0f, 0.0f, 1.0f, 1.0f }, { 4 }, { 7 } });
  REQUIRE(legatoChords(seq, { 0, 8 }));
  CHECK(chordSpan(seq, 0) == 8);
  CHECK(chordSpan(seq, 8) == 8);
  CHECK(chordNoteList(seq, 0)[0].length == 0.0f);
}

TEST_CASE("Chord editing: chance, rhythms, arpeggios, passing notes, bass and a top line", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  setNoteChances(seq, { { 0, 4 } }, 0.25f);
  CHECK(noteOf(chordNoteList(seq, 0), 4)->chance == Catch::Approx(0.25f));
  setNoteChances(seq, { { 0, 4 } }, 3.0f);
  CHECK(noteOf(chordNoteList(seq, 0), 4)->chance == 1.0f);
  REQUIRE(setChordRhythm(seq, { 0 }, 99));
  CHECK(seq.current().chords[0].rhythm == static_cast<int>(sequenceRhythms().size()) - 1);
  CHECK_FALSE(setChordRhythm(seq, { 0 }, 99));
  CHECK(sequenceRhythmHits(1, 16).size() == 4); // quarters
  CHECK(sequenceRhythmHits(1, 2).size() == 1); // shorter than a quarter: struck once
  CHECK(sequenceRhythmHits(0, 7) == std::vector<std::pair<double, double>>{ { 0.0, 7.0 } });
  // The audio thread's own count of the hits (it may not allocate) agrees with the list.
  for (int rhythm = 0; rhythm < static_cast<int>(sequenceRhythms().size()); ++rhythm)
    for (int steps = 1; steps <= 16; ++steps) {
      std::pair<double, double> strikes[NoteSequencer::kMaxStrikes];
      int count = NoteSequencer::chordStrikes(rhythm, steps, 1, strikes);
      std::vector<std::pair<double, double>> listed = sequenceRhythmHits(rhythm, steps);
      REQUIRE(count == static_cast<int>(listed.size()));
      for (int i = 0; i < count; ++i) {
        CHECK(strikes[i].first == Catch::Approx(listed[static_cast<size_t>(i)].first));
        CHECK(strikes[i].second == Catch::Approx(listed[static_cast<size_t>(i)].second));
      }
    }
  for (int rhythm = 0; rhythm < static_cast<int>(sequenceRhythms().size()); ++rhythm)
    for (int steps = 1; steps <= 16; ++steps)
      for (const auto& [at, length] : sequenceRhythmHits(rhythm, steps)) {
        CHECK((at >= 0.0 && at < steps));
        CHECK((length > 0.0 && at + length <= steps + 1e-9));
      }

  // Arpeggios over the chord's length.
  placeChord(seq, 0, 4, { 0, 4, 7 });
  REQUIRE(arpeggiateChords(seq, { 0 }, Arpeggio::kUp, 1));
  std::vector<ChordNote> list = chordNoteList(seq, 0);
  CHECK(list[0].start == 0.0f);
  CHECK(list[1].start == Catch::Approx(4.0f / 3.0f));
  CHECK(list[2].start == Catch::Approx(8.0f / 3.0f));
  CHECK(list[0].length == Catch::Approx(4.0f / 3.0f));
  REQUIRE(arpeggiateChords(seq, { 0 }, Arpeggio::kDownHeld, 1));
  list = chordNoteList(seq, 0);
  CHECK(list[2].start == 0.0f);
  CHECK(list[0].start == Catch::Approx(8.0f / 3.0f));
  CHECK(list[0].length == 0.0f);
  Sequencer r1 = seq, r2 = seq;
  arpeggiateChords(r1, { 0 }, Arpeggio::kRandom, 5);
  arpeggiateChords(r2, { 0 }, Arpeggio::kRandom, 5);
  CHECK(r1 == r2);

  // A passing note from C's top (G) to F major's (C): A, on the last step.
  seq = chordSequencer();
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 5, 9, 12 });
  REQUIRE(connectChords(seq, { 0 }));
  list = chordNoteList(seq, 0);
  REQUIRE(noteOf(list, 9) != nullptr);
  CHECK(noteOf(list, 9)->start == Catch::Approx(3.0f));
  CHECK_FALSE(connectChords(seq, { 4 })); // nothing after it
  placeChord(seq, 0, 4, { 0, 4, 7 });
  placeChord(seq, 4, 4, { 5, 9 });
  CHECK_FALSE(connectChords(seq, { 0 })); // G to A: a step already

  // The root under it.
  seq = chordSequencer();
  placeChord(seq, 0, 4, { 4, 7, 12 });
  REQUIRE(addBass(seq, { 0 }));
  CHECK(chordNotesAt(seq, 0) == std::vector<int>{ 0, 4, 7, 12 });
  placeChord(seq, 0, 4, { -12, -8, -5 });
  CHECK_FALSE(addBass(seq, { 0 })); // no room under it

  // A top line: over the chord, inside the roll, the same for a seed.
  seq = chordSequencer();
  placeChord(seq, 0, 8, { 0, 4, 7 });
  Sequencer t1 = seq, t2 = seq;
  REQUIRE(addTopLine(t1, { 0 }, 3));
  REQUIRE(addTopLine(t2, { 0 }, 3));
  CHECK(t1 == t2);
  list = chordNoteList(t1, 0);
  CHECK(list.size() > 3);
  CHECK(list.size() <= static_cast<size_t>(kMaxChordNotes));
  for (const ChordNote& n : list)
    if (n.note > 7) {
      CHECK(n.note <= kChordNoteHighest);
      CHECK(n.start > 0.0f);
      CHECK(n.length > 0.0f);
    }
}

TEST_CASE("Chord editing: the notes' timing, chance and rhythm are saved and played", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  placeChord(seq, 0, 16, { 0, 4, 7 });
  setChordNoteList(seq, 0, { { 0 }, { 4, 1.0f, 4.0f, 0.0f, 1.0f }, { 7, 0.8f, 8.0f, 2.0f, 0.5f } });
  // Saved and read back; a plain chord writes no shape.
  Patch patch = initPatch();
  patch.sequencer = seq;
  patch.sequencer.current().chords[0].rhythm = 2;
  Patch back;
  REQUIRE(fromJson(toJson(patch), back));
  CHECK(back.sequencer.current().chords[0] == patch.sequencer.current().chords[0]);
  patch.sequencer = chordSequencer();
  placeChord(patch.sequencer, 0, 4, { 7, 0, 4 });
  CHECK(toJson(patch)["sequencer"]["patterns"][0]["chords"][0].size() == 7);
  // Notes placed by hand out of order (an older file) come back lowest first.
  json written = toJson(patch);
  written["sequencer"]["patterns"][0]["chords"][0][6] = { 7, 0, 4 };
  REQUIRE(fromJson(written, back));
  CHECK(back.sequencer.current().chords[0].notes[0] == 0);
  CHECK(back.sequencer.current().chords[0].notes[2] == 7);

  // Written out: each note where it starts, for its length; chance is not rolled.
  double step = graph::sequenceRateBeats(static_cast<float>(seq.rate));
  RenderedSequence pass = renderSequence(seq, 2.0, 1);
  std::map<int, SequenceNote> by_note;
  for (const SequenceNote& note : pass.notes)
    by_note[note.note] = note;
  REQUIRE(by_note.size() == 3);
  CHECK(by_note[60].on == Catch::Approx(0.0));
  CHECK(by_note[64].on == Catch::Approx(4.0 * step));
  CHECK(by_note[67].on == Catch::Approx(8.0 * step));
  CHECK(by_note[67].length == Catch::Approx(2.0 * step));
  CHECK(by_note[60].length > by_note[67].length);
  // A rhythm strikes the chord's shape on each of its hits.
  seq.current().chords[0].rhythm = 1; // quarters
  pass = renderSequence(seq, 2.0, 1);
  CHECK(pass.notes.size() == 12);
  // The shape fitted to each hit (three steps of a quarter's four): E four sixteenths in the
  // chord's shape, so three sixteenths' worth of the hit's three steps... 4 x 3 / 16.
  std::vector<double> e_starts;
  for (const SequenceNote& note : pass.notes)
    if (note.note == 64)
      e_starts.push_back(note.on);
  REQUIRE(e_starts.size() == 4);
  CHECK(e_starts[1] - e_starts[0] == Catch::Approx(4.0 * step));
  CHECK(e_starts[0] == Catch::Approx(0.75 * step));
}

TEST_CASE("Chord editing: a note's chance and start as the sequencer plays", "[chords][edit][sequencer]") {
  Sequencer seq = chordSequencer();
  seq.keys = 1; // from the pattern's root, whatever key starts it
  placeChord(seq, 0, 16, { 0, 4, 7 });
  // E never plays; G comes in two steps late.
  setChordNoteList(seq, 0, { { 0 }, { 4, 1.0f, 0.0f, 0.0f, 0.0f }, { 7, 1.0f, 2.0f, 0.0f, 1.0f } });
  SequencerRig rig(seq);
  rig.midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  std::vector<std::vector<int>> seen = rig.run(60); // five steps
  std::set<int> heard;
  for (const auto& block : seen)
    heard.insert(block.begin(), block.end());
  CHECK(heard.count(60) == 1);
  CHECK(heard.count(67) == 1);
  CHECK(heard.count(64) == 0);
  // G is not there in the first step, and is by the third.
  CHECK(std::find(seen[2].begin(), seen[2].end(), 67) == seen[2].end());
  CHECK(std::find(seen[36].begin(), seen[36].end(), 67) != seen[36].end());
}

TEST_CASE("Chord editing: automatic chords edited together keep the notes picked", "[chords][edit]") {
  // Led smoothly, an automatic chord's notes come from the chord before: writing one chord
  // must not move the notes of the next before they are edited.
  Sequencer seq = chordSequencer(1);
  seq.smooth = true;
  seq.voicing = 1;
  seq.current().chords = defaultSequenceChords();
  std::map<int, std::vector<int>> before;
  NoteSelection tops;
  for (int start : chordStarts(seq)) {
    before[start] = chordNotesAt(seq, start);
    tops.push_back({ start, before[start].back() });
  }
  Sequencer deleted = seq;
  deleteNotes(deleted, tops);
  for (const auto& [start, notes] : before) {
    std::vector<int> wanted(notes.begin(), notes.end() - 1);
    CHECK(chordNotesAt(deleted, start) == wanted);
  }
  // Everything picked, up a scale step: every note moves, each by one.
  Sequencer moved = seq;
  NoteSelection all = allChordNotes(moved), out;
  REQUIRE(transposeNotes(moved, all, Transpose::kScaleStep, 1, out));
  CHECK(out.size() == all.size());
  for (const auto& [start, notes] : before) {
    std::vector<int> wanted;
    for (int note : notes)
      if (note >= kChordNoteLowest && note <= kChordNoteHighest)
        wanted.push_back(scaleStep(moved, note, 1));
      else
        wanted.push_back(note); // off the roll: not picked, left where it was
    std::sort(wanted.begin(), wanted.end());
    CHECK(chordNotesAt(moved, start) == wanted);
  }
  // A duplicate takes the notes as they sound, wherever it lands.
  Sequencer copied = seq;
  copied.current().length = 8;
  std::vector<int> first = chordNotesAt(copied, 0);
  REQUIRE(duplicateChords(copied, { 0 }) == std::vector<int>{ 4 });
  CHECK(chordNotesAt(copied, 4) == first);
}

TEST_CASE("Chord editing: the roll's edges, automatic notes and odd files", "[chords][edit]") {
  // Notes an automatic voicing puts off the roll cannot be picked.
  Sequencer seq = chordSequencer();
  seq.current().chords[0] = { 4, 0, -1, 0 };
  placeChord(seq, 4, 4, { -20, 0, 4 });
  for (const NoteRef& ref : allChordNotes(seq))
    CHECK(ref.note >= kChordNoteLowest);
  CHECK(notesInBox(seq, 0.0f, 16.0f, -36, 48).size() == 5);
  // Back to automatic: the notes' timing and chance go with the notes placed by hand.
  setChordNoteList(seq, 4, { { 0, 0.5f, 1.0f, 2.0f, 0.25f } });
  makeAutomatic(seq.current().chords[4]);
  const SequenceChord& automatic = seq.current().chords[4];
  CHECK(automatic.note_count == 0);
  CHECK_FALSE(automatic.shaped());
  // In time order for ramps: a strummed chord's top note first when it is strummed down.
  placeChord(seq, 0, 4, { 0, 4, 7 });
  strumChords(seq, { 0 }, Strum::kDown, 0.5f);
  CHECK(orderedByTime(seq, { { 0, 0 }, { 0, 4 }, { 0, 7 } }).front() == NoteRef{ 0, 7 });
  // A new scale reaches notes placed by hand in every pattern, not only the one shown.
  Sequencer minor = chordSequencer(1);
  placeChord(minor, 0, 4, { 3 });
  minor.pattern = 1;
  minor.current().chords = {};
  placeChord(minor, 0, 4, { 8 });
  minor.scale = 0;
  refitPlacedNotes(minor, 1);
  CHECK(chordNotesAt(minor, 0) == std::vector<int>{ 9 });
  minor.pattern = 0;
  CHECK(chordNotesAt(minor, 0) == std::vector<int>{ 4 });
  CHECK(minor.pattern == 0);
  // Not a number: kept out.
  // (Built from its bits: fast-math may fold std::nanf away.)
  float nan = 0.0f;
  uint32_t nan_bits = 0x7fc00000u;
  std::memcpy(&nan, &nan_bits, sizeof(nan));
  setChordNoteList(seq, 0, { { 0, nan, nan, nan, nan } });
  ChordNote clean = chordNoteList(seq, 0)[0];
  CHECK(clean == ChordNote{ 0, 1.0f, 0.0f, 0.0f, 1.0f });
  // A file with a value that is not a number: the values after it stay with their notes.
  Patch patch = initPatch();
  patch.sequencer = chordSequencer();
  placeChord(patch.sequencer, 0, 4, { 0, 4, 7 });
  setChordNoteList(patch.sequencer, 0, { { 0 }, { 4, 1.0f, 1.0f, 0.0f, 1.0f }, { 7, 1.0f, 2.0f, 0.0f, 1.0f } });
  json written = toJson(patch);
  written["sequencer"]["patterns"][0]["chords"][0][8]["starts"][0] = nullptr;
  Patch back;
  REQUIRE(fromJson(written, back));
  CHECK(back.sequencer.current().chords[0].starts[1] == Catch::Approx(1.0f));
  CHECK(back.sequencer.current().chords[0].starts[2] == Catch::Approx(2.0f));
}

TEST_CASE("Chord editing: a note after the gate is silent; a rhythm stops at the next chord", "[chords][edit]") {
  Sequencer seq = chordSequencer();
  for (SequenceStep& step : seq.current().steps)
    step.gate = 0.1f;
  placeChord(seq, 0, 1, { 0, 4 });
  setChordNoteList(seq, 0, { { 0 }, { 4, 1.0f, 0.5f, 0.0f, 1.0f } });
  RenderedSequence pass = renderSequence(seq, 2.0, 1);
  std::set<int> written;
  for (const SequenceNote& note : pass.notes)
    written.insert(note.note);
  CHECK(written.count(60) == 1);
  CHECK(written.count(64) == 0); // it would start after the chord let go
  // Sixteenths on a chord of eight steps the next chord cuts to four: four strikes.
  seq = chordSequencer();
  placeChord(seq, 0, 4, { 0 });
  seq.current().chords[0].length = 8; // as an older file might have it
  seq.current().chords[0].rhythm = 3;
  placeChord(seq, 4, 4, { 7 });
  pass = renderSequence(seq, 2.0, 1);
  int strikes = 0;
  for (const SequenceNote& note : pass.notes)
    strikes += note.note == 60 ? 1 : 0;
  CHECK(strikes == 4);
}

TEST_CASE("Chord editing: moving one note leaves the rest of the progression alone", "[chords][edit]") {
  Sequencer seq = chordSequencer(1);
  seq.smooth = true;
  seq.voicing = 1;
  seq.current().chords = defaultSequenceChords();
  std::map<int, std::vector<int>> sounded;
  for (int start : chordStarts(seq))
    sounded[start] = chordNotesAt(seq, start);
  Sequencer before = seq;
  int top = sounded[0].back();
  NoteSelection moved;
  REQUIRE(transposeNotes(seq, { { 0, top } }, Transpose::kOctave, -1, moved));
  // Without keeping them, the automatic chords after it would be led from its new notes.
  bool would_move = false;
  for (int start : { 4, 8, 12 })
    would_move = would_move || chordNotesAt(seq, start) != sounded[start];
  CHECK(would_move);
  keepOtherVoicings(seq, before);
  for (int start : { 4, 8, 12 })
    CHECK(chordNotesAt(seq, start) == sounded[start]);
  // A chord changed on purpose sounds as it now says.
  Sequencer changed = before;
  changed.current().chords[8].degree = 3;
  keepOtherVoicings(changed, before);
  CHECK(changed.current().chords[8].note_count == 0);
}

// ---------------------------------------------------------------- LFO shapes
#include "shape_library.h"

TEST_CASE("LFO shapes: our factory set is whole and every shape a valid line", "[shapes]") {
  const std::vector<ShapeEntry>& shapes = factoryShapes();
  CHECK(shapes.size() == 100);
  CHECK(factoryShapeFolders() == std::vector<std::string>{ "Classic", "Gates", "Ducking", "One-Shots", "Steps", "Wobbles", "Complex", "Random" });
  std::set<std::string> ids;
  for (const ShapeEntry& shape : shapes) {
    CAPTURE(shape.id);
    CHECK(ids.insert(shape.id).second);
    CHECK(shape.factory);
    CHECK(shape.id == "factory/" + shape.folder + "/" + shape.name);
    const json& line = shape.line;
    int count = line["num_points"].get<int>();
    REQUIRE((count >= 2 && count <= LineGenerator::kMaxPoints));
    REQUIRE(line["points"].size() == static_cast<size_t>(count) * 2);
    REQUIRE(line["powers"].size() == static_cast<size_t>(count));
    CHECK(line["points"][0].get<float>() == 0.0f);
    CHECK(line["points"][static_cast<size_t>(count - 1) * 2].get<float>() == Catch::Approx(1.0f));
    float last_x = 0.0f;
    for (int i = 0; i < count; ++i) {
      float x = line["points"][static_cast<size_t>(i) * 2].get<float>(), y = line["points"][static_cast<size_t>(i) * 2 + 1].get<float>();
      CHECK(x >= last_x - 1e-6f); // never back in time
      CHECK((y >= 0.0f && y <= 1.0f));
      last_x = x;
    }
    LineGenerator generator;
    REQUIRE(LineGenerator::isValidJson(line));
    generator.jsonToState(line);
    CHECK(generator.getName() == shape.name);
    CHECK(generator.getNumPoints() == count);
  }
}

TEST_CASE("LFO shapes: the user's own, favourites, folders, search and stepping", "[shapes]") {
  File root = File::getSpecialLocation(File::tempDirectory).getChildFile("modulith_shapes_" + String(Random::getSystemRandom().nextInt(1 << 30)));
  File extra = root.getSiblingFile(root.getFileName() + "_extra");
  {
    ShapeLibrary library(root);
    CHECK(library.compact()); // compact unless the user chose full
    CHECK(library.userShapes().empty());
    json pump = factoryShapes()[30].line;
    File saved = library.save("Bass Pump", "my #pump for basses", pump);
    REQUIRE(saved.existsAsFile());
    CHECK(saved.getFileName() == "Bass Pump.modshape");
    File nested = library.save("Verse Gate", "#gate", factoryShapes()[16].line, "Songs");
    REQUIRE(nested.existsAsFile());
    CHECK(library.save("", "", pump) == File()); // a shape needs a name
    std::vector<ShapeEntry> mine = library.userShapes();
    REQUIRE(mine.size() == 2);
    auto bass = library.find(saved.getFullPathName().toStdString());
    REQUIRE(bass);
    CHECK(bass->name == "Bass Pump");
    CHECK(bass->line["points"] == pump["points"]);
    CHECK(library.find(nested.getFullPathName().toStdString())->folder == "Songs");
    // Favourites, kept between sessions; the view kept too.
    library.setFavorite("factory/Classic/Sine", true);
    library.setFavorite(bass->id, true);
    library.setCompact(false);
    // A folder added.
    REQUIRE(extra.createDirectory());
    ShapeLibrary other(extra);
    other.save("Elsewhere", "", pump);
    library.addLocation(extra);
    library.addLocation(extra); // once
    CHECK(library.locations().size() == 1);
    CHECK(library.all().size() == 100 + 2 + 1);
  }
  ShapeLibrary again(root);
  CHECK_FALSE(again.compact());
  CHECK(again.isFavorite("factory/Classic/Sine"));
  CHECK(again.favorites().size() == 2);
  CHECK(again.locations().size() == 1);
  // Search: words in any order, #tags, by:author.
  CHECK(again.search("pump bass").size() == 1);
  CHECK(again.search("#pump").size() >= 5);
  CHECK(again.search("by:modulith").size() >= 100);
  CHECK(again.search("nothing like this").empty());
  // Stepping goes through a shape's own folder.
  std::vector<ShapeEntry> classic = again.siblings("factory/Classic/Triangle");
  CHECK(classic.size() == 14);
  CHECK(classic[1].name == "Triangle");
  CHECK(again.siblings("factory/Nowhere/Nothing").empty());
  std::string bass_id = root.getChildFile("Bass Pump.modshape").getFullPathName().toStdString();
  CHECK(again.siblings(bass_id).size() == 1); // the Songs folder's shape is listed with its own
  // Renamed and removed (a favourite follows its file); ours cannot be.
  REQUIRE(again.rename(bass_id, "Sub Pump"));
  std::string sub_id = root.getChildFile("Sub Pump.modshape").getFullPathName().toStdString();
  CHECK(again.isFavorite(sub_id));
  CHECK_FALSE(again.isFavorite(bass_id));
  CHECK_FALSE(again.rename("factory/Classic/Sine", "Mine"));
  CHECK_FALSE(again.remove("factory/Classic/Sine"));
  REQUIRE(again.remove(sub_id));
  CHECK_FALSE(again.isFavorite(sub_id));
  again.removeLocation(extra);
  CHECK(again.locations().empty());
  // A damaged settings file is not fatal.
  root.getChildFile(".browser.json").replaceWithText("{ not json");
  ShapeLibrary damaged(root);
  CHECK(damaged.compact());
  root.deleteRecursively();
  extra.deleteRecursively();
}

TEST_CASE("Wavetables: our factory set builds, loads and renders clean frames that move", "[shapes]") {
  const std::vector<ShapeEntry>& tables = factoryWavetables();
  CHECK(tables.size() == 33);
  CHECK(factoryWavetableFolders() == std::vector<std::string>{ "Basic", "Analog", "Harmonic", "Digital", "Vocal" });
  std::set<std::string> ids;
  for (const ShapeEntry& entry : tables) {
    INFO(entry.id);
    CHECK(ids.insert(entry.id).second);
    auto state = factoryWavetableState(entry.id);
    REQUIRE(state.has_value());
    if (entry.name == "Init") {
      CHECK(state->is_null()); // the oscillator's own saw
      continue;
    }
    REQUIRE(WavetableCreator::isValidJson(*state));
    CHECK((*state)["name"] == entry.name);
    // Through the creator as an oscillator loads it: every frame finite, in range, not silent.
    modulith::Wavetable wavetable(modulith::kNumOscillatorWaveFrames);
    WavetableCreator creator(&wavetable);
    creator.jsonToState(*state);
    creator.render();
    int frames = wavetable.numFrames();
    CHECK(frames >= 1);
    float first_last = 0.0f;
    for (int frame = 0; frame < frames; ++frame) {
      const float* wave = wavetable.getBuffer(frame);
      float peak = 0.0f;
      for (int i = 0; i < modulith::Wavetable::kWaveformSize; ++i) {
        volatile float v = wave[i];
        REQUIRE(v == v); // finite (fast-math folds std::isfinite away)
        peak = std::max(peak, std::abs(wave[i]));
      }
      CHECK(peak > 0.05f);
      CHECK(peak < 1.6f);
    }
    // A table of more than one frame changes across it (to its middle: Wah comes back).
    if (frames > 1) {
      const float* a = wavetable.getBuffer(0);
      const float* b = wavetable.getBuffer(frames / 2);
      for (int i = 0; i < modulith::Wavetable::kWaveformSize; ++i)
        first_last = std::max(first_last, std::abs(a[i] - b[i]));
      CHECK(first_last > 0.05f);
    }
  }
  CHECK(!factoryWavetableState("factory/Basic/Nothing").has_value());
}

TEST_CASE("Wavetables: the library lists files by name, saves, renames, steps and keeps favourites", "[shapes]") {
  juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("modulith_test_tables");
  root.deleteRecursively();
  {
    ShapeLibrary library(root, LibraryKind::kWavetables);
    CHECK(library.kind() == LibraryKind::kWavetables);
    CHECK(library.factory().size() == factoryWavetables().size());
    CHECK(library.userShapes().empty());
    // Saving the oscillator's own saw (no state) writes a real table.
    juce::File saved = library.save("Mine", "", json());
    REQUIRE(saved.existsAsFile());
    CHECK(saved.getFileExtension() == ".modtable");
    juce::File pwm = library.save("Pulse", "", *factoryWavetableState("factory/Analog/PWM"), "Pads");
    REQUIRE(pwm.existsAsFile());
    std::vector<ShapeEntry> user = library.userShapes();
    REQUIRE(user.size() == 2);
    CHECK(user[0].line.is_null()); // listed by name only, read when asked
    auto state = library.stateOf(user[1]);
    REQUIRE(state.has_value());
    CHECK(WavetableCreator::isValidJson(*state));
    // Renaming moves the file; a favourite follows it.
    library.setFavorite(saved.getFullPathName().toStdString(), true);
    CHECK(library.rename(saved.getFullPathName().toStdString(), "Renamed"));
    CHECK(!saved.existsAsFile());
    REQUIRE(library.favorites().size() == 1);
    CHECK(library.favorites()[0].name == "Renamed");
    // Siblings: the factory folder, or the file's own folder.
    CHECK(library.siblings("factory/Basic/Sine").size() == 6);
    CHECK(library.siblings(pwm.getFullPathName().toStdString()).size() == 1);
    CHECK(library.search("puls").size() == 2); // the factory PWM's #pulse, and Pulse
    CHECK(!library.rename("factory/Basic/Sine", "No"));
    // The last one picked is kept, and follows a rename.
    library.setLast(pwm.getFullPathName().toStdString());
    CHECK(library.rename(pwm.getFullPathName().toStdString(), "Pulse Two"));
    CHECK(library.last() == root.getChildFile("Pads/Pulse Two.modtable").getFullPathName().toStdString());
  }
  CHECK(ShapeLibrary(root, LibraryKind::kWavetables).last() == root.getChildFile("Pads/Pulse Two.modtable").getFullPathName().toStdString());
  CHECK(ShapeLibrary(root, LibraryKind::kWavetables).find(ShapeLibrary(root, LibraryKind::kWavetables).last())->folder == "Pads");
  root.deleteRecursively();
}

namespace {
  // A held saw (two voices) through a table effect on the generator's row, or on its lane;
  // `state`: the effect's table (null: its default).
  std::vector<float> playTableEffect(const std::string& type, const std::vector<std::pair<std::string, float>>& settings,
                                     const json& state = json(), int note = 57, bool lane = false) {
    EngineHost host(0);
    Patch patch = initPatch();
    patch.voice.oversampling = 1;
    REQUIRE(host.editor().load(patch));
    std::string chain = host.editor().patch().chains[0].id;
    std::string old = host.editor().patch().chains[0].sources[0].id;
    REQUIRE(!host.editor().addSource(chain, "gen.analog").empty());
    REQUIRE(host.editor().removeModule(old));
    std::string id = lane ? host.editor().addEffect(host.editor().patch().lanes[0].id, type) : host.editor().addInsert(chain, type);
    REQUIRE(!id.empty());
    for (const auto& [name, value] : settings)
      REQUIRE(host.editor().setParam(id, name, value));
    if (!state.is_null())
      REQUIRE(host.editor().setState(id, state));
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, note, 1.0f), 0);
    midi.addEvent(MidiMessage::noteOn(1, note + 7, 1.0f), 0);
    std::vector<float> left;
    for (int b = 0; b < 60; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      if (b >= 20)
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(0, i));
    }
    return left;
  }
  float peakOf(const std::vector<float>& samples) {
    float peak = 0.0f;
    for (float s : samples)
      peak = std::max(peak, std::abs(s));
    return peak;
  }
} // namespace

TEST_CASE("Table Shaper: shapes through its curve, every overflow and quality, held in range", "[tables]") {
  for (bool lane : { false, true }) {
    std::string type = lane ? "fx.tableshaper" : "insert.tableshaper";
    INFO(type);
    std::vector<float> dry = playTableEffect(type, { { "mix", 0.0f } }, json(), 57, lane);
    REQUIRE(rms(dry) > 0.01f);
    // Driven hard into a soft clip, the saw is squashed: louder on average, never past the curve.
    std::vector<float> driven = playTableEffect(type, { { "drive", 24.0f }, { "frame", 1.0f } }, json(), 57, lane);
    CHECK(finite(driven));
    CHECK(rms(driven) > rms(dry) * 1.2f);
    // Every overflow and quality, with a fold table, pushed far past the curve's ends.
    auto fold = factoryTableState(LibraryKind::kCurves, "factory/Fold/Foldback");
    REQUIRE(fold.has_value());
    for (int overflow = 0; overflow < 3; ++overflow)
      for (int quality = 0; quality < 2; ++quality) {
        INFO("overflow " << overflow << " quality " << quality);
        std::vector<float> out = playTableEffect(type, { { "drive", 30.0f }, { "bias", 0.3f }, { "overflow", static_cast<float>(overflow) },
                                                          { "quality", static_cast<float>(quality) }, { "smooth", 0.4f }, { "phase", 0.2f } },
                                                 *fold, 57, lane);
        CHECK(finite(out));
        CHECK(rms(out) > 0.01f);
        CHECK(peakOf(out) < 8.0f);
      }
  }
  // Hold and Wrap differ once the signal goes past the curve.
  auto ramp = factoryTableState(LibraryKind::kCurves, "factory/Saturate/Hard Clip");
  std::vector<float> held = playTableEffect("insert.tableshaper", { { "drive", 18.0f }, { "overflow", 0.0f } }, *ramp);
  std::vector<float> wrapped = playTableEffect("insert.tableshaper", { { "drive", 18.0f }, { "overflow", 1.0f } }, *ramp);
  double difference = 0.0;
  for (size_t i = 0; i < held.size(); ++i)
    difference += std::abs(held[i] - wrapped[i]);
  CHECK(difference / held.size() > 0.01);
}

TEST_CASE("Table Filter: filters by its table's response, every phase, reports its delay", "[tables]") {
  auto lowpass = factoryTableState(LibraryKind::kFilters, "factory/Classic/Lowpass");
  auto highpass = factoryTableState(LibraryKind::kFilters, "factory/Classic/Highpass");
  REQUIRE(lowpass.has_value());
  REQUIRE(highpass.has_value());
  for (bool lane : { false, true }) {
    std::string type = lane ? "fx.tablefilter" : "insert.tablefilter";
    for (int phase = 0; phase < 3; ++phase) {
      INFO(type << " phase " << phase);
      // A low pass at 150 Hz takes most of a saw away; opened to 15 kHz it lets it through.
      std::vector<float> closed = playTableEffect(type, { { "cutoff", 50.35f }, { "phase", static_cast<float>(phase) } }, *lowpass, 57, lane);
      std::vector<float> open = playTableEffect(type, { { "cutoff", 130.0f }, { "phase", static_cast<float>(phase) } }, *lowpass, 57, lane);
      CHECK(finite(closed));
      CHECK(finite(open));
      CHECK(rms(open) > 0.01f);
      CHECK(rms(closed) < rms(open) * 0.5f);
      CHECK(peakOf(open) < 8.0f);
      // Wide open it passes the saw at about its own level, lined up with the dry signal: half
      // and half sounds the same (no combing from a late or early filtered signal).
      std::vector<float> dry = playTableEffect(type, { { "mix", 0.0f }, { "phase", static_cast<float>(phase) } }, *lowpass, 57, lane);
      std::vector<float> half = playTableEffect(type, { { "cutoff", 130.0f }, { "mix", 0.5f }, { "phase", static_cast<float>(phase) } }, *lowpass, 57, lane);
      CHECK(rms(open) > rms(dry) * 0.7f);
      CHECK(rms(open) < rms(dry) * 1.3f);
      if (phase != 2) { // (Original keeps the frame's own phases: it is not meant to line up)
        CHECK(rms(half) > rms(dry) * 0.85f);
        CHECK(rms(half) < rms(dry) * 1.15f);
      }
      // A high pass at the same low cutoff keeps most of it.
      std::vector<float> high = playTableEffect(type, { { "cutoff", 50.35f }, { "phase", static_cast<float>(phase) } }, *highpass, 57, lane);
      CHECK(rms(high) > rms(closed) * 1.5f);
    }
    // Morphing and sharpening, driven: still finite.
    std::vector<float> busy = playTableEffect(type, { { "frame", 0.6f }, { "reso", 1.0f }, { "drive", 18.0f }, { "keytrack", 1.0f } },
                                              *factoryTableState(LibraryKind::kFilters, "factory/Formants/Vowels"), 57, lane);
    CHECK(finite(busy));
    CHECK(rms(busy) > 0.001f);
  }
  // With Mix at 0 it is the dry signal, as late as the filtered one would be.
  std::vector<float> through = playTableEffect("insert.tablefilter", { { "mix", 0.0f } });
  CHECK(rms(through) > 0.01f);

  // Its delay, told to the host: a block, and half the kernel in Linear and Original.
  CHECK(modulith::graph::tableFilterLatencySamples(0.0f, 48000.0) == 64);
  CHECK(modulith::graph::tableFilterLatencySamples(1.0f, 48000.0) == 576);
  CHECK(modulith::graph::tableFilterLatencySamples(2.0f, 96000.0) == 1152);
  Patch patch = initPatch();
  Module filter;
  filter.id = "tf";
  filter.type = "fx.tablefilter";
  filter.params["phase"] = 1.0f;
  patch.master.effects.push_back(filter);
  CHECK(std::abs(outputLatencyMs(patch, 48000.0) - 12.0) < 0.01);
  patch.master.effects.clear();
  filter.type = "insert.tablefilter";
  filter.params["phase"] = 0.0f;
  patch.chains[0].inserts.push_back(filter);
  CHECK(std::abs(outputLatencyMs(patch, 48000.0) - 64000.0 / 48000.0) < 0.01);
}

TEST_CASE("Table effects: our curves and responses build and load", "[tables]") {
  for (LibraryKind kind : { LibraryKind::kCurves, LibraryKind::kFilters }) {
    const std::vector<ShapeEntry>& entries = factoryEntries(kind);
    CHECK(entries.size() == 40);
    for (const ShapeEntry& entry : entries) {
      INFO(entry.id);
      auto state = factoryTableState(kind, entry.id);
      REQUIRE(state.has_value());
      REQUIRE(WavetableCreator::isValidJson(*state));
      modulith::Wavetable wavetable(modulith::kNumOscillatorWaveFrames);
      WavetableCreator creator(&wavetable);
      creator.jsonToState(*state);
      creator.render();
      for (int frame = 0; frame < wavetable.numFrames(); ++frame) {
        const float* wave = wavetable.getBuffer(frame);
        for (int i = 0; i < modulith::Wavetable::kWaveformSize; ++i) {
          volatile float v = wave[i];
          REQUIRE(v == v);
        }
      }
    }
    CHECK(factoryTableState(kind, defaultTableId(kind)).has_value());
  }
  CHECK(factoryFoldersOf(LibraryKind::kCurves) == std::vector<std::string>{ "Saturate", "Fold", "Rectify", "Asymmetric", "Crush", "Creative" });
  CHECK(factoryFoldersOf(LibraryKind::kFilters) == std::vector<std::string>{ "Classic", "Formants", "Combs", "Peaks", "Spectral", "Morphs" });
}

namespace {
  // An effect plugin's engine: `setup` shapes its patch, then a 220 Hz sine goes in for a while.
  std::vector<float> playEffect(const std::function<void(PatchEditor&)>& setup, std::vector<float>* input = nullptr) {
    EngineHost host(0);
    host.editor().setEffect(true);
    REQUIRE(host.editor().reset());
    REQUIRE(host.editor().patch().effect);
    if (setup)
      setup(host.editor());
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    std::vector<float> out;
    double phase = 0.0;
    for (int b = 0; b < 80; ++b) {
      for (int i = 0; i < 256; ++i) {
        float x = 0.5f * static_cast<float>(std::sin(phase));
        phase += 2.0 * 3.14159265358979 * 220.0 / kSampleRate;
        buffer.setSample(0, i, x);
        buffer.setSample(1, i, x);
        if (input && b >= 20)
          input->push_back(x);
      }
      host.processBlock(buffer, midi, true);
      if (b >= 20)
        for (int i = 0; i < 256; ++i)
          out.push_back(buffer.getSample(0, i));
    }
    return out;
  }
} // namespace

TEST_CASE("Modulith FX: the input runs through the lanes, sends, routing and Mix", "[fxplugin]") {
  // A new effect patch passes the input through Lane A untouched.
  std::vector<float> input;
  std::vector<float> through = playEffect(nullptr, &input);
  REQUIRE(rms(input) > 0.1f);
  CHECK(std::abs(rms(through) - rms(input)) < rms(input) * 0.02f);
  for (size_t i = 0; i < input.size(); i += 97)
    CHECK(std::abs(through[i] - input[i]) < 0.01f);

  // Lane A's send down: nothing comes through the lanes; with Mix at 0 the dry input does.
  std::vector<float> silent = playEffect([](PatchEditor& editor) { REQUIRE(editor.setParam(sendId(editor.patch().lanes[0].id), "gain", 0.0f)); });
  CHECK(rms(silent) < 1e-4f);
  std::vector<float> dry = playEffect([](PatchEditor& editor) {
    REQUIRE(editor.setParam(sendId(editor.patch().lanes[0].id), "gain", 0.0f));
    REQUIRE(editor.setParam(kMixId, "mix", 0.0f));
  });
  CHECK(std::abs(rms(dry) - rms(input)) < rms(input) * 0.02f);

  // Two lanes in parallel, both taking the whole input: twice as loud.
  std::vector<float> parallel = playEffect([](PatchEditor& editor) {
    std::string b = editor.addLane();
    REQUIRE(!b.empty());
    REQUIRE(editor.setParam(sendId(b), "gain", 1.0f));
  });
  CHECK(std::abs(rms(parallel) - 2.0f * rms(input)) < rms(input) * 0.05f);
  // Lane A into Lane B (which takes none of the input itself): the same as through.
  std::vector<float> series = playEffect([](PatchEditor& editor) {
    std::string b = editor.addLane();
    REQUIRE(editor.setLaneOutput(editor.patch().lanes[0].id, b));
  });
  CHECK(std::abs(rms(series) - rms(input)) < rms(input) * 0.03f);

  // A Table Filter in Linear delays the lanes; Mix at half lines the dry signal up with them,
  // so wide open nothing combs and the level holds.
  std::vector<float> lined = playEffect([](PatchEditor& editor) {
    std::string filter = editor.addEffect(editor.patch().lanes[0].id, "fx.tablefilter");
    REQUIRE(editor.setParam(filter, "cutoff", 130.0f));
    REQUIRE(editor.setParam(filter, "phase", 1.0f));
    REQUIRE(editor.setParam(kMixId, "mix", 0.5f));
  });
  CHECK(rms(lined) > rms(input) * 0.85f);
  CHECK(rms(lined) < rms(input) * 1.15f);

  // The input's gain.
  std::vector<float> louder = playEffect([](PatchEditor& editor) { REQUIRE(editor.setParam(kInputId, "gain", 6.0f)); });
  CHECK(std::abs(rms(louder) / rms(input) - 1.995f) < 0.05f);
}

TEST_CASE("Modulith FX: three lanes at most, saved and loaded, and synth patches made to fit", "[fxplugin]") {
  EngineHost host(0);
  host.editor().setEffect(true);
  REQUIRE(host.editor().reset());
  CHECK(!host.editor().addLane().empty());
  CHECK(!host.editor().addLane().empty());
  CHECK(host.editor().addLane().empty()); // a fourth
  CHECK(host.editor().patch().lanes.size() == 3);
  // A modulator that needs notes is refused; one that runs without them is fine.
  CHECK(host.editor().addModulator("mod.envelope").empty());
  CHECK(!host.editor().addModulator("mod.lfo.global").empty());
  // Saved and loaded whole.
  REQUIRE(host.editor().setParam(sendId(host.editor().patch().lanes[1].id), "gain", 0.4f));
  REQUIRE(host.editor().setParam(kMixId, "mix", 0.7f));
  json saved = toJson(host.editor().patch());
  CHECK(saved["effect"] == true);
  Patch back;
  std::string error;
  REQUIRE(fromJson(saved, back, &error));
  CHECK(back.effect);
  CHECK(back.lanes.size() == 3);
  CHECK(back.mix.params["mix"] == Catch::Approx(0.7f));
  CHECK(back.lanes[1].send.params["gain"] == Catch::Approx(0.4f));
  CHECK(toJson(back) == saved);

  // A synth patch opened in the effect plugin: its lanes and master, without its generators or
  // the modulators that need notes.
  Patch synth = initPatch();
  synth.lanes[0].effects.push_back(makeModule(synth, "fx.reverb"));
  REQUIRE(host.editor().load(synth));
  const Patch& fitted = host.editor().patch();
  CHECK(fitted.effect);
  CHECK(fitted.chains.empty());
  CHECK(fitted.modulators.empty()); // the envelope
  CHECK(fitted.routings.empty()); // its amp routing went with it
  CHECK(fitted.lanes[0].effects.size() == 1);
  CHECK(fitted.lanes[0].send.params.at("gain") == Catch::Approx(1.0f));
  // And the other way: an effect patch in the synth gets a generator into its first lane.
  EngineHost synth_host(0);
  REQUIRE(synth_host.editor().reset());
  REQUIRE(synth_host.editor().load(back));
  CHECK(!synth_host.editor().patch().effect);
  REQUIRE(synth_host.editor().patch().chains.size() == 1);
  CHECK(synth_host.editor().patch().chains[0].lanes[0] == back.lanes[0].id);
  CHECK(synth_host.editor().patch().lanes.size() == 3);

  // Its latency: the lanes' delay, through the master.
  Patch fx = initEffectPatch();
  Module limiter = makeModule(fx, "fx.limiter");
  fx.lanes[0].effects.push_back(limiter);
  CHECK(std::abs(outputLatencyMs(fx, 48000.0) - 5.0) < 0.01);
}


#include "fx_presets.h"

TEST_CASE("Modulith FX: our factory presets load, sound and install once", "[fxplugin]") {
  const std::vector<FxPreset>& presets = factoryFxPresets();
  CHECK(presets.size() == 20);
  std::set<std::string> names;
  for (const FxPreset& preset : presets) {
    INFO(preset.patch.name);
    CHECK(names.insert(preset.patch.name).second);
    CHECK(preset.patch.effect);
    std::string error;
    CHECK(validate(preset.patch, &error));
    // Saved and read back, then played: a sine goes in, something finite and audible comes out.
    Patch back;
    REQUIRE(fromJson(toJson(preset.patch), back, &error));
    std::vector<float> input;
    std::vector<float> out = playEffect([&](PatchEditor& editor) { REQUIRE(editor.load(back)); }, &input);
    CHECK(finite(out));
    // Audible (a sweeping filter on a lone sine lets little of it through at times).
    CHECK(rms(out) > 0.003f);
    CHECK(peakOf(out) < 4.0f);
  }
  juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("modulith_test_fx_presets");
  root.deleteRecursively();
  CHECK(installFactoryFxPresets(root) == 20);
  CHECK(root.getChildFile("Factory/Motion/Trance Gate.modulith").existsAsFile());
  // Once there, the folder is the user's: nothing is written again.
  root.getChildFile("Factory/Motion/Trance Gate.modulith").deleteFile();
  CHECK(installFactoryFxPresets(root) == 0);
  CHECK(!root.getChildFile("Factory/Motion/Trance Gate.modulith").existsAsFile());
  root.deleteRecursively();
}


TEST_CASE("Presets: read for their names alone, remembered in an index between sessions", "[presets]") {
  juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("modulith_test_preset_index");
  root.deleteRecursively();
  REQUIRE(root.getChildFile("Pads").createDirectory());
  auto write = [&](const std::string& path, const std::string& name, std::vector<std::string> tags) {
    Patch patch = initPatch();
    patch.name = name;
    patch.author = "Someone";
    patch.tags = std::move(tags);
    REQUIRE(root.getChildFile(path).replaceWithText(toJson(patch).dump(2)));
  };
  write("One.modulith", "First", { "bass" });
  write("Pads/Two.modulith", "Second", { "pad", "warm" });
  REQUIRE(root.getChildFile("Not a patch.modulith").replaceWithText("{ broken"));

  // Its name, author and tags, without the rest.
  PresetInfo info;
  REQUIRE(PresetLibrary::readInfo(root.getChildFile("Pads/Two.modulith"), info));
  CHECK(info.name == "Second");
  CHECK(info.author == "Someone");
  CHECK(info.tags == std::vector<std::string>{ "pad", "warm" });
  CHECK(!PresetLibrary::readInfo(root.getChildFile("Not a patch.modulith"), info));

  {
    PresetLibrary library(root);
    CHECK(!library.hasScanned());
    std::vector<PresetInfo> found = library.scan();
    REQUIRE(found.size() == 2);
    CHECK(library.hasScanned());
    CHECK(library.lastScan().size() == 2);
    CHECK(root.getChildFile(PresetLibrary::kIndexName).existsAsFile());
  }
  // A new session: the same, from the index; a changed file is read again.
  write("Pads/Two.modulith", "Second, renamed", { "pad" });
  PresetLibrary again(root);
  std::vector<PresetInfo> found = again.scan();
  REQUIRE(found.size() == 2);
  bool renamed = false;
  for (const PresetInfo& preset : found)
    renamed = renamed || preset.name == "Second, renamed";
  CHECK(renamed);
  CHECK(found[0].folder == "");
  CHECK(found[1].folder == "Pads");
  // One library per folder in the process.
  CHECK(PresetLibrary::shared(root) == PresetLibrary::shared(root));
  root.deleteRecursively();
}

// ---------------------------------------------------------------- six-operator FM
#include "fm6_voice.h"

namespace {
  // The init voice with changes: (byte, value) pairs in the engine's patch layout.
  modulith::patch::Fm6Voice fm6Voice(std::vector<std::pair<int, int>> changes) {
    modulith::patch::Fm6Voice voice = fm6::initVoice();
    for (const auto& [index, value] : changes)
      voice[static_cast<size_t>(index)] = static_cast<uint8_t>(value);
    return voice;
  }
  // Operator n's (1..6) byte `field`.
  int op(int n, int field) { return (6 - n) * 21 + field; }

  std::function<void(PatchEditor&, const std::string&)> fm6With(const modulith::patch::Fm6Voice& voice,
                                                                std::vector<std::pair<std::string, float>> values = {}) {
    return [=](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setState(id, modulith::patch::fm6VoiceToState(voice)));
      for (const auto& [name, value] : values)
        REQUIRE(editor.setParam(id, name, value));
    };
  }

  float peak(const std::vector<float>& samples) {
    float top = 0.0f;
    for (float s : samples)
      top = std::max(top, std::abs(s));
    return top;
  }
  bool allFinite(const std::vector<float>& samples) {
    for (float s : samples) {
      volatile float v = s;
      if (!(v == v) || std::abs(s) > 1e6f)
        return false;
    }
    return true;
  }

  // A note held for `held` blocks of `block` samples, then released; every sample, and the
  // voice count at the end.
  struct Fm6Run {
      std::vector<float> samples;
      int voices_at_end = 0;
  };
  Fm6Run playFm6(const modulith::patch::Fm6Voice& voice, int block, int held, int total, int note = 69,
                 float velocity = 1.0f, int rate = kSampleRate) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    std::string chain = host.editor().patch().chains[0].id;
    std::string old = host.editor().patch().chains[0].sources[0].id;
    std::string id = host.editor().addSource(chain, "gen.fm6");
    REQUIRE(!id.empty());
    REQUIRE(host.editor().removeModule(old));
    fm6With(voice)(host.editor(), id);
    host.prepare(rate);
    host.idle();
    AudioBuffer<float> buffer(2, block);
    MidiBuffer midi;
    Fm6Run run;
    int done = 0;
    for (int b = 0; done < total; ++b) {
      if (b == 0)
        midi.addEvent(MidiMessage::noteOn(1, note, velocity), 0);
      if (done < held && done + block >= held)
        midi.addEvent(MidiMessage::noteOff(1, note), held - done);
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      for (int i = 0; i < block; ++i)
        run.samples.push_back(buffer.getSample(0, i));
      done += block;
    }
    run.voices_at_end = host.engine().numActiveVoices();
    return run;
  }
  std::vector<float> slice(const std::vector<float>& samples, size_t from, size_t to) {
    to = std::min(to, samples.size());
    return from < to ? std::vector<float>(samples.begin() + static_cast<long>(from), samples.begin() + static_cast<long>(to))
                     : std::vector<float>();
  }
} // namespace

TEST_CASE("six-operator FM: the init voice is a sine in tune, at every rate", "[fm6]") {
  for (int rate : { 44100, 48000, 96000 }) {
    Fm6Run run = playFm6(fm6::initVoice(), 256, rate, rate, 69, 1.0f, rate);
    std::vector<float> steady = slice(run.samples, static_cast<size_t>(rate / 4), static_cast<size_t>(rate));
    REQUIRE(allFinite(run.samples));
    CHECK(rms(steady) > 0.02f);
    double seconds = static_cast<double>(steady.size()) / rate;
    CHECK(std::abs(risingCrossings(steady) / seconds - 440.0) < 2.0);
    // A pure tone: about as bright as a 440 Hz sine.
    CHECK(brightness(steady) < 2.0f * 3.14159f * 440.0f / rate * 1.2f);
  }
  // The patch's transpose (24 is none): +12 plays an octave up.
  Fm6Run up = playFm6(fm6Voice({ { 144, 36 } }), 256, 48000, 48000);
  std::vector<float> steady = slice(up.samples, 12000, 48000);
  CHECK(std::abs(risingCrossings(steady) / 0.75 - 880.0) < 3.0);
  // A fixed-frequency carrier (coarse 2 is 100 Hz) ignores the key.
  Fm6Run fixed = playFm6(fm6Voice({ { op(1, 17), 1 }, { op(1, 18), 2 }, { op(1, 19), 0 } }), 256, 48000, 48000, 40);
  steady = slice(fixed.samples, 12000, 48000);
  CHECK(std::abs(risingCrossings(steady) / 0.75 - 100.0) < 2.0);
}

TEST_CASE("six-operator FM: modulators brighten, every algorithm stays finite and bounded", "[fm6]") {
  float plain = brightness(slice(playFm6(fm6::initVoice(), 256, 24000, 24000).samples, 4000, 24000));
  // Algorithm 1: operator 2 modulates operator 1, at ratio 1 and full level.
  modulith::patch::Fm6Voice bright = fm6Voice({ { op(2, 16), 90 } });
  float modulated = brightness(slice(playFm6(bright, 256, 24000, 24000).samples, 4000, 24000));
  CHECK(modulated > plain * 2.0f);

  // Every operator at full level with full feedback, in all 32 algorithms.
  for (int algorithm = 0; algorithm < 32; ++algorithm) {
    std::vector<std::pair<int, int>> changes = { { 134, algorithm }, { 135, 7 } };
    for (int n = 1; n <= 6; ++n) {
      changes.push_back({ op(n, 16), 99 });
      changes.push_back({ op(n, 18), n });
    }
    Fm6Run run = playFm6(fm6Voice(changes), 256, 6000, 9600);
    INFO("algorithm " << algorithm + 1);
    REQUIRE(allFinite(run.samples));
    CHECK(rms(run.samples) > 0.01f);
    CHECK(peak(run.samples) < 8.0f);
  }
}

TEST_CASE("six-operator FM: block size does not change the sound", "[fm6]") {
  modulith::patch::Fm6Voice voice = fm6Voice({ { op(2, 16), 80 }, { op(2, 18), 3 }, { 135, 5 }, { op(1, 1), 40 } });
  Fm6Run big = playFm6(voice, 256, 9000, 12800);
  Fm6Run odd = playFm6(voice, 37, 9000, 12800);
  REQUIRE(odd.samples.size() >= big.samples.size());
  // Held: the same to the sample, once the engine's own parameter smoothing (over the first
  // host block) is done. (Key up reaches the engine at the start of a host block, and the
  // envelopes move once every 64 samples, so the release may start one step apart.)
  double diff = 0.0;
  size_t worst = 0;
  for (size_t i = 512; i < 8900; ++i) {
    double d = std::abs(big.samples[i] - odd.samples[i]);
    if (d > diff) {
      diff = d;
      worst = i;
    }
  }
  INFO("worst at sample " << worst << " of " << big.samples.size() << ": " << big.samples[worst] << " vs " << odd.samples[worst]);
  CHECK(diff < 1e-4);
}

TEST_CASE("six-operator FM: envelopes, velocity and the voice's end", "[fm6]") {
  // A carrier that decays to silence while held (level 3 at 0).
  modulith::patch::Fm6Voice decaying = fm6Voice({ { op(1, 1), 60 }, { op(1, 6), 0 } });
  Fm6Run run = playFm6(decaying, 256, 96000, 96000);
  float early = rms(slice(run.samples, 2000, 6000));
  float late = rms(slice(run.samples, 80000, 96000));
  CHECK(early > 0.02f);
  CHECK(late < early * 0.1f);

  // A slow release rings on after the key; the voice ends once it has died away.
  modulith::patch::Fm6Voice ringing = fm6Voice({ { op(1, 3), 45 } });
  Fm6Run rung = playFm6(ringing, 256, 24000, 24000 * 12);
  CHECK(rms(slice(rung.samples, 24000 + 2400, 24000 + 9600)) > 0.005f);
  CHECK(rms(slice(rung.samples, rung.samples.size() - 4800, rung.samples.size())) < 1e-4f);
  CHECK(rung.voices_at_end == 0);

  // A fast release: quiet soon after the key, and the voice is gone.
  Fm6Run quick = playFm6(fm6::initVoice(), 256, 12000, 48000);
  CHECK(rms(slice(quick.samples, 14400, 48000)) < 1e-4f);
  CHECK(quick.voices_at_end == 0);

  // Velocity sensitivity 7 on the carrier: soft is quieter than hard.
  modulith::patch::Fm6Voice sensitive = fm6Voice({ { op(1, 15), 7 } });
  float hard = rms(slice(playFm6(sensitive, 256, 12000, 12000, 69, 1.0f).samples, 2400, 12000));
  float soft = rms(slice(playFm6(sensitive, 256, 12000, 12000, 69, 0.3f).samples, 2400, 12000));
  CHECK(soft < hard * 0.6f);
}

TEST_CASE("six-operator FM: voices survive SysEx and state round trips, and damage", "[fm6]") {
  using namespace modulith::patch;
  // Random voices within range: packed and unpacked unchanged (but for the switches).
  uint32_t seed = 12345;
  auto next = [&seed] {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
  };
  std::vector<Fm6Voice> voices;
  for (int v = 0; v < 32; ++v) {
    Fm6Voice voice = {};
    for (int i = 0; i < fm6::kPatchSize; ++i)
      voice[static_cast<size_t>(i)] = static_cast<uint8_t>(next() % (fm6::maximum(i) + 1));
    for (int i = 145; i < 155; ++i)
      voice[static_cast<size_t>(i)] = static_cast<uint8_t>('A' + next() % 26);
    voice[155] = 0x3f;
    voices.push_back(voice);
  }
  // A bulk dump of all 32.
  std::vector<uint8_t> bulk = { 0xf0, 0x43, 0x00, 0x09, 0x20, 0x00 };
  int sum = 0;
  for (const Fm6Voice& voice : voices) {
    uint8_t packed[128];
    fm6::packVoice(voice.data(), packed);
    for (uint8_t b : packed) {
      bulk.push_back(b);
      sum += b;
    }
  }
  bulk.push_back(static_cast<uint8_t>((128 - (sum & 127)) & 127));
  bulk.push_back(0xf7);
  REQUIRE(bulk.size() == 4104);
  Fm6SysexResult read = readFm6Sysex(bulk);
  REQUIRE(read.voices.size() == 32);
  CHECK(read.bad_checksums == 0);
  for (size_t v = 0; v < 32; ++v)
    CHECK(read.voices[v] == voices[v]);

  // A single-voice dump, and the state form.
  std::vector<uint8_t> single = writeFm6SingleVoice(voices[3]);
  CHECK(single.size() == 163);
  Fm6SysexResult one = readFm6Sysex(single);
  REQUIRE(one.voices.size() == 1);
  CHECK(one.voices[0] == voices[3]);
  CHECK(fm6VoiceFromState(fm6VoiceToState(voices[5])) == voices[5]);
  CHECK(fm6VoiceName(voices[0]).size() == 10);

  // A wrong checksum is read anyway (and counted); nothing at all is an error.
  bulk[4102] ^= 0x11;
  CHECK(readFm6Sysex(bulk).bad_checksums == 1);
  CHECK(!readFm6Sysex({ 1, 2, 3 }).error.empty());
  CHECK(!readFm6Sysex({}).error.empty());

  // Damaged state and random bytes: everything kept within range, and it plays.
  json junk;
  junk["voice"] = json::array({ 500, -3, "x", nullptr, 99.7, 1e9 });
  Fm6Voice mended = fm6VoiceFromState(junk);
  for (int i = 0; i < fm6::kPatchSize; ++i)
    CHECK(static_cast<int>(mended[static_cast<size_t>(i)]) <= std::max(fm6::maximum(i), 127));
  for (int trial = 0; trial < 6; ++trial) {
    Fm6Voice random = {};
    for (auto& b : random)
      b = static_cast<uint8_t>(next() & 0xff);
    fm6::sanitise(random.data());
    for (int i = 0; i < 145; ++i)
      CHECK(static_cast<int>(random[static_cast<size_t>(i)]) <= fm6::maximum(i));
    Fm6Run run = playFm6(random, 128, 4800, 9600, 30 + trial * 15);
    CHECK(allFinite(run.samples));
  }
}

// ---------------------------------------------------------------- phase 0: expression, breath, struck and tuned bodies
namespace {
  // The level of one frequency in a signal (Goertzel), as an amplitude.
  double toneLevel(const std::vector<float>& samples, double hertz, int rate = kSampleRate) {
    double w = 2.0 * 3.14159265358979 * hertz / rate;
    double coefficient = 2.0 * std::cos(w), s1 = 0.0, s2 = 0.0;
    for (float x : samples) {
      double s0 = x + coefficient * s1 - s2;
      s2 = s1;
      s1 = s0;
    }
    double power = s1 * s1 + s2 * s2 - coefficient * s1 * s2;
    return 2.0 * std::sqrt(std::max(0.0, power)) / static_cast<double>(std::max<size_t>(1, samples.size()));
  }

  // A generator played with MIDI controllers sent first; the left channel after `skip` blocks.
  std::vector<float> playWithControllers(const std::string& type,
                                         const std::function<void(PatchEditor&, const std::string&)>& configure,
                                         std::vector<std::pair<int, int>> controllers, float velocity = 1.0f,
                                         int note = 57, int blocks = 120, int skip = 4) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    std::string chain = host.editor().patch().chains[0].id;
    std::string old = host.editor().patch().chains[0].sources[0].id;
    std::string id = host.editor().addSource(chain, type);
    REQUIRE(!id.empty());
    REQUIRE(host.editor().removeModule(old));
    if (configure)
      configure(host.editor(), id);
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    for (const auto& [cc, value] : controllers)
      midi.addEvent(MidiMessage::controllerEvent(1, cc, value), 0);
    midi.addEvent(MidiMessage::noteOn(1, note, velocity), 1);
    std::vector<float> left;
    for (int b = 0; b < blocks; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      if (b >= skip)
        for (int i = 0; i < 256; ++i)
          left.push_back(buffer.getSample(0, i));
    }
    return left;
  }
} // namespace

TEST_CASE("phase 0: expression and breath are voice sources", "[phase0]") {
  // A sine whose level is all from a routing.
  auto routed = [](const char* source) {
    return [source](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setParam(id, "level", 0.0f));
      REQUIRE(!editor.addRouting(source, id + ".level", 1.0f).empty());
    };
  };
  // Expression is full until a controller says otherwise; breath is nothing until then.
  float expression_default = rms(playWithControllers("gen.sine", routed("voice.expression"), {}));
  float expression_low = rms(playWithControllers("gen.sine", routed("voice.expression"), { { 11, 20 } }));
  float breath_default = rms(playWithControllers("gen.sine", routed("voice.breath"), {}));
  float breath_full = rms(playWithControllers("gen.sine", routed("voice.breath"), { { 2, 127 } }));
  CHECK(expression_default > 0.02f);
  CHECK(expression_low < expression_default * 0.5f);
  CHECK(breath_default < 1e-4f);
  CHECK(breath_full > 0.02f);
  // Saved and loaded like the other voice sources.
  Patch patch = initPatch();
  Routing breath;
  breath.id = "r_breath";
  breath.source = "voice.breath";
  breath.target = patch.chains[0].sources[0].id + ".level";
  breath.amount = 0.5f;
  patch.routings.push_back(breath);
  std::string error;
  CHECK(validate(patch, &error));
  INFO(error);
}

TEST_CASE("phase 0: Twist's struck models hear velocity when asked", "[phase0]") {
  auto plucked = [](float amount) {
    return [amount](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setParam(id, "model", 12.0f)); // the struck bar: no noise in its strike
      REQUIRE(editor.setParam(id, "velocity", amount));
    };
  };
  // Off: the same accent however hard the key is struck.
  float off_soft = rms(playWithControllers("gen.twist", plucked(0.0f), {}, 0.2f, 57, 40, 1));
  float off_hard = rms(playWithControllers("gen.twist", plucked(0.0f), {}, 1.0f, 57, 40, 1));
  CHECK(std::abs(off_soft - off_hard) < off_hard * 0.02f);
  // On: soft is quieter than hard.
  float on_soft = rms(playWithControllers("gen.twist", plucked(1.0f), {}, 0.2f, 57, 40, 1));
  float on_hard = rms(playWithControllers("gen.twist", plucked(1.0f), {}, 1.0f, 57, 40, 1));
  INFO("off " << off_soft << " / " << off_hard << ", on " << on_soft << " / " << on_hard);
  CHECK(on_soft > 1e-4f);
  CHECK(on_soft < on_hard * 0.8f);
}

TEST_CASE("phase 0: tuned bars and tines ring at their makers' ratios", "[phase0]") {
  CHECK(ModalGenerator::ratio(ModalGenerator::kMarimba, 1, 0.0f) == Catch::Approx(4.0f));
  CHECK(ModalGenerator::ratio(ModalGenerator::kMarimba, 2, 0.0f) == Catch::Approx(10.0f));
  CHECK(ModalGenerator::ratio(ModalGenerator::kVibraphone, 1, 0.0f) == Catch::Approx(4.0f));
  CHECK(ModalGenerator::ratio(ModalGenerator::kXylophone, 1, 0.0f) == Catch::Approx(3.0f));
  CHECK(ModalGenerator::ratio(ModalGenerator::kXylophone, 2, 0.0f) == Catch::Approx(6.0f));
  CHECK(ModalGenerator::ratio(ModalGenerator::kKalimba, 1, 0.0f) == Catch::Approx(6.267f));
  for (int m = 1; m < ModalGenerator::kMaxModes; ++m)
    for (int body = ModalGenerator::kMarimba; body < ModalGenerator::kNumBodies; ++body)
      CHECK(ModalGenerator::ratio(body, m, 0.0f) > ModalGenerator::ratio(body, m - 1, 0.0f));

  // A marimba note (A3, 220 Hz): its second partial two octaves up, nothing at three times.
  auto marimba = [](PatchEditor& editor, const std::string& id) {
    REQUIRE(editor.setParam(id, "body", static_cast<float>(ModalGenerator::kMarimba)));
    REQUIRE(editor.setParam(id, "position", 0.12f));
    REQUIRE(editor.setParam(id, "damping", 0.2f));
    REQUIRE(editor.setParam(id, "noise", 0.0f));
  };
  std::vector<float> struck = playWithControllers("gen.modal", marimba, {}, 1.0f, 57, 24, 0);
  REQUIRE(rms(struck) > 1e-3f);
  double fundamental = toneLevel(struck, 220.0), fourth = toneLevel(struck, 880.0), third = toneLevel(struck, 660.0);
  CHECK(fourth > third * 4.0);
  CHECK(fundamental > third * 4.0);
  // Every new body plays and stays finite.
  for (int body = ModalGenerator::kMarimba; body < ModalGenerator::kNumBodies; ++body) {
    std::vector<float> out = playWithControllers("gen.modal", [body](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setParam(id, "body", static_cast<float>(body)));
    }, {}, 1.0f, 69, 30, 0);
    CHECK(rms(out) > 1e-3f);
    CHECK(allFinite(out));
  }
}

TEST_CASE("phase 0: a string plucked in its middle loses its even partials; a body adds warmth", "[phase0]") {
  auto plucked = [](float position, float body) {
    return [=](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setParam(id, "exciter_type", 0.0f));
      REQUIRE(editor.setParam(id, "decay", 0.8f));
      REQUIRE(editor.setParam(id, "damping", 0.05f));
      REQUIRE(editor.setParam(id, "pick_position", position));
      REQUIRE(editor.setParam(id, "body", body));
    };
  };
  // A3 = 220 Hz: compare the second partial with the first.
  std::vector<float> plain = playWithControllers("gen.string", plucked(0.0f, 0.0f), {}, 1.0f, 57, 40, 2);
  std::vector<float> middle = playWithControllers("gen.string", plucked(1.0f, 0.0f), {}, 1.0f, 57, 40, 2);
  double plain_ratio = toneLevel(plain, 440.0) / std::max(1e-9, toneLevel(plain, 220.0));
  double middle_ratio = toneLevel(middle, 440.0) / std::max(1e-9, toneLevel(middle, 220.0));
  CHECK(middle_ratio < plain_ratio * 0.25);
  CHECK(rms(middle) > 1e-3f);
  // The body (struck, so no noise differs between the two): still finite and of a similar
  // loudness, with more around its lowest resonance.
  auto struck = [](float body) {
    return [=](PatchEditor& editor, const std::string& id) {
      REQUIRE(editor.setParam(id, "exciter_type", 1.0f));
      REQUIRE(editor.setParam(id, "decay", 0.8f));
      REQUIRE(editor.setParam(id, "body", body));
    };
  };
  std::vector<float> bodied = playWithControllers("gen.string", struck(1.0f), {}, 1.0f, 45, 40, 2);
  std::vector<float> bare = playWithControllers("gen.string", struck(0.0f), {}, 1.0f, 45, 40, 2);
  INFO("110 Hz " << toneLevel(bodied, 110.0) << " / " << toneLevel(bare, 110.0) << ", rms " << rms(bodied) << " / " << rms(bare));
  CHECK(allFinite(bodied));
  CHECK(rms(bodied) < rms(bare) * 4.0f);
  CHECK(rms(bodied) > rms(bare) * 0.5f);
  CHECK(toneLevel(bodied, 110.0) > toneLevel(bare, 110.0));
}

// ---------------------------------------------------------------- factory presets
#include "factory_presets.h"
#include "fx_presets.h"
#include "preset_library.h"

TEST_CASE("factory presets: written once, then the user's; later ones still arrive", "[presets]") {
  File root = File::getSpecialLocation(File::tempDirectory).getChildFile("modulith_factory_test");
  root.deleteRecursively();
  Patch a = initPatch(), b = initPatch(), c = initPatch();
  a.name = "Alpha";
  b.name = "Beta";
  c.name = "Gamma";
  std::vector<FactoryPreset> first = { { "Keys", &a }, { "Pads", &b } };
  CHECK(installFactorySet(root, first) == 2);
  File alpha = root.getChildFile("Factory/Keys/Alpha.modulith");
  File beta = root.getChildFile("Factory/Pads/Beta.modulith");
  REQUIRE(alpha.existsAsFile());
  REQUIRE(beta.existsAsFile());
  CHECK(root.getChildFile("Factory").getChildFile(kFactoryLedger).existsAsFile());

  // The user changes one and deletes the other: a second run leaves both so.
  alpha.replaceWithText("{\"mine\": true}");
  beta.deleteFile();
  CHECK(installFactorySet(root, first) == 0);
  CHECK(alpha.loadFileAsString() == "{\"mine\": true}");
  CHECK(!beta.exists());

  // A later version adds one: only it is written.
  std::vector<FactoryPreset> second = { { "Keys", &a }, { "Pads", &b }, { "Keys", &c } };
  CHECK(installFactorySet(root, second) == 1);
  CHECK(root.getChildFile("Factory/Keys/Gamma.modulith").existsAsFile());
  CHECK(!beta.exists());

  // A file of the user's where a new preset would go is not overwritten.
  Patch d = initPatch();
  d.name = "Delta";
  File delta = root.getChildFile("Factory/Keys/Delta.modulith");
  delta.replaceWithText("{\"theirs\": 1}");
  std::vector<FactoryPreset> third = { { "Keys", &d } };
  CHECK(installFactorySet(root, third) == 0);
  CHECK(delta.loadFileAsString() == "{\"theirs\": 1}");

  // A Factory folder from before the ledger: nothing is written back into it.
  root.deleteRecursively();
  root.getChildFile("Factory/Keys").createDirectory();
  CHECK(installFactorySet(root, first) == 0);
  CHECK(!alpha.exists());
  root.deleteRecursively();

  // The real sets install and read back as patches.
  CHECK(installFactorySynthPresets(root) == static_cast<int>(factorySynthPresets().size()));
  File fx = root.getSiblingFile("modulith_factory_test_fx");
  fx.deleteRecursively();
  CHECK(installFactoryFxPresets(fx) == static_cast<int>(factoryFxPresets().size()));
  PresetLibrary library(root);
  CHECK(library.scan().size() == factorySynthPresets().size());
  root.deleteRecursively();
  fx.deleteRecursively();
}

namespace {
  // A factory preset that plays an instrument from the Multisamples folder that is not there
  // (a checkout without scripts/fetch-samples.sh and the install): its tests are skipped.
  bool samplesMissing(const Patch& patch) {
    for (const Chain& chain : patch.chains)
      for (const Module& source : chain.sources)
        if (source.type == "gen.multi" && source.state.is_object() && source.state.count("sfz") &&
            source.state["sfz"].is_string()) {
          juce::String path(source.state["sfz"].get<std::string>());
          juce::File file = juce::File::isAbsolutePath(path)
              ? juce::File(path)
              : PresetLibrary::defaultRoot().getSiblingFile("Multisamples").getChildFile(path);
          if (!file.existsAsFile())
            return true;
        }
    return false;
  }
} // namespace

TEST_CASE("factory presets: every synth preset plays cleanly and its voices end", "[presets]") {
  REQUIRE(!factorySynthPresets().empty());
  std::set<std::string> names;
  for (const SynthPreset& preset : factorySynthPresets()) {
    INFO(preset.folder << "/" << preset.patch.name);
    CHECK(names.insert(preset.patch.name).second); // no two share a name
    std::string error;
    CHECK(validate(preset.patch, &error));
    if (samplesMissing(preset.patch)) {
      WARN(preset.patch.name << ": its samples are not installed; not played");
      continue;
    }
    // A chord held, then let go: sound, no clipping, nothing non-finite, then silence.
    EngineHost host(0);
    REQUIRE(host.editor().load(preset.patch));
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    std::vector<float> held, all;
    for (int b = 0; b < 1500; ++b) {
      if (b == 0)
        for (int key : { 48, 55, 60, 64 })
          midi.addEvent(MidiMessage::noteOn(1, key, 1.0f), 0);
      if (b == 190)
        for (int key : { 48, 55, 60, 64 })
          midi.addEvent(MidiMessage::noteOff(1, key), 0);
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      for (int i = 0; i < 256; ++i) {
        all.push_back(buffer.getSample(0, i));
        if (b < 190)
          held.push_back(buffer.getSample(0, i));
      }
      host.idle();
    }
    CHECK(allFinite(all));
    CHECK(rms(held) > 0.01f);
    CHECK(peak(all) < 1.0f);
    CHECK(host.engine().numActiveVoices() == 0);
  }
}

TEST_CASE("six-operator FM: a generator added while a key is held sounds, and ends", "[fm6]") {
  EngineHost host(0);
  Patch init = initPatch();
  init.voice.oversampling = 1;
  REQUIRE(host.editor().load(init));
  std::string chain = host.editor().patch().chains[0].id;
  std::string old = host.editor().patch().chains[0].sources[0].id;
  host.prepare(kSampleRate);
  host.idle();
  AudioBuffer<float> buffer(2, 256);
  MidiBuffer midi;
  midi.addEvent(MidiMessage::noteOn(1, 60, 1.0f), 0);
  auto run = [&](int blocks) {
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      host.idle();
      for (int i = 0; i < 256; ++i)
        out.push_back(buffer.getSample(0, i));
    }
    return out;
  };
  run(20);
  // The key is held: swap the oscillator for the FM generator. It takes the note up.
  std::string fm = host.editor().addSource(chain, "gen.fm6");
  REQUIRE(!fm.empty());
  REQUIRE(host.editor().removeModule(old));
  host.idle();
  std::vector<float> held = run(60);
  CHECK(rms(slice(held, held.size() / 2, held.size())) > 0.01f);
  // Let go: silence and no voices left.
  midi.addEvent(MidiMessage::noteOff(1, 60), 0);
  std::vector<float> after = run(400);
  CHECK(rms(slice(after, after.size() - 4800, after.size())) < 1e-4f);
  CHECK(host.engine().numActiveVoices() == 0);
}

// ---------------------------------------------------------------- our six-operator banks
#include "fm6/fm6_banks.h"

namespace plaits {
  extern const uint8_t* const fm_patches_table[];
}

TEST_CASE("six-operator banks: 96 voices of our own, named, packed, and played by Twist", "[fm6]") {
  std::set<std::string> names;
  for (int bank = 0; bank < fm6::kFactoryBanks; ++bank) {
    // Twist's three six-operator models read exactly these.
    CHECK(plaits::fm_patches_table[bank] == fm6::factoryBankPacked(bank));
    for (int i = 0; i < fm6::kBankVoices; ++i) {
      const auto& voice = fm6::factoryVoice(bank, i);
      std::string name = modulith::patch::fm6VoiceName(voice);
      INFO(fm6::factoryBankName(bank) << " " << i + 1 << " " << name);
      CHECK(!name.empty());
      CHECK(names.insert(name).second);
      for (int b = 0; b < 145; ++b)
        CHECK(static_cast<int>(voice[static_cast<size_t>(b)]) <= fm6::maximum(b));
      CHECK(fm6::unpackVoice(fm6::factoryBankPacked(bank) + i * 128) == voice);
      CHECK(fm6::factoryVoiceNamed(name) == voice);
      std::string phrase = fm6::factoryVoicePhrase(bank, i);
      CHECK((phrase == "bass" || phrase == "lead" || phrase == "keys" || phrase == "pluck" || phrase == "pad"));
    }
  }
  CHECK(names.size() == 96);

  // Each of Twist's six-operator models sounds across its voices (harmonics picks one).
  for (int model : { 18, 19, 20 }) {
    for (float harmonics : { 0.0f, 0.3f, 0.6f, 0.95f }) {
      std::vector<float> out = playWithControllers("gen.twist", [=](PatchEditor& editor, const std::string& id) {
        REQUIRE(editor.setParam(id, "model", static_cast<float>(model)));
        REQUIRE(editor.setParam(id, "harmonics", harmonics));
      }, {}, 1.0f, 57, 40, 1);
      INFO("model " << model << " harmonics " << harmonics);
      CHECK(allFinite(out));
      CHECK(rms(out) > 1e-3f);
    }
  }
}

TEST_CASE("factory presets: every named macro changes the sound", "[presets]") {
  for (const SynthPreset& preset : factorySynthPresets()) {
    if (samplesMissing(preset.patch))
      continue;
    for (int m = 0; m < modulith::patch::kNumMacros; ++m) {
      const Module& macro = preset.patch.macros[static_cast<size_t>(m)];
      if (macro.name.rfind("Macro ", 0) == 0)
        continue; // not set up
      INFO(preset.patch.name << ": " << macro.name);
      auto render = [&](float value) {
        EngineHost host(0);
        REQUIRE(host.editor().load(preset.patch));
        REQUIRE(host.editor().setParam(macro.id, "value", value));
        host.prepare(kSampleRate);
        host.idle();
        AudioBuffer<float> buffer(2, 256);
        MidiBuffer midi;
        std::vector<float> out;
        for (int b = 0; b < 280; ++b) {
          if (b == 0)
            for (int key : { 48, 55, 64 })
              midi.addEvent(MidiMessage::noteOn(1, key, 0.8f), 0);
          if (b == 200)
            for (int key : { 48, 55, 64 })
              midi.addEvent(MidiMessage::noteOff(1, key), 0);
          buffer.clear();
          host.processBlock(buffer, midi);
          midi.clear();
          for (int i = 0; i < 256; ++i)
            out.push_back(buffer.getSample(0, i) + buffer.getSample(1, i) * 0.37f);
        }
        return out;
      };
      std::vector<float> low = render(0.0f), high = render(1.0f);
      double difference = 0.0, level = 0.0;
      for (size_t i = 0; i < low.size(); ++i) {
        difference += (low[i] - high[i]) * (low[i] - high[i]);
        level += low[i] * low[i] + high[i] * high[i];
      }
      CHECK(difference > level * 1e-4);
    }
  }
}

TEST_CASE("six-operator FM: each algorithm hears the operators the original does", "[fm6]") {
  // Carriers per algorithm (1..32), as the original instrument's algorithm chart draws them.
  const int kCarriers[32] = { 2, 2, 2, 2, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 3, 3, 4, 4, 4, 5, 5, 3, 3, 3, 4, 4, 5, 6 };
  for (int a = 0; a < 32; ++a) {
    int count = 0;
    for (int op = 0; op < 6; ++op)
      count += fm6::Core::isCarrier(a, op) ? 1 : 0;
    INFO("algorithm " << a + 1);
    CHECK(count == kCarriers[a]);
  }
}

namespace {
  // Plays one note starting `offset` samples into the first block on a patch whose only
  // source is a generator of `type`, and returns the left channel from the note's start.
  std::vector<float> playFromOffset(const std::string& type,
                                    const std::function<void(PatchEditor&, const std::string&)>& configure,
                                    int offset) {
    EngineHost host(0);
    Patch init = initPatch();
    init.voice.oversampling = 1;
    REQUIRE(host.editor().load(init));
    std::string chain = host.editor().patch().chains[0].id;
    std::string old = host.editor().patch().chains[0].sources[0].id;
    std::string id = host.editor().addSource(chain, type);
    REQUIRE(!id.empty());
    REQUIRE(host.editor().removeModule(old));
    if (configure)
      configure(host.editor(), id);
    host.prepare(kSampleRate);
    host.idle();
    AudioBuffer<float> buffer(2, 256);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 57, 1.0f), offset);
    std::vector<float> left;
    for (int b = 0; b < 12; ++b) {
      buffer.clear();
      host.processBlock(buffer, midi);
      midi.clear();
      for (int i = 0; i < 256; ++i)
        left.push_back(buffer.getSample(0, i));
    }
    left.erase(left.begin(), left.begin() + offset);
    left.resize(2048);
    return left;
  }
} // namespace

TEST_CASE("patch v3: with no random phase, a note sounds the same wherever it starts in the block", "[patch3]") {
  struct Case {
      std::string type;
      std::function<void(PatchEditor&, const std::string&)> configure;
  };
  auto no_random = [](PatchEditor& editor, const std::string& id) {
    REQUIRE(editor.setParam(id, "random_phase", 0.0f));
  };
  std::vector<Case> cases = {
    { "gen.analog", no_random },
    { "gen.analog",
      [](PatchEditor& editor, const std::string& id) {
        REQUIRE(editor.setParam(id, "random_phase", 0.0f));
        REQUIRE(editor.setParam(id, "sub_level", 1.0f));
      } },
    { "gen.wavetable", no_random },
    { "gen.sine", nullptr },
    { "gen.fm", nullptr },
    { "gen.alias", nullptr },
    { "gen.harmonic", nullptr },
    { "gen.twist", nullptr },
    // (The modal and string generators are struck with noise, so they differ by design.)
  };
  for (const Case& c : cases) {
    std::vector<float> first = playFromOffset(c.type, c.configure, 0);
    REQUIRE(rms(first) > 0.001f);
    for (int offset : { 37, 100, 201 }) {
      std::vector<float> later = playFromOffset(c.type, c.configure, offset);
      // Past the first block, so only the oscillator's phase is compared.
      float difference = 0.0f;
      for (size_t i = 512; i < first.size(); ++i)
        difference = std::max(difference, std::abs(first[i] - later[i]));
      WARN(c.type << " offset " << offset << ": largest difference " << difference);
      CHECK(difference < 1.0e-4f);
    }
  }
}
