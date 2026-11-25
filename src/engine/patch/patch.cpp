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

#include "patch.h"

#include "node_library.h"

#include <cmath>
#include <functional>
#include <set>
#include <utility>

namespace modulith::patch {
  void upgradeSampler(Module& module) {
    if (module.type != "gen.sampler")
      return;
    auto loop = module.params.find("loop");
    auto bounce = module.params.find("bounce");
    if (module.params.count("mode") == 0 && (loop != module.params.end() || bounce != module.params.end())) {
      // The two old switches: loop (on unless set off) and bounce.
      bool looping = loop == module.params.end() || loop->second != 0.0f;
      bool bouncing = bounce != module.params.end() && bounce->second != 0.0f;
      float mode = bouncing ? 2.0f : looping ? 1.0f : 0.0f;
      if (mode != 1.0f)
        module.params["mode"] = mode;
    }
    module.params.erase("loop");
    module.params.erase("bounce");
  }

  namespace {
    const char* const kVoiceSources[] = { "velocity",  "note",        "lift",   "aftertouch",     "slide",
                                          "mod_wheel", "pitch_wheel", "random", "note_in_octave", "expression",
                                          "breath" };

    bool isVoiceSource(const std::string& source) {
      if (source.rfind(kVoiceSourcePrefix, 0) != 0)
        return false;
      std::string name = source.substr(std::string(kVoiceSourcePrefix).size());
      for (const char* known : kVoiceSources) {
        if (name == known)
          return true;
      }
      return false;
    }

    std::string defaultName(const std::string& type) {
      static const std::map<std::string, std::string> names = {
        { "gen.wavetable", "Oscillator" },
        { "gen.sampler", "Sampler" },
        { "gen.analog", "Analog" },
        { "gen.noise", "Noise" },
        { "gen.string", "String" },
        { "gen.fm", "FM" },
        { "gen.fm6", "FM6" },
        { "gen.sine", "Sine" },
        { "gen.alias", "Alias" },
        { "gen.modal", "Modal" },
        { "gen.grain", "Grain" },
        { "gen.twist", "Twist" },
        { "gen.input", "Input" },
        { "gen.multi", "Multi" },
        { "gen.spectral", "Spectral" },
        { "gen.harmonic", "Harmonic" },
        { "voice.pitch", "Voice" },
        { "mod.envelope", "Envelope" },
        { "mod.lfo", "LFO" },
        { "mod.lfo.global", "Global LFO" },
        { "mod.random", "Random" },
        { "mod.random.global", "Global Random" },
        { "mod.macro", "Macro" },
        { "mod.steps", "Seq" },
        { "fx.chorus", "Chorus" },
        { "fx.compressor", "Compressor" },
        { "fx.delay", "Delay" },
        { "fx.distortion", "Distortion" },
        { "fx.eq", "EQ" },
        { "fx.flanger", "Flanger" },
        { "fx.phaser", "Phaser" },
        { "fx.reverb", "Reverb" },
        { "fx.airwindows", "Airwindows" },
        { "fx.limiter", "Limiter" },
        { "fx.parametric", "Parametric EQ" },
        { "fx.graphic", "Graphic EQ" },
        { "fx.conditioner", "Conditioner" },
        { "fx.shifter", "Frequency Shifter" },
        { "fx.rotary", "Rotary Speaker" },
        { "fx.ringmod", "Ring Modulator" },
        { "fx.midside", "Mid/Side" },
        { "fx.combs", "Comb Bank" },
        { "fx.resonator", "Resonator" },
        { "insert.distortion", "Distortion" },
        { "insert.eq", "EQ" },
        { "insert.filters", "Filter Block" },
        { "insert.tableshaper", "Table Shaper" },
        { "insert.tablefilter", "Table Filter" },
        { "fx.tableshaper", "Table Shaper" },
        { "fx.tablefilter", "Table Filter" },
        { "mix.gain", "Output" },
        { "mix.amp", "Amp Envelope" },
        { "fx.gain", "Fader" },
        { "fx.input", "Input" },
        { "fx.mix", "Mix" },
      };
      auto found = names.find(type);
      if (found != names.end())
        return found->second;
      if (type.rfind("filter.", 0) == 0 || type.rfind("fx.filter.", 0) == 0)
        return "Filter";
      return type;
    }

    json moduleJson(const Module& module) {
      json data;
      data["id"] = module.id;
      data["type"] = module.type;
      data["name"] = module.name;
      if (!module.enabled)
        data["enabled"] = false;
      if (!module.params.empty()) {
        json params = json::object();
        for (const auto& [name, value] : module.params)
          params[name] = value;
        data["params"] = params;
      }
      if (!module.state.is_null())
        data["state"] = module.state;
      if (!module.fm_a.empty())
        data["fm_a"] = module.fm_a;
      if (!module.fm_b.empty())
        data["fm_b"] = module.fm_b;
      if (!module.fm_sample.empty())
        data["fm_sample"] = module.fm_sample;
      if (!module.drives.empty()) {
        static const char* const kTargets[] = { "phase", "pitch", "level" };
        json drives = json::array();
        for (const Drive& drive : module.drives)
          drives.push_back({ { "source", drive.source },
                             { "target", kTargets[std::clamp(drive.target, 0, 2)] },
                             { "amount", drive.amount } });
        data["drives"] = drives;
      }
      return data;
    }

    bool readModule(const json& data, Module& module, std::string* error) {
      if (!data.is_object() || !(data.count("id") > 0) || !(data.count("type") > 0)) {
        if (error)
          *error = "module needs an id and a type";
        return false;
      }
      module.id = data["id"].get<std::string>();
      module.type = data["type"].get<std::string>();
      module.name = data.value("name", defaultName(module.type));
      module.enabled = data.value("enabled", true);
      module.params.clear();
      if ((data.count("params") > 0)) {
        const json& params = data["params"];
        for (auto it = params.begin(); it != params.end(); ++it) {
          if (it.value().is_number())
            module.params[it.key()] = it.value().get<float>();
        }
      }
      module.state = (data.count("state") > 0) ? data["state"] : json();
      upgradeSampler(module);
      module.fm_a = data.value("fm_a", "");
      module.fm_b = data.value("fm_b", "");
      module.fm_sample = data.value("fm_sample", "");
      module.drives.clear();
      if (data.count("drives") > 0 && data["drives"].is_array()) {
        for (const json& item : data["drives"]) {
          if (!item.is_object() || item.count("source") == 0 || !item["source"].is_string())
            continue;
          Drive drive;
          drive.source = item["source"].get<std::string>();
          std::string target = item.value("target", "phase");
          drive.target = target == "pitch" ? 1 : target == "level" ? 2 : 0;
          drive.amount = std::clamp(item.value("amount", 0.5f), 0.0f, 1.0f);
          if (static_cast<int>(module.drives.size()) < kMaxModuleDrives)
            module.drives.push_back(drive);
        }
      }
      return true;
    }

    bool modulesFromJson(const json& data, const char* key, std::vector<Module>& modules, std::string* error) {
      modules.clear();
      if (data.count(key) == 0)
        return true;
      for (const json& item : data[key]) {
        Module module;
        if (!readModule(item, module, error))
          return false;
        modules.push_back(std::move(module));
      }
      return true;
    }

    json modulesToJson(const std::vector<Module>& modules) {
      json list = json::array();
      for (const Module& module : modules)
        list.push_back(moduleJson(module));
      return list;
    }

    bool fail(std::string* error, std::string message) {
      if (error)
        *error = std::move(message);
      return false;
    }
  } // namespace

  json moduleToJson(const Module& module) {
    return moduleJson(module);
  }

  bool moduleFromJson(const json& data, Module& module, std::string* error) {
    return readModule(data, module, error) && graph::findNodeType(module.type) != nullptr;
  }

  // ---------------------------------------------------------------- lookup

  Module* Patch::findModule(const std::string& id) {
    return const_cast<Module*>(std::as_const(*this).findModule(id));
  }

  const Module* Patch::findModule(const std::string& id) const {
    for (const Module* module : allModules()) {
      if (module->id == id)
        return module;
    }
    return nullptr;
  }

  const Chain* Patch::findChain(const std::string& id) const {
    for (const Chain& chain : chains) {
      if (chain.id == id)
        return &chain;
    }
    return nullptr;
  }

  Chain* Patch::findChain(const std::string& id) {
    return const_cast<Chain*>(std::as_const(*this).findChain(id));
  }

  const Lane* Patch::findLane(const std::string& id) const {
    for (const Lane& lane : lanes) {
      if (lane.id == id)
        return &lane;
    }
    return nullptr;
  }

  Lane* Patch::findLane(const std::string& id) {
    return const_cast<Lane*>(std::as_const(*this).findLane(id));
  }

  const Routing* Patch::findRouting(const std::string& id) const {
    for (const Routing& routing : routings) {
      if (routing.id == id)
        return &routing;
    }
    return nullptr;
  }

  Routing* Patch::findRouting(const std::string& id) {
    return const_cast<Routing*>(std::as_const(*this).findRouting(id));
  }

  std::vector<const Module*> Patch::allModules() const {
    std::vector<const Module*> modules;
    modules.push_back(&voice.pitch);
    if (effect)
      modules.push_back(&input);
    for (const Module& macro : macros)
      modules.push_back(&macro);
    for (const Module& modulator : modulators)
      modules.push_back(&modulator);
    for (const Chain& chain : chains) {
      for (const Module& source : chain.sources)
        modules.push_back(&source);
      for (const Module& insert : chain.inserts)
        modules.push_back(&insert);
      modules.push_back(&chain.output);
      modules.push_back(&chain.envelope);
    }
    for (const Lane& lane : lanes) {
      if (effect)
        modules.push_back(&lane.send);
      for (const Module& module : lane.effects)
        modules.push_back(&module);
      modules.push_back(&lane.fader);
    }
    for (const Module& module : master.effects)
      modules.push_back(&module);
    modules.push_back(&master.fader);
    if (effect)
      modules.push_back(&mix);
    return modules;
  }

  std::string sendId(const std::string& lane_id) { return "send_" + lane_id; }

  std::string Patch::newId(const std::string& prefix) {
    return prefix + std::to_string(next_id++);
  }

  std::string idPrefixFor(const std::string& type) {
    if (type == "gen.wavetable")
      return "osc";
    if (type == "gen.sampler")
      return "smp";
    if (type == "gen.analog")
      return "ana";
    if (type == "gen.noise")
      return "noi";
    if (type.rfind("gen.", 0) == 0)
      return type.substr(4, 3); // "str", "fm", "sin", "ali", "mod"...
    if (type.rfind("filter.", 0) == 0)
      return "flt";
    if (type.rfind("insert.", 0) == 0)
      return "ins";
    if (type.rfind("fx.", 0) == 0)
      return "fx";
    if (type == "mod.envelope")
      return "env";
    if (type.rfind("mod.lfo", 0) == 0)
      return "lfo";
    if (type.rfind("mod.random", 0) == 0)
      return "rnd";
    if (type == "mod.macro")
      return "macro";
    if (type == "mod.steps")
      return "seq";
    return "mod";
  }

  Module makeModule(Patch& patch, const std::string& type, const std::string& name) {
    Module module;
    module.type = type;
    module.id = patch.newId(idPrefixFor(type));
    module.name = name.empty() ? defaultName(type) : name;
    if (type == "fx.airwindows")
      setAirwindows(module, graph::kAirwindowsDefault);
    return module;
  }

  // The controls mean something else in every Airwindows effect: choosing one puts them
  // where that effect starts.
  void setAirwindows(Module& module, int algorithm) {
    const std::vector<graph::AirwindowsInfo>& all = graph::airwindowsAlgorithms();
    if (algorithm < 0 || algorithm >= static_cast<int>(all.size()))
      return;
    module.params["algorithm"] = static_cast<float>(algorithm);
    const graph::AirwindowsInfo& info = all[static_cast<size_t>(algorithm)];
    for (int i = 0; i < graph::kAirwindowsControls; ++i) {
      std::string name = "control_" + std::to_string(i + 1);
      if (i < static_cast<int>(info.defaults.size()))
        module.params[name] = info.defaults[static_cast<size_t>(i)];
      else
        module.params.erase(name);
    }
  }

  std::string ampId(const std::string& chain_id) {
    return chain_id + "_amp";
  }

  Module makeAmp(const std::string& chain_id, const std::string& chain_name) {
    Module module;
    module.id = ampId(chain_id);
    module.type = "mix.amp";
    module.name = chain_name + " Amp"; // as modulation targets list it
    module.enabled = false;
    return module;
  }

  // ---------------------------------------------------------------- init patch

  Patch initPatch() {
    Patch patch;
    patch.voice.pitch.id = kVoiceId;
    patch.voice.pitch.type = "voice.pitch";
    patch.voice.pitch.name = "Voice";
    for (int i = 0; i < kNumMacros; ++i) {
      Module& macro = patch.macros[i];
      macro.id = "macro" + std::to_string(i + 1);
      macro.type = "mod.macro";
      macro.name = "Macro " + std::to_string(i + 1);
    }

    Module envelope = makeModule(patch, "mod.envelope", "Envelope 1");
    patch.modulators.push_back(envelope);

    Lane lane;
    lane.id = patch.newId("lane");
    lane.name = "Lane A";
    lane.fader.id = lane.id;
    lane.fader.type = "fx.gain";
    lane.fader.name = "Lane A";
    lane.output = kMasterId;

    Chain chain;
    chain.id = patch.newId("chain");
    chain.name = "Generator 1";
    chain.sources.push_back(makeModule(patch, "gen.wavetable", "Oscillator 1"));
    chain.output.id = chain.id;
    chain.output.type = "mix.gain";
    chain.output.name = "Generator 1";
    // The level comes from the envelope: gain 0 + envelope × 0.5 × range 2.
    chain.output.params["gain"] = 0.0f;
    chain.envelope = makeAmp(chain.id, chain.name);
    chain.lanes = { lane.id };

    patch.master.fader.id = kMasterId;
    patch.master.fader.type = "fx.gain";
    patch.master.fader.name = "Master";

    Routing amp;
    amp.id = patch.newId("r");
    amp.source = envelope.id;
    amp.target = chain.id + ".gain";
    amp.amount = 0.5f;
    patch.routings.push_back(amp);

    patch.chains.push_back(std::move(chain));
    patch.lanes.push_back(std::move(lane));
    return patch;
  }

  Patch initEffectPatch() {
    Patch patch = initPatch();
    patch.chains.clear();
    patch.routings.clear();
    patch.modulators.clear();
    patch.effect = true;
    patch.input.id = kInputId;
    patch.input.type = "fx.input";
    patch.input.name = "Input";
    patch.mix.id = kMixId;
    patch.mix.type = "fx.mix";
    patch.mix.name = "Mix";
    for (Lane& lane : patch.lanes) {
      lane.send.id = sendId(lane.id);
      lane.send.type = "fx.gain";
      lane.send.name = lane.name + " Send";
      lane.send.params["gain"] = 1.0f; // Lane A takes the whole input
    }
    return patch;
  }

  Patch convertPatch(const Patch& from, bool effect) {
    Patch patch = from;
    if (patch.effect == effect)
      return patch;
    if (effect) {
      // Into the effect plugin: its lanes (three at most), the master and the modulators that
      // run without notes; the generators stay behind.
      Patch fresh = initEffectPatch();
      patch.effect = true;
      patch.chains.clear();
      std::erase_if(patch.modulators, [](const Module& module) {
        const graph::NodeType* type = graph::findNodeType(module.type);
        return !type || type->polyphony == graph::Polyphony::kPoly;
      });
      if (static_cast<int>(patch.lanes.size()) > kMaxEffectLanes)
        patch.lanes.resize(kMaxEffectLanes);
      if (patch.lanes.empty()) {
        Lane lane = fresh.lanes[0];
        lane.id = patch.newId("lane");
        lane.fader.id = lane.id;
        patch.lanes.push_back(lane);
      }
      for (size_t i = 0; i < patch.lanes.size(); ++i) {
        Lane& lane = patch.lanes[i];
        lane.send = Module();
        lane.send.id = sendId(lane.id);
        lane.send.type = "fx.gain";
        lane.send.name = lane.name + " Send";
        lane.send.params["gain"] = i == 0 ? 1.0f : 0.0f;
      }
      patch.input = fresh.input;
      patch.mix = fresh.mix;
      return patch;
    }
    // Into the synth: the lanes and master as they were, and a generator into the first lane.
    patch.effect = false;
    patch.input = Module();
    patch.mix = Module();
    for (Lane& lane : patch.lanes)
      lane.send = Module();
    Module envelope = makeModule(patch, "mod.envelope", "Envelope 1");
    Chain chain;
    chain.id = patch.newId("chain");
    chain.name = "Generator 1";
    chain.sources.push_back(makeModule(patch, "gen.wavetable", "Oscillator 1"));
    chain.output.id = chain.id;
    chain.output.type = "mix.gain";
    chain.output.name = chain.name;
    chain.output.params["gain"] = 0.0f;
    chain.envelope = makeAmp(chain.id, chain.name);
    chain.lanes = { patch.lanes.empty() ? std::string(kMasterId) : patch.lanes[0].id };
    Routing amp;
    amp.id = patch.newId("r");
    amp.source = envelope.id;
    amp.target = chain.id + ".gain";
    amp.amount = 0.5f;
    patch.modulators.insert(patch.modulators.begin(), envelope);
    patch.routings.push_back(amp);
    patch.chains.push_back(std::move(chain));
    return patch;
  }

  const std::vector<SequenceScale>& sequenceScales() {
    static const std::vector<SequenceScale> scales = {
      { "Major", { 0, 2, 4, 5, 7, 9, 11 } },      { "Minor", { 0, 2, 3, 5, 7, 8, 10 } },
      { "Dorian", { 0, 2, 3, 5, 7, 9, 10 } },     { "Phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
      { "Lydian", { 0, 2, 4, 6, 7, 9, 11 } },     { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
      { "Harmonic Minor", { 0, 2, 3, 5, 7, 8, 11 } }, { "Major Pentatonic", { 0, 2, 4, 7, 9 } },
      { "Minor Pentatonic", { 0, 3, 5, 7, 10 } }, { "Blues", { 0, 3, 5, 6, 7, 10 } },
      { "Chromatic", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
    };
    return scales;
  }

  const std::vector<SequenceRhythm>& sequenceRhythms() {
    // In steps (sixteenths at the usual rate).
    static const std::vector<SequenceRhythm> rhythms = {
      { "Held", 16.0f, { { 0.0f, 16.0f } } },
      { "Quarters", 4.0f, { { 0.0f, 3.0f } } },
      { "Eighths", 2.0f, { { 0.0f, 1.5f } } },
      { "Sixteenths", 1.0f, { { 0.0f, 0.75f } } },
      { "Offbeats", 4.0f, { { 2.0f, 1.5f } } },
      { "Stabs", 4.0f, { { 0.0f, 0.5f } } },
      { "Gallop", 4.0f, { { 0.0f, 1.5f }, { 2.0f, 0.75f }, { 3.0f, 0.75f } } },
      { "Tresillo", 8.0f, { { 0.0f, 2.5f }, { 3.0f, 2.5f }, { 6.0f, 1.5f } } },
      { "Charleston", 8.0f, { { 0.0f, 2.0f }, { 3.0f, 1.0f } } },
    };
    return rhythms;
  }

  std::vector<std::pair<double, double>> sequenceRhythmHits(int rhythm, int steps) {
    std::vector<std::pair<double, double>> hits;
    steps = std::max(1, steps);
    const std::vector<SequenceRhythm>& rhythms = sequenceRhythms();
    if (rhythm <= 0 || rhythm >= static_cast<int>(rhythms.size())) {
      hits.push_back({ 0.0, static_cast<double>(steps) });
      return hits;
    }
    const SequenceRhythm& shape = rhythms[static_cast<size_t>(rhythm)];
    for (double cycle = 0.0; cycle < steps; cycle += shape.cycle)
      for (const auto& [start, length] : shape.hits) {
        double at = cycle + start;
        if (at >= steps - 1e-9)
          continue;
        hits.push_back({ at, std::min(static_cast<double>(length), steps - at) });
      }
    if (hits.empty())
      hits.push_back({ 0.0, static_cast<double>(steps) }); // shorter than its first hit: struck once
    return hits;
  }

  int sequenceRowSemitones(int scale, int row) {
    const std::vector<SequenceScale>& scales = sequenceScales();
    const std::vector<int>& notes = scales[static_cast<size_t>(std::clamp(scale, 0, static_cast<int>(scales.size()) - 1))].semitones;
    int size = static_cast<int>(notes.size());
    row = std::max(0, row);
    return 12 * (row / size) + notes[static_cast<size_t>(row % size)];
  }

  namespace {
    // A chromatic chord's quality: its own, or the one its note's chord has in a major key
    // (I IV V major, ii iii vi minor, vii diminished; the notes between, major).
    int chromaticQuality(const SequenceChord& chord) {
      if (chord.quality >= 0)
        return std::clamp(chord.quality, 0, kNumChordQualities - 1);
      static const int kInMajor[12] = { 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 2 };
      return kInMajor[((chord.degree % 12) + 12) % 12];
    }

    // A chord's notes in semitones from the root, lowest first (root position, close).
    int chordTones(const Sequencer& sequencer, const SequenceChord& chord, int* tones) {
      int colour = chord.colour >= 0 ? chord.colour : std::clamp(sequencer.colour, 0, 2);
      int size = static_cast<int>(sequenceScales()[static_cast<size_t>(std::clamp(sequencer.scale, 0, static_cast<int>(sequenceScales().size()) - 1))].semitones.size());
      int count = 0;
      if (size == 12) {
        // Every note is in a chromatic scale: the chord is built on the note chosen, in the
        // quality chosen (or the one it would have in a major key).
        int root = ((chord.degree % 12) + 12) % 12;
        int quality = chromaticQuality(chord);
        static const int kThirds[kNumChordQualities] = { 4, 3, 3, 4 };
        static const int kFifths[kNumChordQualities] = { 7, 7, 6, 8 };
        static const int kSevenths[kNumChordQualities] = { 10, 10, 9, 10 }; // dominant, minor, diminished, augmented
        int third = kThirds[quality], fifth = kFifths[quality], seventh = kSevenths[quality];
        switch (std::clamp(colour, 0, kNumChordColours - 1)) {
          case 1: tones[0] = 0, tones[1] = third, tones[2] = fifth, tones[3] = seventh, count = 4; break;
          case 2: tones[0] = 0, tones[1] = third, tones[2] = fifth, tones[3] = seventh, tones[4] = 14, count = 5; break;
          case 3: tones[0] = 0, tones[1] = 2, tones[2] = fifth, count = 3; break;
          case 4: tones[0] = 0, tones[1] = 5, tones[2] = fifth, count = 3; break;
          case 5: tones[0] = 0, tones[1] = third, tones[2] = fifth, tones[3] = 14, count = 4; break;
          case 6: tones[0] = 0, tones[1] = third, tones[2] = fifth, tones[3] = 9, count = 4; break;
          default: tones[0] = 0, tones[1] = third, tones[2] = fifth, count = 3; break;
        }
        for (int i = 0; i < count; ++i)
          tones[i] += root;
        return count;
      }
      int degree = ((chord.degree % 7) + 7) % 7;
      // Stacked from the notes of the scale: every other one, as thirds are in a seven-note scale.
      static const std::vector<int> kSteps[kNumChordColours] = {
        { 0, 2, 4 }, { 0, 2, 4, 6 }, { 0, 2, 4, 6, 8 }, { 0, 1, 4 }, { 0, 3, 4 }, { 0, 2, 4, 8 }, { 0, 2, 4, 5 }
      };
      for (int offset : kSteps[std::clamp(colour, 0, kNumChordColours - 1)])
        tones[count++] = sequenceRowSemitones(sequencer.scale, degree + offset);
      std::sort(tones, tones + count);
      return count;
    }

    const char* const kNoteNames[] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
  } // namespace

  void sequenceChordVoicings(const Sequencer& sequencer, std::array<ChordVoicing, kSequenceSteps>& by_step) {
    const SequencePattern& pattern = sequencer.current();
    for (ChordVoicing& voicing : by_step)
      voicing = ChordVoicing();
    bool first = true;
    double before = 0.0; // the middle of the chord before
    double anchor = 0.0; // and of the first chord
    for (int step = 0; step < kSequenceSteps; ++step) {
      const SequenceChord& chord = pattern.chords[static_cast<size_t>(step)];
      if (chord.length <= 0)
        continue;
      if (chord.note_count > 0) {
        // Placed by hand: played as they are, and the next chord leads on from them.
        ChordVoicing voicing;
        voicing.start = step;
        voicing.count = std::min(chord.note_count, static_cast<int>(voicing.notes.size()));
        for (int i = 0; i < voicing.count; ++i)
          voicing.notes[static_cast<size_t>(i)] = chord.notes[static_cast<size_t>(i)];
        std::sort(voicing.notes.begin(), voicing.notes.begin() + voicing.count);
        double middle = 0.0;
        for (int i = 0; i < voicing.count; ++i)
          middle += voicing.notes[static_cast<size_t>(i)];
        before = middle / std::max(1, voicing.count);
        if (first)
          anchor = before;
        first = false;
        for (int at = step; at < std::min(kSequenceSteps, step + chord.length); ++at) {
          if (at > step && pattern.chords[static_cast<size_t>(at)].length > 0)
            break;
          by_step[static_cast<size_t>(at)] = voicing;
        }
        continue;
      }
      int tones[8];
      int count = chordTones(sequencer, chord, tones);
      int root = tones[0];
      // Inversion k: the lowest k notes go up an octave; the upper inversions come down one,
      // so the chord stays where it was. `shift` moves the whole chord by octaves.
      auto invert = [&](int k, int shift, int* out) {
        for (int i = 0; i < count; ++i)
          out[i] = tones[i] + (i < k ? 12 : 0) - (2 * k > count ? 12 : 0) + 12 * shift;
        std::sort(out, out + count);
        double middle = 0.0;
        for (int i = 0; i < count; ++i)
          middle += out[i];
        return middle / count;
      };
      int chosen[8];
      if (chord.inversion >= 0)
        before = invert(std::clamp(chord.inversion, 0, count - 1), 0, chosen);
      else if (first || !sequencer.smooth)
        before = invert(0, 0, chosen); // the first chord (or every chord, not led smoothly): root position
      else {
        // The inversion, in the octave, that moves least from the chord before; a slight pull
        // back to where the first chord sat keeps a long progression from wandering off.
        double nearest = 1e9;
        int best_k = 0, best_shift = 0;
        for (int k = 0; k < count; ++k) {
          for (int shift = -1; shift <= 1; ++shift) {
            int trial[8];
            double middle = invert(k, shift, trial);
            double distance = std::abs(middle - before) + 0.15 * std::abs(middle - anchor);
            if (distance < nearest - 1e-9) {
              nearest = distance;
              best_k = k;
              best_shift = shift;
            }
          }
        }
        before = invert(best_k, best_shift, chosen);
      }
      if (first)
        anchor = before;
      first = false;

      ChordVoicing voicing;
      voicing.start = step;
      auto add = [&](int note) {
        for (int i = 0; i < voicing.count; ++i)
          if (voicing.notes[static_cast<size_t>(i)] == note)
            return;
        if (voicing.count < static_cast<int>(voicing.notes.size()))
          voicing.notes[static_cast<size_t>(voicing.count++)] = note;
      };
      if (sequencer.voicing == 2 && count >= 3)
        chosen[count - 2] -= 12; // wide: the second note from the top, an octave down
      if (sequencer.voicing >= 1) {
        // The root under it all.
        int bass = root;
        int lowest = *std::min_element(chosen, chosen + count);
        while (bass >= lowest)
          bass -= 12;
        add(bass);
      }
      for (int i = 0; i < count; ++i)
        add(chosen[i]);
      std::sort(voicing.notes.begin(), voicing.notes.begin() + voicing.count);
      for (int at = step; at < std::min(kSequenceSteps, step + chord.length); ++at) {
        // A chord gives way where the next one starts.
        if (at > step && pattern.chords[static_cast<size_t>(at)].length > 0)
          break;
        by_step[static_cast<size_t>(at)] = voicing;
      }
    }
  }

  std::vector<int> sequenceChordSuggestions(const Sequencer& sequencer, int degree) {
    // I -> IV V vi ii, ii -> V vii I, iii -> vi IV ii, IV -> V I ii vi, V -> I vi IV, vi -> IV ii V iii, vii -> I iii vi.
    static const std::vector<int> kMajor[7] = { { 3, 4, 5, 1 }, { 4, 6, 0 }, { 5, 3, 1 }, { 4, 0, 1, 5 },
                                                { 0, 5, 3 },    { 3, 1, 4, 2 }, { 0, 2, 5 } };
    // i -> VI VII iv v, ii° -> v VII, III -> VI VII iv, iv -> v i VII, v -> i VI, VI -> VII III iv, VII -> i III VI.
    static const std::vector<int> kMinor[7] = { { 5, 6, 3, 4 }, { 4, 6, 0 }, { 5, 6, 3 }, { 4, 0, 6 },
                                                { 0, 5, 3 },    { 6, 2, 3, 0 }, { 0, 2, 5 } };
    const std::vector<int>& notes = sequenceScales()[static_cast<size_t>(std::clamp(sequencer.scale, 0, static_cast<int>(sequenceScales().size()) - 1))].semitones;
    if (notes.size() == 12) {
      // Chromatic: the major key's moves, as semitones (and, from a note between, home).
      static const int kMajorNotes[7] = { 0, 2, 4, 5, 7, 9, 11 };
      int note = ((degree % 12) + 12) % 12;
      for (int place = 0; place < 7; ++place) {
        if (kMajorNotes[place] != note)
          continue;
        std::vector<int> out;
        for (int next : kMajor[place])
          out.push_back(kMajorNotes[next]);
        return out;
      }
      return { 0, 7, 5 };
    }
    bool minor = notes.size() >= 3 && notes[2] == 3;
    return (minor ? kMinor : kMajor)[((degree % 7) + 7) % 7];
  }

  bool sequenceChromatic(const Sequencer& sequencer) {
    return sequenceScales()[static_cast<size_t>(std::clamp(sequencer.scale, 0, static_cast<int>(sequenceScales().size()) - 1))].semitones.size() == 12;
  }

  int sequenceChordQuality(const Sequencer& sequencer, const SequenceChord& chord) {
    SequenceChord triad = chord;
    triad.colour = 0;
    int tones[8];
    chordTones(sequencer, triad, tones);
    int third = tones[1] - tones[0], fifth = tones[2] - tones[0];
    if (third == 3)
      return fifth == 6 ? 2 : 1;
    return fifth == 8 ? 3 : 0;
  }

  std::string sequenceNoteName(int note) { return kNoteNames[((note % 12) + 12) % 12]; }

  std::string sequenceChordNumeral(const Sequencer& sequencer, const SequenceChord& chord) {
    static const char* const kUpper[] = { "I", "II", "III", "IV", "V", "VI", "VII" };
    static const char* const kLower[] = { "i", "ii", "iii", "iv", "v", "vi", "vii" };
    static const char* const kColours[] = { "", "7", "9", "sus2", "sus4", "add9", "6" };
    SequenceChord triad = chord;
    triad.colour = 0;
    int tones[8];
    chordTones(sequencer, triad, tones);
    int third = tones[1] - tones[0], fifth = tones[2] - tones[0];
    std::string numeral;
    if (sequenceChromatic(sequencer)) {
      // Against the major scale of the root: flats for the notes between.
      static const char* const kUpperChromatic[] = { "I", "bII", "II", "bIII", "III", "IV", "bV", "V", "bVI", "VI", "bVII", "VII" };
      static const char* const kLowerChromatic[] = { "i", "bii", "ii", "biii", "iii", "iv", "bv", "v", "bvi", "vi", "bvii", "vii" };
      int note = ((chord.degree % 12) + 12) % 12;
      numeral = third <= 3 ? kLowerChromatic[note] : kUpperChromatic[note];
    }
    else {
      int degree = ((chord.degree % 7) + 7) % 7;
      numeral = third <= 3 ? kLower[degree] : kUpper[degree];
    }
    if (third == 3 && fifth == 6)
      numeral += "\xc2\xb0"; // diminished
    else if (third == 4 && fifth == 8)
      numeral += "+";
    int colour = chord.colour >= 0 ? chord.colour : std::clamp(sequencer.colour, 0, 2);
    return numeral + kColours[std::clamp(colour, 0, kNumChordColours - 1)];
  }

  std::string sequenceChordName(const Sequencer& sequencer, const SequenceChord& chord) {
    SequenceChord triad = chord;
    triad.colour = 0;
    int tones[8];
    chordTones(sequencer, triad, tones);
    int third = tones[1] - tones[0], fifth = tones[2] - tones[0];
    int colour = chord.colour >= 0 ? chord.colour : std::clamp(sequencer.colour, 0, 2);
    std::string name = kNoteNames[((sequencer.root + tones[0]) % 12 + 12) % 12];
    bool minor = third == 3, diminished = third == 3 && fifth == 6, augmented = third == 4 && fifth == 8;
    int full[8];
    int count = chordTones(sequencer, chord, full);
    int seventh = count >= 4 ? full[3] - full[0] : 0;
    switch (colour) {
      case 1:
      case 2: {
        std::string number = colour == 1 ? "7" : "9";
        if (diminished)
          name += seventh == 9 ? "dim" + number : "m" + number + "b5";
        else if (minor)
          name += (seventh == 11 ? "mMaj" : "m") + number;
        else
          name += (seventh == 11 ? "maj" : "") + number;
        break;
      }
      case 3: name += "sus2"; break;
      case 4: name += "sus4"; break;
      case 5: name += std::string(minor ? "m" : "") + "add9"; break;
      case 6: name += std::string(minor ? "m" : "") + "6"; break;
      default: name += diminished ? "dim" : augmented ? "aug" : minor ? "m" : ""; break;
    }
    return name;
  }

  double outputLatencyMs(const Patch& patch, double rate) {
    auto delay = [rate](const std::vector<Module>& effects) {
      double total = 0.0;
      for (const Module& effect : effects) {
        if (!effect.enabled)
          continue;
        if (effect.type == "fx.limiter") {
          auto set = effect.params.find("lookahead");
          total += graph::limiterLookaheadMs(set == effect.params.end() ? 2.0f : set->second);
        }
        else if (effect.type == "fx.tablefilter" || effect.type == "insert.tablefilter") {
          auto set = effect.params.find("phase");
          total += 1000.0 * graph::tableFilterLatencySamples(set == effect.params.end() ? 0.0f : set->second, rate) / std::max(1.0, rate);
        }
      }
      return total;
    };
    double master = delay(patch.master.effects);
    // From a lane (or the master) to the output: the lane, the lanes it feeds in turn (no more
    // hops than there are lanes), then the master.
    auto toOutput = [&](const std::string& start) {
      double total = 0.0;
      const Lane* lane = nullptr;
      for (const Lane& other : patch.lanes)
        if (other.id == start)
          lane = &other;
      for (size_t hop = 0; lane && hop <= patch.lanes.size(); ++hop) {
        total += delay(lane->effects);
        const Lane* next = nullptr;
        for (const Lane& other : patch.lanes)
          if (other.id == lane->output && &other != lane)
            next = &other;
        lane = next;
      }
      return total + master;
    };
    double longest = master;
    for (const Lane& lane : patch.lanes)
      longest = std::max(longest, toOutput(lane.id));
    // A generator's own inserts (a Table Filter), then wherever it sends.
    for (const Chain& chain : patch.chains) {
      double own = delay(chain.inserts);
      if (own <= 0.0)
        continue;
      double after = master;
      for (const std::string& lane : chain.lanes)
        after = std::max(after, toOutput(lane));
      longest = std::max(longest, own + after);
    }
    return longest;
  }

  // ---------------------------------------------------------------- JSON

  json toJson(const Patch& patch) {
    json data;
    data["format"] = kFormatVersion;
    data["name"] = patch.name;
    if (!patch.author.empty())
      data["author"] = patch.author;
    if (!patch.comments.empty())
      data["comments"] = patch.comments;
    if (!patch.tags.empty())
      data["tags"] = patch.tags;
    data["next_id"] = patch.next_id;

    json voice;
    voice["polyphony"] = patch.voice.polyphony;
    voice["legato"] = patch.voice.legato;
    voice["priority"] = patch.voice.priority;
    voice["override"] = patch.voice.override_mode;
    voice["oversampling"] = patch.voice.oversampling;
    if (patch.voice.mpe)
      voice["mpe"] = true;
    if (patch.voice.velocity_track != 0.0f)
      voice["velocity_track"] = patch.voice.velocity_track;
    if (!patch.voice.tuning.is_null())
      voice["tuning"] = patch.voice.tuning;
    voice["pitch"] = moduleJson(patch.voice.pitch);
    data["voice"] = voice;

    json chains = json::array();
    for (const Chain& chain : patch.chains) {
      json item;
      item["id"] = chain.id;
      item["name"] = chain.name;
      item["sources"] = modulesToJson(chain.sources);
      item["inserts"] = modulesToJson(chain.inserts);
      item["output"] = moduleJson(chain.output);
      // Only once it has been touched: an untouched one is rebuilt on load.
      if (chain.envelope.enabled || !chain.envelope.params.empty())
        item["envelope"] = moduleJson(chain.envelope);
      item["lanes"] = chain.lanes;
      if (!chain.inputs.empty())
        item["inputs"] = chain.inputs;
      chains.push_back(item);
    }
    data["chains"] = chains;

    json lanes = json::array();
    for (const Lane& lane : patch.lanes) {
      json item;
      item["id"] = lane.id;
      item["name"] = lane.name;
      item["effects"] = modulesToJson(lane.effects);
      item["fader"] = moduleJson(lane.fader);
      item["output"] = lane.output;
      if (patch.effect)
        item["send"] = moduleJson(lane.send);
      lanes.push_back(item);
    }
    data["lanes"] = lanes;

    json master;
    master["effects"] = modulesToJson(patch.master.effects);
    master["fader"] = moduleJson(patch.master.fader);
    data["master"] = master;
    if (patch.effect) {
      data["effect"] = true;
      data["input"] = moduleJson(patch.input);
      data["mix"] = moduleJson(patch.mix);
    }

    data["modulators"] = modulesToJson(patch.modulators);
    json macros = json::array();
    for (const Module& macro : patch.macros)
      macros.push_back(moduleJson(macro));
    data["macros"] = macros;

    json routings = json::array();
    for (const Routing& routing : patch.routings) {
      json item;
      item["id"] = routing.id;
      item["source"] = routing.source;
      item["target"] = routing.target;
      item["amount"] = routing.amount;
      if (routing.power != 0.0f)
        item["power"] = routing.power;
      if (routing.bipolar)
        item["bipolar"] = true;
      if (routing.stereo)
        item["stereo"] = true;
      if (routing.bypass)
        item["bypass"] = true;
      if (!routing.map.is_null())
        item["map"] = routing.map;
      routings.push_back(item);
    }
    data["routings"] = routings;

    json slots = json::object();
    for (int i = 0; i < kNumAutomationSlots; ++i) {
      if (!patch.automation_slots[i].empty())
        slots[std::to_string(i)] = patch.automation_slots[i];
    }
    data["automation_slots"] = slots;
    if (!(patch.sequencer == Sequencer())) {
      const Sequencer& seq = patch.sequencer;
      json sequencer = { { "enabled", seq.enabled },     { "mode", seq.mode },   { "rate", seq.rate },
                         { "direction", seq.direction }, { "keys", seq.keys },   { "root", seq.root }, { "transport", seq.transport },
                         { "scale", seq.scale },         { "swing", seq.swing }, { "gate", seq.gate },
                         { "arp_style", seq.arp_style }, { "arp_octaves", seq.arp_octaves }, { "pattern", seq.pattern },
                         { "chord_play", seq.chord_play }, { "strum", seq.strum }, { "humanise", seq.humanise },
                         { "voicing", seq.voicing }, { "colour", seq.colour }, { "smooth", seq.smooth }, { "fresh", seq.fresh } };
      // Patterns that were never touched are left out.
      json patterns = json::array();
      int last = 0;
      for (int i = 0; i < kSequencePatterns; ++i)
        if (!(seq.patterns[static_cast<size_t>(i)] == SequencePattern()))
          last = i;
      for (int i = 0; i <= last; ++i) {
        const SequencePattern& pattern = seq.patterns[static_cast<size_t>(i)];
        json steps = json::array();
        for (const SequenceStep& step : pattern.steps)
          steps.push_back({ step.notes, step.octave, step.velocity, step.gate, step.repeat, step.chance });
        json chords = json::array();
        for (int step = 0; step < kSequenceSteps; ++step) {
          const SequenceChord& chord = pattern.chords[static_cast<size_t>(step)];
          if (chord.length <= 0)
            continue;
          json written = { step, chord.length, chord.degree, chord.colour, chord.inversion, chord.quality,
                           std::vector<int>(chord.notes.begin(), chord.notes.begin() + std::clamp(chord.note_count, 0, 8)) };
          // The notes' levels, when any is not full (or the shape after them is written).
          bool shaped = chord.shaped();
          if (shaped || std::any_of(chord.levels.begin(), chord.levels.end(), [](float level) { return level < 0.9999f; }))
            written.push_back(std::vector<float>(chord.levels.begin(), chord.levels.end()));
          // Each note's timing and chance, and the rhythm, when any is set.
          if (shaped)
            written.push_back({ { "starts", std::vector<float>(chord.starts.begin(), chord.starts.end()) },
                                { "lengths", std::vector<float>(chord.lengths.begin(), chord.lengths.end()) },
                                { "chances", std::vector<float>(chord.chances.begin(), chord.chances.end()) },
                                { "rhythm", chord.rhythm } });
          chords.push_back(written);
        }
        patterns.push_back({ { "length", pattern.length }, { "rows", pattern.row_length }, { "steps", steps }, { "chords", chords } });
      }
      sequencer["patterns"] = patterns;
      data["sequencer"] = sequencer;
    }
    if (!patch.midi_map.empty()) {
      json midi = json::array();
      for (const MidiMapping& mapping : patch.midi_map)
        midi.push_back({ { "cc", mapping.cc }, { "target", mapping.target } });
      data["midi_map"] = midi;
    }
    return data;
  }

  bool fromJson(const json& data, Patch& patch, std::string* error) {
    try {
      if (!data.is_object() || data.value("format", 0) != kFormatVersion)
        return fail(error, "not a format 3 patch");

      Patch result;
      result.name = data.value("name", "Init");
      result.author = data.value("author", "");
      result.comments = data.value("comments", "");
      if (data.count("tags") && data.at("tags").is_array()) {
        for (const json& tag : data.at("tags")) {
          if (tag.is_string() && !tag.get<std::string>().empty())
            result.tags.push_back(tag.get<std::string>());
        }
      }
      result.next_id = data.value("next_id", 1);

      const json& voice = data.at("voice");
      result.voice.polyphony = voice.value("polyphony", 8);
      result.voice.legato = voice.value("legato", false);
      result.voice.priority = voice.value("priority", 4);
      result.voice.override_mode = voice.value("override", 0);
      result.voice.oversampling = voice.value("oversampling", 2);
      result.voice.mpe = voice.value("mpe", false);
      result.voice.velocity_track = std::min(1.0f, std::max(-1.0f, voice.value("velocity_track", 0.0f)));
      if (voice.count("tuning") && voice.at("tuning").is_object())
        result.voice.tuning = voice.at("tuning");
      if (!readModule(voice.at("pitch"), result.voice.pitch, error))
        return false;

      for (const json& item : data.at("chains")) {
        Chain chain;
        chain.id = item.at("id").get<std::string>();
        chain.name = item.value("name", chain.id);
        if (!modulesFromJson(item, "sources", chain.sources, error) ||
            !modulesFromJson(item, "inserts", chain.inserts, error) ||
            !readModule(item.at("output"), chain.output, error))
          return false;
        chain.envelope = makeAmp(chain.id, chain.name);
        if (item.count("envelope") > 0) {
          if (!readModule(item.at("envelope"), chain.envelope, error))
            return false;
          chain.envelope.id = ampId(chain.id);
          chain.envelope.type = "mix.amp";
        }
        chain.lanes = item.value("lanes", std::vector<std::string>());
        chain.inputs = item.value("inputs", std::vector<std::string>());
        result.chains.push_back(std::move(chain));
      }

      for (const json& item : data.at("lanes")) {
        Lane lane;
        lane.id = item.at("id").get<std::string>();
        lane.name = item.value("name", lane.id);
        if (!modulesFromJson(item, "effects", lane.effects, error) || !readModule(item.at("fader"), lane.fader, error))
          return false;
        lane.output = item.value("output", std::string(kMasterId));
        if (data.value("effect", false)) {
          if (item.count("send") && item["send"].is_object()) {
            if (!readModule(item.at("send"), lane.send, error))
              return false;
          }
          else {
            lane.send.id = sendId(lane.id);
            lane.send.type = "fx.gain";
            lane.send.name = lane.name + " Send";
            lane.send.params["gain"] = result.lanes.empty() ? 1.0f : 0.0f;
          }
        }
        result.lanes.push_back(std::move(lane));
      }

      const json& master = data.at("master");
      if (!modulesFromJson(master, "effects", result.master.effects, error) ||
          !readModule(master.at("fader"), result.master.fader, error))
        return false;
      if (data.value("effect", false)) {
        result.effect = true;
        if (!readModule(data.at("input"), result.input, error) || !readModule(data.at("mix"), result.mix, error))
          return false;
      }

      if (!modulesFromJson(data, "modulators", result.modulators, error))
        return false;

      const json& macros = data.at("macros");
      if (!macros.is_array() || macros.size() != kNumMacros)
        return fail(error, "a patch has 16 macros");
      for (int i = 0; i < kNumMacros; ++i) {
        if (!readModule(macros[i], result.macros[i], error))
          return false;
      }

      for (const json& item : data.value("routings", json::array())) {
        Routing routing;
        routing.id = item.at("id").get<std::string>();
        routing.source = item.at("source").get<std::string>();
        routing.target = item.at("target").get<std::string>();
        routing.amount = item.value("amount", 0.0f);
        routing.power = item.value("power", 0.0f);
        routing.bipolar = item.value("bipolar", false);
        routing.stereo = item.value("stereo", false);
        routing.bypass = item.value("bypass", false);
        routing.map = (item.count("map") > 0) ? item["map"] : json();
        result.routings.push_back(std::move(routing));
      }

      if ((data.count("automation_slots") > 0)) {
        const json& slots = data["automation_slots"];
        for (auto it = slots.begin(); it != slots.end(); ++it) {
          int slot = std::stoi(it.key());
          if (slot >= 0 && slot < kNumAutomationSlots && it.value().is_string())
            result.automation_slots[slot] = it.value().get<std::string>();
        }
      }

      if (data.count("sequencer") > 0 && data["sequencer"].is_object()) {
        const json& in = data["sequencer"];
        Sequencer& seq = result.sequencer;
        seq.enabled = in.value("enabled", false);
        seq.mode = std::clamp(in.value("mode", 0), 0, 2);
        seq.chord_play = std::clamp(in.value("chord_play", 0), 0, 2);
        seq.strum = std::clamp(in.value("strum", 0.018f), 0.0f, 0.08f);
        seq.humanise = std::clamp(in.value("humanise", 0.0f), 0.0f, 1.0f);
        seq.voicing = std::clamp(in.value("voicing", 1), 0, 2);
        seq.smooth = in.value("smooth", true);
        seq.fresh = in.value("fresh", false);
        seq.colour = std::clamp(in.value("colour", 0), 0, 2);
        seq.rate = std::clamp(in.value("rate", 6), 0, 10);
        seq.direction = std::clamp(in.value("direction", 0), 0, 5);
        seq.keys = std::clamp(in.value("keys", 0), 0, 2);
        seq.transport = in.value("transport", true);
        seq.root = std::clamp(in.value("root", 60), 0, 127);
        seq.scale = std::clamp(in.value("scale", 1), 0, static_cast<int>(sequenceScales().size()) - 1);
        seq.swing = std::clamp(in.value("swing", 0.0f), 0.0f, 1.0f);
        seq.gate = std::clamp(in.value("gate", 1.0f), 0.1f, 2.0f);
        seq.arp_style = std::clamp(in.value("arp_style", 0), 0, 5);
        seq.arp_octaves = std::clamp(in.value("arp_octaves", 1), 1, 4);
        seq.pattern = std::clamp(in.value("pattern", 0), 0, kSequencePatterns - 1);
        auto readSteps = [](const json& from, SequencePattern& pattern) {
          if (!from.is_array())
            return;
          size_t index = 0;
          for (const json& step : from) {
            if (index >= pattern.steps.size() || !step.is_array() || step.size() < 6)
              break;
            SequenceStep& out = pattern.steps[index++];
            out.notes = step[0].get<unsigned>() & ((1u << kSequenceRows) - 1u);
            out.octave = std::clamp(step[1].get<int>(), -2, 2);
            out.velocity = std::clamp(step[2].get<float>(), 0.0f, 1.0f);
            out.gate = std::clamp(step[3].get<float>(), 0.05f, 2.0f);
            out.repeat = std::clamp(step[4].get<int>(), 1, 4);
            out.chance = std::clamp(step[5].get<float>(), 0.0f, 1.0f);
          }
        };
        if (in.count("patterns") > 0 && in["patterns"].is_array()) {
          size_t index = 0;
          for (const json& from : in["patterns"]) {
            if (index >= seq.patterns.size() || !from.is_object())
              break;
            SequencePattern& pattern = seq.patterns[index++];
            pattern.length = std::clamp(from.value("length", 16), 1, kSequenceSteps);
            if (from.count("rows") > 0 && from["rows"].is_array()) {
              size_t row = 0;
              for (const json& length : from["rows"])
                if (row < pattern.row_length.size() && length.is_number_integer())
                  pattern.row_length[row++] = std::clamp(length.get<int>(), 0, kSequenceSteps);
            }
            if (from.count("steps") > 0)
              readSteps(from["steps"], pattern);
            if (from.count("chords") > 0 && from["chords"].is_array()) {
              // Written: these are the pattern's chords (none, if the list is empty).
              pattern.chords = {};
              for (const json& chord : from["chords"]) {
                if (!chord.is_array() || chord.size() < 5)
                  continue;
                int step = chord[0].get<int>();
                if (step < 0 || step >= kSequenceSteps)
                  continue;
                pattern.chords[static_cast<size_t>(step)] = {
                  std::clamp(chord[1].get<int>(), 0, kSequenceSteps), std::clamp(chord[2].get<int>(), 0, 11),
                  std::clamp(chord[3].get<int>(), -1, kNumChordColours - 1), std::clamp(chord[4].get<int>(), -1, 3),
                  chord.size() >= 6 ? std::clamp(chord[5].get<int>(), -1, kNumChordQualities - 1) : -1 };
                if (chord.size() >= 7 && chord[6].is_array()) {
                  SequenceChord& placed = pattern.chords[static_cast<size_t>(step)];
                  for (const json& note : chord[6])
                    if (note.is_number_integer() && placed.note_count < 8)
                      placed.notes[static_cast<size_t>(placed.note_count++)] = std::clamp(note.get<int>(), -36, 48);
                }
                if (chord.size() >= 8 && chord[7].is_array()) {
                  SequenceChord& levelled = pattern.chords[static_cast<size_t>(step)];
                  size_t i = 0;
                  for (const json& level : chord[7])
                    if (level.is_number() && i < levelled.levels.size())
                      levelled.levels[i++] = std::clamp(level.get<float>(), 0.0f, 1.0f);
                }
                if (chord.size() >= 9 && chord[8].is_object()) {
                  SequenceChord& shaped = pattern.chords[static_cast<size_t>(step)];
                  const json& shape = chord[8];
                  auto read = [&shape](const char* key, std::array<float, 8>& into, float low, float high) {
                    if (shape.count(key) == 0 || !shape[key].is_array())
                      return;
                    size_t i = 0;
                    for (const json& value : shape[key]) {
                      if (i >= into.size())
                        break;
                      // A value that is not a number (written as null) keeps its note's default,
                      // and the rest stay with their own notes.
                      if (value.is_number())
                        into[i] = std::clamp(value.get<float>(), low, high);
                      i++;
                    }
                  };
                  read("starts", shaped.starts, 0.0f, static_cast<float>(kSequenceSteps));
                  read("lengths", shaped.lengths, 0.0f, static_cast<float>(kSequenceSteps));
                  read("chances", shaped.chances, 0.0f, 1.0f);
                  if (shape.count("rhythm") > 0 && shape["rhythm"].is_number_integer())
                    shaped.rhythm = std::clamp(shape["rhythm"].get<int>(), 0, static_cast<int>(sequenceRhythms().size()) - 1);
                }
                {
                  // Notes placed by hand are kept lowest first, as they sound (their levels and
                  // timing go by that order already).
                  SequenceChord& placed = pattern.chords[static_cast<size_t>(step)];
                  std::sort(placed.notes.begin(), placed.notes.begin() + placed.note_count);
                }
              }
            }
          }
        }
        else if (in.count("steps") > 0) {
          // The first form: one pattern, written straight in the sequencer.
          seq.patterns[0].length = std::clamp(in.value("length", 16), 1, kSequenceSteps);
          readSteps(in["steps"], seq.patterns[0]);
        }
      }

      if (data.count("midi_map") > 0 && data["midi_map"].is_array()) {
        for (const json& mapping : data["midi_map"]) {
          MidiMapping entry;
          entry.cc = mapping.value("cc", -1);
          entry.target = mapping.value("target", std::string());
          if (entry.cc >= 0 && entry.cc < 128 && !entry.target.empty())
            result.midi_map.push_back(entry);
        }
      }

      if (!validate(result, error))
        return false;
      patch = std::move(result);
      return true;
    }
    catch (const std::exception& e) {
      return fail(error, std::string("malformed patch: ") + e.what());
    }
  }

  // ---------------------------------------------------------------- validation

  bool validate(const Patch& patch, std::string* error) {
    std::set<std::string> ids;
    std::map<std::string, const Module*> modules;
    for (const Module* module : patch.allModules()) {
      if (module->id.empty())
        return fail(error, "module without an id");
      if (!ids.insert(module->id).second)
        return fail(error, "duplicate id " + module->id);
      if (graph::findNodeType(module->type) == nullptr)
        return fail(error, "unknown module type " + module->type);
      modules[module->id] = module;
    }
    for (const Routing& routing : patch.routings) {
      if (!ids.insert(routing.id).second)
        return fail(error, "duplicate id " + routing.id);
    }

    auto typeOf = [&](const std::string& id) -> const graph::NodeType* {
      auto found = modules.find(id);
      return found == modules.end() ? nullptr : graph::findNodeType(found->second->type);
    };

    // Containers hold the right kinds of module.
    if (patch.voice.pitch.id != kVoiceId || patch.voice.pitch.type != "voice.pitch")
      return fail(error, "the voice module must be voice.pitch with id \"voice\"");
    if (patch.master.fader.id != kMasterId || patch.master.fader.type != "fx.gain")
      return fail(error, "the master fader must be fx.gain with id \"master\"");
    if (patch.effect) {
      if (patch.input.id != kInputId || patch.input.type != "fx.input")
        return fail(error, "an effect patch's input must be fx.input with id \"input\"");
      if (patch.mix.id != kMixId || patch.mix.type != "fx.mix")
        return fail(error, "an effect patch's mix must be fx.mix with id \"mix\"");
      if (!patch.chains.empty())
        return fail(error, "an effect patch has no generators");
      if (static_cast<int>(patch.lanes.size()) > kMaxEffectLanes)
        return fail(error, "an effect patch has at most " + std::to_string(kMaxEffectLanes) + " lanes");
      for (const Module& modulator : patch.modulators) {
        const graph::NodeType* type = graph::findNodeType(modulator.type);
        if (type && type->polyphony == graph::Polyphony::kPoly)
          return fail(error, modulator.id + " needs notes, which an effect patch has none of");
      }
    }
    std::set<std::string> lane_ids;
    for (const Lane& lane : patch.lanes) {
      if (lane.fader.id != lane.id || lane.fader.type != "fx.gain")
        return fail(error, "lane " + lane.id + " needs an fx.gain fader with the lane's id");
      if (patch.effect && (lane.send.id != sendId(lane.id) || lane.send.type != "fx.gain"))
        return fail(error, "lane " + lane.id + " needs an fx.gain send");
      lane_ids.insert(lane.id);
      for (const Module& effect : lane.effects) {
        const graph::NodeType* type = typeOf(effect.id);
        if (type->polyphony != graph::Polyphony::kMono || type->num_audio_inputs == 0)
          return fail(error, effect.id + " cannot be a lane effect");
      }
    }
    for (const Module& effect : patch.master.effects) {
      const graph::NodeType* type = typeOf(effect.id);
      if (type->polyphony != graph::Polyphony::kMono || type->num_audio_inputs == 0)
        return fail(error, effect.id + " cannot be a master effect");
    }
    for (const Chain& chain : patch.chains) {
      if (chain.output.id != chain.id || chain.output.type != "mix.gain")
        return fail(error, "chain " + chain.id + " needs a mix.gain output with the chain's id");
      if (chain.envelope.id != ampId(chain.id) || chain.envelope.type != "mix.amp")
        return fail(error, "chain " + chain.id + " needs its mix.amp envelope");
      if (chain.sources.size() > kMaxChainSources)
        return fail(error, "chain " + chain.id + " has more than 8 sources");
      for (const Module& source : chain.sources) {
        if (source.type.rfind("gen.", 0) != 0 || !graph::findNodeType(source.type))
          return fail(error, source.id + " is not a generator");
        for (const std::string* fm : { &source.fm_a, &source.fm_b, &source.fm_sample }) {
          if (fm->empty())
            continue;
          const Module* fm_source = patch.findModule(*fm);
          if (!fm_source || fm_source->type.rfind("gen.", 0) != 0)
            return fail(error, source.id + " has an FM source that is not a generator: " + *fm);
        }
        if (static_cast<int>(source.drives.size()) > kMaxModuleDrives)
          return fail(error, source.id + " is driven by more than 4 generators");
        for (const Drive& drive : source.drives) {
          const Module* driver = patch.findModule(drive.source);
          if (!driver || driver->type.rfind("gen.", 0) != 0 || driver->id == source.id)
            return fail(error, source.id + " is driven by something that is not another generator: " + drive.source);
          if (drive.target < 0 || drive.target > 2 || !(graph::driveTargets(source.type) & (1u << drive.target)))
            return fail(error, source.id + " cannot be driven that way");
        }
      }
      for (const Module& insert : chain.inserts) {
        const graph::NodeType* type = typeOf(insert.id);
        if (type->polyphony != graph::Polyphony::kPoly || type->num_audio_inputs == 0 || type->num_audio_outputs == 0)
          return fail(error, insert.id + " cannot be a generator insert");
      }
      for (const std::string& lane : chain.lanes) {
        if (lane != kMasterId && !lane_ids.count(lane))
          return fail(error, "chain " + chain.id + " sends to unknown lane " + lane);
      }
      for (const std::string& input : chain.inputs) {
        if (input == chain.id || !patch.findChain(input))
          return fail(error, "chain " + chain.id + " takes input from unknown chain " + input);
      }
    }
    // Chain inputs form no cycle.
    for (const Chain& chain : patch.chains) {
      std::vector<std::string> pending = chain.inputs;
      std::set<std::string> seen;
      while (!pending.empty()) {
        std::string next = pending.back();
        pending.pop_back();
        if (next == chain.id)
          return fail(error, "chain inputs loop through " + chain.id);
        if (!seen.insert(next).second)
          continue;
        if (const Chain* other = patch.findChain(next))
          pending.insert(pending.end(), other->inputs.begin(), other->inputs.end());
      }
    }
    for (const Module& modulator : patch.modulators) {
      const graph::NodeType* type = typeOf(modulator.id);
      if (type->num_mod_outputs == 0)
        return fail(error, modulator.id + " is not a modulator");
    }

    // Lane outputs form no cycle.
    for (const Lane& lane : patch.lanes) {
      std::set<std::string> seen = { lane.id };
      std::string next = lane.output;
      while (next != kMasterId) {
        if (!lane_ids.count(next))
          return fail(error, "lane " + lane.id + " outputs to unknown lane " + next);
        if (!seen.insert(next).second)
          return fail(error, "lane outputs loop through " + next);
        for (const Lane& other : patch.lanes) {
          if (other.id == next) {
            next = other.output;
            break;
          }
        }
      }
    }

    // Routings point at things that exist.
    std::set<std::string> routing_ids;
    for (const Routing& routing : patch.routings)
      routing_ids.insert(routing.id);
    for (const Routing& routing : patch.routings) {
      if (!isVoiceSource(routing.source)) {
        const graph::NodeType* type = typeOf(routing.source);
        if (!type || type->num_mod_outputs == 0)
          return fail(error, "routing " + routing.id + " has an unknown source " + routing.source);
      }
      size_t dot = routing.target.rfind('.');
      if (dot == std::string::npos)
        return fail(error, "routing " + routing.id + " target needs <id>.<param>");
      std::string target_id = routing.target.substr(0, dot);
      std::string param = routing.target.substr(dot + 1);
      if (routing_ids.count(target_id)) {
        if (param != "amount" || target_id == routing.id)
          return fail(error, "routing " + routing.id + " can only target another routing's amount");
        continue;
      }
      const graph::NodeType* type = typeOf(target_id);
      if (!type)
        return fail(error, "routing " + routing.id + " targets unknown module " + target_id);
      bool found = false;
      for (const graph::ParamSpec& spec : type->params)
        found = found || spec.name == param;
      if (!found)
        return fail(error, "routing " + routing.id + " targets unknown parameter " + routing.target);
    }
    return true;
  }
} // namespace modulith::patch
