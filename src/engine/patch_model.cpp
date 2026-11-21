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

#include "patch_model.h"

#include "effect_rack.h"
#include "producers_module.h"
#include "sound_engine.h"
#include "synth_base.h"

void PatchModel::add(const std::string& id, const std::string& type_id, const std::string& name) {
  const modulith::ModuleType* type = modulith::ModuleRegistry::instance().find(type_id);
  instances_.push_back({ id, type, name });
}

PatchModel PatchModel::fromSynth(SynthBase* synth) {
  PatchModel model;
  modulith::ProducersModule* producers = synth->getEngine()->getProducers();
  for (int i = 0; i < producers->numOscillatorSlots(); ++i) {
    if (producers->oscillatorAt(i))
      model.add("osc_" + std::to_string(i + 1), "gen.wavetable", "Osc " + std::to_string(i + 1));
  }
  model.add("sample", "gen.sampler", "Sampler");
  for (int i = 1; i <= modulith::kNumFilters; ++i)
    model.add("filter_" + std::to_string(i), "filter.classic", "Filter " + std::to_string(i));

  modulith::EffectRack* rack = synth->getEngine()->getEffectRack();
  for (const std::string& id : synth->effectOrderIds()) {
    const modulith::EffectInstance& instance = rack->instances()[rack->findInstance(id)];
    const modulith::ModuleType* type = modulith::ModuleRegistry::instance().find(instance.type);
    std::string name = type ? type->display_name : instance.id;
    std::string prefix = modulith::EffectRack::classicPrefix(instance.kind);
    if (instance.id.size() > prefix.size() + 1)
      name += " " + instance.id.substr(prefix.size() + 1);
    model.add(instance.id, instance.type, name);
  }

  for (const std::string& lane_id : rack->laneIds()) {
    model.add(lane_id, "mix.lane", "Lane " + lane_id.substr(5));
    modulith::EffectRack* lane = rack->lane(lane_id);
    for (int index : lane->order()) {
      const modulith::EffectInstance& instance = lane->instances()[index];
      const modulith::ModuleType* type = modulith::ModuleRegistry::instance().find(instance.type);
      std::string name = type ? type->display_name : instance.id;
      std::string prefix = modulith::EffectRack::classicPrefix(instance.kind);
      if (instance.id.size() > prefix.size() + 1)
        name += " " + instance.id.substr(prefix.size() + 1);
      model.add(instance.id, instance.type, name);
    }
  }

  for (int i = 1; i <= modulith::kNumLfos; ++i)
    model.add("lfo_" + std::to_string(i), "mod.lfo", "LFO " + std::to_string(i));
  for (int i = 1; i <= modulith::kNumEnvelopes; ++i)
    model.add("env_" + std::to_string(i), "mod.env", "Envelope " + std::to_string(i));
  for (int i = 1; i <= modulith::kNumRandomLfos; ++i)
    model.add("random_" + std::to_string(i), "mod.random", "Random " + std::to_string(i));
  for (const std::string& id : synth->modulatorIds()) {
    std::string kind = id.substr(0, id.find('_'));
    std::string number = id.substr(id.find('_') + 1);
    if (kind == "lfo")
      model.add(id, "mod.lfo", "LFO " + number);
    else if (kind == "env")
      model.add(id, "mod.env", "Envelope " + number);
    else
      model.add(id, "mod.random", "Random " + number);
  }
  int connections = synth->getModulationBank().numActive();
  for (int i = 1; i <= connections; ++i)
    model.add("modulation_" + std::to_string(i), "mod.connection", "Modulation " + std::to_string(i));
  return model;
}

PatchModel PatchModel::fromModuleList(const std::vector<std::pair<std::string, std::string>>& id_and_type) {
  PatchModel model;
  for (const auto& entry : id_and_type)
    model.add(entry.first, entry.second, entry.first);
  return model;
}

const PatchModel::Instance* PatchModel::find(const std::string& id) const {
  for (const Instance& instance : instances_) {
    if (instance.id == id)
      return &instance;
  }
  return nullptr;
}

std::string PatchModel::ownerOf(const std::string& control_name) const {
  const Instance* owner = nullptr;
  for (const Instance& instance : instances_) {
    const std::string& id = instance.id;
    if (control_name.size() > id.size() + 1 && control_name.compare(0, id.size(), id) == 0 &&
        control_name[id.size()] == '_' && (owner == nullptr || id.size() > owner->id.size()))
      owner = &instance;
  }
  return owner ? owner->id : kGlobalId;
}

std::string PatchModel::addressOf(const std::string& control_name) const {
  std::string owner = ownerOf(control_name);
  if (owner == kGlobalId)
    return owner + "." + control_name;
  return owner + "." + control_name.substr(owner.size() + 1);
}

std::string PatchModel::controlFor(const std::string& address) {
  size_t dot = address.find('.');
  if (dot == std::string::npos)
    return address;
  std::string id = address.substr(0, dot);
  std::string param = address.substr(dot + 1);
  if (id == kGlobalId)
    return param;
  return id + "_" + param;
}
