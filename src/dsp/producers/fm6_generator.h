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

// The six-operator FM generator: two voices of the ported engine (fm6/dx7.h) per kernel, on
// the shared generator frame. The engine runs in blocks of 64 samples; each voice keeps one
// block in hand and refills it when it runs out, so nothing is delayed.

#pragma once

#include "fm6/dx7.h"
#include "simple_generators.h"

#include <array>
#include <atomic>
#include <memory>

namespace modulith {
  // The voice patch every kernel of a module plays (the message thread writes it, the voices
  // read it when its version moves on).
  struct Fm6Patch {
      std::array<std::atomic<uint8_t>, fm6::kPatchSize> bytes;
      std::atomic<uint32_t> version{ 0 };

      Fm6Patch() { set(fm6::initVoice().data()); }
      // Kept within range first.
      void set(const uint8_t* patch) {
        std::array<uint8_t, fm6::kPatchSize> clean;
        std::copy(patch, patch + fm6::kPatchSize, clean.begin());
        fm6::sanitise(clean.data());
        for (int i = 0; i < fm6::kPatchSize; ++i)
          bytes[static_cast<size_t>(i)].store(clean[static_cast<size_t>(i)], std::memory_order_relaxed);
        version.fetch_add(1, std::memory_order_release);
      }
      void get(uint8_t* into) const {
        for (int i = 0; i < fm6::kPatchSize; ++i)
          into[i] = bytes[static_cast<size_t>(i)].load(std::memory_order_relaxed);
      }
  };

  class Fm6Generator : public GeneratorKernel {
    public:
      enum {
        kWheelPitch = kNumCommonInputs,
        kWheelAmp,
        kWheelEg,
        kPressurePitch,
        kPressureAmp,
        kPressureEg,
        kBrightness,
        kTime,
        kEvent, // not parameters from here: the voice's events (key up), velocity, wheel, pressure
        kVelocity,
        kModWheel,
        kPressure,
        kActive, // the voice is sounding (it may have started before this kernel first ran)
        kHeld, // its key is down
        kNumInputs
      };
      // The engine's sum for a single operator heard at full level is 1 << 25: this puts it
      // at half scale, so the six of algorithm 32 at full level stay within a few times that.
      static constexpr mono_float kOutputScale = 1.0f / static_cast<mono_float>(1 << 26);
      // Brightness at its ends: modulators 12 dB up or down.
      static constexpr int32_t kBrightnessRange = 2 << 24;
      // Time at its ends: every envelope rate 40 DX steps slower (1) or faster (-1).
      static constexpr int kTimeRange = 40;

      Fm6Generator();
      // Each clone has its own voices (they point at its own rate tables) and plays the same patch.
      Fm6Generator(const Fm6Generator& other);
      void process(int num_samples) override;
      Processor* clone() const override { return new Fm6Generator(*this); }

      // The module's patch (read again on the next block).
      void setPatch(std::shared_ptr<Fm6Patch> patch) {
        patch_ = std::move(patch);
        local_version_ = ~0u;
      }
      // The lanes whose voice still sounds (its carriers' envelopes have not finished).
      poly_mask playing() const;

    private:
      struct Voice {
          fm6::Voice engine;
          int32_t block[fm6::kN] = {};
          int read = fm6::kN;
          int midinote = 60; // the note the engine was started on (with the patch's transpose)
          int velocity = 100;
      };
      void refill(Voice& voice, int32_t pitch_offset, const fm6::Controllers& controllers, int32_t modulator_offset);

      std::shared_ptr<Fm6Patch> patch_;
      uint8_t local_[fm6::kPatchSize] = {};
      uint32_t local_version_ = 0;
      fm6::Rates rates_;
      double rate_ = 0.0;
      Voice voices_[2];
  };
} // namespace modulith
