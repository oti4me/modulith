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

#include "patch_builder.h"
#include "preset_library.h"

#include "shape_library.h"

#include "line_generator.h"
#include "node_library.h"
#include "sample_source.h"
#include "multisample.h"
#include "simple_generators.h"
#include "fm6_generator.h"
#include "fm6_voice.h"
#include "tuning.h"
#include "wavetable_creator.h"

#include <set>
#include <optional>
#include <map>
#include <functional>

namespace modulith::patch {
  namespace {
    graph::VoiceSource voiceSourceFor(const std::string& name) {
      static const std::unordered_map<std::string, graph::VoiceSource> sources = {
        { "voice.velocity", graph::VoiceSource::kVelocity },
        { "voice.note", graph::VoiceSource::kNote },
        { "voice.note_in_octave", graph::VoiceSource::kNoteInOctave },
        { "voice.lift", graph::VoiceSource::kLift },
        { "voice.aftertouch", graph::VoiceSource::kAftertouch },
        { "voice.slide", graph::VoiceSource::kSlide },
        { "voice.mod_wheel", graph::VoiceSource::kModWheel },
        { "voice.pitch_wheel", graph::VoiceSource::kPitchWheel },
        { "voice.random", graph::VoiceSource::kRandom },
        { "voice.expression", graph::VoiceSource::kExpression },
        { "voice.breath", graph::VoiceSource::kBreath },
      };
      auto found = sources.find(name);
      return found == sources.end() ? graph::VoiceSource::kNone : found->second;
    }

    std::string busOf(const std::string& target) {
      return target + ".in";
    }
  } // namespace

  PatchBuilder::PatchBuilder(graph::GraphEngine& engine) : engine_(engine) { }

  PatchBuilder::~PatchBuilder() {
    engine_.voices().setTuning(nullptr);
  }

  graph::Node* PatchBuilder::node(const std::string& module_id) const {
    auto found = nodes_.find(module_id);
    return found == nodes_.end() ? nullptr : found->second->node.get();
  }

  std::shared_ptr<graph::Node> PatchBuilder::nodeHandle(const std::string& module_id) const {
    auto found = nodes_.find(module_id);
    return found == nodes_.end() ? nullptr : found->second->node;
  }

  graph::Routing* PatchBuilder::routing(const std::string& routing_id) const {
    auto found = routings_.find(routing_id);
    return found == routings_.end() ? nullptr : found->second.get();
  }

  WavetableCreator* PatchBuilder::wavetableCreator(const std::string& oscillator_id) const {
    auto found = nodes_.find(oscillator_id);
    return found == nodes_.end() ? nullptr : found->second->wavetable.get();
  }

  std::shared_ptr<graph::Node> PatchBuilder::internalNode(const std::string& id, const graph::NodeType& type) {
    std::shared_ptr<graph::Node>& node = internal_[id];
    if (!node) {
      node = graph::createNode(type, id);
      node->prepare(engine_.prepareInfo());
    }
    return node;
  }

  void PatchBuilder::applyDrives(const Module& module) {
    auto found = internal_.find(module.id + ".drive");
    if (found == internal_.end() || !found->second)
      return;
    graph::DriveRow rows[graph::kMaxDrives];
    int count = std::min<int>(graph::kMaxDrives, static_cast<int>(module.drives.size()));
    for (int i = 0; i < count; ++i) {
      rows[i].target = module.drives[static_cast<size_t>(i)].target;
      rows[i].amount = module.drives[static_cast<size_t>(i)].amount;
    }
    graph::setDriveRows(*found->second, rows, count);
  }

  PatchBuilder::Entry& PatchBuilder::ensureNode(const Module& module) {
    auto found = nodes_.find(module.id);
    // Types whose audio is replaced whole: a new one gets a new node.
    bool plays_sample = module.type == "gen.sampler" || module.type == "gen.grain" || module.type == "gen.spectral" ||
        module.type == "gen.multi";
    bool sample_changed = found != nodes_.end() && plays_sample && found->second->state_applied &&
        found->second->applied_state != module.state;
    if (found != nodes_.end() && found->second->type == module.type && !sample_changed)
      return *found->second;

    // New module, a changed type, or a new sample (a fresh node crossfades in, so the old one
    // can keep reading its sample until it is gone).
    const graph::NodeType* type = graph::findNodeType(module.type);
    auto entry = std::make_unique<Entry>();
    entry->type = module.type;
    entry->node = graph::createNode(*type, module.id);
    entry->node->prepare(engine_.prepareInfo());
    if (module.type == "gen.wavetable")
      entry->wavetable = std::make_unique<WavetableCreator>(graph::nodeWavetable(*entry->node));
    else if (Wavetable* table = graph::nodeEffectTable(*entry->node))
      entry->wavetable = std::make_unique<WavetableCreator>(table);
    Entry& result = *entry;
    nodes_[module.id] = std::move(entry);
    return result;
  }

  void PatchBuilder::applyState(const Module& module, Entry& entry) {
    if (entry.state_applied && entry.applied_state == module.state)
      return;
    graph::Node& node = *entry.node;
    if (module.type == "gen.wavetable") {
      if (module.state.is_null())
        entry.wavetable->init();
      else
        entry.wavetable->jsonToState(module.state);
      entry.wavetable->render();
    }
    else if (entry.wavetable) {
      // A table effect: its table, or (none chosen) our default curves or responses.
      LibraryKind kind = module.type.find("tablefilter") != std::string::npos ? LibraryKind::kFilters : LibraryKind::kCurves;
      std::optional<json> state = module.state.is_null() ? factoryTableState(kind, defaultTableId(kind)) : std::optional<json>(module.state);
      if (state && WavetableCreator::isValidJson(*state))
        entry.wavetable->jsonToState(*state);
      else
        entry.wavetable->init();
      entry.wavetable->render();
      graph::effectTableChanged(node);
    }
    else if (::LineGenerator* shape = graph::nodeLfoShape(node)) {
      if (module.state.is_null())
        shape->initTriangle();
      else
        shape->jsonToState(module.state);
      shape->render();
    }
    else if (module.type == "gen.multi") {
      // {"sfz": path}: the instrument is read from disk (once: see loadSfz's cache).
      std::shared_ptr<const MultisampleData> instrument;
      if (module.state.is_object() && module.state.count("sfz") > 0 && module.state["sfz"].is_string()) {
        // A relative path is under the Multisamples folder (how factory presets name theirs).
        juce::String path(module.state["sfz"].get<std::string>());
        juce::File file = juce::File::isAbsolutePath(path)
            ? juce::File(path)
            : PresetLibrary::defaultRoot().getSiblingFile("Multisamples").getChildFile(path);
        instrument = loadSfz(file);
      }
      graph::setNodeMultisample(node, instrument);
    }
    else if (Sample* sample = graph::nodeSample(node)) {
      if (!module.state.is_null())
        sample->jsonToState(module.state);
      // The granular generator's further samples: {"more": [sample or null, ...]}.
      unsigned filled = 1u;
      if (module.state.is_object() && module.state.count("more") > 0 && module.state["more"].is_array()) {
        int slot = 1;
        for (const json& extra : module.state["more"]) {
          Sample* into = graph::nodeSampleSlotForLoading(node, slot);
          if (into && extra.is_object() && extra.count("samples") > 0) {
            into->jsonToState(extra);
            filled |= 1u << slot;
          }
          slot++;
        }
      }
      graph::setNodeSampleSlots(node, filled);
      graph::analyseSpectral(node);
    }
    else if (std::shared_ptr<Fm6Patch> voice = graph::nodeFm6Patch(node)) {
      // {"voice": [156 values]}: the six-operator patch (the init voice when there is none).
      voice->set(fm6VoiceFromState(module.state).data());
    }
    else if (PartialSets* sets = graph::nodePartials(node)) {
      // {"a": [...], "b": [...]}: the two drawn sets; anything missing keeps its default.
      sets->reset();
      if (module.state.is_object()) {
        for (const char* key : { "a", "b" }) {
          if (module.state.count(key) == 0 || !module.state[key].is_array())
            continue;
          std::atomic<mono_float>* levels = key[0] == 'a' ? sets->a : sets->b;
          int k = 0;
          for (const json& value : module.state[key]) {
            if (k >= PartialSets::kSize)
              break;
            levels[k++].store(value.is_number() ? std::clamp(value.get<float>(), 0.0f, 1.0f) : 0.0f,
                              std::memory_order_relaxed);
          }
          for (; k < PartialSets::kSize; ++k)
            levels[k].store(0.0f, std::memory_order_relaxed);
        }
      }
    }
    entry.applied_state = module.state;
    entry.state_applied = true;
  }

  void PatchBuilder::applyParams(const Module& module, graph::Node& node) {
    for (int i = 0; i < node.numParams(); ++i) {
      const graph::ParamSpec& spec = node.type().params[i];
      auto value = module.params.find(spec.name);
      node.param(i).set(value == module.params.end() ? spec.default_value : value->second);
    }
  }

  std::shared_ptr<graph::Routing> PatchBuilder::ensureRouting(const Routing& routing) {
    std::shared_ptr<graph::Routing>& slot = routings_[routing.id];
    if (!slot)
      slot = std::make_shared<graph::Routing>(routing.id);
    updateRouting(routing);
    return slot;
  }

  bool PatchBuilder::updateRouting(const Routing& routing) {
    graph::Routing* target = this->routing(routing.id);
    if (!target)
      return false;
    target->amount().set(routing.amount);
    target->power().set(routing.power);
    target->setBipolar(routing.bipolar);
    target->setStereo(routing.stereo);
    target->setBypass(routing.bypass);
    if (routing.map.is_null())
      target->map()->initLinear();
    else
      target->map()->jsonToState(routing.map);
    target->map()->render();
    return true;
  }

  bool PatchBuilder::setParam(const std::string& module_id, const std::string& param, float value) {
    graph::Node* target = node(module_id);
    if (!target)
      return false;
    int index = target->findParam(param);
    if (index < 0)
      return false;
    target->param(index).set(value);
    return true;
  }

  void PatchBuilder::applyVoiceSettings(const VoiceSettings& voice) {
    engine_.setPolyphony(voice.polyphony);
    engine_.setLegato(voice.legato);
    engine_.setVoicePriority(voice.priority);
    engine_.setVoiceOverride(voice.override_mode);
    engine_.setVelocityTrack(voice.velocity_track);

    if (voice.tuning == tuning_state_)
      return;
    tuning_state_ = voice.tuning;
    std::unique_ptr<Tuning> tuning;
    if (!voice.tuning.is_null()) {
      tuning = std::make_unique<Tuning>();
      try {
        tuning->jsonToState(voice.tuning);
      } catch (const std::exception&) {
        tuning = nullptr;
      }
      if (tuning && tuning->isDefault())
        tuning = nullptr;
    }
    engine_.voices().setTuning(tuning.get());
    if (tuning_)
      retired_tunings_.push_back({ std::move(tuning_), Time::getMillisecondCounter() });
    tuning_ = std::move(tuning);
  }

  bool PatchBuilder::applyModuleState(const Module& module) {
    auto found = nodes_.find(module.id);
    if (found == nodes_.end())
      return false;
    applyState(module, *found->second);
    return true;
  }

  bool PatchBuilder::needsReprepare(const Patch& patch) const {
    return engine_.requestedOversample() != (patch.effect ? 1 : patch.voice.oversampling);
  }

  std::string PatchBuilder::build(const Patch& patch) {
    std::string error;
    if (!validate(patch, &error))
      return error;

    // ---- Nodes ----
    std::set<std::string> live;
    for (const Module* module : patch.allModules()) {
      Entry& entry = ensureNode(*module);
      applyState(*module, entry);
      applyParams(*module, *entry.node);
      live.insert(module->id);
    }
    for (auto it = nodes_.begin(); it != nodes_.end();) {
      if (live.count(it->first))
        ++it;
      else
        it = nodes_.erase(it);
    }
    auto enabled = [&](const std::string& id) {
      const Module* module = patch.findModule(id);
      return module && module->enabled;
    };

    graph::GraphSpec spec;
    auto add = [&](const Module& module, std::vector<graph::GraphSpec::Source> inputs = {},
                   std::vector<graph::GraphSpec::Send> sends = {}) {
      graph::GraphSpec::NodeEntry entry;
      entry.node = nodes_.at(module.id)->node;
      entry.inputs = std::move(inputs);
      entry.sends = std::move(sends);
      spec.nodes.push_back(std::move(entry));
    };

    // ---- Buses ----
    for (const Lane& lane : patch.lanes)
      spec.buses.push_back(busOf(lane.id));
    spec.buses.push_back(busOf(kMasterId));
    spec.buses.push_back("out");
    spec.output_bus = "out";

    // ---- Voice, macros, modulators ----
    add(patch.voice.pitch);
    for (const Module& macro : patch.macros)
      add(macro);
    for (const Module& modulator : patch.modulators) {
      if (!modulator.enabled)
        continue;
      const graph::NodeType& type = nodes_.at(modulator.id)->node->type();
      if (type.num_audio_inputs > 0 && type.polyphony == graph::Polyphony::kPoly)
        add(modulator, { { kVoiceId } });
      else
        add(modulator);
    }

    // ---- Generator chains ----
    // Sources first; then each chain's signal before its inserts: its one source, or a sum
    // of its sources and of the chains it takes input from.
    std::set<std::string> used_internal;
    std::map<std::string, std::vector<std::string>> chain_sources;
    // A level-driven source's signal comes from its ring stage instead.
    std::map<std::string, graph::GraphSpec::Source> levelled;
    for (const Chain& chain : patch.chains) {
      std::vector<std::string>& sources = chain_sources[chain.id];
      for (const Module& source : chain.sources) {
        if (!source.enabled)
          continue;
        auto fm = [&](const std::string& id) -> graph::GraphSpec::Source {
          if (id.empty() || !enabled(id))
            return {};
          return { id, graph::kGeneratorRaw };
        };
        // What drives it: a mixer of the driving generators' raw outputs feeds its phase and
        // pitch inputs, and a ring stage after it applies the level.
        graph::GraphSpec::Source phase_drive, pitch_drive;
        bool level_driven = false;
        std::vector<graph::GraphSpec::Source> drivers;
        for (const Drive& drive : source.drives) {
          drivers.push_back(enabled(drive.source) ? graph::GraphSpec::Source{ drive.source, graph::kGeneratorRaw }
                                                  : graph::GraphSpec::Source{});
          level_driven = level_driven || (drive.target == graph::kDriveLevel && enabled(drive.source));
        }
        std::string drive_id = source.id + ".drive";
        if (!drivers.empty()) {
          graph::GraphSpec::NodeEntry entry;
          entry.node = internalNode(drive_id, graph::driveType());
          used_internal.insert(drive_id);
          entry.inputs = drivers;
          spec.nodes.push_back(std::move(entry));
          applyDrives(source);
          phase_drive = { drive_id, graph::kDrivePhase };
          pitch_drive = { drive_id, graph::kDrivePitch };
        }
        if (source.type == "gen.wavetable")
          add(source, { { kVoiceId }, fm(source.fm_a), fm(source.fm_b), fm(source.fm_sample), phase_drive, pitch_drive });
        else
          add(source, { { kVoiceId }, {}, {}, {}, phase_drive, pitch_drive });
        if (level_driven) {
          std::string ring_id = source.id + ".ring";
          graph::GraphSpec::NodeEntry entry;
          entry.node = internalNode(ring_id, graph::ringType());
          used_internal.insert(ring_id);
          entry.inputs = { { source.id, graph::kGeneratorLevelled }, { drive_id, graph::kDriveLevel } };
          spec.nodes.push_back(std::move(entry));
          levelled[source.id] = { ring_id, 0 };
        }
        sources.push_back(source.id);
      }
    }

    std::map<std::string, std::optional<graph::GraphSpec::Source>> pre_inserts;
    std::function<std::optional<graph::GraphSpec::Source>(const Chain&)> preInserts =
        [&](const Chain& chain) -> std::optional<graph::GraphSpec::Source> {
      auto known = pre_inserts.find(chain.id);
      if (known != pre_inserts.end())
        return known->second;
      pre_inserts[chain.id] = std::nullopt; // validate() rules out input loops
      std::vector<graph::GraphSpec::Source> parts;
      for (const std::string& source : chain_sources[chain.id]) {
        auto ring = levelled.find(source);
        parts.push_back(ring != levelled.end() ? ring->second
                                               : graph::GraphSpec::Source{ source, graph::kGeneratorLevelled });
      }
      for (const std::string& input : chain.inputs) {
        if (const Chain* other = patch.findChain(input)) {
          if (auto part = preInserts(*other))
            parts.push_back(*part);
        }
      }
      std::optional<graph::GraphSpec::Source> result;
      if (parts.size() == 1)
        result = parts[0];
      else if (parts.size() > 1) {
        std::string sum_id = chain.id + ".sum";
        std::shared_ptr<graph::Node> sum = internalNode(sum_id, graph::sumType());
        used_internal.insert(sum_id);
        graph::GraphSpec::NodeEntry entry;
        entry.node = sum;
        int limit = sum->numAudioInputs();
        for (int i = 0; i < static_cast<int>(parts.size()) && i < limit; ++i)
          entry.inputs.push_back(parts[i]);
        spec.nodes.push_back(std::move(entry));
        result = graph::GraphSpec::Source{ sum_id, 0 };
      }
      pre_inserts[chain.id] = result;
      return result;
    };

    for (const Chain& chain : patch.chains) {
      std::optional<graph::GraphSpec::Source> start = preInserts(chain);
      if (!start)
        continue;
      graph::GraphSpec::Source previous = *start;
      for (const Module& insert : chain.inserts) {
        if (!insert.enabled)
          continue;
        const graph::NodeType& type = nodes_.at(insert.id)->node->type();
        if (type.num_audio_inputs > 1)
          add(insert, { previous, { kVoiceId } });
        else
          add(insert, { previous });
        previous = { insert.id, 0 };
      }

      // The generator's own envelope, when it is on: after the inserts, before the level.
      if (chain.envelope.enabled) {
        add(chain.envelope, { previous });
        previous = { chain.envelope.id, 0 };
      }

      std::vector<graph::GraphSpec::Send> sends;
      for (const std::string& lane : chain.lanes)
        sends.push_back({ 0, busOf(lane) });
      add(chain.output, { previous }, sends);
    }
    for (auto it = internal_.begin(); it != internal_.end();) {
      if (used_internal.count(it->first))
        ++it;
      else
        it = internal_.erase(it);
    }

    // ---- Lanes and master ----
    auto addEffects = [&](const std::vector<Module>& effects, const std::string& bus) {
      graph::GraphSpec::Source previous = { "", 0, bus };
      for (const Module& effect : effects) {
        if (!effect.enabled)
          continue;
        add(effect, { previous });
        previous = { effect.id };
      }
      return previous;
    };
    // An effect patch: the plugin's input into each lane through its send.
    if (patch.effect) {
      add(patch.input, {});
      for (const Lane& lane : patch.lanes)
        add(lane.send, { { kInputId, 0 } }, { { 0, busOf(lane.id) } });
    }
    for (const Lane& lane : patch.lanes) {
      graph::GraphSpec::Source last = addEffects(lane.effects, busOf(lane.id));
      add(lane.fader, { last }, { { 0, busOf(lane.output) } });
    }
    graph::GraphSpec::Source master_last = addEffects(patch.master.effects, busOf(kMasterId));
    if (patch.effect) {
      // The master into the dry/wet mix, the dry input as late as the lanes make it.
      add(patch.master.fader, { master_last });
      add(patch.mix, { { kMasterId, 0 }, { kInputId, 0 } }, { { 0, "out" } });
      double rate = static_cast<double>(engine_.prepareInfo().sample_rate);
      graph::setDryDelay(*nodes_.at(kMixId)->node, static_cast<int>(std::lround(outputLatencyMs(patch, rate) * 0.001 * rate)));
    }
    else
      add(patch.master.fader, { master_last }, { { 0, "out" } });

    // ---- Routings ----
    std::set<std::string> live_routings;
    std::set<std::string> routing_ids;
    for (const Routing& routing : patch.routings)
      routing_ids.insert(routing.id);
    std::set<std::string> in_graph;
    for (const auto& entry : spec.nodes)
      in_graph.insert(entry.node->id());

    // A routing is kept when both its ends are in the graph (bypassed modules drop theirs).
    std::function<bool(const Routing&, int)> resolvable = [&](const Routing& routing, int depth) -> bool {
      if (depth > static_cast<int>(patch.routings.size()))
        return false;
      bool source_ok = voiceSourceFor(routing.source) != graph::VoiceSource::kNone || in_graph.count(routing.source);
      std::string target_id = routing.target.substr(0, routing.target.rfind('.'));
      if (routing_ids.count(target_id)) {
        for (const Routing& other : patch.routings) {
          if (other.id == target_id)
            return source_ok && resolvable(other, depth + 1);
        }
        return false;
      }
      return source_ok && in_graph.count(target_id);
    };

    for (const Routing& routing : patch.routings) {
      if (!resolvable(routing, 0))
        continue;
      graph::GraphSpec::RoutingEntry entry;
      entry.routing = ensureRouting(routing);
      graph::VoiceSource voice_source = voiceSourceFor(routing.source);
      if (voice_source != graph::VoiceSource::kNone)
        entry.voice_source = voice_source;
      else
        entry.source_node = routing.source;
      size_t dot = routing.target.rfind('.');
      std::string target_id = routing.target.substr(0, dot);
      if (routing_ids.count(target_id))
        entry.target_routing = target_id;
      else {
        entry.target_node = target_id;
        entry.target_param = routing.target.substr(dot + 1);
      }
      spec.routings.push_back(std::move(entry));
      live_routings.insert(routing.id);
    }
    for (auto it = routings_.begin(); it != routings_.end();) {
      if (live_routings.count(it->first))
        ++it;
      else
        it = routings_.erase(it);
    }

    // ---- Compile and publish ----
    applyVoiceSettings(patch.voice);
    graph::CompileResult result = graph::compileProgram(spec, engine_.latestProgram(), engine_.voiceSignals());
    if (!result.program)
      return result.error;
    engine_.publish(std::move(result.program));
    last_spec_ = std::move(spec);
    has_spec_ = true;
    return "";
  }

  void PatchBuilder::idle() {
    if (has_spec_ && engine_.needsCleanup()) {
      graph::CompileResult result = graph::compileProgram(last_spec_, engine_.latestProgram(), engine_.voiceSignals());
      if (result.program)
        engine_.publish(std::move(result.program));
    }
    engine_.collectGarbage();
    uint32_t now = Time::getMillisecondCounter();
    retired_tunings_.erase(std::remove_if(retired_tunings_.begin(), retired_tunings_.end(),
                                          [now](const RetiredTuning& retired) { return now - retired.time_ms > 1000; }),
                           retired_tunings_.end());
  }

  std::string PatchBuilder::reprepare(const Patch& patch) {
    // An effect patch runs at the host's rate: its input arrives at it.
    engine_.setOversample(patch.effect ? 1 : patch.voice.oversampling);
    graph::PrepareInfo info = engine_.prepareInfo();
    for (auto& [id, entry] : nodes_)
      entry->node->prepare(info);
    for (auto& [id, sum] : internal_)
      sum->prepare(info);
    return build(patch);
  }
} // namespace modulith::patch
