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

#include "param.h"

namespace modulith::graph {
  void ParamSlot::init(const ParamSpec& spec) {
    spec_ = &spec;
    base_.store(spec.default_value, std::memory_order_relaxed);
    block_start_ = block_end_ = spec.default_value;
    primed_ = false;
    if (spec.rate == ParamRate::kAudio)
      output_ = std::make_unique<Output>(kMaxBufferSize, kMaxOversample);
    else
      output_ = std::make_unique<cr::Output>();
    output_->buffer[0] = spec.default_value;
  }

  void ParamSlot::beginBlock(int num_samples, bool modulated) {
    mono_float target = base_.load(std::memory_order_relaxed);
    if (!primed_ || !spec_->smooth) {
      block_start_ = target;
      primed_ = true;
    }
    else
      block_start_ = block_end_;
    block_end_ = target;

    if (!modulated)
      writeBase(num_samples);
  }

  void ParamSlot::writeBase(int num_samples) {
    poly_float* buffer = output_->buffer;
    if (!audioRate()) {
      buffer[0] = block_end_;
      return;
    }

    if (block_start_ == block_end_) {
      poly_float value = block_end_;
      for (int i = 0; i < num_samples; ++i)
        buffer[i] = value;
      return;
    }

    mono_float delta = (block_end_ - block_start_) / num_samples;
    mono_float value = block_start_;
    for (int i = 0; i < num_samples; ++i) {
      value += delta;
      buffer[i] = value;
    }
  }
} // namespace modulith::graph
