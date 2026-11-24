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

#include "patch_editor.h"

#include "node_library.h"

#include <algorithm>
#include <set>

namespace modulith::patch {
  namespace {
    template <typename T>
    void insertAt(std::vector<T>& list, T item, int index) {
      if (index < 0 || index > static_cast<int>(list.size()))
        list.push_back(std::move(item));
      else
        list.insert(list.begin() + index, std::move(item));
    }

    // Finds the list holding a module (sources, inserts, effects or modulators).
    std::vector<Module>* listOf(Patch& patch, const std::string& id, int* index) {
      auto search = [&](std::vector<Module>& list) -> bool {
        for (size_t i = 0; i < list.size(); ++i) {
          if (list[i].id == id) {
            *index = static_cast<int>(i);
            return true;
          }
        }
        return false;
      };
      for (Chain& chain : patch.chains) {
        if (search(chain.sources))
          return &chain.sources;
        if (search(chain.inserts))
          return &chain.inserts;
      }
      for (Lane& lane : patch.lanes) {
        if (search(lane.effects))
          return &lane.effects;
      }
      if (search(patch.master.effects))
        return &patch.master.effects;
      if (search(patch.modulators))
        return &patch.modulators;
      return nullptr;
    }

    bool isGenerator(const std::string& type) {
      return type.rfind("gen.", 0) == 0 && graph::findNodeType(type) != nullptr;
    }
  } // namespace

  PatchEditor::PatchEditor(PatchBuilder& builder) : builder_(builder), patch_(initPatch()) { }

  bool PatchEditor::fail(std::string message) {
    error_ = std::move(message);
    return false;
  }

  bool PatchEditor::load(const Patch& given) {
    // A synth patch opened in the effect plugin (or the other way round) is made to fit.
    Patch patch = convertPatch(given, effect_);
    if (patch.effect != given.effect)
      prune(patch);
    std::string error = builder_.build(patch);
    if (!error.empty())
      return fail(error);
    patch_ = patch;
    undo_.clear();
    redo_.clear();
    error_.clear();
    revision_++;
    return true;
  }

  bool PatchEditor::loadJson(const json& data) {
    Patch patch;
    std::string error;
    if (!fromJson(data, patch, &error))
      return fail(error);
    return load(patch);
  }

  bool PatchEditor::loadPresetJson(const json& data) {
    Patch patch;
    std::string error;
    if (!fromJson(data, patch, &error))
      return fail(error);
    if (patch_.sequencer.enabled)
      patch.sequencer = patch_.sequencer;
    return load(patch);
  }

  bool PatchEditor::commit(Patch next) {
    prune(next);
    std::string error = builder_.build(next);
    if (!error.empty()) {
      // Put the engine back on the current patch's graph.
      builder_.build(patch_);
      return fail(error);
    }
    undo_.push_back(std::move(patch_));
    if (static_cast<int>(undo_.size()) > kMaxUndoSteps)
      undo_.pop_front();
    redo_.clear();
    patch_ = std::move(next);
    error_.clear();
    revision_++;
    return true;
  }

  void PatchEditor::recordValueEdit() {
    revision_++;
    if (in_gesture_) {
      if (gesture_recorded_)
        return;
      gesture_recorded_ = true;
    }
    undo_.push_back(patch_);
    if (static_cast<int>(undo_.size()) > kMaxUndoSteps)
      undo_.pop_front();
    redo_.clear();
  }

  void PatchEditor::prune(Patch& patch) {
    std::set<std::string> modules;
    for (const Module* module : patch.allModules())
      modules.insert(module->id);

    for (Chain& chain : patch.chains) {
      for (Module& source : chain.sources) {
        for (std::string* fm : { &source.fm_a, &source.fm_b, &source.fm_sample }) {
          if (!fm->empty() && !modules.count(*fm))
            fm->clear();
        }
        std::erase_if(source.drives, [&](const Drive& drive) { return !modules.count(drive.source); });
      }
      std::vector<std::string> lanes;
      for (const std::string& lane : chain.lanes) {
        if (lane == kMasterId || patch.findLane(lane))
          lanes.push_back(lane);
      }
      chain.lanes = lanes;
      std::vector<std::string> inputs;
      for (const std::string& input : chain.inputs) {
        if (input != chain.id && patch.findChain(input))
          inputs.push_back(input);
      }
      chain.inputs = inputs;
    }
    for (Lane& lane : patch.lanes) {
      if (lane.output != kMasterId && !patch.findLane(lane.output))
        lane.output = kMasterId;
    }

    // Routings whose ends are gone, repeated until routing-to-routing chains settle.
    for (bool changed = true; changed;) {
      changed = false;
      std::set<std::string> routing_ids;
      for (const Routing& routing : patch.routings)
        routing_ids.insert(routing.id);
      auto keep = [&](const Routing& routing) {
        bool source_ok = routing.source.rfind(kVoiceSourcePrefix, 0) == 0 || modules.count(routing.source);
        std::string target_id = routing.target.substr(0, routing.target.rfind('.'));
        return source_ok && (modules.count(target_id) || routing_ids.count(target_id));
      };
      size_t before = patch.routings.size();
      patch.routings.erase(std::remove_if(patch.routings.begin(), patch.routings.end(),
                                          [&](const Routing& routing) { return !keep(routing); }),
                           patch.routings.end());
      changed = patch.routings.size() != before;
    }

    for (std::string& slot : patch.automation_slots) {
      if (slot.empty())
        continue;
      std::string id = slot.substr(0, slot.rfind('.'));
      if (!modules.count(id) && !patch.findRouting(id))
        slot.clear();
    }
    patch.midi_map.erase(std::remove_if(patch.midi_map.begin(), patch.midi_map.end(),
                                        [&](const MidiMapping& mapping) {
                                          return !modules.count(mapping.target.substr(0, mapping.target.rfind('.')));
                                        }),
                         patch.midi_map.end());
  }

  // ---------------------------------------------------------------- additions

  std::string PatchEditor::addChain(const std::string& source_type) {
    if (!isGenerator(source_type))
      return fail("not a generator: " + source_type), "";
    Patch next = patch_;
    Chain chain;
    chain.id = next.newId("chain");
    chain.name = "Generator " + std::to_string(next.chains.size() + 1);
    chain.sources.push_back(makeModule(next, source_type));
    chain.output.id = chain.id;
    chain.output.type = "mix.gain";
    chain.output.name = chain.name;
    chain.envelope = makeAmp(chain.id, chain.name);
    chain.lanes = { next.lanes.empty() ? std::string(kMasterId) : next.lanes.front().id };
    std::string id = chain.id;
    // Wired as the first generator of a new patch is: the level at zero, opened by the
    // patch's first envelope. With no envelope to take it from, the level stays up.
    for (const Module& modulator : next.modulators) {
      if (modulator.type != "mod.envelope")
        continue;
      chain.output.params["gain"] = 0.0f;
      Routing amp;
      amp.id = next.newId("r");
      amp.source = modulator.id;
      amp.target = id + ".gain";
      amp.amount = 0.5f;
      next.routings.push_back(amp);
      break;
    }
    next.chains.push_back(std::move(chain));
    return commit(std::move(next)) ? id : "";
  }

  std::string PatchEditor::addSource(const std::string& chain_id, const std::string& type) {
    Patch next = patch_;
    Chain* chain = next.findChain(chain_id);
    if (!chain)
      return fail("no chain " + chain_id), "";
    if (!isGenerator(type))
      return fail("not a generator: " + type), "";
    Module module = makeModule(next, type);
    std::string id = module.id;
    chain->sources.push_back(std::move(module));
    return commit(std::move(next)) ? id : "";
  }

  std::string PatchEditor::addInsert(const std::string& chain_id, const std::string& type, int index) {
    Patch next = patch_;
    Chain* chain = next.findChain(chain_id);
    if (!chain)
      return fail("no chain " + chain_id), "";
    Module module = makeModule(next, type);
    std::string id = module.id;
    insertAt(chain->inserts, std::move(module), index);
    return commit(std::move(next)) ? id : "";
  }

  std::string PatchEditor::addLane() {
    int most = patch_.effect ? kMaxEffectLanes : kMaxLanes;
    if (static_cast<int>(patch_.lanes.size()) >= most) {
      fail("a patch has at most " + std::to_string(most) + " lanes");
      return {};
    }
    Patch next = patch_;
    Lane lane;
    lane.id = next.newId("lane");
    lane.name = "Lane " + std::string(1, static_cast<char>('A' + std::min<size_t>(25, next.lanes.size())));
    lane.fader.id = lane.id;
    lane.fader.type = "fx.gain";
    lane.fader.name = lane.name;
    if (next.effect) {
      // A new lane in an effect patch takes none of the input until its send is turned up.
      lane.send.id = sendId(lane.id);
      lane.send.type = "fx.gain";
      lane.send.name = lane.name + " Send";
      lane.send.params["gain"] = 0.0f;
    }
    std::string id = lane.id;
    next.lanes.push_back(std::move(lane));
    return commit(std::move(next)) ? id : "";
  }

  std::string PatchEditor::addEffect(const std::string& container, const std::string& type, int index) {
    Patch next = patch_;
    std::vector<Module>* effects = nullptr;
    if (container == kMasterId)
      effects = &next.master.effects;
    else if (Lane* lane = next.findLane(container))
      effects = &lane->effects;
    if (!effects)
      return fail("no lane " + container), "";
    Module module = makeModule(next, type);
    std::string id = module.id;
    insertAt(*effects, std::move(module), index);
    return commit(std::move(next)) ? id : "";
  }

  std::string PatchEditor::addModulator(const std::string& type) {
    Patch next = patch_;
    Module module = makeModule(next, type);
    std::string id = module.id;
    int count = 0;
    for (const Module& modulator : next.modulators)
      count += modulator.type == type;
    module.name += " " + std::to_string(count + 1);
    next.modulators.push_back(std::move(module));
    return commit(std::move(next)) ? id : "";
  }

  std::string PatchEditor::addRouting(const std::string& source, const std::string& target, float amount) {
    Patch next = patch_;
    Routing routing;
    routing.id = next.newId("r");
    routing.source = source;
    routing.target = target;
    routing.amount = amount;
    std::string id = routing.id;
    next.routings.push_back(std::move(routing));
    return commit(std::move(next)) ? id : "";
  }

  // ---------------------------------------------------------------- removals and moves

  bool PatchEditor::removeChain(const std::string& chain_id) {
    Patch next = patch_;
    auto it = std::find_if(next.chains.begin(), next.chains.end(), [&](const Chain& c) { return c.id == chain_id; });
    if (it == next.chains.end())
      return fail("no chain " + chain_id);
    next.chains.erase(it);
    return commit(std::move(next));
  }

  bool PatchEditor::clearInserts(const std::string& chain_id) {
    Patch next = patch_;
    Chain* chain = next.findChain(chain_id);
    if (!chain)
      return fail("no chain " + chain_id);
    if (chain->inserts.empty())
      return true;
    chain->inserts.clear();
    return commit(std::move(next));
  }

  bool PatchEditor::clearChains() {
    if (patch_.chains.empty())
      return true;
    Patch next = patch_;
    next.chains.clear();
    return commit(std::move(next));
  }

  bool PatchEditor::clearModulators() {
    if (patch_.modulators.empty())
      return true;
    // The modulators of the Synth page: the sequencer's lanes are kept (they are removed on its page).
    Patch next = patch_;
    std::erase_if(next.modulators, [](const Module& modulator) { return modulator.type != "mod.steps"; });
    if (next.modulators.size() == patch_.modulators.size())
      return true;
    return commit(std::move(next));
  }

  bool PatchEditor::clearEffects(const std::string& container) {
    Patch next = patch_;
    std::vector<Module>* effects = nullptr;
    if (container == kMasterId)
      effects = &next.master.effects;
    else if (Lane* lane = next.findLane(container))
      effects = &lane->effects;
    if (!effects)
      return fail("no lane " + container);
    if (effects->empty())
      return true;
    effects->clear();
    return commit(std::move(next));
  }

  bool PatchEditor::removeLane(const std::string& lane_id) {
    Patch next = patch_;
    auto it = std::find_if(next.lanes.begin(), next.lanes.end(), [&](const Lane& l) { return l.id == lane_id; });
    if (it == next.lanes.end())
      return fail("no lane " + lane_id);
    std::string output = it->output;
    next.lanes.erase(it);
    // What fed the lane now feeds where the lane went.
    for (Chain& chain : next.chains) {
      for (std::string& lane : chain.lanes) {
        if (lane == lane_id)
          lane = output;
      }
      std::sort(chain.lanes.begin(), chain.lanes.end());
      chain.lanes.erase(std::unique(chain.lanes.begin(), chain.lanes.end()), chain.lanes.end());
    }
    for (Lane& lane : next.lanes) {
      if (lane.output == lane_id)
        lane.output = output;
    }
    return commit(std::move(next));
  }

  bool PatchEditor::removeModule(const std::string& module_id) {
    Patch next = patch_;
    int index = -1;
    std::vector<Module>* list = listOf(next, module_id, &index);
    if (!list)
      return fail(module_id + " cannot be removed");
    list->erase(list->begin() + index);
    return commit(std::move(next));
  }

  bool PatchEditor::removeRouting(const std::string& routing_id) {
    Patch next = patch_;
    auto it =
        std::find_if(next.routings.begin(), next.routings.end(), [&](const Routing& r) { return r.id == routing_id; });
    if (it == next.routings.end())
      return fail("no routing " + routing_id);
    next.routings.erase(it);
    return commit(std::move(next));
  }

  bool PatchEditor::moveModule(const std::string& module_id, const std::string& container, int index) {
    Patch next = patch_;
    int from = -1;
    std::vector<Module>* source = listOf(next, module_id, &from);
    if (!source)
      return fail(module_id + " cannot be moved");
    Module module = (*source)[from];
    bool generator = isGenerator(module.type);
    const graph::NodeType* type = graph::findNodeType(module.type);

    std::vector<Module>* target = nullptr;
    if (Chain* chain = next.findChain(container))
      target = generator ? &chain->sources : &chain->inserts;
    else if (Lane* lane = next.findLane(container))
      target = &lane->effects;
    else if (container == kMasterId)
      target = &next.master.effects;
    if (!target || !type)
      return fail("cannot move " + module_id + " to " + container);

    source->erase(source->begin() + from);
    if (source == target && index > from)
      index--;
    insertAt(*target, std::move(module), index);
    return commit(std::move(next));
  }

  bool PatchEditor::duplicateModule(const std::string& module_id) {
    Patch next = patch_;
    int index = -1;
    std::vector<Module>* list = listOf(next, module_id, &index);
    if (!list)
      return fail(module_id + " cannot be duplicated");
    Module copy = (*list)[index];
    copy.id = next.newId(idPrefixFor(copy.type));
    copy.name += " copy";
    insertAt(*list, std::move(copy), index + 1);
    return commit(std::move(next));
  }

  // ---------------------------------------------------------------- settings

  bool PatchEditor::setEnabled(const std::string& module_id, bool enabled) {
    Patch next = patch_;
    Module* module = next.findModule(module_id);
    if (!module)
      return fail("no module " + module_id);
    module->enabled = enabled;
    return commit(std::move(next));
  }

  bool PatchEditor::rename(const std::string& id, const std::string& name) {
    Patch next = patch_;
    if (Chain* chain = next.findChain(id)) {
      chain->name = name;
      chain->output.name = name;
      chain->envelope.name = name + " Amp";
    }
    else if (Lane* lane = next.findLane(id)) {
      lane->name = name;
      lane->fader.name = name;
    }
    else if (Module* module = next.findModule(id))
      module->name = name;
    else
      return fail("nothing called " + id);
    return commit(std::move(next));
  }

  bool PatchEditor::setChainLanes(const std::string& chain_id, const std::vector<std::string>& lanes) {
    Patch next = patch_;
    Chain* chain = next.findChain(chain_id);
    if (!chain)
      return fail("no chain " + chain_id);
    chain->lanes = lanes;
    return commit(std::move(next));
  }

  bool PatchEditor::setChainInputs(const std::string& chain_id, const std::vector<std::string>& inputs) {
    Patch next = patch_;
    Chain* chain = next.findChain(chain_id);
    if (!chain)
      return fail("no chain " + chain_id);
    chain->inputs = inputs;
    return commit(std::move(next));
  }

  bool PatchEditor::setLaneOutput(const std::string& lane_id, const std::string& output) {
    Patch next = patch_;
    Lane* lane = next.findLane(lane_id);
    if (!lane)
      return fail("no lane " + lane_id);
    lane->output = output;
    // validate() rejects loops; prune() must not hide them.
    std::string error;
    if (!validate(next, &error))
      return fail(error);
    return commit(std::move(next));
  }

  bool PatchEditor::setFmSource(const std::string& oscillator_id, int slot, const std::string& source_id) {
    Patch next = patch_;
    Module* oscillator = next.findModule(oscillator_id);
    if (!oscillator || oscillator->type != "gen.wavetable")
      return fail(oscillator_id + " is not a wavetable oscillator");
    std::string* field = slot == 0 ? &oscillator->fm_a : slot == 1 ? &oscillator->fm_b : &oscillator->fm_sample;
    *field = source_id;
    std::string error;
    if (!validate(next, &error))
      return fail(error);
    return commit(std::move(next));
  }

  bool PatchEditor::setDrives(const std::string& generator_id, const std::vector<Drive>& drives) {
    Module* current = patch_.findModule(generator_id);
    if (!current)
      return fail("no module " + generator_id);
    // Only the amounts moved: a value edit, applied to the running graph as it is.
    bool same_wiring = current->drives.size() == drives.size();
    for (size_t i = 0; same_wiring && i < drives.size(); ++i)
      same_wiring = current->drives[i].source == drives[i].source && current->drives[i].target == drives[i].target;
    if (same_wiring) {
      if (current->drives == drives)
        return true;
      recordValueEdit();
      current->drives = drives;
      for (Drive& drive : current->drives)
        drive.amount = std::clamp(drive.amount, 0.0f, 1.0f);
      builder_.applyDrives(*current);
      return true;
    }
    Patch next = patch_;
    Module* generator = next.findModule(generator_id);
    generator->drives = drives;
    for (Drive& drive : generator->drives)
      drive.amount = std::clamp(drive.amount, 0.0f, 1.0f);
    std::string error;
    if (!validate(next, &error))
      return fail(error);
    return commit(std::move(next));
  }

  bool PatchEditor::setState(const std::string& module_id, const json& state) {
    // State never changes the graph: apply it to the module's node directly (a value edit, so
    // a gesture's many states are one undo step).
    Module* module = patch_.findModule(module_id);
    if (!module)
      return fail("no module " + module_id);
    recordValueEdit();
    module->state = state;
    if (!builder_.applyModuleState(*module))
      return fail("module " + module_id + " has no node");
    return true;
  }

  bool PatchEditor::setAirwindows(const std::string& module_id, int algorithm) {
    Patch next = patch_;
    Module* module = next.findModule(module_id);
    if (!module || module->type != "fx.airwindows")
      return fail("no Airwindows effect " + module_id);
    if (algorithm < 0 || algorithm >= static_cast<int>(graph::airwindowsAlgorithms().size()))
      return fail("no such Airwindows effect");
    patch::setAirwindows(*module, algorithm);
    return commit(std::move(next));
  }

  bool PatchEditor::setModuleType(const std::string& module_id, const std::string& type,
                                  const std::map<std::string, float>& params) {
    Patch next = patch_;
    Module* module = next.findModule(module_id);
    if (!module)
      return fail("no module " + module_id);
    const graph::NodeType* node_type = graph::findNodeType(type);
    if (!node_type)
      return fail("unknown type " + type);
    if (module->type == type && params.empty())
      return true;
    std::map<std::string, float> kept;
    for (const graph::ParamSpec& spec : node_type->params) {
      auto set = params.find(spec.name);
      auto found = module->params.find(spec.name);
      if (set != params.end())
        kept[spec.name] = std::clamp(set->second, spec.min, spec.max);
      else if (found != module->params.end())
        kept[spec.name] = std::clamp(found->second, spec.min, spec.max);
    }
    module->type = type;
    module->params = kept;
    return commit(std::move(next));
  }

  bool PatchEditor::pasteSettings(const std::string& module_id, const Module& source) {
    Patch next = patch_;
    Module* module = next.findModule(module_id);
    if (!module)
      return fail("no module " + module_id);
    if (module->type != source.type)
      return fail("cannot paste " + source.type + " settings into " + module->type);
    module->params = source.params;
    module->state = source.state;
    return commit(std::move(next));
  }

  bool PatchEditor::setVoice(const VoiceSettings& voice) {
    Patch next = patch_;
    Module pitch = next.voice.pitch;
    next.voice = voice;
    next.voice.pitch = pitch;
    return commit(std::move(next));
  }

  bool PatchEditor::setSequencer(const Sequencer& sequencer) {
    if (sequencer == patch_.sequencer)
      return true;
    Patch next = patch_;
    next.sequencer = sequencer;
    return commit(std::move(next));
  }

  bool PatchEditor::setAutomationSlot(int slot, const std::string& target) {
    if (slot < 0 || slot >= kNumAutomationSlots)
      return fail("no automation slot " + std::to_string(slot));
    recordValueEdit();
    patch_.automation_slots[slot] = target;
    return true;
  }

  bool PatchEditor::setInfo(const std::string& name, const std::string& author, const std::string& comments,
                            const std::vector<std::string>& tags) {
    if (name == patch_.name && author == patch_.author && comments == patch_.comments && tags == patch_.tags)
      return true;
    recordValueEdit();
    patch_.name = name.empty() ? std::string("Untitled") : name;
    patch_.author = author;
    patch_.comments = comments;
    patch_.tags = tags;
    return true;
  }

  bool PatchEditor::setMidiMapping(int cc, const std::string& target) {
    if (cc < 0 || cc >= 128)
      return fail("no MIDI controller " + std::to_string(cc));
    size_t dot = target.rfind('.');
    const Module* module = dot == std::string::npos ? nullptr : patch_.findModule(target.substr(0, dot));
    if (!module)
      return fail("no parameter " + target);
    recordValueEdit();
    clearMidiMappingQuietly(target);
    patch_.midi_map.push_back({ cc, target });
    return true;
  }

  bool PatchEditor::clearMidiMapping(const std::string& target) {
    if (midiMappingFor(target) < 0)
      return true;
    recordValueEdit();
    clearMidiMappingQuietly(target);
    return true;
  }

  void PatchEditor::clearMidiMappingQuietly(const std::string& target) {
    auto& map = patch_.midi_map;
    map.erase(std::remove_if(map.begin(), map.end(),
                             [&](const MidiMapping& mapping) { return mapping.target == target; }),
              map.end());
  }

  int PatchEditor::midiMappingFor(const std::string& target) const {
    for (const MidiMapping& mapping : patch_.midi_map) {
      if (mapping.target == target)
        return mapping.cc;
    }
    return -1;
  }

  // ---------------------------------------------------------------- values

  bool PatchEditor::setParam(const std::string& module_id, const std::string& param, float value) {
    Module* module = patch_.findModule(module_id);
    if (!module)
      return fail("no module " + module_id);
    const graph::NodeType* type = graph::findNodeType(module->type);
    const graph::ParamSpec* spec = nullptr;
    for (const graph::ParamSpec& candidate : type->params) {
      if (candidate.name == param)
        spec = &candidate;
    }
    if (!spec)
      return fail("no parameter " + module_id + "." + param);
    recordValueEdit();
    value = std::clamp(value, spec->min, spec->max);
    if (value == spec->default_value)
      module->params.erase(param);
    else
      module->params[param] = value;
    builder_.setParam(module_id, param, value);
    return true;
  }

  bool PatchEditor::setParamFromHost(const std::string& module_id, const std::string& param, float value) {
    Module* module = patch_.findModule(module_id);
    if (!module)
      return false;
    const graph::NodeType* type = graph::findNodeType(module->type);
    for (const graph::ParamSpec& spec : type->params) {
      if (spec.name != param)
        continue;
      value = std::clamp(value, spec.min, spec.max);
      if (value == spec.default_value)
        module->params.erase(param);
      else
        module->params[param] = value;
      revision_++;
      return true;
    }
    return false;
  }

  bool PatchEditor::setRouting(const Routing& routing) {
    Routing* current = patch_.findRouting(routing.id);
    if (!current)
      return fail("no routing " + routing.id);
    if (current->source != routing.source || current->target != routing.target) {
      Patch next = patch_;
      *next.findRouting(routing.id) = routing;
      return commit(std::move(next));
    }
    recordValueEdit();
    *current = routing;
    builder_.updateRouting(routing);
    return true;
  }

  bool PatchEditor::setMacroName(int index, const std::string& name) {
    if (index < 0 || index >= kNumMacros)
      return fail("no macro " + std::to_string(index + 1));
    recordValueEdit();
    patch_.macros[index].name = name;
    return true;
  }

  void PatchEditor::beginGesture() {
    in_gesture_ = true;
    gesture_recorded_ = false;
  }

  void PatchEditor::endGesture() {
    in_gesture_ = false;
    gesture_recorded_ = false;
  }

  bool PatchEditor::undo() {
    if (undo_.empty())
      return false;
    Patch previous = std::move(undo_.back());
    undo_.pop_back();
    std::string error = builder_.build(previous);
    if (!error.empty())
      return fail(error);
    redo_.push_back(std::move(patch_));
    patch_ = std::move(previous);
    revision_++;
    return true;
  }

  bool PatchEditor::redo() {
    if (redo_.empty())
      return false;
    Patch next = std::move(redo_.back());
    redo_.pop_back();
    std::string error = builder_.build(next);
    if (!error.empty())
      return fail(error);
    undo_.push_back(std::move(patch_));
    patch_ = std::move(next);
    revision_++;
    return true;
  }
} // namespace modulith::patch
