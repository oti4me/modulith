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

#pragma once

#include "synth_module.h"

#include "synth_constants.h"

#include <string>
#include <vector>

namespace modulith {

  class StereoMemory;

  // One effect in the rack (S8/M1). `id` is stable and unique within the rack ("chorus" for
  // the classic instance of each type); `type` is the factory key ("fx.chorus").
  struct EffectInstance {
      std::string id;
      std::string type;
      constants::Effect kind = constants::kChorus;
      SynthModule* module = nullptr; // owned by the rack's processor router
      Value* on = nullptr;
  };

  // The master effects lane: an ordered list of effect instances (replaces the fixed-slot
  // ReorderableEffectChain). Effects are processed in order(); disabled ones are skipped.
  // Built with the classic nine (one of each type, ids = classic names). While the rack is
  // still that classic set, the processing order follows the effect_chain_order parameter
  // (v1 presets and host automation); structural edits switch to an explicit order.
  class EffectRack : public SynthModule {
    public:
      enum {
        kAudio,
        kOrder,
        kNumInputs
      };

      // Upper bound on instances; storage for the processing order is reserved up front so
      // reordering never allocates on the audio thread.
      static constexpr int kMaxInstances = 64;

      // classic: the master chain with the nine classic instances; otherwise an empty lane
      // chain (S11) owned by a master rack.
      EffectRack(const Output* beats_per_second, const Output* keytrack, bool classic = true);

      virtual void process(int num_samples) override;
      virtual void hardReset() override;
      virtual void processWithInput(const poly_float* audio_in, int num_samples) override;
      virtual Processor* clone() const override { return new EffectRack(*this); }

      virtual void correctToTime(double seconds) override;

      // Factory keys for the classic effect types ("fx.chorus", ...).
      static std::string typeName(constants::Effect kind);
      static bool kindFromTypeName(const std::string& type, constants::Effect& kind);

      // First instance of a type (the classic instance), or nullptr if none remains.
      SynthModule* getEffect(constants::Effect kind) const;
      const std::vector<EffectInstance>& instances() const { return instances_; }
      // Processing order, as indices into instances().
      const std::vector<int>& order() const { return order_; }
      bool usesLegacyOrder() const { return legacy_order_; }

      const StereoMemory* getEqualizerMemory() { return equalizer_memory_; }
      // Spectrum memory of a specific EQ instance (UI, S8 step 4); nullptr if `id` is not an EQ.
      const StereoMemory* getEqualizerMemory(const std::string& id);

      // Structural edits (S8). Message thread only, with audio paused by the caller
      // (SynthBase does both). The first edit switches from the legacy order parameter to
      // an explicit order.
      //   addEffect: appends a new instance ("chorus_2", ...) with default settings, off.
      //   duplicateEffect: adds a copy of an instance's settings right after it.
      //   removeEffect: removes it from processing. The module is retired (disabled and
      //     kept until the rack is destroyed) because the UI may still hold pointers into
      //     it; M6 replaces this with deferred deletion.
      // Return the new id / success; "" or false when the id is unknown or the rack is full.
      std::string addEffect(constants::Effect kind);
      std::string duplicateEffect(const std::string& id);
      bool removeEffect(const std::string& id);
      bool moveEffect(const std::string& id, int position);
      int findInstance(const std::string& id) const; // index into instances(), or -1

      // Layout (presets, S8 step 3). resetToClassic(): exactly the classic nine, in classic
      // order, following the legacy order parameter (v1 presets, Init). setLayout(): the
      // given instances (id + kind) in the given order, explicit order; ids not in
      // `instances` are removed, unknown ids in `order` are ignored, unlisted instances
      // are appended. Message thread, audio paused.
      struct LayoutEntry {
          std::string id;
          constants::Effect kind;
      };
      void resetToClassic();
      void setLayout(const std::vector<LayoutEntry>& instances, const std::vector<std::string>& order);

      static std::string classicPrefix(constants::Effect kind);

      // Lanes (S11): parallel effect chains owned by the master rack. Each is fed the
      // master's input scaled by "<lane>_send" (before the master chain), runs its own chain
      // and is mixed into the master's output scaled by "<lane>_gain", unless "<lane>_mute".
      // Effect ids are unique across the master and its lanes. Message thread, audio paused.
      static constexpr int kMaxLanes = 7; // besides the master chain
      std::string addLane();
      bool removeLane(const std::string& id);
      EffectRack* lane(const std::string& id);
      std::vector<std::string> laneIds() const;
      EffectRack* rackOf(const std::string& effect_id); // this rack or one of its lanes
      bool isIdInUse(const std::string& id) const;
      // Inserts an instance with a given id (layouts); "" when the id is taken or full.
      std::string addEffectNamed(constants::Effect kind, const std::string& id);
      void setOversampleAmount(int oversample) override;

    protected:
      SynthModule* createEffectModule(constants::Effect kind, const std::string& prefix);
      EffectInstance& insertInstance(constants::Effect kind, const std::string& prefix, int position);
      void useExplicitOrder() { legacy_order_ = false; }

      const StereoMemory* equalizer_memory_;
      const Output* beats_per_second_;
      const Output* keytrack_;
      std::vector<EffectInstance> instances_;
      std::vector<int> order_;
      std::vector<std::shared_ptr<SynthModule>> retired_; // shared: the rack is copyable (clone)
      bool legacy_order_;
      float last_order_;

      struct Lane {
          std::string id;
          EffectRack* rack;
          Value* send;
          Value* gain;
          Value* mute;
          std::shared_ptr<Output> buffer;
          mono_float last_send = 0.0f;
          mono_float last_gain = 0.0f;
      };
      std::vector<Lane> lanes_;
      EffectRack* owner_ = nullptr; // the master rack, for lane racks

      MODULITH_LEAK_DETECTOR(EffectRack)
  };
} // namespace modulith
