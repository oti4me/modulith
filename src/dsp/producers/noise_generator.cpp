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

#include "noise_generator.h"

#include "futils.h"

#include <algorithm>
#include <cmath>

namespace modulith {
  uint32_t NoiseGenerator::next_seed_ = 0x9e3779b9u;

  NoiseGenerator::NoiseGenerator() : Processor(kNumInputs, kNumOutputs), pan_amplitude_(0.0f) {
    reseed();
    for (poly_float& stage : filter_)
      stage = 0.0f;
  }

  void NoiseGenerator::reseed() {
    for (int lane = 0; lane < 4; ++lane) {
      next_seed_ = next_seed_ * 1664525u + 1013904223u;
      state_[lane] = next_seed_ | 1u;
    }
  }

  void NoiseGenerator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);

    poly_float current_pan_amplitude = pan_amplitude_;
    pan_amplitude_ = futils::panAmplitude(utils::clamp(input(kPan)->at(0), -1.0f, 1.0f));
    current_pan_amplitude = utils::maskLoad(current_pan_amplitude, pan_amplitude_, reset_mask);

    int type = utils::iclamp(static_cast<int>(std::round(input(kType)->at(0)[0])), 0, kNumTypes - 1);
    mono_float stereo = std::min(1.0f, std::max(0.0f, input(kStereo)->at(0)[0]));
    bool same_seed = input(kSameSeed)->at(0)[0] != 0.0f;

    // The note the keytracked kinds follow.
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

    for (int v = 0; v < 2; ++v) {
      if (reset_mask[v * 2] == 0)
        continue;
      // A new note: with "same seed" it starts from the same noise every time.
      for (int lane = v * 2; lane < v * 2 + 2; ++lane) {
        if (same_seed)
          state_[lane] = 0x2545f491u + static_cast<uint32_t>(lane % 2) * 0x9e3779b9u;
        from_[lane] = random(lane);
        to_[lane] = random(lane);
      }
      phase_[v] = 0.0f;
    }
    // Filter state starts clean for a new note.
    for (poly_float& stage : filter_)
      stage = utils::maskLoad(stage, 0.0f, reset_mask);

    poly_float* raw_output = output(kRaw)->buffer;
    mono_float steps[2] = { std::min(0.5f, frequency[0] / sample_rate), std::min(0.5f, frequency[2] / sample_rate) };
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        int left = v * 2, right = v * 2 + 1;
        mono_float a = 0.0f, b = 0.0f;
        if (type == kColoured) {
          a = random(left);
          b = random(right);
        } else {
          phase_[v] += steps[v];
          if (phase_[v] >= 1.0f) {
            phase_[v] -= 1.0f;
            for (int lane = left; lane <= right; ++lane) {
              from_[lane] = to_[lane];
              to_[lane] = random(lane);
            }
          }
          if (type == kStepped) {
            a = to_[left];
            b = to_[right];
          } else {
            // A half-cosine from one level to the next.
            mono_float t = 0.5f - 0.5f * std::cos(kPi * phase_[v]);
            a = from_[left] + (to_[left] - from_[left]) * t;
            b = from_[right] + (to_[right] - from_[right]) * t;
          }
        }
        lanes[left] = a;
        lanes[right] = a + (b - a) * stereo;
      }
      raw_output[i] = poly_float(lanes[0], lanes[1], lanes[2], lanes[3]);
    }

    // Colour: ten shelves an octave apart, each lifting (or cutting) what is above it by the
    // slope, so the whole band tilts by that many dB an octave. Level is held at 640 Hz.
    mono_float slope = std::min(1.0f, std::max(-1.0f, input(kColour)->at(0)[0])) * kMaxSlope;
    if (std::abs(slope) > 0.01f) {
      mono_float gain = std::pow(10.0f, slope / 20.0f);
      mono_float keep = std::pow(gain, -5.5f);
      for (int k = 0; k < kShelves; ++k) {
        mono_float corner = 20.0f * static_cast<mono_float>(1 << k);
        mono_float pole = std::exp(-2.0f * kPi * std::min(corner, sample_rate * 0.45f) / sample_rate);
        poly_float low = filter_[k];
        for (int i = 0; i < num_samples; ++i) {
          poly_float in = raw_output[i];
          low = in + (low - in) * pole;
          raw_output[i] = in + (in - low) * (gain - 1.0f);
        }
        filter_[k] = low;
      }
      for (int i = 0; i < num_samples; ++i)
        raw_output[i] = raw_output[i] * keep;
    }

    if (reset_mask.anyMask())
      clearOutputBufferForReset(reset_mask, kReset, kRaw);

    mono_float tick = 1.0f / num_samples;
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
