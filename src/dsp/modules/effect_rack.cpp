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

#include "effect_rack.h"

#include "chorus_module.h"
#include "compressor_module.h"
#include "delay_module.h"
#include "distortion_module.h"
#include "equalizer_module.h"
#include "flanger_module.h"
#include "filter_fx_module.h"
#include "filter_module.h"
#include "module_registry.h"
#include "phaser_module.h"
#include "reverb_module.h"
#include "synth_strings.h"

namespace modulith {


  std::string EffectRack::typeName(constants::Effect kind) {
    return ModuleRegistry::instance().effectType(kind)->id;
  }

  bool EffectRack::kindFromTypeName(const std::string& type, constants::Effect& kind) {
    const ModuleType* module_type = ModuleRegistry::instance().find(type);
    if (module_type == nullptr || module_type->effect_kind < 0)
      return false;
    kind = static_cast<constants::Effect>(module_type->effect_kind);
    return true;
  }

  EffectRack::EffectRack(const Output* beats_per_second, const Output* keytrack, bool classic) :
      modulith::SynthModule(kNumInputs, 1), equalizer_memory_(nullptr), beats_per_second_(beats_per_second),
      keytrack_(keytrack), legacy_order_(classic), last_order_(0.0f) {
    instances_.reserve(kMaxInstances);
    order_.reserve(kMaxInstances);
    lanes_.reserve(kMaxLanes);
    if (!classic)
      return;

    int classic_order[constants::kNumEffects];
    for (int i = 0; i < constants::kNumEffects; ++i) {
      constants::Effect kind = static_cast<constants::Effect>(i);
      SynthModule* effect_module = createEffectModule(kind, classicPrefix(kind));
      MODULITH_ASSERT(effect_module);

      addSubmodule(effect_module);
      addProcessor(effect_module);

      EffectInstance instance;
      instance.id = strings::kEffectOrder[i];
      instance.type = typeName(kind);
      instance.kind = kind;
      instance.module = effect_module;
      instance.on = createBaseControl(strings::kEffectOrder[i] + "_on");
      instances_.push_back(instance);
      order_.push_back(i);
      classic_order[i] = i;
    }

    last_order_ = utils::encodeOrderToFloat(classic_order, constants::kNumEffects);
  }

  std::string EffectRack::classicPrefix(constants::Effect kind) {
    return strings::kEffectOrder[kind];
  }

  SynthModule* EffectRack::createEffectModule(constants::Effect kind, const std::string& prefix) {
    ModuleContext context;
    context.beats_per_second = beats_per_second_;
    context.keytrack = keytrack_;
    SynthModule* module = ModuleRegistry::instance().effectType(kind)->create(context, prefix);
    if (kind == constants::kEq && equalizer_memory_ == nullptr) // the EQ display shows the first EQ
      equalizer_memory_ = static_cast<EqualizerModule*>(module)->getAudioMemory();
    return module;
  }

  int EffectRack::findInstance(const std::string& id) const {
    for (int i = 0; i < static_cast<int>(instances_.size()); ++i) {
      if (instances_[i].id == id)
        return i;
    }
    return -1;
  }

  EffectInstance& EffectRack::insertInstance(constants::Effect kind, const std::string& prefix, int position) {
    SynthModule* module = createEffectModule(kind, prefix);
    addSubmodule(module);
    addProcessor(module);
    module->init();
    module->setOversampleAmount(getOversampleAmount());
    module->setSampleRate(getSampleRate());
    module->enable(false);

    EffectInstance instance;
    instance.id = prefix;
    instance.type = typeName(kind);
    instance.kind = kind;
    instance.module = module;
    instance.on = createBaseControl(prefix + "_on");
    instances_.push_back(instance);

    position = std::max(0, std::min(position, static_cast<int>(order_.size())));
    order_.insert(order_.begin() + position, static_cast<int>(instances_.size()) - 1);
    return instances_.back();
  }

  std::string EffectRack::addEffect(constants::Effect kind) {
    if (static_cast<int>(instances_.size()) >= kMaxInstances)
      return "";
    useExplicitOrder();

    std::string classic = classicPrefix(kind);
    int number = 2;
    while (isIdInUse(classic + "_" + std::to_string(number)))
      number++;
    return insertInstance(kind, classic + "_" + std::to_string(number), static_cast<int>(order_.size())).id;
  }

  std::string EffectRack::duplicateEffect(const std::string& id) {
    int source_index = findInstance(id);
    if (source_index < 0)
      return "";
    // Copy the settings by name before addEffect can move instances_.
    std::string source_prefix = instances_[source_index].id;
    constants::Effect kind = instances_[source_index].kind;
    control_map source_controls = instances_[source_index].module->getControls();
    mono_float source_on = instances_[source_index].on->value();

    std::string new_id = addEffect(kind);
    if (new_id.empty())
      return "";
    EffectInstance& copy = instances_[findInstance(new_id)];
    for (auto& control : copy.module->getControls()) {
      std::string suffix = control.first.substr(new_id.size());
      auto source = source_controls.find(source_prefix + suffix);
      if (source != source_controls.end())
        control.second->set(source->second->value());
    }
    copy.on->set(source_on);

    // Place it right after the source.
    int source_position = static_cast<int>(std::find(order_.begin(), order_.end(), source_index) - order_.begin());
    moveEffect(new_id, source_position + 1);
    return new_id;
  }

  bool EffectRack::removeEffect(const std::string& id) {
    int index = findInstance(id);
    if (index < 0)
      return false;
    useExplicitOrder();

    EffectInstance instance = instances_[index];
    instance.module->enable(false);
    removeSubmodule(instance.module);
    removeProcessor(instance.module); // releases ownership to us
    removeBaseControl(instance.id + "_on");
    retired_.emplace_back(instance.module); // takes ownership

    instances_.erase(instances_.begin() + index);
    order_.erase(std::remove(order_.begin(), order_.end(), index), order_.end());
    for (int& position : order_) {
      if (position > index)
        position--;
    }

    if (instance.kind == constants::kEq) {
      equalizer_memory_ = nullptr;
      if (SynthModule* eq = getEffect(constants::kEq))
        equalizer_memory_ = static_cast<EqualizerModule*>(eq)->getAudioMemory();
    }
    return true;
  }

  bool EffectRack::moveEffect(const std::string& id, int position) {
    int index = findInstance(id);
    if (index < 0)
      return false;
    useExplicitOrder();

    order_.erase(std::remove(order_.begin(), order_.end(), index), order_.end());
    position = std::max(0, std::min(position, static_cast<int>(order_.size())));
    order_.insert(order_.begin() + position, index);
    return true;
  }

  SynthModule* EffectRack::getEffect(constants::Effect kind) const {
    for (const EffectInstance& instance : instances_) {
      if (instance.kind == kind)
        return instance.module;
    }
    return nullptr;
  }

  void EffectRack::process(int num_samples) {
    MODULITH_PROFILE_SCOPE("EffectRack::process");
    const poly_float* audio_in = input(kAudio)->source->buffer;
    processWithInput(audio_in, num_samples);
  }

  void EffectRack::processWithInput(const poly_float* audio_in, int num_samples) {
    // Lane sends take the dry input before the master chain (S11). No lanes: unchanged path.
    for (Lane& lane : lanes_) {
      mono_float send = lane.mute->value() != 0.0f ? 0.0f : lane.send->value();
      mono_float delta = (send - lane.last_send) / num_samples;
      poly_float* lane_in = lane.buffer->buffer;
      mono_float level = lane.last_send;
      for (int i = 0; i < num_samples; ++i) {
        level += delta;
        lane_in[i] = audio_in[i] * level;
      }
      lane.last_send = send;
    }

    if (legacy_order_) {
      mono_float float_order = std::round(input(kOrder)->at(0)[0]);
      if (float_order != last_order_) {
        int classic_order[constants::kNumEffects];
        utils::decodeFloatToOrder(classic_order, float_order, constants::kNumEffects);
        for (int i = 0; i < constants::kNumEffects; ++i)
          order_[i] = classic_order[i]; // classic instance i is kind i while legacy_order_
      }
      last_order_ = float_order;
    }

    for (int index : order_) {
      MODULITH_ASSERT(utils::isFinite(audio_in, num_samples));

      EffectInstance& instance = instances_[index];
      bool on = instance.on->value();
      bool enabled = instance.module->enabled();
      if (on != enabled)
        instance.module->enable(on);

      if (on) {
        instance.module->processWithInput(audio_in, num_samples);
        audio_in = instance.module->output(0)->buffer;
      }
    }

    MODULITH_ASSERT(utils::isFinite(audio_in, num_samples));
    utils::copyBuffer(output()->buffer, audio_in, num_samples);

    for (Lane& lane : lanes_) {
      lane.rack->processWithInput(lane.buffer->buffer, num_samples);
      const poly_float* lane_out = lane.rack->output()->buffer;
      mono_float gain = lane.mute->value() != 0.0f ? 0.0f : lane.gain->value();
      mono_float delta = (gain - lane.last_gain) / num_samples;
      mono_float level = lane.last_gain;
      poly_float* dest = output()->buffer;
      for (int i = 0; i < num_samples; ++i) {
        level += delta;
        dest[i] += lane_out[i] * level;
      }
      lane.last_gain = gain;
    }
  }

  void EffectRack::setOversampleAmount(int oversample) {
    SynthModule::setOversampleAmount(oversample);
    for (Lane& lane : lanes_)
      lane.buffer->ensureBufferSize(kMaxBufferSize * oversample);
  }

  bool EffectRack::isIdInUse(const std::string& id) const {
    const EffectRack* root = owner_ ? owner_ : this;
    if (root->findInstance(id) >= 0)
      return true;
    for (const Lane& lane : root->lanes_) {
      if (lane.rack->findInstance(id) >= 0)
        return true;
    }
    return false;
  }

  std::string EffectRack::addEffectNamed(constants::Effect kind, const std::string& id) {
    if (static_cast<int>(instances_.size()) >= kMaxInstances || isIdInUse(id))
      return "";
    useExplicitOrder();
    return insertInstance(kind, id, static_cast<int>(order_.size())).id;
  }

  std::vector<std::string> EffectRack::laneIds() const {
    std::vector<std::string> ids;
    for (const Lane& lane : lanes_)
      ids.push_back(lane.id);
    return ids;
  }

  EffectRack* EffectRack::lane(const std::string& id) {
    for (Lane& lane : lanes_) {
      if (lane.id == id)
        return lane.rack;
    }
    return nullptr;
  }

  EffectRack* EffectRack::rackOf(const std::string& effect_id) {
    if (findInstance(effect_id) >= 0)
      return this;
    for (Lane& lane : lanes_) {
      if (lane.rack->findInstance(effect_id) >= 0)
        return lane.rack;
    }
    return nullptr;
  }

  std::string EffectRack::addLane() {
    if (owner_ || static_cast<int>(lanes_.size()) >= kMaxLanes)
      return "";
    std::string id;
    for (int number = 2; number <= kMaxLanes + 1 && id.empty(); ++number) {
      std::string candidate = "lane_" + std::to_string(number);
      if (lane(candidate) == nullptr)
        id = candidate;
    }

    Lane lane;
    lane.id = id;
    lane.rack = new EffectRack(beats_per_second_, keytrack_, false);
    lane.rack->owner_ = this;
    addSubmodule(lane.rack);
    addProcessor(lane.rack);
    lane.rack->init();
    lane.rack->setOversampleAmount(getOversampleAmount());
    lane.rack->setSampleRate(getSampleRate());
    lane.rack->enable(false); // processed by the master rack, not by the router
    lane.send = createBaseControl(id + "_send");
    lane.gain = createBaseControl(id + "_gain");
    lane.mute = createBaseControl(id + "_mute");
    lane.buffer = std::make_shared<Output>();
    lane.buffer->ensureBufferSize(kMaxBufferSize * getOversampleAmount());
    lane.last_send = 0.0f; // ramp in
    lane.last_gain = 0.0f;
    lanes_.push_back(lane);
    return id;
  }

  bool EffectRack::removeLane(const std::string& id) {
    auto found = std::find_if(lanes_.begin(), lanes_.end(), [&id](const Lane& lane) { return lane.id == id; });
    if (found == lanes_.end())
      return false;
    EffectRack* rack = found->rack;
    removeSubmodule(rack);
    removeProcessor(rack); // releases ownership to us
    removeBaseControl(id + "_send");
    removeBaseControl(id + "_gain");
    removeBaseControl(id + "_mute");
    retired_.emplace_back(rack);
    lanes_.erase(found);
    return true;
  }

  void EffectRack::hardReset() {
    for (EffectInstance& instance : instances_)
      instance.module->hardReset();
  }

  void EffectRack::correctToTime(double seconds) {
    for (EffectInstance& instance : instances_)
      instance.module->correctToTime(seconds);
  }
  void EffectRack::resetToClassic() {
    // Drop non-classic instances, restore missing classic ones.
    std::vector<std::string> extra;
    for (const EffectInstance& instance : instances_) {
      if (instance.id != classicPrefix(instance.kind))
        extra.push_back(instance.id);
    }
    for (const std::string& id : extra)
      removeEffect(id);
    for (int i = 0; i < constants::kNumEffects; ++i) {
      constants::Effect kind = static_cast<constants::Effect>(i);
      if (findInstance(classicPrefix(kind)) < 0)
        insertInstance(kind, classicPrefix(kind), static_cast<int>(order_.size()));
    }

    // Legacy ordering decodes into "instance i is kind i".
    std::sort(instances_.begin(), instances_.end(),
              [](const EffectInstance& a, const EffectInstance& b) { return a.kind < b.kind; });
    order_.clear();
    for (int i = 0; i < constants::kNumEffects; ++i)
      order_.push_back(i);
    legacy_order_ = true;
    last_order_ = -1.0f; // re-decode the order parameter on the next block

    if (SynthModule* eq = getEffect(constants::kEq))
      equalizer_memory_ = static_cast<EqualizerModule*>(eq)->getAudioMemory();
  }

  void EffectRack::setLayout(const std::vector<LayoutEntry>& instances, const std::vector<std::string>& order) {
    resetToClassic();

    for (const LayoutEntry& entry : instances) {
      if (findInstance(entry.id) < 0 && static_cast<int>(instances_.size()) < kMaxInstances)
        insertInstance(entry.kind, entry.id, static_cast<int>(order_.size()));
    }
    std::vector<std::string> unlisted;
    for (const EffectInstance& instance : instances_) {
      bool listed = false;
      for (const LayoutEntry& entry : instances)
        listed = listed || entry.id == instance.id;
      if (!listed)
        unlisted.push_back(instance.id);
    }
    for (const std::string& id : unlisted)
      removeEffect(id);

    std::vector<int> new_order;
    for (const std::string& id : order) {
      int index = findInstance(id);
      if (index >= 0 && std::find(new_order.begin(), new_order.end(), index) == new_order.end())
        new_order.push_back(index);
    }
    for (int index = 0; index < static_cast<int>(instances_.size()); ++index) {
      if (std::find(new_order.begin(), new_order.end(), index) == new_order.end())
        new_order.push_back(index);
    }
    order_.assign(new_order.begin(), new_order.end());
    legacy_order_ = false;
  }

  const StereoMemory* EffectRack::getEqualizerMemory(const std::string& id) {
    int index = findInstance(id);
    if (index < 0 || instances_[index].kind != constants::kEq)
      return nullptr;
    return static_cast<EqualizerModule*>(instances_[index].module)->getAudioMemory();
  }

} // namespace modulith
