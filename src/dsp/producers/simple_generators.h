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

// Generators written for Modulith (the feature sets follow Surge XT's String, FM, Sine and
// Alias oscillators and Pigments' Modal engine: researched, not ported). They share one
// frame: the played note with transpose, key snapping and tune; a raw output and a levelled,
// panned one; two voices per kernel (a pair of lanes each).

#pragma once

#include "processor.h"
#include "sample_source.h"
#include "utils.h"

#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace modulith {
  class GeneratorKernel : public Processor {
    public:
      static constexpr mono_float kMaxAmplitude = 1.41421356237f;

      // Every generator's first inputs; its own follow from kNumCommonInputs.
      enum {
        kReset,
        kMidi,
        kPhaseMod, // another generator driving the phase, in cycles (audio rate)
        kPitchMod, // ... or the pitch, in semitones
        kTranspose,
        kTune,
        kLevel,
        kPan,
        kTransposeQuantize,
        kNumCommonInputs
      };

      enum {
        kRaw,
        kLevelled,
        kNumOutputs
      };

      // The source an unconnected drive input reads: lets a kernel skip the work.
      void setQuiet(const Output* quiet) { quiet_ = quiet; }
      // A new noise seed for a voice pair's clone (message thread, when voices are made), so
      // each pair's randomness is its own: a chord on fresh voices is not one noise burst
      // played several times over.
      static uint32_t freshSeed();

    protected:
      explicit GeneratorKernel(int num_inputs) : Processor(num_inputs, kNumOutputs), pan_amplitude_(0.0f) { }

      // A drive input's buffer, or null when nothing drives it.
      const poly_float* drive(int index) const {
        const Output* source = input(index)->source;
        return source == quiet_ || source == nullptr ? nullptr : source->buffer;
      }
      // The pitch drive as a ratio for a voice at sample `i` (1 when undriven).
      static force_inline mono_float bend(const poly_float* pitch, int i, int voice) {
        return pitch ? std::exp2(pitch[i][voice * 2] * (1.0f / 12.0f)) : 1.0f;
      }
      static force_inline mono_float offset(const poly_float* phase, int i, int voice) {
        return phase ? phase[i][voice * 2] : 0.0f;
      }

      // A setting's value for a voice (0 or 1): its left lane's.
      force_inline mono_float setting(int index, int voice) const { return input(index)->at(0)[voice * 2]; }
      force_inline mono_float unit(int index, int voice) const {
        return std::min(1.0f, std::max(0.0f, setting(index, voice)));
      }
      force_inline int choice(int index, int voice, int count) const {
        return utils::iclamp(static_cast<int>(std::round(setting(index, voice))), 0, count - 1);
      }
      // Whether a voice starts a new note this block.
      bool starting(poly_mask reset_mask, int voice) const { return reset_mask[voice * 2] != 0; }
      // The sample a voice's new note starts at in this block (0 when it carries on). The
      // output before it is silenced, so a voice runs only from there: a note then starts at
      // its set phase wherever it falls in the block.
      int startSample(poly_mask reset_mask, int voice) const {
        return starting(reset_mask, voice) ? input(kReset)->source->trigger_offset[voice * 2] : 0;
      }

      // The frequency each lane plays: note, transpose (snapped to the chosen keys), tune.
      poly_float noteFrequency() const;
      // After the raw output is written: silence before a new note's start, then the
      // levelled, panned output.
      void finish(int num_samples, poly_mask reset_mask);
      // Writes both voices' stereo samples for one frame.
      static force_inline void write(poly_float* raw, int i, const mono_float* lanes) {
        raw[i] = poly_float(lanes[0], lanes[1], lanes[2], lanes[3]);
      }

    private:
      poly_float pan_amplitude_;
      const Output* quiet_ = nullptr;
  };

  // ---------------------------------------------------------------- string
  // Two Karplus-Strong strings: a delay line a period long, fed back through a low-pass
  // (damping), an all-pass (stiffness) and a gain (decay).
  class StringGenerator : public GeneratorKernel {
    public:
      enum {
        kExciterType = kNumCommonInputs,
        kExciter,
        kDecay,
        kDamping,
        kDetune,
        kBalance,
        kStiffness,
        kPickPosition, // where along the string it is excited: 0 is off (the whole string)
        kBody, // how much of a wooden body's resonance is heard
        kNumInputs
      };
      enum Exciter { kPluck, kStrike, kBow, kBurst, kNumExciters };
      // The body's resonances (air, top and back plates, a brighter one), in hertz.
      static constexpr int kBodyModes = 4;
      static constexpr int kLineSize = 16384;

      StringGenerator();
      void process(int num_samples) override;
      Processor* clone() const override {
        auto* copy = new StringGenerator(*this);
        copy->noise_ = freshSeed();
        return copy;
      }

    private:
      struct String {
          std::vector<mono_float> line = std::vector<mono_float>(kLineSize, 0.0f);
          int write = 0;
          mono_float low = 0.0f;
          mono_float all_in = 0.0f, all_out = 0.0f;
      };
      struct Voice {
          String strings[2];
          int excite_left = 0; // samples of excitation still to go
          int excite_total = 1;
          mono_float burst_low = 0.0f;
          // The excitation's recent past, for the pick position's comb.
          std::vector<mono_float> picked = std::vector<mono_float>(kLineSize, 0.0f);
          int picked_write = 0;
          mono_float body[kBodyModes][2] = {};
          bool primed = false;
      };
      Voice voices_[2];
      uint32_t noise_ = 0x1234567u;
  };

  // ---------------------------------------------------------------- FM
  // A sine carrier with three sine modulators: two at ratios of the note, one at a fixed
  // frequency.
  class FmGenerator : public GeneratorKernel {
    public:
      enum {
        kAlgorithm = kNumCommonInputs,
        kM1Amount,
        kM1Ratio,
        kM2Amount,
        kM2Ratio,
        kM3Amount,
        kM3Frequency,
        kFeedback,
        kNumInputs
      };
      enum Algorithm { kParallel, kChain, kSplit, kNumAlgorithms };
      static constexpr mono_float kMaxIndex = 12.0f; // radians of phase modulation at full amount

      FmGenerator();
      void process(int num_samples) override;
      Processor* clone() const override { return new FmGenerator(*this); }

      // The fixed modulator's frequency for its 0..1 setting: 1 Hz to about 2 kHz.
      static mono_float fixedFrequency(mono_float setting) { return std::pow(2.0f, setting * 11.0f); }
      // One sample of the wave for carrier phase `t` (what the editor draws).
      static mono_float preview(int algorithm, mono_float t, mono_float m1, mono_float r1, mono_float m2, mono_float r2,
                                mono_float m3, mono_float r3);

    private:
      struct Voice {
          mono_float carrier = 0.0f, m1 = 0.0f, m2 = 0.0f, m3 = 0.0f;
          mono_float last_m1 = 0.0f;
          mono_float amounts[3] = {};
          bool primed = false;
      };
      Voice voices_[2];
  };

  // ---------------------------------------------------------------- sine
  class SineGenerator : public GeneratorKernel {
    public:
      enum {
        kShape = kNumCommonInputs,
        kFeedback,
        kLowCut,
        kHighCut,
        kUnisonVoices,
        kUnisonDetune,
        kNumInputs
      };
      // Our six, then the 28 further shapes of Surge XT's Sine oscillator (its modes 1 to 28).
      enum Shape { kSine, kHalf, kAbsolute, kQuarter, kPulse, kDouble, kFirstSurgeShape, kNumShapes = kFirstSurgeShape + 28 };
      // One of Surge XT's sine shapes, from the sine and cosine of the phase.
      static mono_float surgeShape(int mode, mono_float s, mono_float c);
      static constexpr int kMaxUnison = 16;

      SineGenerator();
      void process(int num_samples) override;
      Processor* clone() const override { return new SineGenerator(*this); }
      // A shape at phase `t` in [0, 1).
      static mono_float shape(int shape, mono_float t);

    private:
      struct Voice {
          mono_float phase[kMaxUnison] = {};
          mono_float last[kMaxUnison] = {};
          mono_float low[2] = {}, high[2] = {};
          bool primed = false;
      };
      Voice voices_[2];
  };

  // ---------------------------------------------------------------- alias
  // Naive digital waves, with the mangling that makes them cruder still.
  class AliasGenerator : public GeneratorKernel {
    public:
      enum {
        kShape = kNumCommonInputs,
        kWrap,
        kMask,
        kThreshold,
        kBitcrush,
        kUnisonVoices,
        kUnisonDetune,
        kNumInputs
      };
      enum Shape { kSaw, kPulse, kTriangle, kSine, kNoise, kNumShapes };
      static constexpr int kMaxUnison = 16;

      AliasGenerator();
      void process(int num_samples) override;
      Processor* clone() const override {
        auto* copy = new AliasGenerator(*this);
        copy->noise_ = freshSeed();
        return copy;
      }
      // One mangled sample for phase `t` (also what the editor draws); `random` feeds the
      // noise shape.
      static mono_float sample(int shape, mono_float t, mono_float wrap, mono_float mask, mono_float threshold,
                               mono_float bitcrush, mono_float random);

    private:
      struct Voice {
          mono_float phase[kMaxUnison] = {};
          mono_float held[kMaxUnison] = {};
          bool primed = false;
      };
      Voice voices_[2];
      uint32_t noise_ = 0x7654321u;
  };

  // ---------------------------------------------------------------- modal
  // An exciter (a mallet's knock, noise, or both) rings a bank of resonators tuned to the
  // modes of a body.
  class ModalGenerator : public GeneratorKernel {
    public:
      enum {
        kBody = kNumCommonInputs,
        kExciterType,
        kModes,
        kHardness,
        kPosition,
        kDecay,
        kDamping,
        kInharmonic,
        kNoise,
        kSustain,
        kNumInputs
      };
      // The tuned bodies come last, so saved patches keep theirs.
      enum Body { kString, kBar, kPlate, kMembrane, kTube, kBell, kMarimba, kVibraphone, kXylophone, kKalimba, kNumBodies };
      enum Exciter { kMallet, kNoiseBurst, kBow, kNumExciters };
      static constexpr int kMaxModes = 24;

      ModalGenerator();
      void process(int num_samples) override;
      Processor* clone() const override {
        auto* copy = new ModalGenerator(*this);
        copy->noise_ = freshSeed();
        return copy;
      }
      // Mode `index`'s frequency as a multiple of the note, for a body.
      static mono_float ratio(int body, int index, mono_float inharmonic);
      // How fast a body's higher modes die against the damping knob: wood sooner, metal later.
      static mono_float material(int body);

    private:
      struct Voice {
          mono_float y1[kMaxModes] = {}, y2[kMaxModes] = {};
          int knock_left = 0, knock_total = 1;
          int burst_left = 0, burst_total = 1;
          bool primed = false;
      };
      Voice voices_[2];
      uint32_t noise_ = 0x2468aceu;
  };

  // ---------------------------------------------------------------- sampler
  // Plays a sample: one shot, looping between two points (with a crossfade over the join),
  // back and forth between them, or backwards. Up to eight detuned copies play at once.
  class SamplerKernel : public GeneratorKernel {
    public:
      enum {
        kMode = kNumCommonInputs,
        kStart,
        kLoopStart,
        kLoopEnd,
        kCrossfade,
        kRoot,
        kUnisonVoices,
        kUnisonDetune,
        kSnap,
        kKeytrack,
        kRandomPhase,
        kNoteCount, // not a parameter: the voice's note count, for the editor's playhead
        kNumInputs
      };
      enum Mode { kOneShot, kLoop, kPingPong, kReverse, kNumModes };
      static constexpr int kMaxUnison = 8;
      static constexpr int kSnapReach = 512; // how far Snap To Zero looks either way, in samples
      // The crossfade's length at full: this much of the loop.
      static constexpr mono_float kMaxCrossfade = 0.5f;

      SamplerKernel();
      void process(int num_samples) override;
      Processor* clone() const override {
        auto* copy = new SamplerKernel(*this);
        copy->noise_ = freshSeed();
        return copy;
      }
      Sample* getSample() { return sample_.get(); }
      // Engine v2 voice contexts: play another kernel's sample (shared, not copied).
      void shareSample(const SamplerKernel& other) { sample_ = other.sample_; }
      force_inline Output* getPhaseOutput() const { return phase_output_.get(); }

    private:
      struct Voice {
          double position[kMaxUnison] = {};
          bool backwards[kMaxUnison] = {};
          bool done[kMaxUnison] = {};
          bool primed = false;
      };
      // The nearest upward zero crossing to `position` in the sample (or `position`).
      double snapToZero(double position, int length) const;

      Voice voices_[2];
      uint32_t noise_ = 0x13579bdu;
      std::shared_ptr<Sample> sample_;
      std::shared_ptr<cr::Output> phase_output_;
  };

  // ---------------------------------------------------------------- granular
  // Plays overlapping, windowed grains of a sample from around a position. The position
  // holds still (freeze) or travels through the sample at its recorded speed, whatever the
  // pitch. How grains are seeded, their envelope and how the level is kept steady as they
  // pile up follow the granular player of the "Clouds" texture synthesizer by Emilie Gillet
  // (MIT; notice in simple_generators.cpp).
  class GrainGenerator : public GeneratorKernel {
    public:
      enum {
        kGrains = kNumCommonInputs,
        kShape,
        kPosition,
        kSize,
        kDensity,
        kSpray,
        kPitchRandom,
        kPanRandom,
        kTempoSync,
        kReverse,
        kFreeze,
        kSizeRandom,
        kLevelRandom,
        kDirectionRandom,
        kScan,
        kSizeSync,
        kUnisonVoices,
        kUnisonDetune,
        kFilter,
        kResonance,
        kFilterRandom,
        kLoop,
        kLoopStart,
        kLoopEnd,
        kSampleMode,
        kBps, // not parameters: the host tempo, and the voice's note count for the playhead
        kNoteCount,
        kNumInputs
      };
      static constexpr int kMaxGrains = 96;
      // Up to four samples; each grain is cut from one of them.
      static constexpr int kNumSlots = 4;
      enum SampleMode { kFirstSample, kRoundRobin, kRandomSample, kNumSampleModes };
      static constexpr int kMaxUnison = 8;
      static constexpr mono_float kRootNote = 60.0f; // the key that plays grains as recorded
      static constexpr mono_float kMaxPitchRandom = 12.0f; // semitones either way
      static constexpr int kNumDivisions = 7;
      static constexpr mono_float kMaxSizeRandom = 2.0f; // octaves of length either way
      static constexpr mono_float kMaxScan = 4.0f; // times the recorded speed, either way
      static constexpr mono_float kMaxFilterRandom = 3.0f; // octaves of cutoff either way

      // A grain's length for the size knob: 5 ms to a second.
      static mono_float sizeSeconds(mono_float setting) { return 0.005f * std::pow(200.0f, setting); }
      // How many grains sound at once, of those allowed, for the density knob: it rises
      // slowly at first (a sparse scatter) and fast at the top (a dense cloud).
      static mono_float overlap(mono_float setting, int grains) {
        return 0.25f + (static_cast<mono_float>(grains) - 0.25f) * setting * setting * setting;
      }
      // With tempo sync the knob picks a division: grains a beat, from one a bar to 1/64 notes.
      static int division(mono_float setting) {
        return utils::iclamp(static_cast<int>(setting * kNumDivisions), 0, kNumDivisions - 1);
      }
      static mono_float grainsPerBeat(int division) { return 0.25f * static_cast<mono_float>(1 << division); }
      // With size sync the size knob picks a note length: a 64th note up to a whole bar.
      static mono_float sizeBeats(mono_float setting) { return 0.0625f * static_cast<mono_float>(1 << division(setting)); }
      // The per-grain filter's cutoff for its knob: 60 Hz to 20 kHz (fully up: no filter).
      static mono_float filterHertz(mono_float setting) { return 60.0f * std::pow(20000.0f / 60.0f, setting); }

      // A grain's level `t` (0..1) of the way through it, for the shape knob: square-edged
      // at none, a triangle half-way, a smooth bell at full.
      static mono_float window(mono_float shape, mono_float t);

      GrainGenerator();
      void process(int num_samples) override;
      Processor* clone() const override {
        auto* copy = new GrainGenerator(*this);
        copy->noise_ = freshSeed();
        return copy;
      }
      Sample* getSample(int slot = 0) { return samples_[slot].get(); }
      // Which slots hold a sample (a bit each; the first always does). Set only on a
      // generator that is not yet running.
      void setFilled(unsigned mask) { filled_->store(mask | 1u, std::memory_order_relaxed); }
      unsigned filled() const { return filled_->load(std::memory_order_relaxed); }
      void shareSample(const GrainGenerator& other) {
        for (int slot = 0; slot < kNumSlots; ++slot)
          samples_[slot] = other.samples_[slot];
        filled_ = other.filled_;
      }
      force_inline Output* getPhaseOutput() const { return phase_output_.get(); }

    private:
      struct Grain {
          double position = 0.0, step = 0.0;
          // The sample it is cut from, and the loop it stays inside (when looping).
          const mono_float* source_left = nullptr;
          const mono_float* source_right = nullptr;
          int shift = 0;
          double last = 1.0, loop_start = 0.0, loop_end = 1.0, fade = 0.0;
          bool looped = false;
          // The envelope: a phase running 0..2 (up, then down), shaped by slope or smoothness.
          mono_float phase = 2.0f, phase_step = 0.0f, smoothness = 0.0f, slope = 0.0f;
          mono_float left = 0.0f, right = 0.0f, level = 1.0f;
          // Its own low-pass filter (a state-variable filter), when it has one.
          mono_float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, state[2][2] = {};
          bool filtered = false;
          bool active = false;
      };
      struct Voice {
          Grain grains[kMaxGrains];
          double travel = 0.0; // how far the position has moved, as a part of the sample
          int next_slot = 0; // round robin
          mono_float since_seed = 0.0f; // samples since the last grain started
          mono_float sounding = 0.0f; // grains sounding, smoothed
          mono_float gain = 1.0f; // the level correction, smoothed
          int active = 0;
          bool strike = false; // a new note: seed a grain at once
          bool primed = false;
      };

      Voice voices_[2];
      uint32_t noise_ = 0x2b992ddfu;
      std::shared_ptr<Sample> samples_[kNumSlots];
      std::shared_ptr<std::atomic<unsigned>> filled_;
      std::shared_ptr<cr::Output> phase_output_;
  };

  // ---------------------------------------------------------------- harmonic
  // Two drawn sets of partial levels, shared by every voice of one generator.
  struct PartialSets {
      static constexpr int kSize = 64;
      std::atomic<mono_float> a[kSize];
      std::atomic<mono_float> b[kSize];
      PartialSets() { reset(); }
      // A saw in A, a square in B.
      void reset() {
        for (int k = 0; k < kSize; ++k) {
          a[k].store(1.0f / (k + 1), std::memory_order_relaxed);
          b[k].store(k % 2 == 0 ? 1.0f / (k + 1) : 0.0f, std::memory_order_relaxed);
        }
      }
  };

  // Additive synthesis: up to 64 sine partials whose levels morph between the two sets,
  // tilted, balanced between odd and even, and stretched away from whole multiples.
  class HarmonicGenerator : public GeneratorKernel {
    public:
      enum {
        kPartials = kNumCommonInputs,
        kTilt,
        kOddEven,
        kStretch,
        kMorph,
        kNumInputs
      };
      static constexpr int kMaxPartials = PartialSets::kSize;
      static constexpr int kNumCounts = 4;
      static constexpr int kMaxBlock = 2048;

      static int partialCount(int choice) { return 8 << utils::iclamp(choice, 0, kNumCounts - 1); }
      // Partial `number` (from 1) as a multiple of the note.
      static mono_float multiple(int number, mono_float stretch) {
        return std::pow(static_cast<mono_float>(number), 1.0f + stretch * 0.25f);
      }
      // What tilt and the odd / even balance do to partial `number`'s level.
      static mono_float weight(int number, mono_float tilt, mono_float odd_even) {
        mono_float value = std::pow(static_cast<mono_float>(number), tilt * 2.0f);
        if (number > 1) // the first partial is the note itself: the balance leaves it alone
          value *= number % 2 == 0 ? std::min(1.0f, 1.0f + odd_even) : std::min(1.0f, 1.0f - odd_even);
        return value;
      }

      HarmonicGenerator();
      void process(int num_samples) override;
      Processor* clone() const override { return new HarmonicGenerator(*this); }
      PartialSets* sets() { return sets_.get(); }
      void shareSets(const HarmonicGenerator& other) { sets_ = other.sets_; }

    private:
      struct Voice {
          mono_float phase[kMaxPartials] = {};
          mono_float level[kMaxPartials] = {};
          bool primed = false;
      };
      Voice voices_[2];
      std::shared_ptr<PartialSets> sets_;
      std::vector<mono_float> mix_;
  };

  // ---------------------------------------------------------------- multisample
  // A sampled instrument: recordings mapped across keys and velocities (read from an SFZ
  // file). Built once, then only read.
  struct MultisampleData {
      struct Zone {
          int low_key = 0, high_key = 127;
          int low_velocity = 0, high_velocity = 127;
          mono_float root = 60.0f; // the key the recording plays at its own pitch (with tune)
          mono_float gain = 1.0f, pan = 0.0f;
          int offset = 0;
          bool loop = false;
          int loop_start = 0, loop_end = 0;
          int sequence_length = 1, sequence_position = 1; // round robin
          int sample_rate = 44100;
          int length = 0;
          // Sample n sits at [n + 1]; a few zeros follow the end.
          std::vector<mono_float> left, right;
      };
      std::string name;
      std::vector<Zone> zones;
      int layers = 1; // the most velocity layers any key has
  };

  class MultisampleKernel : public GeneratorKernel {
    public:
      enum {
        kStart = kNumCommonInputs,
        kRelease,
        kVelocityLevel,
        kVelocityLayer,
        kRoundRobin,
        kLoop,
        kVelocity, // not parameters: the note's velocity and the voice's events
        kEvent,
        kNumInputs
      };
      static constexpr int kMaxLayers = 4; // recordings one note may sound at once
      // What every clone and twin reads: set before the node goes live.
      struct Slot {
          std::shared_ptr<const MultisampleData> data;
          // Notes started, by every voice: round robin takes turns across the keyboard, not
          // within one voice pair (each pair is a clone of its own, run by any context).
          std::atomic<unsigned> notes{ 0 };
      };
      // The fade after a key is let go, for the release knob: 5 ms up to 5 s; at full, none
      // (the patch's envelopes end the note).
      static mono_float releaseSeconds(mono_float setting) { return 0.005f * std::pow(1000.0f, setting); }

      MultisampleKernel();
      void process(int num_samples) override;
      Processor* clone() const override { return new MultisampleKernel(*this); }
      const std::shared_ptr<Slot>& slot() const { return slot_; }
      void shareSlot(const MultisampleKernel& other) { slot_ = other.slot_; }

    private:
      struct Layer {
          int zone = -1;
          double position = 0.0;
          mono_float left = 0.0f, right = 0.0f;
      };
      struct Voice {
          Layer layers[kMaxLayers];
          mono_float fade = 1.0f;
          bool released = false;
          bool primed = false;
      };
      Voice voices_[2];
      std::shared_ptr<Slot> slot_;
  };

  // ---------------------------------------------------------------- spectral
  // A sample taken apart into the shape of its spectrum over time: `kBands` levels a frame.
  // Built once, then only read.
  struct SpectralData {
      static constexpr int kBands = 64;
      static constexpr int kFrameBits = 11; // 2048-sample frames...
      static constexpr int kHop = 512; // ...every 512 samples
      static constexpr mono_float kLowHertz = 40.0f, kHighHertz = 18000.0f;
      int frames = 0;
      mono_float seconds = 0.0f;
      std::vector<mono_float> bands; // frames * kBands, each frame scaled to unit power
      std::vector<mono_float> loudness; // a frame's level against the loudest, 0..1

      // Analyses a mono recording.
      static std::shared_ptr<const SpectralData> analyse(const mono_float* audio, int length, int sample_rate);
      // The band (fractional) a frequency falls in.
      static mono_float bandOf(mono_float hertz) {
        return (kBands - 1) * std::log(std::max(hertz, kLowHertz) / kLowHertz) / std::log(kHighHertz / kLowHertz);
      }
  };

  // Plays a sample from its spectrum: a bank of sine partials at the note's pitch takes its
  // levels from the sample's spectral shape at a position that moves at its own speed.
  class SpectralGenerator : public GeneratorKernel {
    public:
      enum {
        kPosition = kNumCommonInputs,
        kSpeed,
        kHarmonics,
        kFormant,
        kSmear,
        kNoise,
        kFreeze,
        kTransients,
        kLoop,
        kNoteCount, // not a parameter: for the editor's playhead
        kNumInputs
      };
      static constexpr int kMaxPartials = 64;
      static constexpr int kMaxBlock = 2048;
      static constexpr mono_float kMaxSpeed = 2.0f;
      static constexpr mono_float kFormantOctaves = 1.0f; // either way
      struct Slot {
          std::shared_ptr<const SpectralData> data;
      };

      SpectralGenerator();
      void process(int num_samples) override;
      Processor* clone() const override {
        auto* copy = new SpectralGenerator(*this);
        copy->noise_ = freshSeed();
        return copy;
      }
      Sample* getSample() { return sample_.get(); }
      const std::shared_ptr<Slot>& slot() const { return slot_; }
      void share(const SpectralGenerator& other) {
        sample_ = other.sample_;
        slot_ = other.slot_;
      }
      force_inline Output* getPhaseOutput() const { return phase_output_.get(); }

    private:
      struct Voice {
          mono_float phase[kMaxPartials] = {};
          mono_float level[kMaxPartials] = {};
          mono_float shape[SpectralData::kBands] = {}; // the smeared spectrum
          double frame = 0.0;
          mono_float loud = 0.0f;
          bool primed = false;
      };
      Voice voices_[2];
      uint32_t noise_ = 0x7f4a7c15u;
      std::shared_ptr<Sample> sample_;
      std::shared_ptr<Slot> slot_;
      std::shared_ptr<cr::Output> phase_output_;
      std::vector<mono_float> mix_;
  };

  // ---------------------------------------------------------------- audio input
  // The audio coming into the plugin, as a source: every sounding voice plays a copy.
  class InputGenerator : public GeneratorKernel {
    public:
      enum {
        kChannel = kNumCommonInputs,
        kGain,
        kLowCut,
        kHighCut,
        kAudio, // not a parameter: the incoming audio, at the host's rate
        kNumInputs
      };
      enum Channel { kStereo, kLeft, kRight, kMono, kNumChannels };
      static constexpr mono_float kMaxGain = 4.0f; // +12 dB

      InputGenerator();
      void process(int num_samples) override;
      Processor* clone() const override { return new InputGenerator(*this); }

    private:
      mono_float low_[4] = {}, high_[4] = {};
  };

  // ---------------------------------------------------------------- twist
  // Sixteen sound models behind three controls (see twist_voice.h). The models run at their
  // own fixed rate; their output is resampled to the engine's.
  class TwistGenerator : public GeneratorKernel {
    public:
      enum {
        kModel = kNumCommonInputs,
        kHarmonics,
        kTimbre,
        kMorph,
        kAuxMix,
        kVelocityAmount,
        kEvent, // not parameters from here: the voice's events (key up, for the gated models), velocity
        kVelocity,
        kNumInputs
      };

      TwistGenerator();
      TwistGenerator(const TwistGenerator& other);
      ~TwistGenerator() override;
      void process(int num_samples) override;
      Processor* clone() const override { return new TwistGenerator(*this); }

    private:
      struct Voice;
      std::unique_ptr<Voice> voices_[2];
  };
} // namespace modulith
