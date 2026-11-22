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

// The noise generator: coloured noise (white, tilted up or down by up to 6 dB an octave), or
// noise that follows the keyboard: new random levels at the note's frequency, stepped or
// smoothed. Written for Modulith; the three kinds follow Phase Plant's noise generator
// (researched, not ported).

#pragma once

#include "processor.h"
#include "utils.h"

namespace modulith {
  class NoiseGenerator : public Processor {
    public:
      static constexpr int kShelves = 10; // one an octave from 20 Hz
      static constexpr mono_float kMaxAmplitude = 1.41421356237f;
      static constexpr mono_float kMaxSlope = 6.0f; // dB an octave, either way

      enum {
        kReset,
        kMidi,
        kTranspose,
        kTransposeQuantize,
        kTune,
        kLevel,
        kPan,
        kType,
        kColour,
        kStereo,
        kSameSeed,
        kNumInputs
      };

      enum {
        kRaw,
        kLevelled,
        kNumOutputs
      };

      enum Type {
        kColoured,
        kStepped,
        kSmooth,
        kNumTypes
      };

      NoiseGenerator();
      void process(int num_samples) override;
      // A clone gets its own noise (a copy would repeat the original's exactly).
      Processor* clone() const override {
        auto* copy = new NoiseGenerator(*this);
        copy->reseed();
        return copy;
      }
      void reseed();

    private:
      force_inline mono_float random(int lane) {
        // xorshift32: fast, and seedable per lane so "same seed" repeats exactly.
        uint32_t x = state_[lane];
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state_[lane] = x;
        return static_cast<mono_float>(x) * (2.0f / 4294967296.0f) - 1.0f;
      }

      uint32_t state_[4];
      mono_float phase_[2] = {};
      mono_float from_[4] = {};
      mono_float to_[4] = {};
      poly_float filter_[kShelves];
      poly_float pan_amplitude_;
      static uint32_t next_seed_;
  };
} // namespace modulith
