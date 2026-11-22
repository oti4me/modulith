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

// The classic (analogue-style) oscillator: saw, pulse, dual saw, triangle or sine, with pulse
// width, hard sync, a sub-oscillator and unison. Edges are band-limited with polyBLEP
// corrections (the oscillator's own wraps and the sync resets). Written for Modulith; the
// feature set follows the classic oscillators of Surge XT and Phase Plant (researched, not
// ported).

#pragma once

#include "processor.h"
#include "utils.h"

namespace modulith {
  class AnalogOscillator : public Processor {
    public:
      static constexpr int kMaxUnison = 16;
      static constexpr mono_float kMaxAmplitude = 1.41421356237f;
      static constexpr mono_float kMaxSyncSemitones = 48.0f;

      enum {
        kReset,
        kMidi,
        kTranspose,
        kTransposeQuantize,
        kTune,
        kLevel,
        kPan,
        kShape,
        kWidth,
        kSync,
        kSubLevel,
        kSubOctave,
        kSubShape,
        kUnisonVoices,
        kUnisonDetune,
        kDetunePower,
        kStereoSpread,
        kPhase,
        kRandomPhase,
        kPitchMod, // another generator driving the pitch, in semitones (audio rate)
        kNumInputs
      };

      enum {
        kRaw,
        kLevelled,
        kNumOutputs
      };

      enum Shape {
        kSaw,
        kPulse,
        kDualSaw,
        kTriangle,
        kSine,
        kNumShapes
      };

      enum SubShape {
        kSubSquare,
        kSubSine,
        kSubTriangle,
        kNumSubShapes
      };

      AnalogOscillator();
      // The source an unconnected drive input reads: lets the kernel skip the work.
      void setQuiet(const Output* quiet) { quiet_ = quiet; }
      void process(int num_samples) override;
      Processor* clone() const override { return new AnalogOscillator(*this); }

      // One sample of a shape at phase `t` in [0, 1), without band-limiting (also what the
      // editor draws).
      static mono_float naive(int shape, mono_float t, mono_float width);

    private:
      const Output* quiet_ = nullptr;
      // One of the two voices a pair of lanes carries.
      struct Voice {
          mono_float master[kMaxUnison] = {};
          mono_float slave[kMaxUnison] = {};
          mono_float step[kMaxUnison] = {}; // the jump the last sync reset made
          mono_float sub = 0.0f;
          mono_float increment = 0.0f;
          mono_float width = 0.5f;
          mono_float ratio = 1.0f;
          mono_float sub_level = 0.0f;
          bool primed = false;
      };

      Voice voices_[2];
      poly_float pan_amplitude_;
      utils::RandomGenerator random_;
  };
} // namespace modulith
