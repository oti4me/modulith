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

// Engine v2: a modulation routing (source → parameter). The curve, bipolar, stereo and
// remap math is the upstream ModulationConnectionProcessor's. Routings persist across
// program swaps like nodes, and keep per-voice-pair state.

#pragma once

#include "graph_common.h"
#include "line_generator.h"
#include "param.h"

#include <atomic>
#include <memory>
#include <span>
#include <string>

namespace modulith::graph {
  class Routing {
    public:
      enum Param {
        kAmount,
        kPower,
        kNumParams
      };

      static std::span<const ParamSpec> paramSpecs();

      explicit Routing(std::string id);
      Routing(const Routing&) = delete;
      Routing& operator=(const Routing&) = delete;

      const std::string& id() const { return id_; }

      ParamSlot& param(int index) { return params_[index]; }
      ParamSlot& amount() { return params_[kAmount]; }
      ParamSlot& power() { return params_[kPower]; }

      void setBipolar(bool bipolar) { bipolar_.store(bipolar, std::memory_order_relaxed); }
      bool bipolar() const { return bipolar_.load(std::memory_order_relaxed); }
      void setStereo(bool stereo) { stereo_.store(stereo, std::memory_order_relaxed); }
      bool stereo() const { return stereo_.load(std::memory_order_relaxed); }
      void setBypass(bool bypass) { bypass_.store(bypass, std::memory_order_relaxed); }
      bool bypass() const { return bypass_.load(std::memory_order_relaxed); }

      // Remap curve (linear by default). Edited in place by the UI, as upstream.
      LineGenerator* map() { return map_.get(); }

      // ---- Audio thread ----

      // Contribution from a control-rate source value, in destination units.
      poly_float controlValue(poly_float source_value, mono_float destination_range, mono_float fade);

      // Adds a control-rate contribution to an audio-rate destination, interpolated from the
      // previous block's value (snapping on voice reset).
      void addInterpolated(poly_float* dest, int num_samples, int slot, poly_float value, poly_mask reset_mask);

      // Adds an audio-rate source's contribution to an audio-rate destination.
      void addAudioRate(poly_float* dest, int num_samples, int slot, const poly_float* source,
                        mono_float destination_range, mono_float fade, poly_mask reset_mask);

      // Snapshot of a source value, read later in the block or in the next one (cycles and
      // crossings between the voice pass and the mono passes).
      void capture(int slot, poly_float value) { snapshot_[slot] = value; }
      poly_float snapshot(int slot) const { return snapshot_[slot]; }

      // Clears per-slot ramps so a bypassed or newly published routing starts from zero.
      void resetSlot(int slot);

    private:
      poly_float remap(poly_float value);

      std::string id_;
      ParamSlot params_[kNumParams];
      std::atomic<bool> bipolar_{ false };
      std::atomic<bool> stereo_{ false };
      std::atomic<bool> bypass_{ false };
      std::shared_ptr<LineGenerator> map_;

      poly_float amount_state_[kNumStateSlots] = {};
      poly_float power_state_[kNumStateSlots] = {};
      poly_float last_value_[kNumStateSlots] = {};
      poly_float snapshot_[kNumStateSlots] = {};
  };
} // namespace modulith::graph
