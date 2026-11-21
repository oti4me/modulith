/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "synth_base.h"

#include "patch_model.h"
#include "producers_module.h"

#include <set>
#include "user_paths.h"

#include "sample_source.h"
#include "effect_rack.h"
#include "sound_engine.h"
#include "preset_serializer.h"
#include "memory.h"
#include "modulation_connection_processor.h"
#include "startup.h"
#include "synth_gui_callbacks.h"
#include "synth_parameters.h"
#include "utils.h"

SynthBase::SynthBase() {

  engine_ = std::make_unique<modulith::SoundEngine>();
  engine_->setTuning(&tuning_);

  mod_connections_.reserve(modulith::kMaxModulationConnections);

  static_assert(std::tuple_size<decltype(wavetable_creators_)>::value == modulith::ProducersModule::kMaxOscillators);
  for (int i = 0; i < modulith::kNumOscillators; ++i) {
    modulith::Wavetable* wavetable = engine_->getWavetable(i);
    if (wavetable) {
      wavetable_creators_[i] = std::make_unique<WavetableCreator>(wavetable);
      wavetable_creators_[i]->init();
    }
  }

  keyboard_state_ = std::make_unique<MidiKeyboardState>();
  midi_manager_ = std::make_unique<MidiManager>(this, keyboard_state_.get(), &save_info_, this);

  last_played_note_ = 0.0f;
  last_num_pressed_ = 0;
  audio_memory_ = std::make_unique<modulith::StereoMemory>(modulith::kAudioMemorySamples);
  memset(oscilloscope_memory_, 0, 2 * modulith::kOscilloscopeMemoryResolution * sizeof(modulith::poly_float));
  memset(oscilloscope_memory_write_, 0, 2 * modulith::kOscilloscopeMemoryResolution * sizeof(modulith::poly_float));
  memory_reset_period_ = modulith::kOscilloscopeMemoryResolution;
  memory_input_offset_ = 0;
  memory_index_ = 0;

  controls_ = engine_->getControls();
  buildGuiNotificationTable();

  Startup::doStartupChecks(midi_manager_.get());
}

SynthBase::~SynthBase() { }

void SynthBase::valueChanged(const std::string& name, modulith::mono_float value) {
  controls_[name]->set(value);
}

void SynthBase::valueChangedInternal(const std::string& name, modulith::mono_float value) {
  valueChanged(name, value);
  setValueNotifyHost(name, value);
}

// These run on the audio thread (MidiManager::processMidi). They used to post a heap-
// allocated CallbackMessage per MIDI event; now they queue a notification that the message
// thread drains (S7: no allocation on the audio thread).
void SynthBase::valueChangedThroughMidi(const std::string& name, modulith::mono_float value) {
  controls_[name]->set(value);
  setValueNotifyHost(name, value);
  notifyGui(name, value);
}

void SynthBase::pitchWheelMidiChanged(modulith::mono_float value) {
  notifyGui("pitch_wheel", value);
}

void SynthBase::modWheelMidiChanged(modulith::mono_float value) {
  notifyGui("mod_wheel", value);
}

void SynthBase::buildGuiNotificationTable() {
  gui_control_index_.clear();
  gui_control_names_.clear();
  pending_gui_values_ = std::make_unique<PendingGuiValue[]>(controls_.size());
  for (auto& control : controls_) {
    gui_control_index_[control.first] = static_cast<int>(gui_control_names_.size());
    gui_control_names_.push_back(&control.first);
  }
}

void SynthBase::controlsChanged() {
  controls_ = engine_->getControls();
  buildGuiNotificationTable();
  onControlsChanged();
  dropStaleAutomationSlots();
}

std::string SynthBase::addEffect(modulith::constants::Effect kind, const std::string& lane) {
  recordEdit();
  modulith::EffectRack* master = engine_->getEffectRack();
  modulith::EffectRack* rack = lane.empty() || lane == "master" ? master : master->lane(lane);
  if (rack == nullptr)
    return finishEdit(false), "";
  pauseProcessing(true);
  std::string id = rack->addEffect(kind);
  engine_->refreshEffectStatusOutputs();
  pauseProcessing(false);
  controlsChanged();
  finishEdit(!id.empty());
  return id;
}

std::string SynthBase::duplicateEffect(const std::string& id) {
  recordEdit();
  modulith::EffectRack* rack = engine_->getEffectRack()->rackOf(id);
  if (rack == nullptr)
    return finishEdit(false), "";
  pauseProcessing(true);
  std::string new_id = rack->duplicateEffect(id);
  engine_->refreshEffectStatusOutputs();
  pauseProcessing(false);
  controlsChanged();
  finishEdit(!new_id.empty());
  return new_id;
}

bool SynthBase::removeEffect(const std::string& id) {
  recordEdit();
  // Modulations into the instance's parameters go first ("<id>_<param>").
  std::string prefix = id + "_";
  std::vector<modulith::ModulationConnection*> to_disconnect;
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->destination_name.compare(0, prefix.size(), prefix) == 0)
      to_disconnect.push_back(connection);
  }
  for (modulith::ModulationConnection* connection : to_disconnect)
    disconnectModulation(connection);

  modulith::EffectRack* rack = engine_->getEffectRack()->rackOf(id);
  if (rack == nullptr)
    return finishEdit(false), false;
  pauseProcessing(true);
  processModulationChanges();
  bool removed = rack->removeEffect(id);
  engine_->refreshEffectStatusOutputs();
  pauseProcessing(false);
  controlsChanged();
  finishEdit(removed);
  return removed;
}

bool SynthBase::moveEffect(const std::string& id, int position) {
  recordEdit();
  modulith::EffectRack* rack = engine_->getEffectRack()->rackOf(id);
  if (rack == nullptr)
    return finishEdit(false), false;
  pauseProcessing(true);
  bool moved = rack->moveEffect(id, position);
  pauseProcessing(false);
  finishEdit(moved);
  return moved;
}

std::string SynthBase::addOscillator() {
  recordEdit();
  modulith::ProducersModule* producers = engine_->getProducers();
  int index = modulith::kNumOscillators;
  while (index < modulith::ProducersModule::kMaxOscillators && producers->oscillatorAt(index))
    index++;
  if (index >= modulith::ProducersModule::kMaxOscillators)
    return finishEdit(false), "";

  pauseProcessing(true);
  bool added = producers->addOscillator(index);
  if (added && wavetable_creators_[0]) { // headless synths without wavetable support have none
    wavetable_creators_[index] = std::make_unique<WavetableCreator>(producers->getWavetable(index));
    wavetable_creators_[index]->init();
  }
  if (added)
    engine_->refreshPolyModulationReadouts();
  pauseProcessing(false);
  if (!added)
    return finishEdit(false), "";
  controlsChanged();
  finishEdit(true);
  return "osc_" + std::to_string(index + 1);
}

bool SynthBase::removeOscillator(const std::string& id) {
  recordEdit();
  if (id.compare(0, 4, "osc_") != 0)
    return finishEdit(false), false;
  int index = std::atoi(id.c_str() + 4) - 1;
  modulith::ProducersModule* producers = engine_->getProducers();
  if (index < modulith::kNumOscillators || producers->oscillatorAt(index) == nullptr)
    return finishEdit(false), false;

  std::string prefix = id + "_";
  std::vector<modulith::ModulationConnection*> to_disconnect;
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->destination_name.compare(0, prefix.size(), prefix) == 0)
      to_disconnect.push_back(connection);
  }
  for (modulith::ModulationConnection* connection : to_disconnect)
    disconnectModulation(connection);

  pauseProcessing(true);
  processModulationChanges();
  bool removed = producers->removeOscillator(index);
  wavetable_creators_[index].reset();
  pauseProcessing(false);
  controlsChanged();
  finishEdit(removed);
  return removed;
}

std::vector<std::string> SynthBase::oscillatorIds() const {
  std::vector<std::string> ids;
  modulith::ProducersModule* producers = engine_->getProducers();
  for (int i = modulith::kNumOscillators; i < producers->numOscillatorSlots(); ++i) {
    if (producers->oscillatorAt(i))
      ids.push_back("osc_" + std::to_string(i + 1));
  }
  return ids;
}

std::string SynthBase::addModulator(const std::string& kind) {
  recordEdit();
  pauseProcessing(true);
  std::string id = engine_->addModulator(kind);
  if (!id.empty())
    engine_->refreshPolyModulationReadouts();
  pauseProcessing(false);
  if (!id.empty())
    controlsChanged();
  finishEdit(!id.empty());
  return id;
}

bool SynthBase::removeModulator(const std::string& id) {
  recordEdit();
  std::vector<std::string> ids = engine_->modulatorIds();
  if (std::find(ids.begin(), ids.end(), id) == ids.end())
    return finishEdit(false), false;

  std::string prefix = id + "_";
  std::vector<modulith::ModulationConnection*> to_disconnect;
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->source_name == id || connection->destination_name.compare(0, prefix.size(), prefix) == 0)
      to_disconnect.push_back(connection);
  }
  for (modulith::ModulationConnection* connection : to_disconnect)
    disconnectModulation(connection);

  pauseProcessing(true);
  processModulationChanges();
  bool removed = engine_->removeModulator(id);
  pauseProcessing(false);
  controlsChanged();
  finishEdit(removed);
  return removed;
}

std::vector<std::string> SynthBase::modulatorIds() const {
  return engine_->modulatorIds();
}

void SynthBase::applyModulatorLayout(const json& data) {
  struct Kind {
      const char* type;
      const char* prefix;
      int classic;
  };
  const Kind kinds[] = { { "mod.lfo", "lfo", modulith::kNumLfos },
                         { "mod.env", "env", modulith::kNumEnvelopes },
                         { "mod.random", "random", modulith::kNumRandomLfos } };
  std::vector<std::pair<std::string, std::string>> wanted; // id, kind
  if (data.count("modules") && data["modules"].is_array()) {
    for (const json& module : data["modules"]) {
      std::string type = module.value("type", std::string());
      std::string id = module.value("id", std::string());
      for (const Kind& kind : kinds) {
        std::string stem = std::string(kind.prefix) + "_";
        if (type == kind.type && id.compare(0, stem.size(), stem) == 0 &&
            std::atoi(id.c_str() + stem.size()) > kind.classic)
          wanted.push_back({ id, kind.prefix });
      }
    }
  }
  for (const std::string& id : modulatorIds()) {
    bool keep = false;
    for (const auto& entry : wanted)
      keep = keep || entry.first == id;
    if (!keep)
      removeModulator(id);
  }
  // Ids are assigned lowest-free first, so add in numeric order until each wanted one exists.
  std::sort(wanted.begin(), wanted.end(), [](const auto& a, const auto& b) {
    if (a.second != b.second)
      return a.second < b.second;
    return std::atoi(a.first.c_str() + a.second.size() + 1) < std::atoi(b.first.c_str() + b.second.size() + 1);
  });
  for (const auto& entry : wanted) {
    std::vector<std::string> ids = modulatorIds();
    std::vector<std::string> created;
    while (std::find(ids.begin(), ids.end(), entry.first) == ids.end()) {
      std::string id = addModulator(entry.second);
      if (id.empty())
        break;
      created.push_back(id);
      ids.push_back(id);
    }
    // Fill-ins below the wanted number that the preset does not list go again.
    for (const std::string& id : created) {
      bool listed = false;
      for (const auto& other : wanted)
        listed = listed || other.first == id;
      if (!listed)
        removeModulator(id);
    }
  }
}

void SynthBase::applyGeneratorLayout(const json& data) {
  std::vector<std::string> wanted;
  if (data.count("modules") && data["modules"].is_array()) {
    for (const json& module : data["modules"]) {
      std::string id = module.value("id", std::string());
      if (module.value("type", std::string()) == "gen.wavetable" && id.compare(0, 4, "osc_") == 0 &&
          std::atoi(id.c_str() + 4) > modulith::kNumOscillators)
        wanted.push_back(id);
    }
  }
  for (const std::string& id : oscillatorIds()) {
    if (std::find(wanted.begin(), wanted.end(), id) == wanted.end())
      removeOscillator(id);
  }
  modulith::ProducersModule* producers = engine_->getProducers();
  for (const std::string& id : wanted) {
    int index = std::atoi(id.c_str() + 4) - 1;
    if (index >= modulith::ProducersModule::kMaxOscillators || producers->oscillatorAt(index))
      continue;
    producers->addOscillator(index);
    if (wavetable_creators_[0]) {
      wavetable_creators_[index] = std::make_unique<WavetableCreator>(producers->getWavetable(index));
      wavetable_creators_[index]->init();
    }
  }
  if (!wanted.empty())
    engine_->refreshPolyModulationReadouts();
  controlsChanged();
}

std::vector<std::string> SynthBase::effectOrderIds() const {
  modulith::EffectRack* rack = engine_->getEffectRack();
  std::vector<std::string> ids;
  if (rack->usesLegacyOrder()) {
    int order[modulith::constants::kNumEffects];
    auto control = controls_.find("effect_chain_order");
    float encoded = control == controls_.end() ? 0.0f : control->second->value();
    modulith::utils::decodeFloatToOrder(order, encoded, modulith::constants::kNumEffects);
    for (int i = 0; i < modulith::constants::kNumEffects; ++i)
      ids.push_back(modulith::EffectRack::classicPrefix(static_cast<modulith::constants::Effect>(order[i])));
    return ids;
  }
  for (int index : rack->order())
    ids.push_back(rack->instances()[index].id);
  return ids;
}

void SynthBase::effectLayoutToJson(json& data) {
  modulith::EffectRack* rack = engine_->getEffectRack();
  json modules = json::array();
  for (const modulith::EffectInstance& instance : rack->instances())
    modules.push_back({ { "id", instance.id }, { "type", instance.type } });
  json chain = json::array();
  for (const std::string& id : effectOrderIds())
    chain.push_back(id);
  json lanes = json::array({ { { "id", "master" }, { "chain", chain } } });
  for (const std::string& lane_id : rack->laneIds()) {
    modulith::EffectRack* lane = rack->lane(lane_id);
    json lane_chain = json::array();
    for (int index : lane->order()) {
      const modulith::EffectInstance& instance = lane->instances()[index];
      modules.push_back({ { "id", instance.id }, { "type", instance.type } });
      lane_chain.push_back(instance.id);
    }
    lanes.push_back({ { "id", lane_id }, { "chain", lane_chain } });
  }
  data["modules"] = modules;
  data["lanes"] = lanes;
}

json SynthBase::moduleToJson(const std::string& id) {
  PatchModel patch = PatchModel::fromSynth(this);
  const PatchModel::Instance* instance = patch.find(id);
  if (instance == nullptr || instance->type == nullptr)
    return json();

  json data;
  data["modulith_module"] = 1;
  data["type"] = instance->type->id;
  data["name"] = instance->name;
  json params = json::object();
  for (auto& control : controls_) {
    if (patch.ownerOf(control.first) == id)
      params[control.first.substr(id.size() + 1)] = control.second->value();
  }
  data["params"] = params;

  if (instance->type->id == "gen.wavetable") {
    WavetableCreator* creator = getWavetableCreator(std::atoi(id.c_str() + 4) - 1);
    if (creator)
      data["state"] = { { "wavetable", creator->stateToJson() } };
  }
  else if (instance->type->id == "mod.lfo") {
    LineGenerator* shape = getLfoSource(std::atoi(id.c_str() + 4) - 1);
    if (shape)
      data["state"] = { { "shape", shape->stateToJson() } };
  }
  return data;
}

bool SynthBase::moduleFromJson(const std::string& id, const json& data) {
  if (!data.is_object() || !data.count("modulith_module") || !data.count("params"))
    return false;
  PatchModel patch = PatchModel::fromSynth(this);
  const PatchModel::Instance* instance = patch.find(id);
  if (instance == nullptr || instance->type == nullptr || data.value("type", std::string()) != instance->type->id)
    return false;

  recordEdit();
  pauseProcessing(true);
  for (auto& param : data["params"].items()) {
    auto control = controls_.find(id + "_" + param.key());
    if (control != controls_.end() && param.value().is_number())
      control->second->set(param.value().get<float>());
  }
  if (data.count("state")) {
    const json& state = data["state"];
    if (state.count("wavetable")) {
      if (WavetableCreator* creator = getWavetableCreator(std::atoi(id.c_str() + 4) - 1)) {
        creator->jsonToState(state["wavetable"]);
        creator->render();
      }
    }
    if (state.count("shape")) {
      if (LineGenerator* shape = getLfoSource(std::atoi(id.c_str() + 4) - 1)) {
        shape->jsonToState(state["shape"]);
        shape->render();
      }
    }
  }
  pauseProcessing(false);
  finishEdit(true);
  if (SynthGuiCallbacks* gui_interface = getGuiInterface())
    gui_interface->updateFullGui();
  return true;
}

void SynthBase::recordEdit() {
  if (suppress_undo_ > 0)
    return;
  undo_stack_.push_back(PresetSerializer::stateToJson(this));
  if (static_cast<int>(undo_stack_.size()) > kMaxUndoSteps)
    undo_stack_.erase(undo_stack_.begin());
}

void SynthBase::finishEdit(bool changed) {
  if (suppress_undo_ > 0)
    return;
  if (!changed) {
    if (!undo_stack_.empty())
      undo_stack_.pop_back();
    return;
  }
  redo_stack_.clear();
}

bool SynthBase::restoreSnapshot(const json& snapshot) {
  suppress_undo_++;
  bool loaded = loadFromJson(snapshot);
  suppress_undo_--;
  SynthGuiCallbacks* gui_interface = getGuiInterface();
  if (loaded && gui_interface)
    gui_interface->updateFullGui();
  return loaded;
}

bool SynthBase::undo() {
  if (undo_stack_.empty())
    return false;
  json current = PresetSerializer::stateToJson(this);
  json previous = std::move(undo_stack_.back());
  undo_stack_.pop_back();
  redo_stack_.push_back(std::move(current));
  return restoreSnapshot(previous);
}

bool SynthBase::redo() {
  if (redo_stack_.empty())
    return false;
  json current = PresetSerializer::stateToJson(this);
  json next = std::move(redo_stack_.back());
  redo_stack_.pop_back();
  undo_stack_.push_back(std::move(current));
  return restoreSnapshot(next);
}

void SynthBase::clearUndoHistory() {
  undo_stack_.clear();
  redo_stack_.clear();
}

std::string SynthBase::addLane() {
  recordEdit();
  pauseProcessing(true);
  std::string id = engine_->getEffectRack()->addLane();
  engine_->refreshEffectStatusOutputs();
  pauseProcessing(false);
  if (!id.empty())
    controlsChanged();
  finishEdit(!id.empty());
  return id;
}

bool SynthBase::removeLane(const std::string& id) {
  recordEdit();
  modulith::EffectRack* lane = engine_->getEffectRack()->lane(id);
  if (lane == nullptr)
    return finishEdit(false), false;
  std::vector<std::string> prefixes = { id + "_" };
  for (const modulith::EffectInstance& instance : lane->instances())
    prefixes.push_back(instance.id + "_");
  std::vector<modulith::ModulationConnection*> to_disconnect;
  for (modulith::ModulationConnection* connection : mod_connections_) {
    for (const std::string& prefix : prefixes) {
      if (connection->destination_name.compare(0, prefix.size(), prefix) == 0) {
        to_disconnect.push_back(connection);
        break;
      }
    }
  }
  for (modulith::ModulationConnection* connection : to_disconnect)
    disconnectModulation(connection);

  pauseProcessing(true);
  processModulationChanges();
  bool removed = engine_->getEffectRack()->removeLane(id);
  engine_->refreshEffectStatusOutputs();
  pauseProcessing(false);
  controlsChanged();
  finishEdit(removed);
  return removed;
}

std::vector<std::string> SynthBase::laneIds() const {
  return engine_->getEffectRack()->laneIds();
}

std::string SynthBase::laneOfEffect(const std::string& effect_id) const {
  modulith::EffectRack* master = engine_->getEffectRack();
  modulith::EffectRack* rack = master->rackOf(effect_id);
  if (rack == nullptr)
    return "";
  if (rack == master)
    return "master";
  for (const std::string& id : master->laneIds()) {
    if (master->lane(id) == rack)
      return id;
  }
  return "";
}

std::vector<std::string> SynthBase::laneEffectIds(const std::string& lane) const {
  if (lane.empty() || lane == "master")
    return effectOrderIds();
  std::vector<std::string> ids;
  modulith::EffectRack* rack = engine_->getEffectRack()->lane(lane);
  if (rack) {
    for (int index : rack->order())
      ids.push_back(rack->instances()[index].id);
  }
  return ids;
}

bool SynthBase::assignAutomationSlot(int slot, const std::string& control_name) {
  if (slot < 0 || slot >= modulith::kNumAutomationSlots || controls_.count(control_name) == 0)
    return false;
  int existing = findAutomationSlot(control_name);
  if (existing >= 0 && existing != slot)
    automation_slots_[existing].clear(); // one slot per control
  automation_slots_[slot] = control_name;
  onAutomationSlotsChanged();
  return true;
}

void SynthBase::clearAutomationSlot(int slot) {
  if (slot < 0 || slot >= modulith::kNumAutomationSlots || automation_slots_[slot].empty())
    return;
  automation_slots_[slot].clear();
  onAutomationSlotsChanged();
}

int SynthBase::findAutomationSlot(const std::string& control_name) const {
  for (int i = 0; i < modulith::kNumAutomationSlots; ++i) {
    if (automation_slots_[i] == control_name)
      return i;
  }
  return -1;
}

int SynthBase::firstFreeAutomationSlot() const {
  return findAutomationSlot("");
}

void SynthBase::dropStaleAutomationSlots() {
  bool changed = false;
  for (std::string& slot : automation_slots_) {
    if (!slot.empty() && controls_.count(slot) == 0) {
      slot.clear();
      changed = true;
    }
  }
  if (changed)
    onAutomationSlotsChanged();
}

void SynthBase::automationSlotsToJson(json& data) const {
  json slots = json::object();
  for (int i = 0; i < modulith::kNumAutomationSlots; ++i) {
    if (!automation_slots_[i].empty())
      slots[std::to_string(i)] = automation_slots_[i];
  }
  data["automation_slots"] = slots;
}

void SynthBase::automationSlotsFromJson(const json& data) {
  for (std::string& slot : automation_slots_)
    slot.clear();
  if (data.count("automation_slots") && data["automation_slots"].is_object()) {
    for (auto& entry : data["automation_slots"].items()) {
      int slot = std::atoi(entry.key().c_str());
      if (slot >= 0 && slot < modulith::kNumAutomationSlots && entry.value().is_string() &&
          controls_.count(entry.value().get<std::string>()))
        automation_slots_[slot] = entry.value().get<std::string>();
    }
  }
  onAutomationSlotsChanged();
}

std::string SynthBase::hostParameterTarget(const std::string& classic_name) const {
  if (controls_.count(classic_name))
    return classic_name;

  for (const std::string& prefix : modulith::ParameterRegistry::instancePrefixes()) {
    if (classic_name.compare(0, prefix.size() + 1, prefix + "_") != 0)
      continue;
    std::string suffix = classic_name.substr(prefix.size());
    // First remaining instance in rack order, so "first" matches what the user sees.
    modulith::EffectRack* rack = engine_->getEffectRack();
    for (const std::string& id : effectOrderIds()) {
      const modulith::EffectInstance& instance = rack->instances()[rack->findInstance(id)];
      if (modulith::EffectRack::classicPrefix(instance.kind) != prefix)
        continue;
      std::string name = instance.id + suffix;
      if (controls_.count(name))
        return name;
    }
    break;
  }
  return "";
}

void SynthBase::applyEffectLayout(const json& data) {
  modulith::EffectRack* rack = engine_->getEffectRack();
  for (const std::string& lane_id : rack->laneIds())
    rack->removeLane(lane_id);

  if (!data.count("modules") || !data.count("lanes")) {
    rack->resetToClassic();
  }
  else {
    const json& lanes = data["lanes"];
    std::map<std::string, modulith::constants::Effect> kinds;
    for (const json& module : data["modules"]) {
      modulith::constants::Effect kind;
      std::string type = module.value("type", std::string());
      std::string id = module.value("id", std::string());
      if (!id.empty() && modulith::EffectRack::kindFromTypeName(type, kind))
        kinds[id] = kind;
    }
    // Effects listed in another lane's chain belong to that lane, not the master.
    std::set<std::string> in_lanes;
    if (lanes.is_array()) {
      for (size_t i = 1; i < lanes.size(); ++i) {
        if (lanes[i].count("chain")) {
          for (const json& id : lanes[i]["chain"])
            in_lanes.insert(id.get<std::string>());
        }
      }
    }
    std::vector<modulith::EffectRack::LayoutEntry> instances;
    for (const auto& entry : kinds) {
      if (in_lanes.count(entry.first) == 0)
        instances.push_back({ entry.first, entry.second });
    }
    std::vector<std::string> order;
    if (lanes.is_array() && !lanes.empty() && lanes[0].count("chain")) {
      for (const json& id : lanes[0]["chain"])
        order.push_back(id.get<std::string>());
    }
    rack->setLayout(instances, order);

    // Lanes: recreate each listed lane id, then its chain in order.
    std::vector<std::string> wanted_lanes;
    if (lanes.is_array()) {
      for (size_t i = 1; i < lanes.size(); ++i)
        wanted_lanes.push_back(lanes[i].value("id", std::string()));
    }
    for (size_t i = 0; i < wanted_lanes.size(); ++i) {
      const std::string& lane_id = wanted_lanes[i];
      std::vector<std::string> created;
      while (rack->lane(lane_id) == nullptr) {
        std::string id = rack->addLane();
        if (id.empty())
          break;
        created.push_back(id);
      }
      for (const std::string& id : created) {
        if (std::find(wanted_lanes.begin(), wanted_lanes.end(), id) == wanted_lanes.end())
          rack->removeLane(id);
      }
      modulith::EffectRack* lane = rack->lane(lane_id);
      if (lane == nullptr || !lanes[i + 1].count("chain"))
        continue;
      for (const json& id_json : lanes[i + 1]["chain"]) {
        std::string id = id_json.get<std::string>();
        if (kinds.count(id))
          lane->addEffectNamed(kinds[id], id);
      }
    }
  }
  engine_->refreshEffectStatusOutputs();
  controlsChanged();
}

void SynthBase::notifyGui(const std::string& name, modulith::mono_float value) {
  auto index = gui_control_index_.find(name);
  if (index == gui_control_index_.end())
    return;
  PendingGuiValue& pending = pending_gui_values_[index->second];
  pending.value.store(value, std::memory_order_relaxed);
  pending.dirty.store(true, std::memory_order_release);
}

void SynthBase::drainGuiNotifications() {
  SynthGuiCallbacks* gui_interface = getGuiInterface();
  for (size_t i = 0; i < gui_control_names_.size(); ++i) {
    if (!pending_gui_values_[i].dirty.exchange(false, std::memory_order_acq_rel))
      continue;
    modulith::mono_float value = pending_gui_values_[i].value.load(std::memory_order_relaxed);
    const std::string& name = *gui_control_names_[i];
    if (gui_interface) {
      gui_interface->updateGuiControl(name, value);
      if (name != "pitch_wheel")
        gui_interface->notifyChange();
    }
  }
}

void SynthBase::pitchWheelGuiChanged(modulith::mono_float value) {
  engine_->setZonedPitchWheel(value, 0, modulith::kNumMidiChannels - 1);
}

void SynthBase::modWheelGuiChanged(modulith::mono_float value) {
  engine_->setModWheelAllChannels(value);
}

void SynthBase::presetChangedThroughMidi(File preset) {
  SynthGuiCallbacks* gui_interface = getGuiInterface();
  if (gui_interface) {
    gui_interface->updateFullGui();
    gui_interface->notifyFresh();
  }
}

void SynthBase::valueChangedExternal(const std::string& name, modulith::mono_float value) {
  valueChanged(name, value);
  if (name == "mod_wheel")
    engine_->setModWheelAllChannels(value);
  else if (name == "pitch_wheel")
    engine_->setZonedPitchWheel(value, 0, modulith::kNumMidiChannels - 1);

  notifyGui(name, value);
}

modulith::ModulationConnection* SynthBase::getConnection(const std::string& source, const std::string& destination) {
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->source_name == source && connection->destination_name == destination)
      return connection;
  }
  return nullptr;
}

int SynthBase::getConnectionIndex(const std::string& source, const std::string& destination) {
  modulith::ModulationConnectionBank& modulation_bank = getModulationBank();
  for (int i = 0; i < modulith::kMaxModulationConnections; ++i) {
    modulith::ModulationConnection* connection = modulation_bank.atIndex(i);
    if (connection->source_name == source && connection->destination_name == destination)
      return i;
  }
  return -1;
}

modulith::modulation_change SynthBase::createModulationChange(modulith::ModulationConnection* connection) {
  modulith::modulation_change change;
  change.source = engine_->getModulationSource(connection->source_name);
  change.mono_destination = engine_->getMonoModulationDestination(connection->destination_name);
  change.mono_modulation_switch = engine_->getMonoModulationSwitch(connection->destination_name);
  MODULITH_ASSERT(change.source != nullptr);
  MODULITH_ASSERT(change.mono_destination != nullptr);
  MODULITH_ASSERT(change.mono_modulation_switch != nullptr);

  change.destination_scale = getParameterRegistry().getParameterRange(connection->destination_name);
  change.poly_modulation_switch = engine_->getPolyModulationSwitch(connection->destination_name);
  change.poly_destination = engine_->getPolyModulationDestination(connection->destination_name);
  change.modulation_processor = connection->modulation_processor.get();

  int num_audio_rate = 0;
  modulith::ModulationConnectionBank& modulation_bank = getModulationBank();
  for (int i = 0; i < modulith::kMaxModulationConnections; ++i) {
    if (modulation_bank.atIndex(i)->source_name == connection->source_name &&
        modulation_bank.atIndex(i)->destination_name != connection->destination_name &&
        !modulation_bank.atIndex(i)->modulation_processor->isControlRate()) {
      num_audio_rate++;
    }
  }
  change.num_audio_rate = num_audio_rate;
  return change;
}

bool SynthBase::isInvalidConnection(const modulith::modulation_change& change) {
  return change.poly_destination && change.poly_destination->router() == change.modulation_processor;
}

void SynthBase::connectModulation(modulith::ModulationConnection* connection) {
  modulith::modulation_change change = createModulationChange(connection);
  if (isInvalidConnection(change)) {
    connection->destination_name = "";
    connection->source_name = "";
  }
  else if (mod_connections_.count(connection) == 0) {
    change.disconnecting = false;
    mod_connections_.push_back(connection);
    modulation_change_queue_.enqueue(change);
  }
}

void SynthBase::ensureModulationConnections(int count) {
  count = std::min(count, modulith::kMaxModulationConnections);
  if (getModulationBank().numActive() >= count)
    return;
  pauseProcessing(true);
  while (getModulationBank().numActive() < count && engine_->growModulationBank()) {
  }
  pauseProcessing(false);
  controlsChanged();
}

bool SynthBase::connectModulation(const std::string& source, const std::string& destination) {
  modulith::ModulationConnection* connection = getConnection(source, destination);
  bool create = connection == nullptr;
  if (create) {
    connection = getModulationBank().createConnection(source, destination);
    if (connection == nullptr && getModulationBank().numActive() < modulith::kMaxModulationConnections) {
      ensureModulationConnections(getModulationBank().numActive() + 1);
      connection = getModulationBank().createConnection(source, destination);
    }
  }

  if (connection)
    connectModulation(connection);

  return create;
}

void SynthBase::disconnectModulation(modulith::ModulationConnection* connection) {
  if (mod_connections_.count(connection) == 0)
    return;

  modulith::modulation_change change = createModulationChange(connection);
  connection->source_name = "";
  connection->destination_name = "";

  mod_connections_.remove(connection);
  change.disconnecting = true;
  modulation_change_queue_.enqueue(change);
}

void SynthBase::disconnectModulation(const std::string& source, const std::string& destination) {
  modulith::ModulationConnection* connection = getConnection(source, destination);
  if (connection)
    disconnectModulation(connection);
}

void SynthBase::clearModulations() {
  clearModulationQueue();

  while (mod_connections_.size()) {
    modulith::ModulationConnection* connection = *mod_connections_.begin();
    mod_connections_.remove(connection);
    modulith::modulation_change change = createModulationChange(connection);
    change.disconnecting = true;
    engine_->disconnectModulation(change);
    connection->source_name = "";
    connection->destination_name = "";
  }

  int num_connections = static_cast<int>(getModulationBank().numConnections());
  for (int i = 0; i < num_connections; ++i)
    getModulationBank().atIndex(i)->modulation_processor->lineMapGenerator()->initLinear();

  engine_->disableUnnecessaryModSources();
}

void SynthBase::forceShowModulation(const std::string& source, bool force) {
  if (force)
    engine_->enableModSource(source);
  else if (!isSourceConnected(source))
    engine_->disableModSource(source);
}

bool SynthBase::isModSourceEnabled(const std::string& source) {
  return engine_->isModSourceEnabled(source);
}

int SynthBase::getNumModulations(const std::string& destination) {
  int connections = 0;
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->destination_name == destination)
      connections++;
  }
  return connections;
}

std::vector<modulith::ModulationConnection*> SynthBase::getSourceConnections(const std::string& source) {
  std::vector<modulith::ModulationConnection*> connections;
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->source_name == source)
      connections.push_back(connection);
  }
  return connections;
}

bool SynthBase::isSourceConnected(const std::string& source) {
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->source_name == source)
      return true;
  }
  return false;
}

std::vector<modulith::ModulationConnection*> SynthBase::getDestinationConnections(const std::string& destination) {
  std::vector<modulith::ModulationConnection*> connections;
  for (modulith::ModulationConnection* connection : mod_connections_) {
    if (connection->destination_name == destination)
      connections.push_back(connection);
  }
  return connections;
}

const modulith::StatusOutput* SynthBase::getStatusOutput(const std::string& name) {
  return engine_->getStatusOutput(name);
}

modulith::Wavetable* SynthBase::getWavetable(int index) {
  return engine_->getWavetable(index);
}

WavetableCreator* SynthBase::getWavetableCreator(int index) {
  if (index < 0 || index >= static_cast<int>(wavetable_creators_.size()))
    return nullptr;
  return wavetable_creators_[index].get();
}

modulith::Sample* SynthBase::getSample() {
  return engine_->getSample();
}

LineGenerator* SynthBase::getLfoSource(int index) {
  return engine_->getLfoSource(index);
}

json SynthBase::saveToJson() {
  return PresetSerializer::stateToJson(this);
}

const modulith::ParameterRegistry& SynthBase::getParameterRegistry() const {
  return engine_->parameters();
}

int SynthBase::getSampleRate() {
  return engine_->getSampleRate();
}

void SynthBase::initEngine() {
  clearModulations();
  for (const std::string& id : oscillatorIds()) // Init is the classic three
    removeOscillator(id);
  for (const std::string& id : modulatorIds()) // and the classic modulators
    removeModulator(id);
  if (getWavetableCreator(0)) {
    for (int i = 0; i < modulith::kNumOscillators; ++i)
      getWavetableCreator(i)->init();

    engine_->getSample()->init();
  }

  for (int i = 0; i < modulith::kNumLfos; ++i)
    getLfoSource(i)->initTriangle();

  for (const std::string& lane : engine_->getEffectRack()->laneIds())
    engine_->getEffectRack()->removeLane(lane);
  engine_->getEffectRack()->resetToClassic();
  engine_->refreshEffectStatusOutputs();
  controlsChanged();
  for (int i = 0; i < modulith::kNumAutomationSlots; ++i)
    clearAutomationSlot(i);

  modulith::control_map controls = engine_->getControls();
  for (auto& control : controls) {
    modulith::ValueDetails details = getParameterRegistry().getDetails(control.first);
    control.second->set(details.default_value);
  }
  checkOversampling();

  clearActiveFile();
}

void SynthBase::loadTuningFile(const File& file) {
  tuning_.loadFile(file);
}

void SynthBase::loadInitPreset() {
  clearUndoHistory();
  suppress_undo_++;
  pauseProcessing(true);
  engine_->allSoundsOff();
  initEngine();
  suppress_undo_--;
  PresetSerializer::initSaveInfo(save_info_);
  pauseProcessing(false);
}

bool SynthBase::loadFromJson(const json& data) {
  if (suppress_undo_ == 0)
    clearUndoHistory(); // a new patch, not an undo step
  suppress_undo_++; // layout steps below use the edit API
  pauseProcessing(true);
  engine_->allSoundsOff();
  try {
    bool result = PresetSerializer::jsonToState(this, save_info_, data);
    pauseProcessing(false);
    suppress_undo_--;
    return result;
  }
  catch (const json::exception& e) {
    pauseProcessing(false);
    suppress_undo_--;
    throw e;
  }
}

bool SynthBase::loadFromFile(File preset, std::string& error) {
  if (!preset.exists())
    return false;

  try {
    json parsed_json_state = json::parse(preset.loadFileAsString().toStdString(), nullptr);
    if (!loadFromJson(parsed_json_state)) {
      error = "Preset was created with a newer version.";
      return false;
    }

    active_file_ = preset;
  }
  catch (const json::exception& e) {
    error = "Preset file is corrupted.";
    return false;
  }

  setPresetName(preset.getFileNameWithoutExtension());

  SynthGuiCallbacks* gui_interface = getGuiInterface();
  if (gui_interface) {
    gui_interface->updateFullGui();
    gui_interface->notifyFresh();
  }

  return true;
}

void SynthBase::renderAudioToFile(File file, float seconds, float bpm, std::vector<int> notes, bool render_images) {
  static constexpr int kSampleRate = 44100;
  static constexpr int kPreProcessSamples = 44100;
  static constexpr int kFadeSamples = 200;
  static constexpr int kBufferSize = 64;
  static constexpr int kVideoRate = 30;
  static constexpr int kImageNumberPlaces = 3;
  static constexpr int kImageWidth = 500;
  static constexpr int kImageHeight = 250;
  static constexpr int kOscilloscopeResolution = 512;
  static constexpr float kFadeRatio = 0.3f;

  ScopedLock lock(getCriticalSection());

  processModulationChanges();
  engine_->setSampleRate(kSampleRate);
  engine_->setBpm(bpm);
  engine_->updateAllModulationSwitches();

  double sample_time = 1.0 / getSampleRate();
  double current_time = -kPreProcessSamples * sample_time;

  for (int samples = 0; samples < kPreProcessSamples; samples += kBufferSize) {
    engine_->correctToTime(current_time);
    current_time += kBufferSize * sample_time;
    engine_->process(kBufferSize);
  }

  for (int note : notes)
    engine_->noteOn(note, 0.7f, 0, 0);

  file.deleteFile();
  std::unique_ptr<FileOutputStream> file_stream = file.createOutputStream();
  WavAudioFormat wav_format;
  std::unique_ptr<AudioFormatWriter> writer(wav_format.createWriterFor(file_stream.get(), kSampleRate, 2, 16, {}, 0));

  int on_samples = seconds * kSampleRate;
  int total_samples = on_samples + seconds * kSampleRate * kFadeRatio;
  std::unique_ptr<float[]> left_buffer = std::make_unique<float[]>(kBufferSize);
  std::unique_ptr<float[]> right_buffer = std::make_unique<float[]>(kBufferSize);
  float* buffers[2] = { left_buffer.get(), right_buffer.get() };
  const modulith::mono_float* engine_output = (const modulith::mono_float*)engine_->output(0)->buffer;

#if JUCE_MODULE_AVAILABLE_juce_graphics
  int current_image_index = -1;
  PNGImageFormat png;
  File images_folder = File::getCurrentWorkingDirectory().getChildFile("images");
  if (!images_folder.exists() && render_images)
    images_folder.createDirectory();
  const modulith::poly_float* memory = getOscilloscopeMemory();
#endif

  for (int samples = 0; samples < total_samples; samples += kBufferSize) {
    engine_->correctToTime(current_time);
    current_time += kBufferSize * sample_time;
    engine_->process(kBufferSize);
    updateMemoryOutput(kBufferSize, engine_->output(0)->buffer);

    if (on_samples > samples && on_samples <= samples + kBufferSize) {
      for (int note : notes)
        engine_->noteOff(note, 0.5f, 0, 0);
    }

    for (int i = 0; i < kBufferSize; ++i) {
      modulith::mono_float t = (total_samples - samples) / (1.0f * kFadeSamples);
      t = modulith::utils::min(t, 1.0f);
      left_buffer[i] = t * engine_output[modulith::poly_float::kSize * i];
      right_buffer[i] = t * engine_output[modulith::poly_float::kSize * i + 1];
    }

    writer->writeFromFloatArrays(buffers, 2, kBufferSize);

#if JUCE_MODULE_AVAILABLE_juce_graphics
    int image_index = (samples * kVideoRate) / kSampleRate;
    if (image_index > current_image_index && render_images) {
      current_image_index = image_index;
      String number(image_index);
      while (number.length() < kImageNumberPlaces)
        number = "0" + number;

      File image_file = images_folder.getChildFile("rendered_image" + number + ".png");
      FileOutputStream image_file_stream(image_file);
      Image image(Image::RGB, kImageWidth, kImageHeight, true);
      Graphics g(image);
      g.fillAll(Colour(0xff1d2125));

      Path left_path;
      Path right_path;
      left_path.startNewSubPath(-2.0f, kImageHeight / 2);
      right_path.startNewSubPath(-2.0f, kImageHeight / 2);

      for (int i = 0; i < kOscilloscopeResolution; ++i) {
        float t = i / (kOscilloscopeResolution - 1.0f);
        float memory_spot = (1.0f * i * modulith::kOscilloscopeMemoryResolution) / kOscilloscopeResolution;
        int memory_index = memory_spot;
        float remainder = memory_spot - memory_index;
        modulith::poly_float from = memory[memory_index];
        modulith::poly_float to = memory[memory_index + 1];
        modulith::poly_float y =
            -modulith::utils::interpolate(from, to, remainder) * kImageHeight / 2.0f + kImageHeight / 2;
        left_path.lineTo(t * kImageWidth, y[0]);
        right_path.lineTo(t * kImageWidth, y[1]);
      }
      left_path.lineTo(kImageWidth + 2.0f, kImageHeight / 2.0f);
      right_path.lineTo(kImageWidth + 2.0f, kImageHeight / 2.0f);

      g.setColour(Colour(0x64aa88ff));
      g.fillPath(left_path);
      g.fillPath(right_path);

      g.setColour(Colour(0xffaa88ff));
      g.strokePath(left_path, PathStrokeType(2.0f, PathStrokeType::curved, PathStrokeType::rounded));
      g.strokePath(right_path, PathStrokeType(2.0f, PathStrokeType::curved, PathStrokeType::rounded));

      png.writeImageToStream(image, image_file_stream);
    }
#endif
  }

  writer->flush();
  file_stream->flush();

  writer = nullptr;
  file_stream.release();
}

void SynthBase::renderAudioForResynthesis(float* data, int samples, int note) {
  static constexpr int kPreProcessSamples = 44100;
  static constexpr int kBufferSize = 64;

  ScopedLock lock(getCriticalSection());

  double sample_time = 1.0 / getSampleRate();
  double current_time = -kPreProcessSamples * sample_time;

  engine_->allSoundsOff();
  for (int s = 0; s < kPreProcessSamples; s += kBufferSize) {
    engine_->correctToTime(current_time);
    current_time += kBufferSize * sample_time;
    engine_->process(kBufferSize);
  }

  engine_->noteOn(note, 0.7f, 0, 0);
  const modulith::poly_float* engine_output = engine_->output(0)->buffer;
  float max_value = 0.01f;
  for (int s = 0; s < samples; s += kBufferSize) {
    int num_samples = std::min(samples - s, kBufferSize);
    engine_->correctToTime(current_time);
    current_time += num_samples * sample_time;
    engine_->process(num_samples);

    for (int i = 0; i < num_samples; ++i) {
      float sample = engine_output[i][0];
      data[s + i] = sample;
      max_value = std::max(max_value, fabsf(sample));
    }
  }

  float scale = 1.0f / max_value;
  for (int s = 0; s < samples; ++s)
    data[s] *= scale;

  engine_->allSoundsOff();
}

bool SynthBase::saveToFile(File preset) {
  preset = preset.withFileExtension(String(modulith::kPresetExtension));

  File parent = preset.getParentDirectory();
  if (!parent.exists()) {
    if (!parent.createDirectory().wasOk() || !parent.hasWriteAccess())
      return false;
  }

  setPresetName(preset.getFileNameWithoutExtension());

  SynthGuiCallbacks* gui_interface = getGuiInterface();
  if (gui_interface)
    gui_interface->notifyFresh();

  if (preset.replaceWithText(saveToJson().dump())) {
    active_file_ = preset;
    return true;
  }
  return false;
}

bool SynthBase::saveToActiveFile() {
  if (!active_file_.exists())
    return false;

  // Never write into a legacy file or library: save a Modulith copy in the user presets
  // folder and continue from that (D-006).
  if (UserPaths::isLegacyFile(active_file_))
    return saveToFile(UserPaths::getUserPresetDirectory().getChildFile(active_file_.getFileName()));

  if (!active_file_.hasWriteAccess())
    return false;
  return saveToFile(active_file_);
}

void SynthBase::setMpeEnabled(bool enabled) {
  midi_manager_->setMpeEnabled(enabled);
}

void SynthBase::processHostBlock(AudioSampleBuffer* buffer, int channels, MidiBuffer& midi, int num_samples,
                                 double sample_rate, double& seconds_time) MODULITH_NONBLOCKING {
  MODULITH_PROFILE_SCOPE("processHostBlock");
  processModulationChanges();
  if (num_samples)
    processKeyboardEvents(midi, num_samples);

  double sample_time = 1.0 / sample_rate;
  for (int sample_offset = 0; sample_offset < num_samples;) {
    int chunk = std::min<int>(num_samples - sample_offset, modulith::kMaxBufferSize);

    engine_->correctToTime(seconds_time);
    processMidi(midi, sample_offset, sample_offset + chunk);
    processAudio(buffer, channels, chunk, sample_offset);

    seconds_time += chunk * sample_time;
    sample_offset += chunk;
  }
  MODULITH_PROFILE_FRAME();
}

void SynthBase::processAudio(AudioSampleBuffer* buffer, int channels, int samples, int offset) {
  engine_->process(samples);
  writeAudio(buffer, channels, samples, offset);
}

void SynthBase::processAudioWithInput(AudioSampleBuffer* buffer, const modulith::poly_float* input_buffer, int channels,
                                      int samples, int offset) {
  engine_->processWithInput(input_buffer, samples);
  writeAudio(buffer, channels, samples, offset);
}

void SynthBase::writeAudio(AudioSampleBuffer* buffer, int channels, int samples, int offset) {
  const modulith::mono_float* engine_output = (const modulith::mono_float*)engine_->output(0)->buffer;
  for (int channel = 0; channel < channels; ++channel) {
    float* channel_data = buffer->getWritePointer(channel, offset);

    for (int i = 0; i < samples; ++i) {
      channel_data[i] = engine_output[modulith::poly_float::kSize * i + channel];
      MODULITH_ASSERT(std::isfinite(channel_data[i]));
    }
  }

  updateMemoryOutput(samples, engine_->output(0)->buffer);
}

void SynthBase::processMidi(MidiBuffer& midi_messages, int start_sample, int end_sample) {
  bool process_all = end_sample == 0;
  for (const MidiMessageMetadata message : midi_messages) {
    int midi_sample = message.samplePosition;
    if (process_all || (midi_sample >= start_sample && midi_sample < end_sample))
      midi_manager_->processMidiMessage(message.getMessage(), midi_sample - start_sample);
  }
}

void SynthBase::processKeyboardEvents(MidiBuffer& buffer, int num_samples) {
  midi_manager_->replaceKeyboardMessages(buffer, num_samples);
}

void SynthBase::processModulationChanges() {
  modulith::modulation_change change;
  while (getNextModulationChange(change)) {
    if (change.disconnecting)
      engine_->disconnectModulation(change);
    else
      engine_->connectModulation(change);
  }
}

void SynthBase::updateMemoryOutput(int samples, const modulith::poly_float* audio) {
  for (int i = 0; i < samples; ++i)
    audio_memory_->push(audio[i]);

  modulith::mono_float last_played = engine_->getLastActiveNote();
  last_played = modulith::utils::clamp(last_played, kOutputWindowMinNote, kOutputWindowMaxNote);

  int num_pressed = engine_->getNumPressedNotes();
  int output_inc = std::max<int>(1, engine_->getSampleRate() / modulith::kOscilloscopeMemorySampleRate);
  int oscilloscope_samples = 2 * modulith::kOscilloscopeMemoryResolution;

  if (last_played && (last_played_note_ != last_played || num_pressed > last_num_pressed_)) {
    last_played_note_ = last_played;

    modulith::mono_float frequency = modulith::utils::midiNoteToFrequency(last_played_note_);
    modulith::mono_float period = engine_->getSampleRate() / frequency;
    int window_length = output_inc * modulith::kOscilloscopeMemoryResolution;

    memory_reset_period_ = period;
    while (memory_reset_period_ < window_length)
      memory_reset_period_ += memory_reset_period_;

    memory_reset_period_ = std::min(memory_reset_period_, 2.0f * window_length);
    memory_index_ = 0;
    modulith::utils::copyBuffer(oscilloscope_memory_, oscilloscope_memory_write_, oscilloscope_samples);
  }
  last_num_pressed_ = num_pressed;

  for (; memory_input_offset_ < samples; memory_input_offset_ += output_inc) {
    int input_index = modulith::utils::iclamp(memory_input_offset_, 0, samples);
    memory_index_ = modulith::utils::iclamp(memory_index_, 0, oscilloscope_samples - 1);
    MODULITH_ASSERT(input_index >= 0);
    MODULITH_ASSERT(input_index < samples);
    MODULITH_ASSERT(memory_index_ >= 0);
    MODULITH_ASSERT(memory_index_ < oscilloscope_samples);
    oscilloscope_memory_write_[memory_index_++] = audio[input_index];

    if (memory_index_ * output_inc >= memory_reset_period_) {
      memory_input_offset_ += memory_reset_period_ - memory_index_ * output_inc;
      memory_index_ = 0;
      modulith::utils::copyBuffer(oscilloscope_memory_, oscilloscope_memory_write_, oscilloscope_samples);
    }
  }

  memory_input_offset_ -= samples;
}

void SynthBase::armMidiLearn(const std::string& name) {
  midi_manager_->armMidiLearn(name);
}

void SynthBase::cancelMidiLearn() {
  midi_manager_->cancelMidiLearn();
}

void SynthBase::clearMidiLearn(const std::string& name) {
  midi_manager_->clearMidiLearn(name);
}

bool SynthBase::isMidiMapped(const std::string& name) {
  return midi_manager_->isMidiMapped(name);
}

void SynthBase::setAuthor(const String& author) {
  save_info_["author"] = author;
}

void SynthBase::setComments(const String& comments) {
  save_info_["comments"] = comments;
}

void SynthBase::setStyle(const String& style) {
  save_info_["style"] = style;
}

void SynthBase::setPresetName(const String& preset_name) {
  save_info_["preset_name"] = preset_name;
}

void SynthBase::setMacroName(int index, const String& macro_name) {
  save_info_["macro" + std::to_string(index + 1)] = macro_name;
}

String SynthBase::getAuthor() {
  return save_info_["author"];
}

String SynthBase::getComments() {
  return save_info_["comments"];
}

String SynthBase::getStyle() {
  return save_info_["style"];
}

String SynthBase::getPresetName() {
  return save_info_["preset_name"];
}

String SynthBase::getMacroName(int index) {
  String name = save_info_["macro" + std::to_string(index + 1)];
  if (name.trim().isEmpty())
    return "MACRO " + String(index + 1);
  return name;
}

const modulith::StereoMemory* SynthBase::getEqualizerMemory() {
  if (engine_)
    return engine_->getEqualizerMemory();
  return nullptr;
}

const modulith::StereoMemory* SynthBase::getEqualizerMemory(const std::string& id) {
  modulith::EffectRack* rack = engine_ ? engine_->getEffectRack()->rackOf(id) : nullptr;
  if (rack)
    return rack->getEqualizerMemory(id);
  return nullptr;
}

modulith::ModulationConnectionBank& SynthBase::getModulationBank() {
  return engine_->getModulationBank();
}

void SynthBase::notifyOversamplingChanged() {
  pauseProcessing(true);
  engine_->allSoundsOff();
  checkOversampling();
  pauseProcessing(false);
}

void SynthBase::checkOversampling() {
  return engine_->checkOversampling();
}
