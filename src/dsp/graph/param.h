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

// Engine v2: parameter schema and the runtime slot a node reads its value from.

#pragma once

#include "graph_common.h"
#include "processor.h"

#include <atomic>
#include <memory>
#include <string>

namespace modulith {
  struct ValueDetails;
}

namespace modulith::graph {
  enum class ParamRate : uint8_t {
    kControl, // one value per block
    kAudio // one value per sample
  };

  struct ParamSpec {
      std::string name;
      mono_float min = 0.0f;
      mono_float max = 1.0f;
      mono_float default_value = 0.0f;
      ParamRate rate = ParamRate::kControl;
      // Audio-rate only: ramp the base value across the block when it changes.
      bool smooth = false;
      // Display metadata for the UI (units, scale, display name), when the type has it.
      const ValueDetails* details = nullptr;
  };

  // One parameter of one node (or routing). The UI and host write the base value from any
  // thread; the audio thread turns base + modulation into the buffer the DSP reads.
  class ParamSlot {
    public:
      ParamSlot() = default;
      ParamSlot(const ParamSlot&) = delete;
      ParamSlot& operator=(const ParamSlot&) = delete;

      void init(const ParamSpec& spec);

      const ParamSpec& spec() const { return *spec_; }
      mono_float range() const { return spec_->max - spec_->min; }
      bool audioRate() const { return spec_->rate == ParamRate::kAudio; }

      void set(mono_float value) { base_.store(value, std::memory_order_relaxed); }
      mono_float get() const { return base_.load(std::memory_order_relaxed); }

      // What the DSP reads: one value (control rate) or one block (audio rate).
      Output* output() { return output_.get(); }
      const Output* output() const { return output_.get(); }

      // Audio thread, once per block before anything reads the slot. Advances the base
      // value's smoothing; when nothing modulates the slot, writes the final value too.
      void beginBlock(int num_samples, bool modulated);

      // Audio thread: write the base value (ramped when smoothing) as the starting point
      // that routings add to.
      void writeBase(int num_samples);

      poly_float baseEnd() const { return block_end_; }

    private:
      const ParamSpec* spec_ = nullptr;
      std::atomic<mono_float> base_{ 0.0f };
      mono_float block_start_ = 0.0f;
      mono_float block_end_ = 0.0f;
      bool primed_ = false;
      std::unique_ptr<Output> output_;
  };
} // namespace modulith::graph
