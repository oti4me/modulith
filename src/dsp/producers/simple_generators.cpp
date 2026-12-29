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

#include "fourier_transform.h"
#include "futils.h"
#include "twist_voice.h"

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

  uint32_t GeneratorKernel::freshSeed() {
    static uint32_t next = 0x85ebca6bu;
    next = next * 1664525u + 1013904223u;
    return next | 1u; // xorshift never leaves zero
  }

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
        int pick = 0; // samples between the excitation and its reflection (0: no comb)
        mono_float body = 0.0f;
    };
    // The body's resonators: two-pole band-passes with unity gain at their peak.
    static constexpr mono_float kBodyHertz[kBodyModes] = { 105.0f, 210.0f, 420.0f, 2400.0f };
    static constexpr mono_float kBodyQ[kBodyModes] = { 9.0f, 7.0f, 5.0f, 2.0f };
    static constexpr mono_float kBodyGain[kBodyModes] = { 1.2f, 1.0f, 0.7f, 0.35f };
    mono_float body_a1[kBodyModes], body_a2[kBodyModes], body_b0[kBodyModes];
    for (int m = 0; m < kBodyModes; ++m) {
      mono_float w = kTwoPi * std::min(kBodyHertz[m], sample_rate * 0.45f) / sample_rate;
      mono_float alpha = std::sin(w) / (2.0f * kBodyQ[m]);
      mono_float a0 = 1.0f + alpha;
      body_b0[m] = alpha / a0 * kBodyGain[m];
      body_a1[m] = 2.0f * std::cos(w) / a0;
      body_a2[m] = -(1.0f - alpha) / a0;
    }
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.exciter = choice(kExciterType, v, kNumExciters);
      block.body = unit(kBody, v);
      block.level = unit(kExciter, v);
      block.balance = unit(kBalance, v);
      // Damping: the loop's low-pass. Stiffness: an all-pass that spreads the partials.
      block.pole = 0.02f + 0.9f * unit(kDamping, v);
      block.all_pass = 0.7f * unit(kStiffness, v);
      mono_float seconds = 0.05f * std::pow(200.0f, unit(kDecay, v)); // 50 ms to 10 s
      mono_float detune_cents = std::min(1.0f, std::max(-1.0f, setting(kDetune, v))) * 50.0f;
      mono_float base = std::max(20.0f, frequency[v * 2]);
      // Excited a fraction of the way along (from the bridge to the middle), the string loses
      // the partials with a node there: the excitation less its own reflection that far back.
      mono_float pick = unit(kPickPosition, v);
      if (pick > 0.0f)
        block.pick = std::max(1, std::min(kLineSize - 1, static_cast<int>(std::round(pick * 0.5f * sample_rate / base))));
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
        std::fill(voice.picked.begin(), voice.picked.end(), 0.0f);
        voice.picked_write = 0;
        for (auto& mode : voice.body)
          mode[0] = mode[1] = 0.0f;
        voice.primed = true;
      }
    }

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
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
        if (block.pick > 0) {
          voice.picked[static_cast<size_t>(voice.picked_write)] = excitation;
          int back = (voice.picked_write - block.pick) & (kLineSize - 1);
          excitation -= voice.picked[static_cast<size_t>(back)];
          voice.picked_write = (voice.picked_write + 1) & (kLineSize - 1);
        }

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
        if (block.body > 0.0f) {
          // The body rings with what the strings give it (transposed direct form II).
          mono_float resonance = 0.0f;
          for (int m = 0; m < kBodyModes; ++m) {
            mono_float* state = voice.body[m];
            mono_float y = body_b0[m] * mixed + state[0];
            state[0] = body_a1[m] * y + state[1];
            state[1] = -body_b0[m] * mixed + body_a2[m] * y;
            resonance += y;
          }
          mixed += block.body * resonance * 2.5f;
        }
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

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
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

  // The shapes of Surge XT's Sine oscillator (SineOscillator.cpp, GPL-3.0-or-later,
  // copyright the Surge Synth Team), written out one value at a time: each is cut and
  // folded from a sine `s`, its cosine `c` and their double and quadruple angles.
  mono_float SineGenerator::surgeShape(int mode, mono_float s, mono_float c) {
    mono_float s2 = 2.0f * s * c, c2 = 1.0f - 2.0f * s * s;
    bool up = s >= 0.0f;
    auto one = [](mono_float sv, mono_float cv) { // mode 1: half the double-angle cosine, turned over below
      mono_float c2x = 1.0f - 2.0f * sv * sv;
      return sv >= 0.0f ? 0.5f * (1.0f - c2x) : 0.5f * (c2x - 1.0f);
    };
    mono_float quadrant = up ? (c >= 0.0f ? 1.0f : 2.0f) : (c <= 0.0f ? 3.0f : 4.0f);
    mono_float sign = up ? 1.0f : -1.0f;
    switch (mode) {
      case 1: return one(s, c);
      case 2: return up ? s : 0.0f;
      case 3: return up ? 0.5f * (1.0f - c2) : 0.0f;
      case 4: return up ? s2 : 0.0f;
      case 5: return up ? one(s2, c2) : 0.0f;
      case 6: return up ? std::abs(s2) : 0.0f;
      case 7: return up ? std::abs(one(s2, c2)) : 0.0f;
      case 8: return 2.0f * (up ? s : 0.0f) - 1.0f;
      case 9: return s * c <= 0.0f ? s : 0.0f;
      case 10: return s * c >= 0.0f ? s : 0.0f;
      case 11: return 2.0f * (up ? 0.5f * (1.0f - c2) : 0.0f) - 1.0f;
      case 12: return s2 * (c >= 0.0f ? 1.0f : -1.0f);
      case 13: return s2 >= 0.0f ? (s <= 0.0f ? -1.0f : 1.0f) * s2 : 0.0f;
      case 14: return up ? std::abs(c2) : 0.0f;
      case 15: return c >= 0.0f ? (up ? 1.0f - s : -1.0f - s) : 0.0f;
      case 16: return c >= 0.0f ? (up ? 1.0f - s : c - 1.0f) : 0.0f;
      case 17: return sign - s;
      case 18: return c <= 0.0f ? c : sign * s2;
      case 19: return up ? (c >= 0.0f ? s2 : -2.0f * s2 * c2) : s;
      case 20: return s * c >= 0.0f ? s : sign;
      case 21: return s * c >= 0.0f ? sign : s;
      case 22: return c >= 0.0f ? s : 0.0f;
      case 23: return c <= 0.0f ? s : 0.0f;
      case 24: return up ? 1.0f - s : s;
      case 25: return up ? s2 / quadrant : 0.0f;
      case 26: return (s <= 0.0f && c <= 0.0f) ? 0.0f : s;
      case 27: return s2 / quadrant;
      case 28: return sign + (s * c < 0.0f ? 1.0f : -1.0f) * c;
      default: return s;
    }
  }

  mono_float SineGenerator::shape(int shape, mono_float t) {
    mono_float sine = std::sin(kTwoPi * t);
    if (shape >= kFirstSurgeShape)
      return surgeShape(shape - kFirstSurgeShape + 1, sine, std::cos(kTwoPi * t));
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

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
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

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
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
    // Tuned bars: the maker cuts the bar's underside until its first overtones fall on
    // chosen multiples (1:4:10 for marimba and vibraphone, 1:3:6 for xylophone); the modes
    // above stay where the bar puts them. A kalimba tine is a bar clamped at one end.
    static const mono_float kMarimbaModes[] = { 1.0f, 4.0f, 10.0f, 17.6f, 27.2f, 38.4f, 51.6f, 66.5f };
    static const mono_float kVibraphoneModes[] = { 1.0f, 4.0f, 10.0f, 16.9f, 25.1f, 34.8f, 46.3f, 59.2f };
    static const mono_float kXylophoneModes[] = { 1.0f, 3.0f, 6.0f, 10.2f, 15.4f, 21.6f, 28.8f, 37.0f };
    static const mono_float kKalimbaModes[] = { 1.0f, 6.267f, 17.55f, 34.39f, 56.84f, 84.91f, 118.6f, 157.9f };
    auto tuned = [index](const mono_float* modes, mono_float step) {
      return index < 8 ? modes[index] : modes[7] + (index - 7) * step;
    };
    mono_float n = static_cast<mono_float>(index + 1);
    mono_float value = n;
    switch (body) {
      case kBar: value = (n + 0.5f) * (n + 0.5f) / 2.25f; break; // a free bar: (n + 1/2) squared
      case kPlate: value = index < 16 ? kPlateModes[index] : kPlateModes[15] + (index - 15) * 0.63f; break;
      case kMembrane: value = index < 16 ? kMembraneModes[index] : kMembraneModes[15] + (index - 15) * 0.21f; break;
      case kTube: value = 2.0f * n - 1.0f; break; // closed at one end: odd harmonics
      case kBell: value = index < 16 ? kBellModes[index] : kBellModes[15] + (index - 15) * 1.6f; break;
      case kMarimba: value = tuned(kMarimbaModes, 16.0f); break;
      case kVibraphone: value = tuned(kVibraphoneModes, 14.0f); break;
      case kXylophone: value = tuned(kXylophoneModes, 9.0f); break;
      case kKalimba: value = tuned(kKalimbaModes, 45.0f); break;
      default: break; // an ideal string: whole multiples
    }
    // Inharmonicity stretches the series further apart the higher it goes.
    return value * (1.0f + inharmonic * 0.02f * (value - 1.0f) * (value - 1.0f));
  }

  mono_float ModalGenerator::material(int body) {
    switch (body) {
      case kMarimba: return 1.6f; // rosewood: the overtones go quickly
      case kVibraphone: return 0.3f; // aluminium: they ring on
      case kXylophone: return 1.2f;
      case kKalimba: return 0.6f; // steel tine on a wooden box
      default: return 1.0f;
    }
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
      mono_float damping = unit(kDamping, v) * material(body);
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
      // After a new note has set the burst's length (a voice's first note found it unset).
      block.burst_scale = 2.0f / std::sqrt(static_cast<mono_float>(std::max(2, voice.burst_total)));
    }

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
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

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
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

  // ---------------------------------------------------------------- granular
  //
  // The seeding of grains (at random moments, as many as the overlap asks for, or on a
  // regular beat), the grain envelope (a triangle bent towards a square edge or smoothed into
  // a bell) and the level correction (by the smoothed count of sounding grains) are adapted
  // from clouds/dsp/granular_sample_player.h and clouds/dsp/grain.h:
  //
  //   Copyright 2014 Emilie Gillet.
  //   Author: Emilie Gillet (emilie.o.gillet@gmail.com)
  //
  //   Permission is hereby granted, free of charge, to any person obtaining a copy
  //   of this software and associated documentation files (the "Software"), to deal
  //   in the Software without restriction, including without limitation the rights
  //   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  //   copies of the Software, and to permit persons to whom the Software is
  //   furnished to do so, subject to the following conditions:
  //
  //   The above copyright notice and this permission notice shall be included in
  //   all copies or substantial portions of the Software.
  //
  //   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  //   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  //   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  //   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  //   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  //   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
  //   THE SOFTWARE.
  //
  // Here the grains read a loaded sample (not a live recording buffer), follow the keyboard,
  // and gain spray, random pitch, reverse and a travelling position.

  GrainGenerator::GrainGenerator() : GeneratorKernel(kNumInputs) {
    for (auto& sample : samples_)
      sample = std::make_shared<Sample>();
    filled_ = std::make_shared<std::atomic<unsigned>>(1u);
    phase_output_ = std::make_shared<cr::Output>();
  }

  namespace {
    // The envelope for a phase folded to 0..1 (0 at a grain's ends, 1 at its middle).
    force_inline mono_float grainEnvelope(mono_float folded, mono_float smoothness, mono_float slope) {
      if (smoothness > 0.0f)
        return folded + smoothness * (0.5f - 0.5f * std::cos(kPi * folded) - folded);
      return std::min(1.0f, folded * slope);
    }
    force_inline void envelopeShape(mono_float shape, mono_float& smoothness, mono_float& slope) {
      if (shape >= 0.5f) {
        smoothness = (shape - 0.5f) * 2.0f;
        slope = 1.0f;
      }
      else {
        smoothness = 0.0f;
        slope = 0.5f / (shape + 0.01f);
      }
    }
  } // namespace

  mono_float GrainGenerator::window(mono_float shape, mono_float t) {
    mono_float smoothness, slope;
    envelopeShape(std::min(1.0f, std::max(0.0f, shape)), smoothness, slope);
    mono_float phase = 2.0f * std::min(1.0f, std::max(0.0f, t));
    return grainEnvelope(phase >= 1.0f ? 2.0f - phase : phase, smoothness, slope);
  }

  void GrainGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    poly_float* raw = output(kRaw)->buffer;
    const poly_float* pitch_drive = drive(kPitchMod);
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    mono_float root = utils::midiNoteToFrequency(kRootNote);

    // The samples grains may be cut from.
    struct Slot {
        bool on = false;
        double last = 1.0;
        mono_float rate = 1.0f; // its frames for each of ours, at its recorded pitch
    };
    Slot slots[kNumSlots];
    unsigned filled = this->filled();
    int available = 0, first = -1;
    for (int s = 0; s < kNumSlots; ++s) {
      if (!(filled & (1u << s)))
        continue;
      samples_[s]->markUsed();
      int length = samples_[s]->activeLength();
      slots[s].on = length > 8;
      slots[s].last = std::max(1, length - 1);
      slots[s].rate = (1.0f * samples_[s]->activeSampleRate()) / sample_rate * (1 << Sample::kUpsampleTimes);
      if (slots[s].on) {
        available++;
        if (first < 0)
          first = s;
      }
    }

    struct Block {
        int grains, unison, mode;
        double centre, spray, scan, loop_start, loop_end, step;
        mono_float grain_length, target, chance, spacing, pitch_random, pan_random, smoothness, slope, gain_target;
        mono_float size_random, level_random, direction_random;
        mono_float cutoff, damping, filter_random;
        mono_float unison_ratio[kMaxUnison], unison_side[kMaxUnison];
        bool filtering, reverse, frozen, regular, loop;
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.grains = utils::iclamp(static_cast<int>(std::round(setting(kGrains, v))), 1, kMaxGrains);
      block.mode = choice(kSampleMode, v, kNumSampleModes);
      block.spray = unit(kSpray, v) * 0.5;
      block.pitch_random = unit(kPitchRandom, v) * kMaxPitchRandom;
      block.pan_random = unit(kPanRandom, v);
      block.reverse = setting(kReverse, v) != 0.0f;
      block.frozen = setting(kFreeze, v) != 0.0f;
      block.size_random = unit(kSizeRandom, v) * kMaxSizeRandom;
      block.level_random = unit(kLevelRandom, v);
      block.direction_random = unit(kDirectionRandom, v);
      // The loop grains stay inside, as parts of the sample (at least a hundredth of it).
      block.loop = setting(kLoop, v) != 0.0f;
      block.loop_start = std::min<double>(unit(kLoopStart, v), 0.99);
      block.loop_end = std::max<double>(unit(kLoopEnd, v), block.loop_start + 0.01);
      if (!block.loop) {
        block.loop_start = 0.0;
        block.loop_end = 1.0;
      }
      // How fast the position travels when not frozen: the first sample's recorded speed
      // times this, back or forth, as a part of the sample for each of our frames.
      const Slot& lead = slots[std::max(0, first)];
      block.scan = lead.rate / lead.last * std::min(kMaxScan, std::max(-kMaxScan, setting(kScan, v)));
      mono_float shape = unit(kShape, v);
      envelopeShape(shape, block.smoothness, block.slope);
      mono_float seconds = sizeSeconds(unit(kSize, v));
      if (setting(kSizeSync, v) != 0.0f)
        seconds = sizeBeats(unit(kSize, v)) / std::max(0.05f, input(kBps)->at(0)[0]);
      block.grain_length = std::max(32.0f, std::min(8.0f, seconds) * sample_rate);

      // Unison: grains are dealt among detuned streams, spread left and right.
      block.unison = utils::iclamp(static_cast<int>(std::round(setting(kUnisonVoices, v))), 1, kMaxUnison);
      mono_float detune = unit(kUnisonDetune, v);
      for (int u = 0; u < block.unison; ++u) {
        mono_float place = block.unison == 1 ? 0.0f : -1.0f + 2.0f * u / (block.unison - 1.0f);
        block.unison_ratio[u] = std::exp2(place * detune * 100.0f / 1200.0f);
        block.unison_side[u] = block.unison == 1 ? 0.0f : (u % 2 == 0 ? -1.0f : 1.0f) * std::abs(place) * 0.4f;
      }

      // Each grain's own low-pass: off with the cutoff fully up, no resonance and no straying.
      mono_float cutoff = unit(kFilter, v);
      mono_float resonance = unit(kResonance, v);
      block.filter_random = unit(kFilterRandom, v) * kMaxFilterRandom;
      block.filtering = cutoff < 0.999f || resonance > 0.001f || block.filter_random > 0.0f;
      block.cutoff = filterHertz(cutoff);
      block.damping = 2.0f - 1.9f * resonance;

      // How many grains should sound at once; each sample then has that many chances in a
      // grain's length of starting one, so they arrive at random and the cloud has no beat
      // of its own. Tempo sync starts them on a regular division instead.
      // (Each unison stream is a cloud of its own, as far as the grains allowed go round.)
      mono_float density = unit(kDensity, v);
      block.target = std::min<mono_float>(block.grains, overlap(density, block.grains) * block.unison);
      block.chance = block.target / block.grain_length;
      block.regular = setting(kTempoSync, v) != 0.0f;
      block.spacing = block.grain_length / block.target;
      if (block.regular) {
        mono_float per_second = std::max(0.05f, input(kBps)->at(0)[0] * grainsPerBeat(division(density)));
        block.spacing = std::max(1.0f, sample_rate / per_second);
      }
      // Our frames' worth of pitch: a sample's own rate is added when a grain is cut from it.
      block.step = std::min(64.0f, frequency[v * 2] / root);

      if (starting(reset_mask, v) || !voice.primed) {
        for (Grain& grain : voice.grains)
          grain.active = false;
        voice.active = 0;
        voice.travel = 0.0;
        voice.since_seed = 0.0f;
        voice.sounding = 0.0f;
        voice.gain = 1.0f;
        voice.strike = true;
        voice.primed = true;
      }
      if (block.frozen)
        voice.travel = 0.0;
      block.centre = unit(kPosition, v);

      // The level: quick to notice more grains, slow to notice fewer, then down by the root
      // of their number (they are not in step), and up a little for narrow windows.
      mono_float active = static_cast<mono_float>(voice.active);
      voice.sounding += (active - voice.sounding) * (active > voice.sounding ? 0.9f : 0.2f);
      block.gain_target = voice.sounding > 2.0f ? 1.0f / std::sqrt(voice.sounding - 1.0f) : 1.0f;
      mono_float window_gain = std::min(2.0f, std::max(1.0f, 1.0f + 2.0f * shape));
      block.gain_target *= 1.0f + (window_gain - 1.0f) * density;
    }

    auto read = [](const mono_float* buffer, double position, int shift) {
      double scaled = position / (1 << shift);
      int index = static_cast<int>(scaled);
      mono_float t = static_cast<mono_float>(scaled - index);
      const mono_float* p = buffer + index;
      return p[1] + 0.5f * t * (p[2] - p[0] + t * (2.0f * p[0] - 5.0f * p[1] + 4.0f * p[2] - p[3] +
                                                  t * (3.0f * (p[1] - p[2]) + p[3] - p[0])));
    };
    // A place (as a part of the sample) kept inside the loop, or the whole sample.
    auto within = [](double place, double from, double to) {
      double span = to - from;
      double wrapped = std::fmod(place - from, span);
      return from + (wrapped < 0.0 ? wrapped + span : wrapped);
    };
    // A grain's sample at a position, crossfaded over the loop's join when it is looping.
    auto cut = [&read](const Grain& grain, const mono_float* buffer, double position) {
      if (position < 0.0 || position >= grain.last)
        return 0.0f;
      mono_float value = read(buffer, position, grain.shift);
      if (!grain.looped || grain.fade <= 0.0)
        return value;
      double length = grain.loop_end - grain.loop_start;
      if (grain.step >= 0.0 && position > grain.loop_end - grain.fade && position - length >= 0.0) {
        mono_float mix = static_cast<mono_float>((position - (grain.loop_end - grain.fade)) / grain.fade);
        value += (read(buffer, position - length, grain.shift) - value) * std::min(1.0f, mix);
      }
      else if (grain.step < 0.0 && position < grain.loop_start + grain.fade && position + length < grain.last) {
        mono_float mix = static_cast<mono_float>((grain.loop_start + grain.fade - position) / grain.fade);
        value += (read(buffer, position + length, grain.shift) - value) * std::min(1.0f, mix);
      }
      return value;
    };

    double places[2] = { 0.0, 0.0 };
    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
        Voice& voice = voices_[v];
        const Block& block = blocks[v];
        if (available == 0) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
        if (!block.frozen)
          voice.travel = std::fmod(voice.travel + block.scan, 1.0);
        double place = within(block.centre + voice.travel, block.loop_start, block.loop_end);
        places[v] = place;

        voice.since_seed += 1.0f;
        bool seed = voice.strike;
        if (block.regular)
          seed = seed || voice.since_seed >= block.spacing;
        else
          seed = seed || ((white(noise_) * 0.5f + 0.5f) < block.chance && block.target > voice.active);
        if (seed && voice.active < block.grains) {
          for (int g = 0; g < block.grains; ++g) {
            Grain& grain = voice.grains[g];
            if (grain.active)
              continue;
            // Which sample: the first, each in turn, or any.
            int slot = first;
            if (block.mode != kFirstSample && available > 1) {
              int skip = block.mode == kRoundRobin ? 0 : static_cast<int>((white(noise_) * 0.5f + 0.5f) * available);
              if (block.mode == kRoundRobin) {
                do
                  voice.next_slot = (voice.next_slot + 1) % kNumSlots;
                while (!slots[voice.next_slot].on);
                slot = voice.next_slot;
              }
              else {
                for (int s = 0; s < kNumSlots; ++s) {
                  if (slots[s].on && skip-- <= 0) {
                    slot = s;
                    break;
                  }
                }
              }
            }
            const Slot& source = slots[slot];
            int stream = block.unison == 1 ? 0
                                           : std::min(block.unison - 1,
                                                      static_cast<int>((white(noise_) * 0.5f + 0.5f) * block.unison));
            mono_float bend_by = bend(pitch_drive, i, v) * block.unison_ratio[stream] *
                std::exp2(white(noise_) * block.pitch_random * (1.0f / 12.0f));
            grain.step = block.step * source.rate * bend_by;
            grain.shift = samples_[slot]->getActiveIndex(static_cast<mono_float>(grain.step));
            grain.source_left = samples_[slot]->getActiveLeftBuffer(grain.shift);
            grain.source_right = samples_[slot]->getActiveRightBuffer(grain.shift);
            grain.last = source.last;
            grain.looped = block.loop;
            grain.loop_start = block.loop_start * source.last;
            grain.loop_end = block.loop_end * source.last;
            // The join is crossfaded over a few milliseconds' worth, or a quarter of a short loop.
            grain.fade = std::min(256.0 * std::max(1.0, grain.step), (grain.loop_end - grain.loop_start) * 0.25);
            grain.phase = 0.0f;
            grain.filtered = block.filtering;
            if (grain.filtered) {
              mono_float hertz = block.cutoff * std::exp2(white(noise_) * block.filter_random);
              mono_float g_ = std::tan(kPi * std::min(0.45f, std::max(30.0f, hertz) / sample_rate));
              grain.a1 = 1.0f / (1.0f + g_ * (g_ + block.damping));
              grain.a2 = g_ * grain.a1;
              grain.a3 = g_ * grain.a2;
              grain.state[0][0] = grain.state[0][1] = grain.state[1][0] = grain.state[1][1] = 0.0f;
            }
            // Its own length, level and direction, each as far from the settings as its
            // random amount allows.
            mono_float grain_length =
                std::max(32.0f, block.grain_length * std::exp2(white(noise_) * block.size_random));
            mono_float grain_level = 1.0f - block.level_random * (white(noise_) * 0.5f + 0.5f);
            bool backwards = block.reverse != ((white(noise_) * 0.5f + 0.5f) < block.direction_random);
            grain.phase_step = 2.0f / grain_length;
            grain.smoothness = block.smoothness;
            grain.slope = block.slope;
            double from = within(place + white(noise_) * block.spray, block.loop_start, block.loop_end) * source.last;
            if (backwards) {
              // Backwards over the same stretch: start at its far end.
              from += grain.step * grain_length;
              if (grain.looped && from >= grain.loop_end)
                from = grain.loop_start + std::fmod(from - grain.loop_start, grain.loop_end - grain.loop_start);
              grain.step = -grain.step;
            }
            grain.position = from;
            // Where it sits: scattered about the middle by Pan Rnd.
            mono_float pan = std::min(1.0f, std::max(0.0f, 0.5f + block.pan_random * (white(noise_) * 0.5f) +
                                                               block.unison_side[stream]));
            if (grain.source_right == grain.source_left) {
              grain.left = 1.41421356237f * std::cos(pan * 0.5f * kPi);
              grain.right = 1.41421356237f * std::sin(pan * 0.5f * kPi);
            }
            else {
              // A stereo sample keeps its image: a pan only turns the far side down.
              grain.left = pan < 0.5f ? 1.0f : 2.0f * (1.0f - pan);
              grain.right = pan < 0.5f ? 2.0f * pan : 1.0f;
            }
            grain.level = grain_level;
            grain.active = true;
            voice.active++;
            voice.since_seed = 0.0f;
            break;
          }
        }
        voice.strike = false;

        mono_float left = 0.0f, right = 0.0f;
        for (int g = 0; g < kMaxGrains; ++g) {
          Grain& grain = voice.grains[g];
          if (!grain.active)
            continue;
          mono_float folded = grain.phase >= 1.0f ? 2.0f - grain.phase : grain.phase;
          mono_float level = grainEnvelope(folded, grain.smoothness, grain.slope) * grain.level;
          // Filtered before its envelope, so the envelope still closes it to silence.
          auto low_pass = [&grain](mono_float in, int side) {
            mono_float* state = grain.state[side];
            mono_float v3 = in - state[1];
            mono_float v1 = grain.a1 * state[0] + grain.a2 * v3;
            mono_float v2 = state[1] + grain.a2 * state[0] + grain.a3 * v3;
            state[0] = 2.0f * v1 - state[0];
            state[1] = 2.0f * v2 - state[1];
            return v2;
          };
          mono_float l = cut(grain, grain.source_left, grain.position);
          if (grain.filtered)
            l = low_pass(l, 0);
          l *= level;
          if (grain.source_right == grain.source_left) {
            left += l * grain.left;
            right += l * grain.right;
          }
          else {
            mono_float r = cut(grain, grain.source_right, grain.position);
            if (grain.filtered)
              r = low_pass(r, 1);
            r *= level;
            left += l * grain.left + r * (1.0f - grain.right);
            right += r * grain.right + l * (1.0f - grain.left);
          }
          grain.position += grain.step;
          if (grain.looped) {
            // Past the loop's end (or, backwards, its start): round to the other side.
            double length = grain.loop_end - grain.loop_start;
            if (grain.step >= 0.0 && grain.position >= grain.loop_end)
              grain.position -= length;
            else if (grain.step < 0.0 && grain.position < grain.loop_start)
              grain.position += length;
          }
          grain.phase += grain.phase_step;
          if (grain.phase >= 2.0f) {
            grain.active = false;
            voice.active--;
          }
        }
        voice.gain += (block.gain_target - voice.gain) * 0.01f;
        lanes[v * 2] = left * voice.gain;
        lanes[v * 2 + 1] = right * voice.gain;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);

    // The playhead: where grains are being taken from.
    mono_float one = static_cast<mono_float>(places[0]), two = static_cast<mono_float>(places[1]);
    poly_float phase = utils::clamp(poly_float(one, one, two, two), 0.0f, 1.0f);
    phase_output_->buffer[0] = utils::encodePhaseAndVoice(phase, input(kNoteCount)->at(0));
    for (int s = 0; s < kNumSlots; ++s)
      if (filled & (1u << s))
        samples_[s]->markUnused();
  }

  // ---------------------------------------------------------------- harmonic

  HarmonicGenerator::HarmonicGenerator() : GeneratorKernel(kNumInputs), sets_(std::make_shared<PartialSets>()) {
    mix_.assign(kMaxBlock * 2, 0.0f);
  }

  void HarmonicGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    poly_float* raw = output(kRaw)->buffer;
    int n = std::min(num_samples, kMaxBlock);
    mono_float tick = 1.0f / n;

    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      mono_float* mix = mix_.data() + v * kMaxBlock;
      std::fill(mix, mix + n, 0.0f);
      int count = partialCount(choice(kPartials, v, kNumCounts));
      mono_float tilt = std::min(1.0f, std::max(-1.0f, setting(kTilt, v)));
      mono_float odd_even = std::min(1.0f, std::max(-1.0f, setting(kOddEven, v)));
      mono_float stretch = std::min(1.0f, std::max(-1.0f, setting(kStretch, v)));
      mono_float morph = unit(kMorph, v);
      bool start = starting(reset_mask, v) || !voice.primed;
      voice.primed = true;

      // This block's levels, set so the whole keeps a steady loudness however it is drawn.
      mono_float targets[kMaxPartials];
      mono_float steps[kMaxPartials];
      mono_float power = 0.0f, total = 0.0f;
      for (int k = 0; k < kMaxPartials; ++k) {
        targets[k] = 0.0f;
        steps[k] = kTwoPi * frequency[v * 2] * multiple(k + 1, stretch) / sample_rate;
        if (k >= count || steps[k] >= kTwoPi * 0.45f)
          continue;
        mono_float a = sets_->a[k].load(std::memory_order_relaxed);
        mono_float b = sets_->b[k].load(std::memory_order_relaxed);
        targets[k] = std::max(0.0f, a + (b - a) * morph) * weight(k + 1, tilt, odd_even);
        power += targets[k] * targets[k];
        total += targets[k];
      }
      mono_float scale = power > 1e-9f ? std::min(0.7f / std::sqrt(power), 3.0f / total) : 0.0f;

      for (int k = 0; k < kMaxPartials; ++k) {
        mono_float target = targets[k] * scale;
        mono_float level = start ? target : voice.level[k];
        // A new note: back by its start in the block, so the partial is at 0 when it sounds.
        if (start)
          voice.phase[k] = -steps[k] * startSample(reset_mask, v);
        if (target == 0.0f && level == 0.0f) {
          voice.phase[k] = std::fmod(voice.phase[k] + steps[k] * n, kTwoPi);
          continue;
        }
        // A sine by recurrence: each sample from the two before it.
        mono_float delta = (target - level) * tick;
        mono_float twice = 2.0f * std::cos(steps[k]);
        mono_float now = std::sin(voice.phase[k]);
        mono_float before = std::sin(voice.phase[k] - steps[k]);
        for (int i = 0; i < n; ++i) {
          level += delta;
          mix[i] += now * level;
          mono_float next = twice * now - before;
          before = now;
          now = next;
        }
        voice.level[k] = target;
        voice.phase[k] = std::fmod(voice.phase[k] + steps[k] * n, kTwoPi);
      }
    }
    const mono_float* first = mix_.data();
    const mono_float* second = mix_.data() + kMaxBlock;
    for (int i = 0; i < num_samples; ++i) {
      int at = std::min(i, n - 1);
      raw[i] = poly_float(first[at], first[at], second[at], second[at]);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- multisample

  MultisampleKernel::MultisampleKernel() : GeneratorKernel(kNumInputs), slot_(std::make_shared<Slot>()) { }

  void MultisampleKernel::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    poly_float midi = input(kMidi)->at(0);
    poly_float velocity = input(kVelocity)->at(0);
    const Output* event = input(kEvent)->source;
    const poly_float* pitch_drive = drive(kPitchMod);
    poly_float* raw = output(kRaw)->buffer;
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    // Held for the block: a new instrument only ever arrives with a new node.
    const MultisampleData* data = slot_->data.get();

    struct Block {
        mono_float fade_step;
        bool loop;
        double step[kMaxLayers];
    };
    Block blocks[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.loop = setting(kLoop, v) != 0.0f;
      mono_float release = unit(kRelease, v);
      // -60 dB over the release time.
      block.fade_step = release >= 0.999f ? 1.0f : std::exp(-6.9f / (releaseSeconds(release) * sample_rate));

      if (starting(reset_mask, v) || !voice.primed) {
        voice.primed = true;
        voice.fade = 1.0f;
        voice.released = false;
        for (Layer& layer : voice.layers)
          layer.zone = -1;
        if (data) {
          int key = utils::iclamp(static_cast<int>(std::round(midi[v * 2])), 0, 127);
          mono_float struck = utils::clamp(velocity[v * 2], 0.0f, 1.0f);
          // Vel Layer at none always plays the layer a firm touch would; at full, the one struck.
          mono_float layered = 0.8f + (struck - 0.8f) * unit(kVelocityLayer, v);
          int level = utils::iclamp(static_cast<int>(std::round(layered * 127.0f)), 1, 127);
          bool round_robin = setting(kRoundRobin, v) != 0.0f;
          mono_float loudness = 1.0f - unit(kVelocityLevel, v) * (1.0f - struck);
          mono_float start = unit(kStart, v) * 0.5f;
          // Only a note starting takes a turn (not a lane woken unused with its pair).
          unsigned count = starting(reset_mask, v) ? slot_->notes.fetch_add(1, std::memory_order_relaxed)
                                                   : slot_->notes.load(std::memory_order_relaxed);
          int used = 0;
          for (int z = 0; z < static_cast<int>(data->zones.size()) && used < kMaxLayers; ++z) {
            const MultisampleData::Zone& zone = data->zones[static_cast<size_t>(z)];
            if (key < zone.low_key || key > zone.high_key || level < zone.low_velocity || level > zone.high_velocity)
              continue;
            int turn = round_robin ? static_cast<int>(count % static_cast<unsigned>(std::max(1, zone.sequence_length))) + 1 : 1;
            if (zone.sequence_position != turn || zone.length < 8)
              continue;
            Layer& layer = voice.layers[used++];
            layer.zone = z;
            layer.position = std::min<double>(zone.length - 4, zone.offset + start * zone.length);
            mono_float angle = (utils::clamp(zone.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * kPi;
            layer.left = 1.41421356237f * std::cos(angle) * zone.gain * loudness;
            layer.right = 1.41421356237f * std::sin(angle) * zone.gain * loudness;
          }
        }
      }
      // A key let go starts the fade.
      if (event && event->trigger_mask[v * 2] != 0 && event->trigger_value[v * 2] == kVoiceOff)
        voice.released = true;
      for (int l = 0; l < kMaxLayers; ++l) {
        const Layer& layer = voice.layers[l];
        block.step[l] = 0.0;
        if (layer.zone < 0 || !data)
          continue;
        const MultisampleData::Zone& zone = data->zones[static_cast<size_t>(layer.zone)];
        block.step[l] = std::min(64.0f, frequency[v * 2] / utils::midiNoteToFrequency(zone.root)) * zone.sample_rate /
            sample_rate;
      }
    }

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
        Voice& voice = voices_[v];
        const Block& block = blocks[v];
        mono_float left = 0.0f, right = 0.0f;
        mono_float driven_pitch = bend(pitch_drive, i, v);
        for (int l = 0; l < kMaxLayers; ++l) {
          Layer& layer = voice.layers[l];
          if (layer.zone < 0)
            continue;
          const MultisampleData::Zone& zone = data->zones[static_cast<size_t>(layer.zone)];
          int index = static_cast<int>(layer.position);
          mono_float t = static_cast<mono_float>(layer.position - index);
          auto read = [&](const std::vector<mono_float>& buffer) {
            const mono_float* p = buffer.data() + index;
            return p[1] + 0.5f * t * (p[2] - p[0] + t * (2.0f * p[0] - 5.0f * p[1] + 4.0f * p[2] - p[3] +
                                                        t * (3.0f * (p[1] - p[2]) + p[3] - p[0])));
          };
          mono_float l_value = read(zone.left);
          mono_float r_value = zone.right.empty() ? l_value : read(zone.right);
          left += l_value * layer.left;
          right += r_value * layer.right;
          layer.position += block.step[l] * driven_pitch;
          if (block.loop && zone.loop && zone.loop_end > zone.loop_start + 4) {
            if (layer.position >= zone.loop_end)
              layer.position = zone.loop_start + std::fmod(layer.position - zone.loop_end, zone.loop_end - zone.loop_start);
          }
          else if (layer.position >= zone.length - 2)
            layer.zone = -1;
        }
        if (voice.released)
          voice.fade *= block.fade_step;
        lanes[v * 2] = left * voice.fade;
        lanes[v * 2 + 1] = right * voice.fade;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- spectral

  std::shared_ptr<const SpectralData> SpectralData::analyse(const mono_float* audio, int length, int sample_rate) {
    auto data = std::make_shared<SpectralData>();
    const int size = 1 << kFrameBits;
    if (!audio || length < 16 || sample_rate <= 0)
      return data;
    data->frames = std::max(1, (length + kHop - 1) / kHop);
    data->seconds = static_cast<mono_float>(length) / sample_rate;
    data->bands.assign(static_cast<size_t>(data->frames) * kBands, 0.0f);
    data->loudness.assign(static_cast<size_t>(data->frames), 0.0f);
    FourierTransform transform(kFrameBits);
    // The transform works in place on 2 * size floats (the kissfft backend uses all of them).
    std::vector<mono_float> frame(static_cast<size_t>(size) * 2);
    std::vector<mono_float> window(static_cast<size_t>(size));
    for (int i = 0; i < size; ++i)
      window[static_cast<size_t>(i)] = 0.5f - 0.5f * std::cos(kTwoPi * i / size);
    mono_float loudest = 1e-9f;
    for (int f = 0; f < data->frames; ++f) {
      // Centred on the frame's place in the recording.
      int from = f * kHop - size / 2;
      for (int i = 0; i < size; ++i) {
        int at = from + i;
        frame[static_cast<size_t>(i)] = at >= 0 && at < length ? audio[at] * window[static_cast<size_t>(i)] : 0.0f;
      }
      frame[static_cast<size_t>(size)] = frame[static_cast<size_t>(size) + 1] = 0.0f;
      transform.transformRealForward(frame.data());
      // Mean power in each band (log spaced), then the level a partial there should have.
      mono_float power[kBands] = {};
      int counts[kBands] = {};
      for (int bin = 1; bin < size / 2; ++bin) {
        mono_float hertz = static_cast<mono_float>(bin) * sample_rate / size;
        if (hertz < kLowHertz * 0.7f || hertz > kHighHertz)
          continue;
        int band = utils::iclamp(static_cast<int>(std::round(bandOf(hertz))), 0, kBands - 1);
        mono_float real = frame[static_cast<size_t>(bin) * 2], imaginary = frame[static_cast<size_t>(bin) * 2 + 1];
        power[band] += real * real + imaginary * imaginary;
        counts[band]++;
      }
      mono_float total = 0.0f;
      mono_float* bands = data->bands.data() + static_cast<size_t>(f) * kBands;
      for (int b = 0; b < kBands; ++b) {
        // Low bands narrower than a bin borrow from the band above (filled in below).
        bands[b] = counts[b] > 0 ? std::sqrt(power[b] / counts[b]) : -1.0f;
      }
      for (int b = kBands - 1; b >= 0; --b) {
        if (bands[b] < 0.0f)
          bands[b] = b + 1 < kBands ? bands[b + 1] : 0.0f;
        total += bands[b] * bands[b];
      }
      mono_float level = std::sqrt(total);
      data->loudness[static_cast<size_t>(f)] = level;
      loudest = std::max(loudest, level);
      if (level > 1e-9f)
        for (int b = 0; b < kBands; ++b)
          bands[b] /= level;
    }
    for (mono_float& level : data->loudness)
      level /= loudest;
    return data;
  }

  SpectralGenerator::SpectralGenerator() :
      GeneratorKernel(kNumInputs), sample_(std::make_shared<Sample>()), slot_(std::make_shared<Slot>()),
      phase_output_(std::make_shared<cr::Output>()) {
    mix_.assign(kMaxBlock * 2, 0.0f);
  }

  void SpectralGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    poly_float* raw = output(kRaw)->buffer;
    int n = std::min(num_samples, kMaxBlock);
    mono_float tick = 1.0f / n;
    const SpectralData* data = slot_->data.get();
    mono_float places[2] = { 0.0f, 0.0f };

    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      mono_float* mix = mix_.data() + v * kMaxBlock;
      std::fill(mix, mix + n, 0.0f);
      bool start = starting(reset_mask, v) || !voice.primed;
      voice.primed = true;
      if (!data || data->frames < 1)
        continue;
      int last = data->frames - 1;
      mono_float position = unit(kPosition, v) * last;
      bool frozen = setting(kFreeze, v) != 0.0f;
      bool loop = setting(kLoop, v) != 0.0f;
      if (start)
        voice.frame = 0.0;
      // Frames a block at the recording's own speed, times the speed knob (which can run back).
      mono_float speed = std::min(kMaxSpeed, std::max(-kMaxSpeed, setting(kSpeed, v)));
      double frames_a_block = static_cast<double>(n) / sample_rate * data->frames / std::max(0.01f, data->seconds);
      if (frozen)
        voice.frame = 0.0;
      double at = position + voice.frame;
      bool ended = false;
      if (loop && last > 0)
        at = std::fmod(std::fmod(at, last) + last, last);
      else {
        ended = !frozen && (at > last || at < 0.0);
        at = std::min<double>(last, std::max(0.0, at));
      }
      if (!frozen)
        voice.frame += frames_a_block * speed;
      places[v] = static_cast<mono_float>(at / std::max(1, last));

      // The spectrum here, between two frames; smear lets the last one linger.
      int first = static_cast<int>(at);
      int second = std::min(last, first + 1);
      mono_float between = static_cast<mono_float>(at - first);
      const mono_float* low = data->bands.data() + static_cast<size_t>(first) * SpectralData::kBands;
      const mono_float* high = data->bands.data() + static_cast<size_t>(second) * SpectralData::kBands;
      mono_float smear = unit(kSmear, v);
      // How much of the new spectrum each block takes: all of it down to a few percent.
      mono_float take = start ? 1.0f : std::pow(0.02f, smear);
      for (int b = 0; b < SpectralData::kBands; ++b)
        voice.shape[b] += (low[b] + (high[b] - low[b]) * between - voice.shape[b]) * take;
      mono_float loud = data->loudness[static_cast<size_t>(first)] +
          (data->loudness[static_cast<size_t>(second)] - data->loudness[static_cast<size_t>(first)]) * between;
      voice.loud += (loud - voice.loud) * take;
      // With transients, the recording's own rise and fall; without, a steady level.
      mono_float dynamics = setting(kTransients, v) != 0.0f ? std::sqrt(voice.loud) : 1.0f;
      if (ended)
        dynamics = 0.0f;

      int count = utils::iclamp(static_cast<int>(std::round(setting(kHarmonics, v))), 1, kMaxPartials);
      mono_float formant = std::exp2(std::min(1.0f, std::max(-1.0f, setting(kFormant, v))) * kFormantOctaves);
      mono_float noise = unit(kNoise, v);
      mono_float targets[kMaxPartials];
      mono_float steps[kMaxPartials];
      mono_float power = 0.0f;
      for (int k = 0; k < kMaxPartials; ++k) {
        mono_float hertz = frequency[v * 2] * (k + 1);
        // Noise wanders each partial off its place, a little more the higher it is.
        mono_float wander = 1.0f + noise * white(noise_) * 0.03f * std::sqrt(static_cast<mono_float>(k + 1));
        steps[k] = kTwoPi * hertz * wander / sample_rate;
        targets[k] = 0.0f;
        if (k >= count || steps[k] >= kTwoPi * 0.45f)
          continue;
        // The spectrum's level where this partial falls, with the formants moved.
        mono_float band = SpectralData::bandOf(hertz / formant);
        int b = utils::iclamp(static_cast<int>(band), 0, SpectralData::kBands - 2);
        mono_float t = std::min(1.0f, std::max(0.0f, band - b));
        targets[k] = voice.shape[b] + (voice.shape[b + 1] - voice.shape[b]) * t;
        if (noise > 0.0f)
          targets[k] *= 1.0f + noise * white(noise_) * 0.5f;
        power += targets[k] * targets[k];
      }
      mono_float scale = power > 1e-12f ? 0.7f * dynamics / std::sqrt(power) : 0.0f;

      for (int k = 0; k < kMaxPartials; ++k) {
        mono_float target = targets[k] * scale;
        mono_float level = start ? target : voice.level[k];
        // A new note: back by its start in the block, so the partial is at 0 when it sounds.
        if (start)
          voice.phase[k] = -steps[k] * startSample(reset_mask, v);
        if (target == 0.0f && level == 0.0f) {
          voice.phase[k] = std::fmod(voice.phase[k] + steps[k] * n, kTwoPi);
          continue;
        }
        mono_float delta = (target - level) * tick;
        mono_float twice = 2.0f * std::cos(steps[k]);
        mono_float now = std::sin(voice.phase[k]);
        mono_float before = std::sin(voice.phase[k] - steps[k]);
        for (int i = 0; i < n; ++i) {
          level += delta;
          mix[i] += now * level;
          mono_float next = twice * now - before;
          before = now;
          now = next;
        }
        voice.level[k] = target;
        voice.phase[k] = std::fmod(voice.phase[k] + steps[k] * n, kTwoPi);
      }
    }
    const mono_float* first = mix_.data();
    const mono_float* second = mix_.data() + kMaxBlock;
    for (int i = 0; i < num_samples; ++i) {
      int at = std::min(i, n - 1);
      raw[i] = poly_float(first[at], first[at], second[at], second[at]);
    }
    finish(num_samples, reset_mask);
    poly_float phase = utils::clamp(poly_float(places[0], places[0], places[1], places[1]), 0.0f, 1.0f);
    phase_output_->buffer[0] = utils::encodePhaseAndVoice(phase, input(kNoteCount)->at(0));
  }

  // ---------------------------------------------------------------- audio input

  InputGenerator::InputGenerator() : GeneratorKernel(kNumInputs) { }

  void InputGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float* raw = output(kRaw)->buffer;
    const Output* source = input(kAudio)->source;
    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    // The input arrives at the host's rate; voices may run faster: hold each sample.
    int oversample = std::max(1, getOversampleAmount());
    int available = source ? source->buffer_size : 0;

    int channel[2];
    mono_float gain[2], low_pole[2], high_pole[2];
    bool low_on[2], high_on[2];
    for (int v = 0; v < 2; ++v) {
      channel[v] = choice(kChannel, v, kNumChannels);
      gain[v] = std::min(kMaxGain, std::max(0.0f, setting(kGain, v)));
      mono_float low_cut = unit(kLowCut, v), high_cut = unit(kHighCut, v);
      low_on[v] = low_cut > 0.001f;
      high_on[v] = high_cut < 0.999f;
      low_pole[v] = std::exp(-kTwoPi * std::min(0.45f, 20.0f * std::pow(1000.0f, low_cut) / sample_rate));
      high_pole[v] = std::exp(-kTwoPi * std::min(0.45f, 20.0f * std::pow(1000.0f, high_cut) / sample_rate));
      if (starting(reset_mask, v))
        for (int side = 0; side < 2; ++side)
          low_[v * 2 + side] = high_[v * 2 + side] = 0.0f;
    }
    for (int i = 0; i < num_samples; ++i) {
      int at = i / oversample;
      poly_float in = at < available ? source->buffer[at] : poly_float(0.0f);
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        mono_float left = in[0], right = in[1];
        switch (channel[v]) {
          case kLeft: right = left; break;
          case kRight: left = right; break;
          case kMono: left = right = 0.5f * (left + right); break;
          default: break;
        }
        mono_float sides[2] = { left * gain[v], right * gain[v] };
        for (int side = 0; side < 2; ++side) {
          int lane = v * 2 + side;
          mono_float value = sides[side];
          if (low_on[v]) {
            low_[lane] = value + (low_[lane] - value) * low_pole[v];
            value -= low_[lane];
          }
          if (high_on[v]) {
            high_[lane] = value + (high_[lane] - value) * high_pole[v];
            value = high_[lane];
          }
          lanes[lane] = value;
        }
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }

  // ---------------------------------------------------------------- twist

  struct TwistGenerator::Voice {
      TwistVoice models;
      // The models' output a block at a time, and the last four frames read from it.
      mono_float block[TwistVoice::kBlock] = {};
      int read = TwistVoice::kBlock;
      mono_float recent[4] = {};
      mono_float between = 0.0f;
      mono_float mix = 0.0f;
      mono_float accent = -1.0f; // the models' level input for this note (see TwistVoice::Settings)
      bool held = false;
      bool primed = false;
  };

  TwistGenerator::TwistGenerator() : GeneratorKernel(kNumInputs) {
    for (auto& voice : voices_)
      voice = std::make_unique<Voice>();
  }

  // Each clone runs its own models (they hold their own memory).
  TwistGenerator::TwistGenerator(const TwistGenerator& other) : GeneratorKernel(other) {
    for (auto& voice : voices_)
      voice = std::make_unique<Voice>();
  }

  TwistGenerator::~TwistGenerator() = default;

  void TwistGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    poly_float frequency = noteFrequency();
    poly_float* raw = output(kRaw)->buffer;
    // Frames of the models' output for each of ours.
    mono_float step = TwistVoice::kRate / static_cast<mono_float>(getSampleRate());

    TwistVoice::Settings settings[2];
    mono_float mix_step[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = *voices_[v];
      settings[v].model = choice(kModel, v, TwistVoice::kNumModels);
      settings[v].note = 69.0f + 12.0f * std::log2(std::max(1.0f, frequency[v * 2]) / 440.0f);
      settings[v].harmonics = unit(kHarmonics, v);
      settings[v].timbre = unit(kTimbre, v);
      settings[v].morph = unit(kMorph, v);
      mono_float mix = unit(kAuxMix, v);
      if (starting(reset_mask, v) || !voice.primed) {
        voice.models.start();
        voice.read = TwistVoice::kBlock;
        voice.between = 0.0f;
        std::fill(std::begin(voice.recent), std::end(voice.recent), 0.0f);
        voice.mix = mix;
        voice.held = true;
        voice.primed = true;
        // Velocity moves the accent away from the models' own 0.8; the level input that gives
        // that accent undoes their compression (accent = 1.3 level / (0.3 + level)).
        mono_float amount = unit(kVelocityAmount, v);
        voice.accent = -1.0f;
        if (amount > 0.0f) {
          mono_float velocity = utils::clamp(input(kVelocity)->at(0)[v * 2], 0.0f, 1.0f);
          mono_float accent = utils::clamp(0.8f + (velocity - 0.8f) * amount, 0.05f, 1.0f);
          voice.accent = 0.3f * accent / (1.3f - accent);
        }
      }
      settings[v].accent = voice.accent;
      const Output* event = input(kEvent)->source;
      if (event && event->trigger_mask[v * 2] != 0 && event->trigger_value[v * 2] == kVoiceOff)
        voice.held = false;
      settings[v].held = voice.held;
      mix_step[v] = (mix - voice.mix) / num_samples;
    }

    const int from[2] = { startSample(reset_mask, 0), startSample(reset_mask, 1) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        if (i < from[v]) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
        Voice& voice = *voices_[v];
        voice.between += step;
        while (voice.between >= 1.0f) {
          voice.between -= 1.0f;
          if (voice.read >= TwistVoice::kBlock) {
            // The next block: the main and auxiliary outputs, mixed.
            mono_float out[TwistVoice::kBlock], aux[TwistVoice::kBlock];
            voice.models.render(settings[v], out, aux);
            for (int f = 0; f < TwistVoice::kBlock; ++f)
              voice.block[f] = out[f] + (aux[f] - out[f]) * voice.mix;
            voice.read = 0;
          }
          voice.recent[0] = voice.recent[1];
          voice.recent[1] = voice.recent[2];
          voice.recent[2] = voice.recent[3];
          voice.recent[3] = voice.block[voice.read++];
        }
        voice.mix += mix_step[v];
        // Catmull-Rom between the middle two of the last four frames.
        const mono_float* p = voice.recent;
        mono_float t = voice.between;
        mono_float value = p[1] + 0.5f * t * (p[2] - p[0] + t * (2.0f * p[0] - 5.0f * p[1] + 4.0f * p[2] - p[3] +
                                                                t * (3.0f * (p[1] - p[2]) + p[3] - p[0])));
        lanes[v * 2] = value;
        lanes[v * 2 + 1] = value;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }
} // namespace modulith
