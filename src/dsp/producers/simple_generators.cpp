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

#include "simple_generators.h"

#include "futils.h"

#include <algorithm>
#include <cmath>

namespace modulith {
  namespace {
    constexpr mono_float kTwoPi = 2.0f * kPi;

    force_inline mono_float wrapPhase(mono_float phase) {
      return phase - std::floor(phase);
    }

    // xorshift32 noise in [-1, 1).
    force_inline mono_float white(uint32_t& state) {
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      return static_cast<mono_float>(state) * (2.0f / 4294967296.0f) - 1.0f;
    }

    // A unison voice's detune ratio and its left / right gains.
    struct Spread {
        mono_float ratio[16];
        mono_float left[16];
        mono_float right[16];
    };
    void spreadUnison(int voices, mono_float detune, Spread& spread) {
      mono_float normalise = 1.0f / std::sqrt(static_cast<mono_float>(voices));
      for (int u = 0; u < voices; ++u) {
        mono_float position = voices == 1 ? 0.0f : -1.0f + 2.0f * u / (voices - 1.0f);
        spread.ratio[u] = std::pow(2.0f, position * detune * 100.0f / 1200.0f);
        mono_float side = voices == 1 ? 0.0f : (u % 2 == 0 ? -1.0f : 1.0f) * std::abs(position);
        mono_float angle = (side + 1.0f) * 0.25f * kPi;
        spread.left[u] = 1.41421356237f * std::cos(angle) * normalise;
        spread.right[u] = 1.41421356237f * std::sin(angle) * normalise;
      }
    }
  } // namespace

  // ---------------------------------------------------------------- shared frame

  poly_float GeneratorKernel::noteFrequency() const {
    poly_float midi = input(kMidi)->at(0);
    poly_float transpose = input(kTranspose)->at(0);
    int quantize = static_cast<int>(input(kTransposeQuantize)->at(0)[0]);
    poly_float note = midi + transpose;
    if (quantize != 0) {
      if (utils::isTransposeQuantizeGlobal(quantize))
        note = utils::snapTranspose(midi + transpose, quantize);
      else
        note = midi + utils::snapTranspose(transpose, quantize);
    }
    note += input(kTune)->at(0);
    return utils::midiNoteToFrequency(note);
  }

  void GeneratorKernel::finish(int num_samples, poly_mask reset_mask) {
    if (reset_mask.anyMask())
      clearOutputBufferForReset(reset_mask, kReset, kRaw);
    poly_float current = pan_amplitude_;
    pan_amplitude_ = futils::panAmplitude(utils::clamp(input(kPan)->at(0), -1.0f, 1.0f));
    current = utils::maskLoad(current, pan_amplitude_, reset_mask);
    poly_float delta = (pan_amplitude_ - current) * (1.0f / num_samples);
    const poly_float* level_input = input(kLevel)->source->buffer;
    const poly_float* raw_output = output(kRaw)->buffer;
    poly_float* levelled_output = output(kLevelled)->buffer;
    poly_float zero = 0.0f;
    poly_float max = kMaxAmplitude;
    for (int i = 0; i < num_samples; ++i) {
      current += delta;
      poly_float level = utils::clamp(level_input[i], zero, max);
      levelled_output[i] = current * level * level * raw_output[i];
    }
  }

  // ---------------------------------------------------------------- string

  StringGenerator::StringGenerator() : GeneratorKernel(kNumInputs) { }

  void StringGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    poly_float* raw = output(kRaw)->buffer;

    struct Block {
        int exciter;
        mono_float level, balance;
        mono_float delay[2], feedback[2], pole, all_pass;
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.exciter = choice(kExciterType, v, kNumExciters);
      block.level = unit(kExciter, v);
      block.balance = unit(kBalance, v);
      // Damping: the loop's low-pass. Stiffness: an all-pass that spreads the partials.
      block.pole = 0.02f + 0.9f * unit(kDamping, v);
      block.all_pass = 0.7f * unit(kStiffness, v);
      mono_float seconds = 0.05f * std::pow(200.0f, unit(kDecay, v)); // 50 ms to 10 s
      mono_float detune_cents = std::min(1.0f, std::max(-1.0f, setting(kDetune, v))) * 50.0f;
      mono_float base = std::max(20.0f, frequency[v * 2]);
      for (int s = 0; s < 2; ++s) {
        mono_float hertz = s == 0 ? base : base * std::pow(2.0f, detune_cents / 1200.0f);
        // The loop filters delay the wave too: take that off the line's length to stay in tune.
        mono_float filter_delay = block.pole / (1.0f - block.pole) + (1.0f - block.all_pass) / (1.0f + block.all_pass) -
            (block.all_pass > 0.0f ? 0.0f : 1.0f);
        block.delay[s] = std::min(kLineSize - 4.0f, std::max(2.0f, sample_rate / hertz - filter_delay));
        block.feedback[s] = std::pow(10.0f, -3.0f / (seconds * hertz));
      }
      if (starting(reset_mask, v) || !voice.primed) {
        for (String& string : voice.strings) {
          std::fill(string.line.begin(), string.line.end(), 0.0f);
          string.write = 0;
          string.low = string.all_in = string.all_out = 0.0f;
        }
        int period = std::max(2, static_cast<int>(sample_rate / base));
        switch (block.exciter) {
          case kPluck: voice.excite_total = period; break;
          case kStrike: voice.excite_total = std::max(2, period / 4); break;
          case kBurst: voice.excite_total = period * 6; break;
          default: voice.excite_total = 1; break; // bow: continuous
        }
        voice.excite_left = voice.excite_total;
        voice.burst_low = 0.0f;
        voice.primed = true;
      }
    }

    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        const Block& block = blocks[v];
        // What sets the strings going this sample.
        mono_float excitation = 0.0f;
        if (block.exciter == kBow) {
          excitation = white(noise_) * 0.06f;
        } else if (voice.excite_left > 0) {
          mono_float progress = 1.0f - static_cast<mono_float>(voice.excite_left) / voice.excite_total;
          if (block.exciter == kStrike)
            excitation = std::sin(kPi * progress); // one soft knock
          else if (block.exciter == kBurst)
            excitation = white(noise_) * (1.0f - progress);
          else
            excitation = white(noise_);
          --voice.excite_left;
        }
        excitation *= block.level;

        mono_float out[2];
        for (int s = 0; s < 2; ++s) {
          String& string = voice.strings[s];
          mono_float position = string.write - block.delay[s];
          if (position < 0.0f)
            position += kLineSize;
          int index = static_cast<int>(position);
          mono_float fraction = position - index;
          mono_float a = string.line[static_cast<size_t>(index & (kLineSize - 1))];
          mono_float b = string.line[static_cast<size_t>((index + 1) & (kLineSize - 1))];
          mono_float read = a + (b - a) * fraction;
          string.low = read + (string.low - read) * block.pole;
          mono_float through = string.low;
          if (block.all_pass > 0.0f) {
            through = -block.all_pass * string.low + string.all_in + block.all_pass * string.all_out;
            string.all_in = string.low;
            string.all_out = through;
          }
          string.line[static_cast<size_t>(string.write)] = excitation + through * block.feedback[s];
          string.write = (string.write + 1) & (kLineSize - 1);
          out[s] = read;
        }
        mono_float mixed = (out[0] * (1.0f - block.balance) + out[1] * block.balance) * 2.0f;
        lanes[v * 2] = mixed;
        lanes[v * 2 + 1] = mixed;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- FM

  FmGenerator::FmGenerator() : GeneratorKernel(kNumInputs) { }

  mono_float FmGenerator::preview(int algorithm, mono_float t, mono_float m1, mono_float r1, mono_float m2, mono_float r2,
                                  mono_float m3, mono_float r3) {
    mono_float third = m3 * std::sin(kTwoPi * t * r3);
    mono_float second = m2 * std::sin(kTwoPi * t * r2 + (algorithm == kChain ? third : 0.0f));
    mono_float first = m1 * std::sin(kTwoPi * t * r1 + (algorithm != kParallel ? second : 0.0f));
    mono_float into = first;
    if (algorithm == kParallel)
      into += second + third;
    else if (algorithm == kSplit)
      into += third;
    return std::sin(kTwoPi * t + into);
  }

  void FmGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    poly_float* raw = output(kRaw)->buffer;
    const poly_float* phase_drive = drive(kPhaseMod);
    const poly_float* pitch_drive = drive(kPitchMod);
    mono_float tick = 1.0f / num_samples;

    struct Block {
        int algorithm;
        mono_float steps[4]; // carrier, m1, m2, m3
        mono_float amounts[3], deltas[3];
        mono_float feedback;
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.algorithm = choice(kAlgorithm, v, kNumAlgorithms);
      mono_float hertz = frequency[v * 2];
      block.steps[0] = std::min(0.49f, hertz / sample_rate);
      block.steps[1] = std::min(0.49f, hertz * std::max(0.01f, setting(kM1Ratio, v)) / sample_rate);
      block.steps[2] = std::min(0.49f, hertz * std::max(0.01f, setting(kM2Ratio, v)) / sample_rate);
      block.steps[3] = std::min(0.49f, fixedFrequency(unit(kM3Frequency, v)) / sample_rate);
      // Amounts are squared so the low end of the knob is fine.
      mono_float targets[3];
      int inputs[3] = { kM1Amount, kM2Amount, kM3Amount };
      for (int m = 0; m < 3; ++m) {
        mono_float amount = unit(inputs[m], v);
        targets[m] = amount * amount * kMaxIndex;
      }
      block.feedback = unit(kFeedback, v) * 2.5f;
      if (starting(reset_mask, v) || !voice.primed) {
        voice.carrier = voice.m1 = voice.m2 = voice.m3 = 0.0f;
        voice.last_m1 = 0.0f;
        for (int m = 0; m < 3; ++m)
          voice.amounts[m] = targets[m];
        voice.primed = true;
      }
      for (int m = 0; m < 3; ++m) {
        block.amounts[m] = voice.amounts[m];
        block.deltas[m] = (targets[m] - voice.amounts[m]) * tick;
        voice.amounts[m] = targets[m];
      }
    }

    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        Block& block = blocks[v];
        for (int m = 0; m < 3; ++m)
          block.amounts[m] += block.deltas[m];
        mono_float third = block.amounts[2] * std::sin(kTwoPi * voice.m3);
        mono_float second = block.amounts[1] * std::sin(kTwoPi * voice.m2 + (block.algorithm == kChain ? third : 0.0f));
        mono_float first_wave = std::sin(kTwoPi * voice.m1 + (block.algorithm != kParallel ? second : 0.0f) +
                                         block.feedback * voice.last_m1);
        voice.last_m1 = first_wave;
        mono_float into = block.amounts[0] * first_wave;
        if (block.algorithm == kParallel)
          into += second + third;
        else if (block.algorithm == kSplit)
          into += third;
        mono_float value = std::sin(kTwoPi * (voice.carrier + offset(phase_drive, i, v)) + into);
        // A pitch drive moves the carrier and the two modulators tuned to it; the fixed one stays.
        mono_float driven_pitch = bend(pitch_drive, i, v);
        voice.carrier = wrapPhase(voice.carrier + block.steps[0] * driven_pitch);
        voice.m1 = wrapPhase(voice.m1 + block.steps[1] * driven_pitch);
        voice.m2 = wrapPhase(voice.m2 + block.steps[2] * driven_pitch);
        voice.m3 = wrapPhase(voice.m3 + block.steps[3]);
        lanes[v * 2] = value;
        lanes[v * 2 + 1] = value;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- sine

  SineGenerator::SineGenerator() : GeneratorKernel(kNumInputs) { }

  mono_float SineGenerator::shape(int shape, mono_float t) {
    mono_float sine = std::sin(kTwoPi * t);
    switch (shape) {
      // The rectified shapes sit around zero (their own average taken off) and fill the range.
      case kHalf: return (std::max(sine, 0.0f) - 1.0f / kPi) * 1.4669f; // the upper half only
      case kAbsolute: return (std::abs(sine) - 2.0f / kPi) * 1.5708f;
      case kQuarter: return (t < 0.25f || (t >= 0.5f && t < 0.75f)) ? sine : 0.0f; // rising quarters only
      case kPulse: return t < 0.5f ? std::sin(kTwoPi * 2.0f * t) : 0.0f; // one fast cycle, then rest
      case kDouble: return std::sin(kTwoPi * 2.0f * t) * (t < 0.5f ? 1.0f : -1.0f); // two cycles, the second turned over
      default: return sine;
    }
  }

  void SineGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    poly_float* raw = output(kRaw)->buffer;
    const poly_float* phase_drive = drive(kPhaseMod);
    const poly_float* pitch_drive = drive(kPitchMod);

    struct Block {
        int shape, unison;
        mono_float step, feedback, low_pole, high_pole;
        bool low_on, high_on;
        Spread spread;
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.shape = choice(kShape, v, kNumShapes);
      block.unison = utils::iclamp(static_cast<int>(std::round(setting(kUnisonVoices, v))), 1, kMaxUnison);
      block.step = std::min(0.49f, frequency[v * 2] / sample_rate);
      block.feedback = unit(kFeedback, v) * 1.4f;
      // Low cut and high cut: one-pole filters from 20 Hz to 20 kHz across their knobs.
      mono_float low_cut = unit(kLowCut, v), high_cut = unit(kHighCut, v);
      block.low_on = low_cut > 0.001f;
      block.high_on = high_cut < 0.999f;
      block.low_pole = std::exp(-kTwoPi * std::min(0.45f, 20.0f * std::pow(1000.0f, low_cut) / sample_rate));
      block.high_pole = std::exp(-kTwoPi * std::min(0.45f, 20.0f * std::pow(1000.0f, high_cut) / sample_rate));
      spreadUnison(block.unison, unit(kUnisonDetune, v), block.spread);
      if (starting(reset_mask, v) || !voice.primed) {
        for (int u = 0; u < kMaxUnison; ++u) {
          voice.phase[u] = 0.0f;
          voice.last[u] = 0.0f;
        }
        voice.low[0] = voice.low[1] = voice.high[0] = voice.high[1] = 0.0f;
        voice.primed = true;
      }
    }

    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        const Block& block = blocks[v];
        mono_float sides[2] = { 0.0f, 0.0f };
        mono_float driven_phase = offset(phase_drive, i, v), driven_pitch = bend(pitch_drive, i, v);
        for (int u = 0; u < block.unison; ++u) {
          // Feedback bends the phase by the last sample.
          mono_float value =
              shape(block.shape, wrapPhase(voice.phase[u] + driven_phase + block.feedback * voice.last[u] / kTwoPi));
          voice.last[u] = value;
          voice.phase[u] = wrapPhase(voice.phase[u] + block.step * block.spread.ratio[u] * driven_pitch);
          sides[0] += value * block.spread.left[u];
          sides[1] += value * block.spread.right[u];
        }
        for (int side = 0; side < 2; ++side) {
          mono_float value = sides[side];
          if (block.low_on) {
            voice.low[side] = value + (voice.low[side] - value) * block.low_pole;
            value -= voice.low[side];
          }
          if (block.high_on) {
            voice.high[side] = value + (voice.high[side] - value) * block.high_pole;
            value = voice.high[side];
          }
          lanes[v * 2 + side] = value;
        }
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- alias

  AliasGenerator::AliasGenerator() : GeneratorKernel(kNumInputs) { }

  mono_float AliasGenerator::sample(int shape, mono_float t, mono_float wrap, mono_float mask, mono_float threshold,
                                    mono_float bitcrush, mono_float random) {
    mono_float value = 0.0f;
    switch (shape) {
      case kSaw: value = 2.0f * t - 1.0f; break;
      case kPulse: value = t < threshold ? 1.0f : -1.0f; break;
      case kTriangle: value = 4.0f * std::abs(t - 0.5f) - 1.0f; break;
      case kSine: value = std::sin(kTwoPi * t); break;
      default: value = random; break;
    }
    // Wrap: turn it up past full scale and let it fold round.
    value *= 1.0f + wrap * 7.0f;
    if (std::abs(value) > 1.0f)
      value = value - 2.0f * std::floor((value + 1.0f) * 0.5f);
    // As an 8-bit number: flip the masked bits, then (except on the pulse, where the threshold
    // is its width) blank what falls under the threshold.
    int byte = utils::iclamp(static_cast<int>((value * 0.5f + 0.5f) * 255.0f), 0, 255);
    byte ^= utils::iclamp(static_cast<int>(mask * 255.0f), 0, 255);
    if (shape != kPulse && byte < static_cast<int>((threshold - 0.5f) * 2.0f * 255.0f))
      byte = 0;
    // Bitcrush: fewer of its 8 bits.
    int drop = utils::iclamp(static_cast<int>(bitcrush * 7.0f + 0.5f), 0, 7);
    byte = (byte >> drop) << drop;
    return static_cast<mono_float>(byte) / 127.5f - 1.0f;
  }

  void AliasGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    poly_float* raw = output(kRaw)->buffer;
    const poly_float* phase_drive = drive(kPhaseMod);
    const poly_float* pitch_drive = drive(kPitchMod);

    struct Block {
        int shape, unison;
        mono_float step, wrap, mask, threshold, bitcrush;
        Spread spread;
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.shape = choice(kShape, v, kNumShapes);
      block.unison = utils::iclamp(static_cast<int>(std::round(setting(kUnisonVoices, v))), 1, kMaxUnison);
      block.step = std::min(0.49f, frequency[v * 2] / sample_rate);
      block.wrap = unit(kWrap, v);
      block.mask = unit(kMask, v);
      block.threshold = unit(kThreshold, v);
      block.bitcrush = unit(kBitcrush, v);
      spreadUnison(block.unison, unit(kUnisonDetune, v), block.spread);
      if (starting(reset_mask, v) || !voice.primed) {
        for (int u = 0; u < kMaxUnison; ++u) {
          voice.phase[u] = 0.0f;
          voice.held[u] = 0.0f;
        }
        voice.primed = true;
      }
    }

    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        const Block& block = blocks[v];
        mono_float left = 0.0f, right = 0.0f;
        mono_float driven_phase = offset(phase_drive, i, v), driven_pitch = bend(pitch_drive, i, v);
        for (int u = 0; u < block.unison; ++u) {
          mono_float next = voice.phase[u] + block.step * block.spread.ratio[u] * driven_pitch;
          if (next >= 1.0f || voice.held[u] == 0.0f)
            voice.held[u] = white(noise_); // the noise shape takes a new level once a cycle
          mono_float value = sample(block.shape, std::min(0.99999f, wrapPhase(voice.phase[u] + driven_phase)), block.wrap,
                                    block.mask, block.threshold, block.bitcrush, voice.held[u]);
          voice.phase[u] = wrapPhase(next);
          left += value * block.spread.left[u];
          right += value * block.spread.right[u];
        }
        lanes[v * 2] = left;
        lanes[v * 2 + 1] = right;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- modal

  ModalGenerator::ModalGenerator() : GeneratorKernel(kNumInputs) { }

  mono_float ModalGenerator::ratio(int body, int index, mono_float inharmonic) {
    // The first modes of each body, as multiples of its lowest; later ones continue the series.
    static const mono_float kMembraneModes[] = { 1.0f,   1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f,
                                            3.600f, 3.652f, 4.060f, 4.154f, 4.480f, 4.610f, 4.832f, 4.903f };
    static const mono_float kPlateModes[] = { 1.0f,  1.63f, 2.5f,  2.92f, 3.6f,  4.24f, 4.81f, 5.12f,
                                         5.83f, 6.4f,  6.71f, 7.5f,  8.06f, 8.6f,  9.22f, 9.85f };
    static const mono_float kBellModes[] = { 0.5f,  1.0f, 1.183f, 1.506f, 2.0f,  2.514f, 2.662f, 3.011f,
                                        4.166f, 5.433f, 6.796f, 8.215f, 9.7f, 11.2f, 12.8f, 14.4f };
    mono_float n = static_cast<mono_float>(index + 1);
    mono_float value = n;
    switch (body) {
      case kBar: value = (n + 0.5f) * (n + 0.5f) / 2.25f; break; // a free bar: (n + 1/2) squared
      case kPlate: value = index < 16 ? kPlateModes[index] : kPlateModes[15] + (index - 15) * 0.63f; break;
      case kMembrane: value = index < 16 ? kMembraneModes[index] : kMembraneModes[15] + (index - 15) * 0.21f; break;
      case kTube: value = 2.0f * n - 1.0f; break; // closed at one end: odd harmonics
      case kBell: value = index < 16 ? kBellModes[index] : kBellModes[15] + (index - 15) * 1.6f; break;
      default: break; // an ideal string: whole multiples
    }
    // Inharmonicity stretches the series further apart the higher it goes.
    return value * (1.0f + inharmonic * 0.02f * (value - 1.0f) * (value - 1.0f));
  }

  void ModalGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    poly_float* raw = output(kRaw)->buffer;

    struct Block {
        int modes, exciter;
        bool sustain;
        mono_float a1[kMaxModes], a2[kMaxModes], gain[kMaxModes];
        mono_float noise, burst_scale, sustain_scale;
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      int body = choice(kBody, v, kNumBodies);
      block.exciter = choice(kExciterType, v, kNumExciters);
      block.modes = utils::iclamp(static_cast<int>(std::round(setting(kModes, v))), 1, kMaxModes);
      block.sustain = setting(kSustain, v) != 0.0f || block.exciter == kBow;
      block.noise = unit(kNoise, v);
      mono_float hertz = frequency[v * 2];
      mono_float seconds = 0.05f * std::pow(200.0f, unit(kDecay, v)); // 50 ms to 10 s for the lowest mode
      mono_float damping = unit(kDamping, v);
      mono_float position = 0.02f + 0.48f * unit(kPosition, v);
      mono_float inharmonic = unit(kInharmonic, v);
      mono_float total = 0.0f;
      for (int m = 0; m < block.modes; ++m) {
        mono_float multiple = ratio(body, m, inharmonic);
        mono_float mode_hertz = hertz * multiple;
        if (mode_hertz >= sample_rate * 0.45f) {
          block.a1[m] = block.a2[m] = block.gain[m] = 0.0f;
          continue;
        }
        // Higher modes die sooner, the more so with damping.
        mono_float mode_seconds = seconds / (1.0f + damping * 4.0f * (multiple - 1.0f));
        mono_float radius = std::pow(10.0f, -3.0f / std::max(1.0f, mode_seconds * sample_rate));
        mono_float angle = kTwoPi * mode_hertz / sample_rate;
        block.a1[m] = 2.0f * radius * std::cos(angle);
        block.a2[m] = -radius * radius;
        // Where it is struck decides how much each mode is woken.
        // (A resonator rings 1 / sin(angle) times louder than it is fed: take that back out.)
        mono_float woken = std::abs(std::sin(kPi * position * (m + 1)));
        block.gain[m] = woken * std::sin(angle);
        total += woken;
      }
      mono_float normalise = total > 0.0f ? 1.0f / total : 0.0f;
      for (int m = 0; m < block.modes; ++m)
        block.gain[m] *= normalise * 4.0f;
      // Noise builds up in a resonator the longer it rings: scale it by the lowest mode's
      // ring time so bursts and sustained noise land near the knock's level.
      mono_float ring_samples = std::max(64.0f, seconds * sample_rate / 6.9f);
      block.burst_scale = 2.0f / std::sqrt(static_cast<mono_float>(std::max(2, voice.burst_total)));
      block.sustain_scale = 0.8f / std::sqrt(ring_samples);

      if (starting(reset_mask, v) || !voice.primed) {
        for (int m = 0; m < kMaxModes; ++m)
          voice.y1[m] = voice.y2[m] = 0.0f;
        // A hard mallet is a short knock, a soft one a longer one: 0.3 to 8 ms.
        mono_float knock = 0.008f * std::pow(0.04f, unit(kHardness, v));
        voice.knock_total = std::max(2, static_cast<int>(knock * sample_rate));
        voice.knock_left = block.exciter == kMallet ? voice.knock_total : 0;
        voice.burst_total = std::max(2, static_cast<int>(0.04f * sample_rate));
        voice.burst_left = voice.burst_total;
        voice.primed = true;
      }
    }

    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        const Block& block = blocks[v];
        mono_float excitation = 0.0f;
        if (voice.knock_left > 0) {
          // A knock of unit area, so a soft (long) mallet is no louder than a hard one.
          mono_float progress = 1.0f - static_cast<mono_float>(voice.knock_left) / voice.knock_total;
          excitation += (0.5f - 0.5f * std::cos(kTwoPi * progress)) * 2.0f / voice.knock_total;
          --voice.knock_left;
        }
        if (voice.burst_left > 0) {
          mono_float fade = static_cast<mono_float>(voice.burst_left) / voice.burst_total;
          mono_float amount = block.exciter == kMallet ? block.noise : 1.0f;
          excitation += white(noise_) * fade * amount * block.burst_scale;
          --voice.burst_left;
        }
        if (block.sustain)
          excitation += white(noise_) * block.sustain_scale;

        mono_float sum = 0.0f;
        for (int m = 0; m < block.modes; ++m) {
          mono_float value = block.a1[m] * voice.y1[m] + block.a2[m] * voice.y2[m] + block.gain[m] * excitation;
          voice.y2[m] = voice.y1[m];
          voice.y1[m] = value;
          sum += value;
        }
        lanes[v * 2] = sum;
        lanes[v * 2 + 1] = sum;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- sampler

  SamplerKernel::SamplerKernel() : GeneratorKernel(kNumInputs) {
    sample_ = std::make_shared<Sample>();
    phase_output_ = std::make_shared<cr::Output>();
  }

  double SamplerKernel::snapToZero(double position, int length) const {
    const mono_float* data = sample_->getActiveLeftBuffer(0);
    int centre = utils::iclamp(static_cast<int>(position), 1, length - 2);
    for (int reach = 0; reach < kSnapReach; ++reach) {
      for (int at : { centre + reach, centre - reach }) {
        if (at < 1 || at >= length - 1)
          continue;
        // Sample n sits at data[n + 1].
        if (data[at] <= 0.0f && data[at + 1] > 0.0f)
          return at;
      }
    }
    return position;
  }

  void SamplerKernel::process(int num_samples) {
    sample_->markUsed();
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    poly_float midi = input(kMidi)->at(0);
    poly_float* raw = output(kRaw)->buffer;
    const poly_float* pitch_drive = drive(kPitchMod);
    int length = sample_->activeLength();
    mono_float rate = (1.0f * sample_->activeSampleRate()) / getSampleRate() * (1 << Sample::kUpsampleTimes);

    struct Block {
        int mode, unison, shift;
        const mono_float* left;
        const mono_float* right;
        double start, loop_start, loop_end, loop_length, crossfade, last;
        double step[kMaxUnison];
        Spread spread;
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.mode = choice(kMode, v, kNumModes);
      block.unison = utils::iclamp(static_cast<int>(std::round(setting(kUnisonVoices, v))), 1, kMaxUnison);
      spreadUnison(block.unison, unit(kUnisonDetune, v), block.spread);

      // Against the root note with keytrack on; else only transpose and tune move the pitch.
      mono_float base = setting(kKeytrack, v) != 0.0f ? utils::midiNoteToFrequency(setting(kRoot, v))
                                                      : utils::midiNoteToFrequency(midi[v * 2]);
      mono_float ratio = std::min(256.0f, frequency[v * 2] / std::max(1.0f, base)) * rate;
      for (int u = 0; u < block.unison; ++u)
        block.step[u] = ratio * block.spread.ratio[u];

      block.last = std::max(1, length - 1);
      block.start = unit(kStart, v) * block.last;
      block.loop_start = unit(kLoopStart, v) * block.last;
      block.loop_end = unit(kLoopEnd, v) * block.last;
      if (setting(kSnap, v) != 0.0f && length > 8) {
        block.start = snapToZero(block.start, length);
        block.loop_start = snapToZero(block.loop_start, length);
        block.loop_end = snapToZero(block.loop_end, length);
      }
      block.loop_start = std::min(block.loop_start, block.last - 16.0);
      block.loop_end = std::max(block.loop_end, block.loop_start + 16.0);
      block.loop_end = std::min(block.loop_end, block.last);
      block.loop_start = std::max(0.0, std::min(block.loop_start, block.loop_end - 1.0));
      block.loop_length = std::max(1.0, block.loop_end - block.loop_start);
      // The crossfade reads what comes before the loop, so it can be no longer than that.
      block.crossfade = block.mode == kLoop
                            ? std::min<double>(unit(kCrossfade, v) * kMaxCrossfade * block.loop_length, block.loop_start)
                            : 0.0;

      // Faster playback reads a buffer with the top octaves already taken out.
      block.shift = sample_->getActiveIndex(ratio);
      bool whole = block.mode == kLoop && block.loop_start < 1.0 && block.loop_end > block.last - 1.0;
      block.left = whole ? sample_->getActiveLeftLoopBuffer(block.shift) : sample_->getActiveLeftBuffer(block.shift);
      block.right = whole ? sample_->getActiveRightLoopBuffer(block.shift) : sample_->getActiveRightBuffer(block.shift);

      if (starting(reset_mask, v) || !voice.primed) {
        bool random = setting(kRandomPhase, v) != 0.0f;
        for (int u = 0; u < kMaxUnison; ++u) {
          voice.backwards[u] = block.mode == kReverse;
          voice.done[u] = length <= 8;
          double from = block.mode == kReverse ? block.loop_end : block.start;
          if (random) {
            // Anywhere between the start and where playing ends or turns round.
            double span = (block.mode == kOneShot ? block.last : block.loop_end) - block.start;
            from = block.start + std::max(0.0, span) * (white(noise_) * 0.5f + 0.5f);
          }
          voice.position[u] = from;
        }
        voice.primed = true;
      }
    }

    // Catmull-Rom between a buffer's second and third of four samples.
    auto read = [](const mono_float* buffer, double position, int shift) {
      double scaled = position / (1 << shift);
      int index = static_cast<int>(scaled);
      mono_float t = static_cast<mono_float>(scaled - index);
      const mono_float* p = buffer + index;
      return p[1] + 0.5f * t * (p[2] - p[0] + t * (2.0f * p[0] - 5.0f * p[1] + 4.0f * p[2] - p[3] +
                                                  t * (3.0f * (p[1] - p[2]) + p[3] - p[0])));
    };

    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        const Block& block = blocks[v];
        mono_float left = 0.0f, right = 0.0f;
        mono_float driven_pitch = bend(pitch_drive, i, v);
        for (int u = 0; u < block.unison; ++u) {
          if (voice.done[u])
            continue;
          double position = std::min(block.last, std::max(0.0, voice.position[u]));
          mono_float l = read(block.left, position, block.shift);
          mono_float r = block.right == block.left ? l : read(block.right, position, block.shift);
          if (block.crossfade > 0.0 && !voice.backwards[u] && position > block.loop_end - block.crossfade &&
              position < block.loop_end) {
            // Coming up to the loop's end: fade into what leads up to its start.
            mono_float mix = static_cast<mono_float>((position - (block.loop_end - block.crossfade)) / block.crossfade);
            double other = std::max(0.0, position - block.loop_length);
            mono_float other_l = read(block.left, other, block.shift);
            mono_float other_r = block.right == block.left ? other_l : read(block.right, other, block.shift);
            l += (other_l - l) * mix;
            r += (other_r - r) * mix;
          }
          left += l * block.spread.left[u];
          right += r * block.spread.right[u];

          double step = block.step[u] * driven_pitch;
          position = voice.position[u] + (voice.backwards[u] ? -step : step);
          switch (block.mode) {
            case kLoop:
              if (position >= block.loop_end)
                position = block.loop_start + std::fmod(position - block.loop_end, block.loop_length);
              break;
            case kPingPong:
              if (!voice.backwards[u] && position >= block.loop_end) {
                position = std::max(block.loop_start, 2.0 * block.loop_end - position);
                voice.backwards[u] = true;
              }
              else if (voice.backwards[u] && position <= block.loop_start) {
                position = std::min(block.loop_end, 2.0 * block.loop_start - position);
                voice.backwards[u] = false;
              }
              break;
            case kReverse:
              voice.backwards[u] = true;
              if (position <= std::min(block.start, block.loop_end - 1.0) || position <= 0.0)
                voice.done[u] = true;
              break;
            default:
              voice.backwards[u] = false;
              if (position >= block.last)
                voice.done[u] = true;
              break;
          }
          voice.position[u] = position;
        }
        lanes[v * 2] = left;
        lanes[v * 2 + 1] = right;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);

    // The playhead: the first copy's place in the sample.
    mono_float scale = 1.0f / std::max(1, length);
    mono_float first = static_cast<mono_float>(voices_[0].position[0]) * scale;
    mono_float second = static_cast<mono_float>(voices_[1].position[0]) * scale;
    poly_float phase = utils::clamp(poly_float(first, first, second, second), 0.0f, 1.0f);
    phase_output_->buffer[0] = utils::encodePhaseAndVoice(phase, input(kNoteCount)->at(0));
    sample_->markUnused();
  }
} // namespace modulith
