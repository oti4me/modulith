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

#include "fm6_generator.h"

#include "synth_constants.h"

#include <algorithm>
#include <cmath>

namespace modulith {
  namespace {
    // A controller (0..1) through a 0..1 range, as the DX applies it (0..127).
    int scaled(mono_float controller, mono_float range) {
      mono_float c = std::min(1.0f, std::max(0.0f, controller));
      mono_float r = std::min(1.0f, std::max(0.0f, range));
      return static_cast<int>(c * r * 127.0f);
    }
  } // namespace

  Fm6Generator::Fm6Generator() : GeneratorKernel(kNumInputs), patch_(std::make_shared<Fm6Patch>()) {
    fm6::initTables();
    rates_.init(kDefaultSampleRate);
    rate_ = kDefaultSampleRate;
    patch_->get(local_);
    local_version_ = patch_->version.load(std::memory_order_acquire);
  }

  Fm6Generator::Fm6Generator(const Fm6Generator& other) :
      GeneratorKernel(other), patch_(other.patch_), local_version_(other.local_version_), rates_(other.rates_),
      rate_(other.rate_) {
    std::copy(std::begin(other.local_), std::end(other.local_), std::begin(local_));
  }

  poly_mask Fm6Generator::playing() const {
    poly_mask mask = 0;
    if (voices_[0].engine.isPlaying())
      mask |= constants::kFirstMask;
    if (voices_[1].engine.isPlaying())
      mask |= constants::kSecondMask;
    return mask;
  }

  void Fm6Generator::refill(Voice& voice, int32_t pitch_offset, const fm6::Controllers& controllers,
                            int32_t modulator_offset) {
    std::fill(std::begin(voice.block), std::end(voice.block), 0);
    if (voice.engine.isPlaying())
      voice.engine.compute(voice.block, pitch_offset, controllers, modulator_offset);
    voice.read = 0;
  }

  void Fm6Generator::process(int num_samples) {
    poly_mask reset_mask = getResetMask(kReset);
    double rate = getSampleRate();
    if (rate != rate_ && rate > 0.0) {
      rates_.init(rate);
      rate_ = rate;
    }

    // A new patch: sounding notes take it up (as the DX does when it is edited).
    if (patch_) {
      uint32_t version = patch_->version.load(std::memory_order_acquire);
      if (version != local_version_) {
        patch_->get(local_);
        local_version_ = version;
        for (int v = 0; v < 2; ++v) {
          if (voices_[v].engine.initialised() && !starting(reset_mask, v))
            voices_[v].engine.update(local_, voices_[v].midinote, voices_[v].velocity);
        }
      }
    }

    poly_float frequency = noteFrequency();
    const poly_float* pitch_drive = drive(kPitchMod);
    const Output* event = input(kEvent)->source;
    poly_float* raw = output(kRaw)->buffer;
    int transpose = static_cast<int>(local_[144]) - 24;

    fm6::Controllers controllers[2];
    mono_float semitones[2];
    int32_t modulator_offset[2];
    for (int v = 0; v < 2; ++v) {
      Voice& voice = voices_[v];
      // The note being played (glide and bend included), with the patch's own transpose.
      mono_float played = 69.0f + 12.0f * std::log2(std::max(1.0f, frequency[v * 2]) / 440.0f) + transpose;
      played = std::min(200.0f, std::max(-100.0f, played));
      // A new note; or a voice already sounding when this kernel first ran (a patch loaded,
      // or this generator added, while keys were held), which starts here, let go at once if
      // its key is already up.
      bool start = starting(reset_mask, v);
      bool late = !start && !voice.engine.initialised() && input(kActive)->at(0)[v * 2] > 0.5f;
      if (start || late) {
        voice.midinote = std::clamp(static_cast<int>(std::lround(played)), 0, 127);
        mono_float velocity = input(kVelocity)->at(0)[v * 2];
        voice.velocity = std::clamp(static_cast<int>(std::lround(velocity * 127.0f)), 0, 127);
        int time = -static_cast<int>(std::lround(std::min(1.0f, std::max(-1.0f, setting(kTime, v))) * kTimeRange));
        voice.engine.init(rates_, local_, voice.midinote, voice.velocity, time);
        if (local_[136])
          voice.engine.oscSync();
        voice.read = fm6::kN; // what was in hand belonged to the last note
        if (late && input(kHeld)->at(0)[v * 2] < 0.5f)
          voice.engine.keyup();
      }
      if (event && event->trigger_mask[v * 2] != 0 && event->trigger_value[v * 2] == kVoiceOff)
        voice.engine.keyup();
      semitones[v] = played - static_cast<mono_float>(voice.midinote);

      // Wheel and pressure, each to pitch (LFO depth), amplitude (LFO depth) and EG bias.
      mono_float wheel = input(kModWheel)->at(0)[v * 2];
      mono_float pressure = input(kPressure)->at(0)[v * 2];
      fm6::Controllers& c = controllers[v];
      c.pitch_mod = std::max(scaled(wheel, setting(kWheelPitch, v)), scaled(pressure, setting(kPressurePitch, v)));
      c.amp_mod = std::max(scaled(wheel, setting(kWheelAmp, v)), scaled(pressure, setting(kPressureAmp, v)));
      bool bias = unit(kWheelEg, v) > 0.0f || unit(kPressureEg, v) > 0.0f;
      c.eg_mod = bias ? std::max(scaled(wheel, setting(kWheelEg, v)), scaled(pressure, setting(kPressureEg, v))) : 127;
      mono_float brightness = std::min(1.0f, std::max(-1.0f, setting(kBrightness, v)));
      modulator_offset[v] = static_cast<int32_t>(brightness * static_cast<mono_float>(kBrightnessRange));
    }

    constexpr mono_float kOctave = static_cast<mono_float>(1 << 24) / 12.0f; // a semitone, Q24 octaves
    for (int i = 0; i < num_samples; ++i) {
      mono_float lanes[4];
      for (int v = 0; v < 2; ++v) {
        Voice& voice = voices_[v];
        if (voice.read >= fm6::kN) {
          mono_float drive_semitones = pitch_drive ? pitch_drive[i][v * 2] : 0.0f;
          mono_float total = std::min(240.0f, std::max(-240.0f, semitones[v] + drive_semitones));
          refill(voice, static_cast<int32_t>(total * kOctave), controllers[v], modulator_offset[v]);
        }
        mono_float value = static_cast<mono_float>(voice.block[voice.read++]) * kOutputScale;
        lanes[v * 2] = value;
        lanes[v * 2 + 1] = value;
      }
      write(raw, i, lanes);
    }
    finish(num_samples, reset_mask);
  }
} // namespace modulith
