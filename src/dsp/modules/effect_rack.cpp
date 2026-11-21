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

      FilterFxModule(const Output* keytrack) : SynthModule(kNumInputs, 1) {
        filter_ = new FilterModule("filter_fx");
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
      SynthModule* effect_module = createEffectModule(kind);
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

  SynthModule* EffectRack::createEffectModule(constants::Effect kind) {
    switch (kind) {
      case constants::kChorus: return new ChorusModule(beats_per_second_);
      case constants::kCompressor: return new CompressorModule();
      case constants::kDelay: return new DelayModule(beats_per_second_);
      case constants::kDistortion: return new DistortionModule();
      case constants::kEq: {
        EqualizerModule* eq = new EqualizerModule();
        equalizer_memory_ = eq->getAudioMemory();
        return eq;
      }
      case constants::kFlanger: return new FlangerModule(beats_per_second_);
      case constants::kFilterFx: return new FilterFxModule(keytrack_);
      case constants::kPhaser: return new PhaserModule(beats_per_second_);
      case constants::kReverb: return new ReverbModule();
      default: return nullptr;
    }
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
} // namespace modulith
