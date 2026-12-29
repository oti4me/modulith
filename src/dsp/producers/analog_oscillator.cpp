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

#include "analog_oscillator.h"

#include "futils.h"

#include <algorithm>
#include <cmath>

namespace modulith {
  namespace {
    constexpr mono_float kTwoPi = 2.0f * kPi;

    force_inline mono_float wrap(mono_float phase) {
      return phase - std::floor(phase);
    }

    // The two-sample polynomial correction for a unit step at a phase wrap: nonzero for one
    // sample either side of it.
    force_inline mono_float blep(mono_float t, mono_float dt) {
      if (t < dt) {
        mono_float x = t / dt;
        return x + x - x * x - 1.0f;
      }
      if (t > 1.0f - dt) {
        mono_float x = (t - 1.0f) / dt;
        return x * x + x + x + 1.0f;
      }
      return 0.0f;
    }

    force_inline mono_float saw(mono_float t, mono_float dt) {
      return 2.0f * t - 1.0f - blep(t, dt);
    }

    force_inline mono_float square(mono_float t, mono_float dt, mono_float width) {
      mono_float value = t < width ? 1.0f : -1.0f;
      return value + blep(t, dt) - blep(wrap(t + 1.0f - width), dt);
    }

    force_inline mono_float limited(int shape, mono_float t, mono_float dt, mono_float width) {
      switch (shape) {
        case AnalogOscillator::kSaw: return saw(t, dt);
        case AnalogOscillator::kPulse: return square(t, dt, width);
        case AnalogOscillator::kDualSaw: return 0.5f * (saw(t, dt) + saw(wrap(t + width), dt));
        case AnalogOscillator::kTriangle: return 4.0f * std::abs(t - 0.5f) - 1.0f;
        default: return std::sin(kTwoPi * t);
      }
    }
  } // namespace

  mono_float AnalogOscillator::naive(int shape, mono_float t, mono_float width) {
    switch (shape) {
      case kSaw: return 2.0f * t - 1.0f;
      case kPulse: return t < width ? 1.0f : -1.0f;
      case kDualSaw: return 0.5f * ((2.0f * t - 1.0f) + (2.0f * wrap(t + width) - 1.0f));
      case kTriangle: return 4.0f * std::abs(t - 0.5f) - 1.0f;
      default: return std::sin(kTwoPi * t);
    }
  }

  AnalogOscillator::AnalogOscillator() : Processor(kNumInputs, kNumOutputs), pan_amplitude_(0.0f), random_(0.0f, 1.0f) { }

  void AnalogOscillator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);

    poly_float current_pan_amplitude = pan_amplitude_;
    pan_amplitude_ = futils::panAmplitude(utils::clamp(input(kPan)->at(0), -1.0f, 1.0f));
    current_pan_amplitude = utils::maskLoad(current_pan_amplitude, pan_amplitude_, reset_mask);

    // The note: the played pitch plus the transpose (snapped to the chosen keys) and tune.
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
    poly_float frequency = utils::midiNoteToFrequency(note);

    mono_float sample_rate = static_cast<mono_float>(getSampleRate());
    mono_float tick = 1.0f / num_samples;
    poly_float* raw_output = output(kRaw)->buffer;

    // Per voice: this block's settings, and what its unison voices are doing.
    struct Block {
        int shape, sub_shape, unison;
        int from; // the sample a new note starts at: the voice runs only from there
        bool synced;
        mono_float increment, delta_increment;
        mono_float width, delta_width;
        mono_float ratio, delta_ratio;
        mono_float sub_level, delta_sub_level;
        mono_float sub_divide;
        mono_float normalise;
        mono_float detune[kMaxUnison];
        mono_float left[kMaxUnison];
        mono_float right[kMaxUnison];
    };
    Block blocks[2];

    for (int v = 0; v < 2; ++v) {
      int lane = v * 2;
      Voice& voice = voices_[v];
      Block& block = blocks[v];
      block.shape = utils::iclamp(static_cast<int>(std::round(input(kShape)->at(0)[lane])), 0, kNumShapes - 1);
      block.sub_shape = utils::iclamp(static_cast<int>(std::round(input(kSubShape)->at(0)[lane])), 0, kNumSubShapes - 1);
      block.unison = utils::iclamp(static_cast<int>(std::round(input(kUnisonVoices)->at(0)[lane])), 1, kMaxUnison);

      mono_float increment = std::min(0.45f, std::max(0.0f, frequency[lane] / sample_rate));
      mono_float width = std::min(0.98f, std::max(0.02f, input(kWidth)->at(0)[lane]));
      mono_float sync = std::min(1.0f, std::max(0.0f, input(kSync)->at(0)[lane]));
      mono_float ratio = std::pow(2.0f, sync * kMaxSyncSemitones / 12.0f);
      mono_float sub_level = std::min(1.0f, std::max(0.0f, input(kSubLevel)->at(0)[lane]));
      int octaves = utils::iclamp(static_cast<int>(std::round(input(kSubOctave)->at(0)[lane])), 0, 2) + 1;
      block.sub_divide = 1.0f / static_cast<mono_float>(1 << octaves);
      block.synced = sync > 0.0005f;

      bool reset = reset_mask[lane] != 0;
      // The output before a new note's start is silenced, so the voice waits for it: the
      // note then starts at its set phase wherever it falls in the block.
      block.from = reset ? input(kReset)->source->trigger_offset[lane] : 0;
      if (reset || !voice.primed) {
        // A new note: every unison voice starts at the set phase, moved by its share of the
        // random phase.
        mono_float phase = input(kPhase)->at(0)[lane];
        mono_float random_amount = std::min(1.0f, std::max(0.0f, input(kRandomPhase)->at(0)[lane]));
        for (int u = 0; u < kMaxUnison; ++u) {
          mono_float start = wrap(phase + random_.next() * random_amount);
          voice.master[u] = start;
          voice.slave[u] = start;
          voice.step[u] = 0.0f;
        }
        voice.sub = 0.0f;
        voice.increment = increment;
        voice.width = width;
        voice.ratio = ratio;
        voice.sub_level = sub_level;
        voice.primed = true;
      }

      block.increment = voice.increment;
      block.delta_increment = (increment - voice.increment) * tick;
      block.width = voice.width;
      block.delta_width = (width - voice.width) * tick;
      block.ratio = voice.ratio;
      block.delta_ratio = (ratio - voice.ratio) * tick;
      block.sub_level = voice.sub_level;
      block.delta_sub_level = (sub_level - voice.sub_level) * tick;
      voice.increment = increment;
      voice.width = width;
      voice.ratio = ratio;
      voice.sub_level = sub_level;

      // Unison: voices spread evenly across the detune (shaped by the detune power) and
      // across the stereo field.
      mono_float detune_cents = std::min(1.0f, std::max(0.0f, input(kUnisonDetune)->at(0)[lane])) * 100.0f;
      mono_float power = input(kDetunePower)->at(0)[lane];
      mono_float spread = std::min(1.0f, std::max(0.0f, input(kStereoSpread)->at(0)[lane]));
      block.normalise = 1.0f / std::sqrt(static_cast<mono_float>(block.unison));
      for (int u = 0; u < block.unison; ++u) {
        mono_float position = block.unison == 1 ? 0.0f : -1.0f + 2.0f * u / (block.unison - 1.0f);
        mono_float amount = std::abs(position);
        if (std::abs(power) > 0.01f)
          amount = (std::exp(power * amount) - 1.0f) / (std::exp(power) - 1.0f);
        mono_float shaped = position < 0.0f ? -amount : amount;
        block.detune[u] = std::pow(2.0f, shaped * detune_cents / 1200.0f);
        // Neighbours go to opposite sides, so a small detune already sounds wide.
        mono_float side = (u % 2 == 0 ? -1.0f : 1.0f) * amount * spread;
        if (block.unison == 1)
          side = 0.0f;
        mono_float angle = (side + 1.0f) * 0.25f * kPi;
        block.left[u] = 1.41421356237f * std::cos(angle) * block.normalise;
        block.right[u] = 1.41421356237f * std::sin(angle) * block.normalise;
      }
    }

    const Output* pitch_source = input(kPitchMod)->source;
    const poly_float* pitch_drive = pitch_source == quiet_ || pitch_source == nullptr ? nullptr : pitch_source->buffer;
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        Block& block = blocks[v];
        if (i < block.from) {
          lanes[v * 2] = lanes[v * 2 + 1] = 0.0f;
          continue;
        }
        mono_float driven_pitch = pitch_drive ? std::exp2(pitch_drive[i][v * 2] * (1.0f / 12.0f)) : 1.0f;
        block.increment += block.delta_increment;
        block.width += block.delta_width;
        block.ratio += block.delta_ratio;
        block.sub_level += block.delta_sub_level;
        mono_float width = block.width;
        mono_float after_reset = naive(block.shape, 0.0f, width);

        mono_float left = 0.0f, right = 0.0f;
        for (int u = 0; u < block.unison; ++u) {
          mono_float master_step = std::min(0.49f, block.increment * block.detune[u] * driven_pitch);
          mono_float slave_step = block.synced ? std::min(0.49f, master_step * block.ratio) : master_step;
          mono_float master = voice.master[u];
          mono_float slave = block.synced ? voice.slave[u] : master;

          mono_float value = limited(block.shape, slave, slave_step, width);
          if (block.synced && master_step > 0.0f) {
            // The sync reset is a step too: smooth the sample after it (the jump it made) and
            // the sample before it (the jump it is about to make).
            if (master < master_step) {
              mono_float x = master / master_step;
              value += 0.5f * voice.step[u] * (x + x - x * x - 1.0f);
            } else if (master > 1.0f - master_step) {
              mono_float x = (master - 1.0f) / master_step;
              mono_float at_reset = wrap(slave + slave_step * (1.0f - master) / master_step);
              mono_float jump = after_reset - naive(block.shape, at_reset, width);
              value += 0.5f * jump * (x * x + x + x + 1.0f);
            }
          }
          left += value * block.left[u];
          right += value * block.right[u];

          master += master_step;
          if (master >= 1.0f) {
            master -= 1.0f;
            if (block.synced) {
              mono_float since = master / master_step; // how far into this sample the wrap fell
              mono_float at_reset = wrap(slave + slave_step * (1.0f - since));
              voice.step[u] = after_reset - naive(block.shape, at_reset, width);
              slave = since * slave_step;
            }
          } else if (block.synced) {
            slave = wrap(slave + slave_step);
          }
          voice.master[u] = master;
          voice.slave[u] = block.synced ? slave : master;
        }

        // The sub-oscillator: one, undetuned, an octave or more below.
        if (block.sub_level > 0.0f || block.delta_sub_level != 0.0f) {
          mono_float sub_step = std::min(0.49f, block.increment * block.sub_divide * driven_pitch);
          mono_float phase = voice.sub;
          mono_float sub = 0.0f;
          switch (block.sub_shape) {
            case kSubSquare: sub = square(phase, sub_step, 0.5f); break;
            case kSubSine: sub = std::sin(kTwoPi * phase); break;
            default: sub = 4.0f * std::abs(phase - 0.5f) - 1.0f; break;
          }
          left += sub * block.sub_level;
          right += sub * block.sub_level;
          voice.sub = wrap(phase + sub_step);
        }
        lanes[v * 2] = left;
        lanes[v * 2 + 1] = right;
      }
      raw_output[i] = poly_float(lanes[0], lanes[1], lanes[2], lanes[3]);
    }

    if (reset_mask.anyMask())
      clearOutputBufferForReset(reset_mask, kReset, kRaw);

    const poly_float* level_input = input(kLevel)->source->buffer;
    poly_float* levelled_output = output(kLevelled)->buffer;
    poly_float delta_pan_amplitude = (pan_amplitude_ - current_pan_amplitude) * tick;
    poly_float zero = 0.0f;
    poly_float max = kMaxAmplitude;
    for (int i = 0; i < num_samples; ++i) {
      current_pan_amplitude += delta_pan_amplitude;
      poly_float level = utils::clamp(level_input[i], zero, max);
      levelled_output[i] = current_pan_amplitude * level * level * raw_output[i];
    }
  }
} // namespace modulith
