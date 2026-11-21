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
#include "filter_module.h"
#include "phaser_module.h"
#include "reverb_module.h"
#include "synth_strings.h"

namespace modulith {

  class FilterFxModule : public SynthModule {
    public:
      enum {
        kAudio,
        kKeytrack,
        kNumInputs
      };

      FilterFxModule(const Output* keytrack, const std::string& prefix = "filter_fx") : SynthModule(kNumInputs, 1) {
        filter_ = new FilterModule(prefix);
        filter_->setCreateOnValue(false);
        filter_->setMono(true);
        addSubmodule(filter_);
        addProcessor(filter_);
        filter_->useOutput(output());
        filter_->plug(&input_, FilterModule::kAudio);
        filter_->plug(keytrack, FilterModule::kKeytrack);
      }

      void processWithInput(const poly_float* audio_in, int num_samples) override {
        utils::copyBuffer(input_.buffer, audio_in, num_samples);
        filter_->process(num_samples);
      }

      void setOversampleAmount(int oversampling) override {
        input_.ensureBufferSize(kMaxBufferSize * oversampling);
        SynthModule::setOversampleAmount(oversampling);
      }

    private:
      FilterModule* filter_;
      Output input_;
  };

  namespace {
    const char* const kTypeNames[constants::kNumEffects] = {
      "fx.chorus", "fx.compressor", "fx.delay",  "fx.distortion", "fx.eq",
      "fx.filter", "fx.flanger",    "fx.phaser", "fx.reverb",
    };
  } // namespace

  std::string EffectRack::typeName(constants::Effect kind) {
    return kTypeNames[kind];
  }

  bool EffectRack::kindFromTypeName(const std::string& type, constants::Effect& kind) {
    for (int i = 0; i < constants::kNumEffects; ++i) {
      if (type == kTypeNames[i]) {
        kind = static_cast<constants::Effect>(i);
        return true;
      }
    }
    return false;
  }

  EffectRack::EffectRack(const Output* beats_per_second, const Output* keytrack) :
      modulith::SynthModule(kNumInputs, 1), equalizer_memory_(nullptr), beats_per_second_(beats_per_second),
      keytrack_(keytrack), legacy_order_(true), last_order_(0.0f) {
    instances_.reserve(kMaxInstances);
    order_.reserve(kMaxInstances);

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
    switch (kind) {
      case constants::kChorus: return new ChorusModule(beats_per_second_, prefix);
      case constants::kCompressor: return new CompressorModule(prefix);
      case constants::kDelay: return new DelayModule(beats_per_second_, prefix);
      case constants::kDistortion: return new DistortionModule(prefix);
      case constants::kEq: {
        EqualizerModule* eq = new EqualizerModule(prefix);
        if (equalizer_memory_ == nullptr) // the EQ display shows the first EQ
          equalizer_memory_ = eq->getAudioMemory();
        return eq;
      }
      case constants::kFlanger: return new FlangerModule(beats_per_second_, prefix);
      case constants::kFilterFx: return new FilterFxModule(keytrack_, prefix);
      case constants::kPhaser: return new PhaserModule(beats_per_second_, prefix);
      case constants::kReverb: return new ReverbModule(prefix);
      default: return nullptr;
    }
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
    while (findInstance(classic + "_" + std::to_string(number)) >= 0)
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
