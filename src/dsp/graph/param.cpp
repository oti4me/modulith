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

#include "futils.h"
#include "utils.h"

namespace modulith::graph {
  namespace {
    constexpr mono_float kAudioSmoothCutoff = 5.0f;
    constexpr mono_float kControlSmoothCutoff = 20.0f;
    constexpr mono_float kSnapDistance = 1e-5f;
  } // namespace

  void ParamSlot::init(const ParamSpec& spec) {
    spec_ = &spec;
    base_.store(spec.default_value, std::memory_order_relaxed);
    block_start_ = block_end_ = spec.default_value;
    primed_ = false;
    if (spec.rate == ParamRate::kAudio)
      output_ = std::make_unique<Output>(kMaxBufferSize, kMaxOversample);
    else
      output_ = std::make_unique<cr::Output>();
    output_->buffer[0] = audioRate() ? poly_float(spec.default_value) : scaled(spec.default_value);
  }

  poly_float ParamSlot::scaled(poly_float raw) const {
    switch (spec_->scale) {
      case ParamScale::kNone: return raw;
      case ParamScale::kSquare: {
        poly_float value = utils::max(raw, 0.0f);
        return value * value + spec_->scale_offset;
      }
      case ParamScale::kCube: {
        poly_float value = utils::max(raw, 0.0f);
        return value * value * value + spec_->scale_offset;
      }
      case ParamScale::kQuart: {
        poly_float value = utils::max(raw, 0.0f);
        value *= value;
        return value * value + spec_->scale_offset;
      }
      case ParamScale::kSquareRoot: return utils::sqrt(utils::max(raw, 0.0f)) + spec_->scale_offset;
      case ParamScale::kExponential: return futils::pow(2.0f, utils::clamp(raw, spec_->min, spec_->max));
    }
    return raw;
  }

  void ParamSlot::beginBlock(int num_samples, bool modulated) {
    mono_float target = get();
    if (follow_) {
      // A twin's slot: the node's slot has already begun this block; take its ramp, so the
      // twin matches it exactly however many blocks the twin sat idle.
      block_start_ = follow_->block_start_;
      block_end_ = follow_->block_end_;
      target_ = follow_->target_;
      primed_ = true;
    }
    else if (!primed_ || !spec_->smooth) {
      block_start_ = block_end_ = target;
      primed_ = true;
    }
    else if (block_end_ == target) {
      // Settled: nothing to smooth.
      block_start_ = target;
      target_ = target;
    }
    else {
      block_start_ = block_end_;
      if (audioRate()) {
        // The per-sample one-pole over the block, in closed form.
        mono_float decay = futils::exp(-2.0f * kPi * kAudioSmoothCutoff * num_samples / sample_rate_);
        mono_float value = target + (block_start_ - target) * decay;
        block_end_ = std::abs(value - target) < kSnapDistance ? target : value;
      }
      else {
        mono_float decay = futils::exp(-2.0f * kPi * kControlSmoothCutoff * num_samples / sample_rate_);
        mono_float value = target + (block_start_ - target) * decay;
        block_end_ = std::abs(value - target) < kSnapDistance ? target : value;
      }
      target_ = target;
    }

    if (modulated) {
      clean_samples_ = 0; // routings write over the buffer this block
      return;
    }
    // A settled audio-rate value only needs filling when it changed or the block grew.
    if (audioRate() && block_start_ == block_end_ && clean_samples_ >= num_samples && clean_value_ == block_end_)
      return;
    writeBase(num_samples);
    if (audioRate() && block_start_ == block_end_) {
      clean_samples_ = num_samples;
      clean_value_ = block_end_;
    }
  }

  void ParamSlot::writeBase(int num_samples) {
    poly_float* buffer = output_->buffer;
    clean_samples_ = 0;
    if (!audioRate()) {
      buffer[0] = scaled(block_end_);
      return;
    }

    if (block_start_ == block_end_) {
      poly_float value = block_end_;
      for (int i = 0; i < num_samples; ++i)
        buffer[i] = value;
      return;
    }

    // Replays the one-pole from the block start, so every voice pair sees the same ramp.
    mono_float decay = futils::exp(-2.0f * kPi * kAudioSmoothCutoff / sample_rate_);
    mono_float value = block_start_;
    for (int i = 0; i < num_samples; ++i) {
      value = target_ + (value - target_) * decay;
      buffer[i] = value;
    }
    buffer[num_samples - 1] = block_end_;
  }
} // namespace modulith::graph
