/*
 * Copyright 2016-2025 Pascal Gauthier.
 * Copyright 2012 Google Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * Modified for Modulith (2026): the MSFA envelope, pitch envelope, LFO, operator kernels,
 * algorithm core, tables and note logic consolidated here; per-instance rate constants; no
 * MTS-ESP, tuning state, portamento or MPE (the host gives pitch per block); a per-voice LFO;
 * a brightness (modulator level) and time (envelope rate) offset. See README.md.
 */

// A DX7-compatible six-operator FM voice. Patches are the DX7's 155 voice parameters (in its
// unpacked order: operator 6 first) plus an operator on/off mask at [155].

#pragma once

#include <array>
#include <cstdint>

namespace modulith::fm6 {
  constexpr int kLgN = 6;
  constexpr int kN = 1 << kLgN; // samples per engine block (envelopes step once a block)
  constexpr int kPatchSize = 156;

  // The sine and exp2 tables (rate independent): made once, off the audio thread.
  void initTables();
  int32_t sinLookup(int32_t phase);
  int32_t exp2Lookup(int32_t x);

  // What depends on the sample rate.
  struct Rates {
      uint32_t env_multiplier = 1u << 24; // envelope rates are calibrated at 44.1 kHz
      std::array<int32_t, 1025> freq_table = {};
      uint32_t lfo_unit = 0, lfo_ratio = 0;
      int pitch_env_unit = 0;
      void init(double sample_rate);
      int32_t frequency(int32_t logfreq) const; // log frequency (Q24 octaves) to phase increment
  };

  class Env {
    public:
      // Rates and levels 0..99; outlevel in microsteps (about 0.023 dB, 99 * 32 full scale);
      // rate_scaling in qRate units.
      void init(const Rates& rates, const int r[4], const int l[4], int outlevel, int rate_scaling);
      void update(const int r[4], const int l[4], int outlevel, int rate_scaling);
      int32_t getsample(); // Q24 log level, once a block
      void keydown(bool down);
      static int scaleoutlevel(int outlevel);
      bool isActive() const;
      int stage() const { return ix_; }

    private:
      void advance(int newix);
      const Rates* rates_ = nullptr;
      bool initialised_ = false;
      int rates_r_[4] = {}, levels_[4] = {};
      int outlevel_ = 0, rate_scaling_ = 0;
      int32_t level_ = 0;
      int targetlevel_ = 0;
      bool rising_ = false;
      int ix_ = 0, inc_ = 0, staticcount_ = 0;
      bool down_ = true;
  };

  class PitchEnv {
    public:
      void set(const Rates& rates, const int r[4], const int l[4]);
      int32_t getsample();
      void keydown(bool down);

    private:
      void advance(int newix);
      const Rates* rates_ = nullptr;
      int rates_r_[4] = {}, levels_[4] = {};
      int32_t level_ = 0;
      int targetlevel_ = 0;
      bool rising_ = false;
      int ix_ = 0, inc_ = 0;
      bool down_ = true;
  };

  class Lfo {
    public:
      void reset(const Rates& rates, const uint8_t params[6]); // speed, delay, pmd, amd, sync, wave
      int32_t getsample(); // 0..1 in Q24
      int32_t getdelay(); // 0..1 in Q24
      void keydown();

    private:
      uint32_t phase_ = 0, delta_ = 0;
      uint8_t waveform_ = 0, randstate_ = 0;
      bool sync_ = false;
      uint32_t delaystate_ = 0, delayinc_ = 0, delayinc2_ = 0;
  };

  struct OpParams {
      int32_t level_in = 0; // computed (from level to gain[0])
      int32_t gain_out = 0; // computed (gain[1] to gain[0])
      int32_t freq = 0;
      int32_t phase = 0;
  };

  // The 32 algorithms: which operator feeds which, and which are heard.
  class Core {
    public:
      void render(int32_t* output, OpParams* params, int algorithm, int32_t* fb_buf, int feedback_shift);
      static bool isCarrier(int algorithm, int op);
      // Algorithm `algorithm`'s (0..31) wiring flags for operator index `op` (0 is operator 6):
      // bits 0-1 the bus written (0 the output), 2 added to it, 4-5 the bus read, 6-7 feedback.
      static uint8_t flags(int algorithm, int op);

    private:
      int32_t buf_[2][kN] = {};
  };

  // Wheel, pressure and the like, as the DX7 applies them (0..127 scale).
  struct Controllers {
      int amp_mod = 0;
      int pitch_mod = 0;
      int eg_mod = 127;
  };

  class Voice {
    public:
      // A new note. `time` offsets every envelope rate (DX units, -99..99; positive is faster).
      void init(const Rates& rates, const uint8_t patch[kPatchSize], int midinote, int velocity, int time = 0);
      // The patch changed while the note sounds.
      void update(const uint8_t patch[kPatchSize], int midinote, int velocity, int time = 0);
      void keyup();
      void oscSync();
      // One block (kN samples) into `buf`, adding to what is there. `pitch_offset` (Q24
      // octaves) moves every operator: glide, bend and vibrato from outside.
      // `modulator_offset` (Q24 octaves of gain, 1 << 24 is 6 dB) raises or lowers every
      // operator that is not heard directly: brightness.
      void compute(int32_t* buf, int32_t pitch_offset, const Controllers& controllers, int32_t modulator_offset = 0);
      bool isPlaying() const;
      bool initialised() const { return initialised_; }
      int note() const { return midinote_; }

    private:
      int32_t oscFrequency(int midinote, int mode, int coarse, int fine, int detune) const;
      void setLevels(const uint8_t patch[kPatchSize], int midinote, int velocity, int time, bool fresh);

      const Rates* rates_ = nullptr;
      bool initialised_ = false;
      Env env_[6];
      OpParams params_[6];
      PitchEnv pitchenv_;
      Lfo lfo_;
      Core core_;
      int32_t basepitch_[6] = {};
      int32_t fb_buf_[2] = {};
      int32_t fb_shift_ = 16;
      int32_t ampmodsens_[6] = {};
      int32_t op_mode_[6] = {};
      uint8_t op_switch_ = 0x3f;
      int midinote_ = 60;
      int ampmoddepth_ = 0, algorithm_ = 0, pitchmoddepth_ = 0, pitchmodsens_ = 0;
  };

  // ---- Patches ----
  // The DX7 "INIT VOICE": one sine (operator 1) at full level.
  std::array<uint8_t, kPatchSize> initVoice();
  // One voice from a DX7 bulk dump's 128-byte packed form, into the 155 + switch layout.
  std::array<uint8_t, kPatchSize> unpackVoice(const uint8_t packed[128]);
  // The other way: a voice into the bulk dump's packed form (the operator switches are not kept).
  void packVoice(const uint8_t patch[kPatchSize], uint8_t packed[128]);
  // Values kept within each parameter's range (a damaged or hand-made patch never misbehaves).
  void sanitise(uint8_t patch[kPatchSize]);
  // The largest value each of the 155 parameters may take.
  int maximum(int index);
} // namespace modulith::fm6
