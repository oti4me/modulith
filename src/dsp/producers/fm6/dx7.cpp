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
 * Modified for Modulith (2026): see dx7.h and README.md.
 */

#include "dx7.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace modulith::fm6 {
  namespace {
    // ---------------------------------------------------------------- tables
    constexpr int kSinLgSamples = 10;
    constexpr int kSinSamples = 1 << kSinLgSamples;
    constexpr int kExpLgSamples = 10;
    constexpr int kExpSamples = 1 << kExpLgSamples;
    int32_t g_sintab[kSinSamples << 1];
    int32_t g_exp2tab[kExpSamples << 1];

    void makeSin() {
      double dphase = 2.0 * M_PI / kSinSamples;
      int32_t c = static_cast<int32_t>(std::floor(std::cos(dphase) * (1 << 30) + 0.5));
      int32_t s = static_cast<int32_t>(std::floor(std::sin(dphase) * (1 << 30) + 0.5));
      int32_t u = 1 << 30;
      int32_t v = 0;
      constexpr int32_t kR = 1 << 29;
      for (int i = 0; i < kSinSamples / 2; i++) {
        g_sintab[(i << 1) + 1] = (v + 32) >> 6;
        g_sintab[((i + kSinSamples / 2) << 1) + 1] = -((v + 32) >> 6);
        int32_t t = static_cast<int32_t>((static_cast<int64_t>(u) * s + static_cast<int64_t>(v) * c + kR) >> 30);
        u = static_cast<int32_t>((static_cast<int64_t>(u) * c - static_cast<int64_t>(v) * s + kR) >> 30);
        v = t;
      }
      for (int i = 0; i < kSinSamples - 1; i++)
        g_sintab[i << 1] = g_sintab[(i << 1) + 3] - g_sintab[(i << 1) + 1];
      g_sintab[(kSinSamples << 1) - 2] = -g_sintab[(kSinSamples << 1) - 1];
    }

    void makeExp2() {
      double inc = std::exp2(1.0 / kExpSamples);
      double y = 1 << 30;
      for (int i = 0; i < kExpSamples; i++) {
        g_exp2tab[(i << 1) + 1] = static_cast<int32_t>(std::floor(y + 0.5));
        y *= inc;
      }
      for (int i = 0; i < kExpSamples - 1; i++)
        g_exp2tab[i << 1] = g_exp2tab[(i << 1) + 3] - g_exp2tab[(i << 1) + 1];
      g_exp2tab[(kExpSamples << 1) - 2] = static_cast<int32_t>((1u << 31) - static_cast<uint32_t>(g_exp2tab[(kExpSamples << 1) - 1]));
    }

    template <typename T>
    T clampValue(T v, T lo, T hi) { return std::min(hi, std::max(lo, v)); }

    // ---------------------------------------------------------------- envelope data
    const int kLevelLut[] = { 0, 5, 9, 13, 17, 20, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 42, 43, 45, 46 };

    const int kStatics[] = { 1764000, 1764000, 1411200, 1411200, 1190700, 1014300, 992250, 882000, 705600, 705600, 584325,
                             507150,  502740,  441000,  418950,  352800,  308700,  286650, 253575, 220500, 220500, 176400,
                             145530,  145530,  125685,  110250,  110250,  88200,   88200,  74970,  61740,  61740,  55125,
                             48510,   44100,   37485,   31311,   30870,   27562,   27562,  22050,  18522,  17640,  15435,
                             14112,   13230,   11025,   9261,    9261,    7717,    6615,   6615,   5512,   5512,   4410,
                             3969,    3969,    3439,    2866,    2690,    2249,    1984,   1896,   1808,   1411,   1367,
                             1234,    1146,    926,     837,     837,     705,     573,    573,    529,    441,    441 };

    const uint8_t kPitchEnvRate[] = { 1,   2,   3,   3,   4,   4,   5,   5,   6,   6,   7,   7,   8,   8,   9,   9,   10,
                                      10,  11,  11,  12,  12,  13,  13,  14,  14,  15,  16,  16,  17,  18,  18,  19,  20,
                                      21,  22,  23,  24,  25,  26,  27,  28,  30,  31,  33,  34,  36,  37,  38,  39,  41,
                                      42,  44,  46,  47,  49,  51,  53,  54,  56,  58,  60,  62,  64,  66,  68,  70,  72,
                                      74,  76,  79,  82,  85,  88,  91,  94,  98,  102, 106, 110, 115, 120, 125, 130, 135,
                                      141, 147, 153, 159, 165, 171, 178, 185, 193, 202, 211, 232, 243, 254, 255 };

    const int8_t kPitchEnvTab[] = { -128, -116, -104, -95, -85, -76, -68, -61, -56, -52, -49, -46, -43, -41, -39, -37, -35,
                                    -33,  -32,  -31,  -30, -29, -28, -27, -26, -25, -24, -23, -22, -21, -20, -19, -18, -17,
                                    -16,  -15,  -14,  -13, -12, -11, -10, -9,  -8,  -7,  -6,  -5,  -4,  -3,  -2,  -1,  0,
                                    1,    2,    3,    4,   5,   6,   7,   8,   9,   10,  11,  12,  13,  14,  15,  16,  17,
                                    18,   19,   20,   21,  22,  23,  24,  25,  26,  27,  28,  29,  30,  31,  32,  33,  34,
                                    35,   38,   40,   43,  46,  49,  53,  58,  65,  73,  82,  92,  103, 115, 127 };

    const double kLfoSource[] = { 0.062541,  0.125031,  0.312393,  0.437120,  0.624610,  0.750694,  0.936330,  1.125302,
                                  1.249609,  1.436782,  1.560915,  1.752081,  1.875117,  2.062494,  2.247191,  2.374451,
                                  2.560492,  2.686728,  2.873976,  2.998950,  3.188013,  3.369840,  3.500175,  3.682224,
                                  3.812065,  4.000800,  4.186202,  4.310716,  4.501260,  4.623209,  4.814636,  4.930480,
                                  5.121901,  5.315191,  5.434783,  5.617346,  5.750431,  5.946717,  6.062811,  6.248438,
                                  6.431695,  6.564264,  6.749460,  6.868132,  7.052186,  7.250580,  7.375719,  7.556294,
                                  7.687577,  7.877738,  7.993605,  8.181967,  8.372405,  8.504848,  8.685079,  8.810573,
                                  8.986341,  9.122423,  9.300595,  9.500285,  9.607994,  9.798158,  9.950249,  10.117361,
                                  11.251125, 11.384335, 12.562814, 13.676149, 13.904338, 15.092062, 16.366612, 16.638935,
                                  17.869907, 19.193858, 19.425019, 20.833333, 21.034918, 22.502250, 24.003841, 24.260068,
                                  25.746653, 27.173913, 27.578599, 29.052876, 30.693677, 31.191516, 32.658393, 34.317090,
                                  34.674064, 36.416606, 38.197097, 38.550501, 40.387722, 40.749796, 42.625746, 44.326241,
                                  44.883303, 46.772685, 48.590865, 49.261084 };

    // ---------------------------------------------------------------- algorithms
    enum OpFlags {
      kOutBusOne = 1 << 0,
      kOutBusTwo = 1 << 1,
      kOutBusAdd = 1 << 2,
      kInBusOne = 1 << 4,
      kInBusTwo = 1 << 5,
      kFbIn = 1 << 6,
      kFbOut = 1 << 7
    };
    const uint8_t kAlgorithms[32][6] = {
      { 0xc1, 0x11, 0x11, 0x14, 0x01, 0x14 }, { 0x01, 0x11, 0x11, 0x14, 0xc1, 0x14 }, { 0xc1, 0x11, 0x14, 0x01, 0x11, 0x14 },
      { 0xc1, 0x11, 0x94, 0x01, 0x11, 0x14 }, { 0xc1, 0x14, 0x01, 0x14, 0x01, 0x14 }, { 0xc1, 0x94, 0x01, 0x14, 0x01, 0x14 },
      { 0xc1, 0x11, 0x05, 0x14, 0x01, 0x14 }, { 0x01, 0x11, 0xc5, 0x14, 0x01, 0x14 }, { 0x01, 0x11, 0x05, 0x14, 0xc1, 0x14 },
      { 0x01, 0x05, 0x14, 0xc1, 0x11, 0x14 }, { 0xc1, 0x05, 0x14, 0x01, 0x11, 0x14 }, { 0x01, 0x05, 0x05, 0x14, 0xc1, 0x14 },
      { 0xc1, 0x05, 0x05, 0x14, 0x01, 0x14 }, { 0xc1, 0x05, 0x11, 0x14, 0x01, 0x14 }, { 0x01, 0x05, 0x11, 0x14, 0xc1, 0x14 },
      { 0xc1, 0x11, 0x02, 0x25, 0x05, 0x14 }, { 0x01, 0x11, 0x02, 0x25, 0xc5, 0x14 }, { 0x01, 0x11, 0x11, 0xc5, 0x05, 0x14 },
      { 0xc1, 0x14, 0x14, 0x01, 0x11, 0x14 }, { 0x01, 0x05, 0x14, 0xc1, 0x14, 0x14 }, { 0x01, 0x14, 0x14, 0xc1, 0x14, 0x14 },
      { 0xc1, 0x14, 0x14, 0x14, 0x01, 0x14 }, { 0xc1, 0x14, 0x14, 0x01, 0x14, 0x04 }, { 0xc1, 0x14, 0x14, 0x14, 0x04, 0x04 },
      { 0xc1, 0x14, 0x14, 0x04, 0x04, 0x04 }, { 0xc1, 0x05, 0x14, 0x01, 0x14, 0x04 }, { 0x01, 0x05, 0x14, 0xc1, 0x14, 0x04 },
      { 0x04, 0xc1, 0x11, 0x14, 0x01, 0x14 }, { 0xc1, 0x14, 0x01, 0x14, 0x04, 0x04 }, { 0x04, 0xc1, 0x11, 0x14, 0x04, 0x04 },
      { 0xc1, 0x14, 0x04, 0x04, 0x04, 0x04 }, { 0xc4, 0x04, 0x04, 0x04, 0x04, 0x04 },
    };

    // ---------------------------------------------------------------- operator kernels
    void computeOp(int32_t* output, const int32_t* input, int32_t phase, int32_t freq, int32_t gain1, int32_t gain2, bool add) {
      int32_t dgain = (gain2 - gain1 + (kN >> 1)) >> kLgN;
      int32_t gain = gain1;
      for (int i = 0; i < kN; i++) {
        gain += dgain;
        int32_t y = sinLookup(phase + input[i]);
        int32_t y1 = static_cast<int32_t>((static_cast<int64_t>(y) * gain) >> 24);
        output[i] = add ? output[i] + y1 : y1;
        phase += freq;
      }
    }
    void computePure(int32_t* output, int32_t phase, int32_t freq, int32_t gain1, int32_t gain2, bool add) {
      int32_t dgain = (gain2 - gain1 + (kN >> 1)) >> kLgN;
      int32_t gain = gain1;
      for (int i = 0; i < kN; i++) {
        gain += dgain;
        int32_t y = sinLookup(phase);
        int32_t y1 = static_cast<int32_t>((static_cast<int64_t>(y) * gain) >> 24);
        output[i] = add ? output[i] + y1 : y1;
        phase += freq;
      }
    }
    void computeFeedback(int32_t* output, int32_t phase, int32_t freq, int32_t gain1, int32_t gain2, int32_t* fb_buf, int fb_shift,
                         bool add) {
      int32_t dgain = (gain2 - gain1 + (kN >> 1)) >> kLgN;
      int32_t gain = gain1;
      int32_t y0 = fb_buf[0];
      int32_t y = fb_buf[1];
      for (int i = 0; i < kN; i++) {
        gain += dgain;
        int32_t scaled_fb = (y0 + y) >> (fb_shift + 1);
        y0 = y;
        y = sinLookup(phase + scaled_fb);
        y = static_cast<int32_t>((static_cast<int64_t>(y) * gain) >> 24);
        output[i] = add ? output[i] + y : y;
        phase += freq;
      }
      fb_buf[0] = y0;
      fb_buf[1] = y;
    }

    // ---------------------------------------------------------------- note scaling
    const int32_t kCoarseMul[] = { -16777216, 0,        16777216, 26591258, 33554432, 38955489, 43368474, 47099600,
                                   50331648,  53182516, 55732705, 58039632, 60145690, 62083076, 63876816, 65546747,
                                   67108864,  68576247, 69959732, 71268397, 72509921, 73690858, 74816848, 75892776,
                                   76922906,  77910978, 78860292, 79773775, 80654032, 81503396, 82323963, 83117622 };

    const uint8_t kVelocityData[64] = { 0,   70,  86,  97,  106, 114, 121, 126, 132, 138, 142, 148, 152, 156, 160, 163,
                                        166, 170, 173, 174, 178, 181, 184, 186, 189, 190, 194, 196, 198, 200, 202, 205,
                                        206, 209, 211, 214, 216, 218, 220, 222, 224, 225, 227, 229, 230, 232, 233, 235,
                                        237, 238, 240, 241, 242, 243, 244, 246, 246, 248, 249, 250, 251, 252, 253, 254 };

    int scaleVelocity(int velocity, int sensitivity) {
      int clamped = clampValue(velocity, 0, 127);
      int value = kVelocityData[clamped >> 1] - 239;
      return ((sensitivity * value + 7) >> 3) << 4;
    }

    int scaleRate(int midinote, int sensitivity) {
      int x = clampValue(midinote / 3 - 7, 0, 31);
      return (sensitivity * x) >> 3;
    }

    const uint8_t kExpScaleData[] = { 0,  1,  2,  3,  4,  5,  6,  7,   8,   9,   11,  14,  16,  19,  23,  27,  33,
                                      39, 47, 56, 66, 80, 94, 110, 126, 142, 158, 174, 190, 206, 222, 238, 250 };

    int scaleCurve(int group, int depth, int curve) {
      int scale;
      if (curve == 0 || curve == 3)
        scale = (group * depth * 329) >> 12; // linear
      else {
        int count = static_cast<int>(sizeof(kExpScaleData));
        scale = (kExpScaleData[std::min(group, count - 1)] * depth * 329) >> 15; // exponential
      }
      return curve < 2 ? -scale : scale;
    }

    int scaleLevel(int midinote, int break_pt, int left_depth, int right_depth, int left_curve, int right_curve) {
      int offset = midinote - break_pt - 17;
      if (offset >= 0)
        return scaleCurve((offset + 1) / 3, right_depth, right_curve);
      return scaleCurve(-(offset - 1) / 3, left_depth, left_curve);
    }

    const uint8_t kPitchModSens[] = { 0, 10, 20, 33, 55, 92, 153, 255 };
    const uint32_t kAmpModSens[] = { 0, 4342338, 7171437, 16777216 };
    constexpr int kFeedbackBitDepth = 8;

    // log2 frequency in Q24 of a (possibly fractional) MIDI note at standard tuning.
    int32_t noteLogFrequency(double note) {
      return static_cast<int32_t>(std::lround((std::log2(440.0) + (note - 69.0) / 12.0) * (1 << 24)));
    }
  } // namespace

  void initTables() {
    static std::once_flag once;
    std::call_once(once, [] {
      makeSin();
      makeExp2();
    });
  }

  int32_t sinLookup(int32_t phase) {
    constexpr int kShift = 24 - kSinLgSamples;
    int lowbits = phase & ((1 << kShift) - 1);
    int index = (phase >> (kShift - 1)) & ((kSinSamples - 1) << 1);
    int dy = g_sintab[index];
    int y0 = g_sintab[index + 1];
    return y0 + static_cast<int32_t>((static_cast<int64_t>(dy) * lowbits) >> kShift);
  }

  int32_t exp2Lookup(int32_t x) {
    constexpr int kShift = 24 - kExpLgSamples;
    int lowbits = x & ((1 << kShift) - 1);
    int index = (x >> (kShift - 1)) & ((kExpSamples - 1) << 1);
    int dy = g_exp2tab[index];
    int y0 = g_exp2tab[index + 1];
    int y = y0 + static_cast<int32_t>((static_cast<int64_t>(dy) * lowbits) >> kShift);
    int shift = 6 - (x >> 24);
    if (shift >= 31)
      return 0;
    return shift >= 0 ? y >> shift : y << -shift;
  }

  // ---------------------------------------------------------------- rates

  void Rates::init(double sample_rate) {
    initTables();
    env_multiplier = static_cast<uint32_t>((44100.0 / sample_rate) * (1 << 24));
    constexpr int kMaxLogFreqInt = 20;
    double y = static_cast<double>(1LL << (24 + kMaxLogFreqInt)) / sample_rate;
    double inc = std::pow(2.0, 1.0 / 1024.0);
    for (size_t i = 0; i < freq_table.size(); i++) {
      freq_table[i] = static_cast<int32_t>(std::floor(y + 0.5));
      y *= inc;
    }
    lfo_unit = static_cast<uint32_t>(kN * 25190424 / sample_rate + 0.5);
    lfo_ratio = static_cast<uint32_t>(4437500000.0 * kN / sample_rate);
    pitch_env_unit = static_cast<int>(kN * (1 << 24) / (21.3 * sample_rate) + 0.5);
  }

  int32_t Rates::frequency(int32_t logfreq) const {
    constexpr int kSampleShift = 24 - 10;
    constexpr int kMaxLogFreqInt = 20;
    int index = (logfreq & 0xffffff) >> kSampleShift;
    int32_t y0 = freq_table[static_cast<size_t>(index)];
    int32_t y1 = freq_table[static_cast<size_t>(index + 1)];
    int lowbits = logfreq & ((1 << kSampleShift) - 1);
    int32_t y = y0 + static_cast<int32_t>((static_cast<int64_t>(y1 - y0) * lowbits) >> kSampleShift);
    int hibits = logfreq >> 24;
    int shift = kMaxLogFreqInt - hibits;
    if (shift < 0)
      return y << std::min(-shift, 8);
    return shift >= 31 ? 0 : y >> shift;
  }

  // ---------------------------------------------------------------- envelope

  void Env::init(const Rates& rates, const int r[4], const int l[4], int outlevel, int rate_scaling) {
    rates_ = &rates;
    initialised_ = true;
    for (int i = 0; i < 4; i++) {
      rates_r_[i] = r[i];
      levels_[i] = l[i];
    }
    outlevel_ = outlevel;
    rate_scaling_ = rate_scaling;
    level_ = 0;
    down_ = true;
    advance(0);
  }

  int32_t Env::getsample() {
    if (staticcount_) {
      staticcount_ -= kN;
      if (staticcount_ <= 0) {
        staticcount_ = 0;
        advance(ix_ + 1);
      }
    }
    if (ix_ < 3 || (ix_ < 4 && !down_)) {
      if (staticcount_) {
      }
      else if (rising_) {
        constexpr int kJumpTarget = 1716;
        if (level_ < (kJumpTarget << 16))
          level_ = kJumpTarget << 16;
        level_ += (((17 << 24) - level_) >> 24) * inc_;
        if (level_ >= targetlevel_) {
          level_ = targetlevel_;
          advance(ix_ + 1);
        }
      }
      else {
        level_ -= inc_;
        if (level_ <= targetlevel_) {
          level_ = targetlevel_;
          advance(ix_ + 1);
        }
      }
    }
    return level_;
  }

  void Env::keydown(bool down) {
    if (!initialised_)
      return;
    if (down_ != down) {
      down_ = down;
      advance(down ? 0 : 3);
    }
  }

  int Env::scaleoutlevel(int outlevel) {
    outlevel = clampValue(outlevel, 0, 99);
    return outlevel >= 20 ? 28 + outlevel : kLevelLut[outlevel];
  }

  void Env::advance(int newix) {
    ix_ = newix;
    if (ix_ >= 4 || rates_ == nullptr)
      return;
    int newlevel = levels_[ix_];
    int actuallevel = scaleoutlevel(newlevel) >> 1;
    actuallevel = (actuallevel << 6) + outlevel_ - 4256;
    actuallevel = actuallevel < 16 ? 16 : actuallevel;
    targetlevel_ = actuallevel << 16;
    rising_ = targetlevel_ > level_;
    int qrate = (rates_r_[ix_] * 41) >> 6;
    qrate += rate_scaling_;
    qrate = clampValue(qrate, 0, 63);
    if (targetlevel_ == level_ || (ix_ == 0 && newlevel == 0)) {
      // A stage that does not move still takes its time (measured on a DX7).
      int staticrate = clampValue(rates_r_[ix_] + rate_scaling_, 0, 99);
      staticcount_ = staticrate < 77 ? kStatics[staticrate] : 20 * (99 - staticrate);
      if (staticrate < 77 && ix_ == 0 && newlevel == 0)
        staticcount_ /= 20; // attack is scaled faster
      staticcount_ = static_cast<int>((static_cast<int64_t>(staticcount_) * rates_->env_multiplier) >> 24);
    }
    else
      staticcount_ = 0;
    inc_ = (4 + (qrate & 3)) << (2 + kLgN + (qrate >> 2));
    inc_ = static_cast<int>((static_cast<int64_t>(inc_) * rates_->env_multiplier) >> 24);
  }

  void Env::update(const int r[4], const int l[4], int outlevel, int rate_scaling) {
    if (!initialised_)
      return;
    for (int i = 0; i < 4; i++) {
      rates_r_[i] = r[i];
      levels_[i] = l[i];
    }
    outlevel_ = outlevel;
    rate_scaling_ = rate_scaling;
    if (down_) {
      // Held: carry on towards the (new) sustain level.
      int actuallevel = scaleoutlevel(levels_[2]) >> 1;
      actuallevel = (actuallevel << 6) - 4256;
      actuallevel = actuallevel < 16 ? 16 : actuallevel;
      targetlevel_ = actuallevel << 16;
      advance(2);
    }
  }

  bool Env::isActive() const { return initialised_ && (ix_ < 4 || levels_[3] > 0); }

  // ---------------------------------------------------------------- pitch envelope

  void PitchEnv::set(const Rates& rates, const int r[4], const int l[4]) {
    rates_ = &rates;
    for (int i = 0; i < 4; i++) {
      rates_r_[i] = clampValue(r[i], 0, 99);
      levels_[i] = clampValue(l[i], 0, 99);
    }
    level_ = kPitchEnvTab[levels_[3]] << 19;
    down_ = true;
    advance(0);
  }

  int32_t PitchEnv::getsample() {
    if (ix_ < 3 || (ix_ < 4 && !down_)) {
      if (rising_) {
        level_ += inc_;
        if (level_ >= targetlevel_) {
          level_ = targetlevel_;
          advance(ix_ + 1);
        }
      }
      else {
        level_ -= inc_;
        if (level_ <= targetlevel_) {
          level_ = targetlevel_;
          advance(ix_ + 1);
        }
      }
    }
    return level_;
  }

  void PitchEnv::keydown(bool down) {
    if (rates_ == nullptr)
      return;
    if (down_ != down) {
      down_ = down;
      advance(down ? 0 : 3);
    }
  }

  void PitchEnv::advance(int newix) {
    ix_ = newix;
    if (ix_ >= 4 || rates_ == nullptr)
      return;
    targetlevel_ = kPitchEnvTab[levels_[ix_]] << 19;
    rising_ = targetlevel_ > level_;
    inc_ = kPitchEnvRate[rates_r_[ix_]] * rates_->pitch_env_unit;
  }

  // ---------------------------------------------------------------- LFO

  void Lfo::reset(const Rates& rates, const uint8_t params[6]) {
    int rate = clampValue<int>(params[0], 0, 99);
    delta_ = static_cast<uint32_t>(kLfoSource[rate] * rates.lfo_ratio);
    int a = 99 - clampValue<int>(params[1], 0, 99);
    if (a == 99) {
      delayinc_ = ~0u;
      delayinc2_ = ~0u;
    }
    else {
      a = (16 + (a & 15)) << (1 + (a >> 4));
      delayinc_ = rates.lfo_unit * static_cast<uint32_t>(a);
      a &= 0xff80;
      a = std::max(0x80, a);
      delayinc2_ = rates.lfo_unit * static_cast<uint32_t>(a);
    }
    waveform_ = static_cast<uint8_t>(clampValue<int>(params[5], 0, 5));
    sync_ = params[4] != 0;
  }

  int32_t Lfo::getsample() {
    phase_ += delta_;
    int32_t x;
    switch (waveform_) {
      case 0: // triangle
        x = static_cast<int32_t>(phase_ >> 7);
        x ^= -static_cast<int32_t>(phase_ >> 31);
        x &= (1 << 24) - 1;
        return x;
      case 1: return static_cast<int32_t>((~phase_ ^ (1u << 31)) >> 8); // saw down
      case 2: return static_cast<int32_t>((phase_ ^ (1u << 31)) >> 8); // saw up
      case 3: return static_cast<int32_t>(((~phase_) >> 7) & (1u << 24)); // square
      case 4: return (1 << 23) + (sinLookup(static_cast<int32_t>(phase_ >> 8)) >> 1); // sine
      case 5: // sample and hold
        if (phase_ < delta_)
          randstate_ = static_cast<uint8_t>((randstate_ * 179 + 17) & 0xff);
        x = randstate_ ^ 0x80;
        return (x + 1) << 16;
      default: return 1 << 23;
    }
  }

  int32_t Lfo::getdelay() {
    uint32_t delta = delaystate_ < (1u << 31) ? delayinc_ : delayinc2_;
    uint64_t d = static_cast<uint64_t>(delaystate_) + delta;
    if (d > ~0u)
      return 1 << 24;
    delaystate_ = static_cast<uint32_t>(d);
    if (d < (1u << 31))
      return 0;
    return static_cast<int32_t>((d >> 7) & ((1 << 24) - 1));
  }

  void Lfo::keydown() {
    if (sync_)
      phase_ = (1u << 31) - 1;
    delaystate_ = 0;
  }

  // ---------------------------------------------------------------- core

  void Core::render(int32_t* output, OpParams* params, int algorithm, int32_t* fb_buf, int feedback_shift) {
    constexpr int kLevelThresh = 1120;
    const uint8_t* alg = kAlgorithms[clampValue(algorithm, 0, 31)];
    bool has_contents[3] = { true, false, false };
    for (int op = 0; op < 6; op++) {
      int flags = alg[op];
      bool add = (flags & kOutBusAdd) != 0;
      OpParams& param = params[op];
      int inbus = (flags >> 4) & 3;
      int outbus = flags & 3;
      int32_t* out = outbus == 0 ? output : buf_[outbus - 1];
      int32_t gain1 = param.gain_out;
      int32_t gain2 = exp2Lookup(param.level_in - (14 * (1 << 24)));
      param.gain_out = gain2;
      if (gain1 >= kLevelThresh || gain2 >= kLevelThresh) {
        if (!has_contents[outbus])
          add = false;
        if (inbus == 0 || !has_contents[inbus]) {
          if ((flags & 0xc0) == 0xc0 && feedback_shift < 16)
            computeFeedback(out, param.phase, param.freq, gain1, gain2, fb_buf, feedback_shift, add);
          else
            computePure(out, param.phase, param.freq, gain1, gain2, add);
        }
        else
          computeOp(out, buf_[inbus - 1], param.phase, param.freq, gain1, gain2, add);
        has_contents[outbus] = true;
      }
      else if (!add)
        has_contents[outbus] = false;
      param.phase += param.freq << kLgN;
    }
  }

  uint8_t Core::flags(int algorithm, int op) { return kAlgorithms[clampValue(algorithm, 0, 31)][clampValue(op, 0, 5)]; }

  // Heard: it writes the output bus. (The add flag alone also marks modulators that add onto a
  // shared bus, as in algorithm 16.)
  bool Core::isCarrier(int algorithm, int op) { return (kAlgorithms[clampValue(algorithm, 0, 31)][clampValue(op, 0, 5)] & 3) == 0; }

  // ---------------------------------------------------------------- voice

  int32_t Voice::oscFrequency(int midinote, int mode, int coarse, int fine, int detune) const {
    int32_t logfreq;
    if (mode == 0) {
      logfreq = noteLogFrequency(midinote);
      // Measured on a DX7: the detune step depends on the pitch.
      double detune_ratio = 0.0209 * std::exp(-0.396 * (static_cast<double>(logfreq) / (1 << 24))) / 7.0;
      logfreq += static_cast<int32_t>(detune_ratio * logfreq * (detune - 7));
      logfreq += kCoarseMul[coarse & 31];
      if (fine)
        logfreq += static_cast<int32_t>(std::floor(24204406.323123 * std::log(1.0 + 0.01 * fine) + 0.5));
    }
    else {
      logfreq = (4458616 * ((coarse & 3) * 100 + fine)) >> 3;
      logfreq += detune > 7 ? 13457 * (detune - 7) : 0;
    }
    return logfreq;
  }

  void Voice::setLevels(const uint8_t patch[kPatchSize], int midinote, int velocity, int time, bool fresh) {
    int algorithm = clampValue<int>(patch[134], 0, 31);
    for (int op = 0; op < 6; op++) {
      int off = op * 21;
      int r[4], l[4];
      for (int i = 0; i < 4; i++) {
        r[i] = clampValue(patch[off + i] + time, 0, 99);
        l[i] = patch[off + 4 + i];
      }
      int outlevel = Env::scaleoutlevel(patch[off + 16]);
      outlevel += scaleLevel(midinote, patch[off + 8], patch[off + 9], patch[off + 10], patch[off + 11], patch[off + 12]);
      outlevel = std::min(127, outlevel);
      outlevel = outlevel << 5;
      outlevel += scaleVelocity(velocity, patch[off + 15]);
      outlevel = std::max(0, outlevel);
      int rate_scaling = scaleRate(midinote, patch[off + 13]);
      if (fresh)
        env_[op].init(*rates_, r, l, outlevel, rate_scaling);
      else
        env_[op].update(r, l, outlevel, rate_scaling);
      op_mode_[op] = patch[off + 17];
      basepitch_[op] = oscFrequency(midinote, patch[off + 17], patch[off + 18], patch[off + 19], patch[off + 20]);
      ampmodsens_[op] = static_cast<int32_t>(kAmpModSens[patch[off + 14] & 3]);
    }
    algorithm_ = algorithm;
    int feedback = clampValue<int>(patch[135], 0, 7);
    fb_shift_ = feedback != 0 ? kFeedbackBitDepth - feedback : 16;
    pitchmoddepth_ = (clampValue<int>(patch[139], 0, 99) * 165) >> 6;
    pitchmodsens_ = kPitchModSens[patch[143] & 7];
    ampmoddepth_ = (clampValue<int>(patch[140], 0, 99) * 165) >> 6;
    op_switch_ = patch[155];
  }

  void Voice::init(const Rates& rates, const uint8_t patch[kPatchSize], int midinote, int velocity, int time) {
    rates_ = &rates;
    initialised_ = true;
    midinote_ = clampValue(midinote, 0, 127);
    setLevels(patch, midinote_, velocity, time, true);
    int r[4], l[4];
    for (int i = 0; i < 4; i++) {
      r[i] = patch[126 + i];
      l[i] = patch[130 + i];
    }
    pitchenv_.set(rates, r, l);
    lfo_.reset(rates, patch + 137);
    lfo_.keydown();
  }

  void Voice::update(const uint8_t patch[kPatchSize], int midinote, int velocity, int time) {
    if (!initialised_)
      return;
    setLevels(patch, clampValue(midinote, 0, 127), velocity, time, false);
    lfo_.reset(*rates_, patch + 137);
  }

  void Voice::keyup() {
    if (!initialised_)
      return;
    for (Env& env : env_)
      env.keydown(false);
    pitchenv_.keydown(false);
  }

  void Voice::oscSync() {
    for (OpParams& param : params_) {
      param.gain_out = 0;
      param.phase = 0;
    }
    fb_buf_[0] = fb_buf_[1] = 0;
  }

  void Voice::compute(int32_t* buf, int32_t pitch_offset, const Controllers& controllers, int32_t modulator_offset) {
    int32_t lfo_val = lfo_.getsample();
    int32_t lfo_delay = lfo_.getdelay();
    // ---- pitch: the LFO (or the wheel's share of it) and the pitch envelope
    uint32_t pmd = static_cast<uint32_t>(pitchmoddepth_) * static_cast<uint32_t>(lfo_delay);
    int32_t senslfo = pitchmodsens_ * (lfo_val - (1 << 23));
    int32_t pmod_1 = static_cast<int32_t>((static_cast<int64_t>(pmd) * senslfo) >> 39);
    pmod_1 = std::abs(pmod_1);
    int32_t pmod_2 = static_cast<int32_t>((static_cast<int64_t>(controllers.pitch_mod) * senslfo) >> 14);
    pmod_2 = std::abs(pmod_2);
    int32_t pitch_mod = std::max(pmod_1, pmod_2);
    pitch_mod = pitchenv_.getsample() + pitch_mod * (senslfo < 0 ? -1 : 1);
    pitch_mod += pitch_offset;

    // ---- amplitude modulation
    lfo_val = (1 << 24) - lfo_val;
    uint32_t amod_1 = static_cast<uint32_t>((static_cast<int64_t>(ampmoddepth_) * lfo_delay) >> 8);
    amod_1 = static_cast<uint32_t>((static_cast<int64_t>(amod_1) * lfo_val) >> 24);
    uint32_t amod_2 = static_cast<uint32_t>((static_cast<int64_t>(controllers.amp_mod) * lfo_val) >> 7);
    uint32_t amd_mod = std::max(amod_1, amod_2);
    uint32_t amod_3 = static_cast<uint32_t>(controllers.eg_mod + 1) << 17;
    amd_mod = std::max((1u << 24) - amod_3, amd_mod);

    for (int op = 0; op < 6; op++) {
      if (!(op_switch_ & (1u << op))) {
        env_[op].getsample(); // the envelope moves on even while the operator is off
        params_[op].level_in = 0;
        continue;
      }
      params_[op].freq = rates_->frequency(basepitch_[op] + (op_mode_[op] ? pitch_offset : pitch_mod));
      int32_t level = env_[op].getsample();
      if (ampmodsens_[op] != 0) {
        uint32_t sensamp = static_cast<uint32_t>((static_cast<uint64_t>(amd_mod) * static_cast<uint64_t>(ampmodsens_[op])) >> 24);
        uint32_t pt = static_cast<uint32_t>(std::exp(static_cast<float>(sensamp) / 262144.0f * 0.07f + 12.2f));
        uint32_t ldiff = static_cast<uint32_t>((static_cast<uint64_t>(level) * (static_cast<uint64_t>(pt) << 4)) >> 28);
        level -= static_cast<int32_t>(ldiff);
      }
      if (modulator_offset != 0 && !Core::isCarrier(algorithm_, op))
        level = std::max(0, level + modulator_offset);
      params_[op].level_in = level;
    }
    core_.render(buf, params_, algorithm_, fb_buf_, fb_shift_);
  }

  bool Voice::isPlaying() const {
    if (!initialised_)
      return false;
    for (int op = 0; op < 6; op++)
      if (Core::isCarrier(algorithm_, op) && env_[op].isActive())
        return true;
    return false;
  }

  // ---------------------------------------------------------------- patches

  int maximum(int index) {
    if (index < 0 || index >= kPatchSize)
      return 0;
    if (index < 126) {
      static const int kOp[21] = { 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 3, 3, 7, 3, 7, 99, 1, 31, 99, 14 };
      return kOp[index % 21];
    }
    static const int kGlobal[] = { 99, 99, 99, 99, 99, 99, 99, 99, 31, 7, 1, 99, 99, 99, 99, 1, 5, 7, 48 };
    if (index < 145)
      return kGlobal[index - 126];
    if (index < 155)
      return 127; // the name
    return 63; // the operator switches
  }

  void sanitise(uint8_t patch[kPatchSize]) {
    for (int i = 0; i < kPatchSize; ++i) {
      int top = maximum(i);
      if (i >= 145 && i < 155) // the name: printable characters
        patch[i] = static_cast<uint8_t>(patch[i] < 32 || patch[i] > 126 ? ' ' : patch[i]);
      else if (patch[i] > top)
        patch[i] = static_cast<uint8_t>(top);
    }
  }

  std::array<uint8_t, kPatchSize> initVoice() {
    std::array<uint8_t, kPatchSize> patch = {};
    for (int op = 0; op < 6; op++) {
      int off = op * 21;
      for (int i = 0; i < 4; i++) {
        patch[static_cast<size_t>(off + i)] = 99;
        patch[static_cast<size_t>(off + 4 + i)] = i < 3 ? 99 : 0;
      }
      patch[static_cast<size_t>(off + 8)] = 39; // break point C3
      patch[static_cast<size_t>(off + 16)] = op == 5 ? 99 : 0; // operator 1 (the last) heard
      patch[static_cast<size_t>(off + 18)] = 1; // ratio 1.00
      patch[static_cast<size_t>(off + 20)] = 7; // no detune
    }
    for (int i = 0; i < 4; i++) {
      patch[static_cast<size_t>(126 + i)] = 99;
      patch[static_cast<size_t>(130 + i)] = 50;
    }
    patch[134] = 0; // algorithm 1
    patch[136] = 1; // oscillator key sync
    patch[137] = 35; // LFO speed
    patch[141] = 1; // LFO key sync
    patch[143] = 3; // pitch mod sensitivity
    patch[144] = 24; // transpose: none (C3)
    const char* name = "INIT VOICE";
    for (int i = 0; i < 10; i++)
      patch[static_cast<size_t>(145 + i)] = static_cast<uint8_t>(name[i]);
    patch[155] = 0x3f;
    return patch;
  }

  std::array<uint8_t, kPatchSize> unpackVoice(const uint8_t packed[128]) {
    std::array<uint8_t, kPatchSize> patch = {};
    for (int op = 0; op < 6; op++) {
      const uint8_t* p = packed + op * 17;
      uint8_t* u = patch.data() + op * 21;
      for (int i = 0; i < 11; i++)
        u[i] = static_cast<uint8_t>(p[i] & 0x7f); // rates, levels, break point, depths
      u[11] = p[11] & 3; // left curve
      u[12] = (p[11] >> 2) & 3; // right curve
      u[13] = p[12] & 7; // rate scaling
      u[20] = (p[12] >> 3) & 15; // detune
      u[14] = p[13] & 3; // amp mod sensitivity
      u[15] = (p[13] >> 2) & 7; // velocity sensitivity
      u[16] = p[14] & 0x7f; // output level
      u[17] = p[15] & 1; // mode (ratio or fixed)
      u[18] = (p[15] >> 1) & 31; // coarse
      u[19] = p[16] & 0x7f; // fine
    }
    for (int i = 0; i < 8; i++)
      patch[static_cast<size_t>(126 + i)] = static_cast<uint8_t>(packed[102 + i] & 0x7f); // pitch envelope
    patch[134] = packed[110] & 31; // algorithm
    patch[135] = packed[111] & 7; // feedback
    patch[136] = (packed[111] >> 3) & 1; // oscillator key sync
    patch[137] = packed[112] & 0x7f; // LFO speed
    patch[138] = packed[113] & 0x7f; // delay
    patch[139] = packed[114] & 0x7f; // pitch mod depth
    patch[140] = packed[115] & 0x7f; // amp mod depth
    patch[141] = packed[116] & 1; // LFO key sync
    patch[142] = (packed[116] >> 1) & 7; // wave
    patch[143] = (packed[116] >> 4) & 7; // pitch mod sensitivity
    patch[144] = packed[117] & 0x7f; // transpose
    for (int i = 0; i < 10; i++)
      patch[static_cast<size_t>(145 + i)] = static_cast<uint8_t>(packed[118 + i] & 0x7f);
    patch[155] = 0x3f;
    sanitise(patch.data());
    return patch;
  }

  void packVoice(const uint8_t patch[kPatchSize], uint8_t packed[128]) {
    uint8_t p[kPatchSize];
    std::copy(patch, patch + kPatchSize, p);
    sanitise(p);
    for (int op = 0; op < 6; op++) {
      const uint8_t* u = p + op * 21;
      uint8_t* o = packed + op * 17;
      for (int i = 0; i < 11; i++)
        o[i] = u[i];
      o[11] = static_cast<uint8_t>((u[11] & 3) | ((u[12] & 3) << 2));
      o[12] = static_cast<uint8_t>((u[13] & 7) | ((u[20] & 15) << 3));
      o[13] = static_cast<uint8_t>((u[14] & 3) | ((u[15] & 7) << 2));
      o[14] = u[16];
      o[15] = static_cast<uint8_t>((u[17] & 1) | ((u[18] & 31) << 1));
      o[16] = u[19];
    }
    for (int i = 0; i < 8; i++)
      packed[102 + i] = p[126 + i];
    packed[110] = p[134] & 31;
    packed[111] = static_cast<uint8_t>((p[135] & 7) | ((p[136] & 1) << 3));
    packed[112] = p[137];
    packed[113] = p[138];
    packed[114] = p[139];
    packed[115] = p[140];
    packed[116] = static_cast<uint8_t>((p[141] & 1) | ((p[142] & 7) << 1) | ((p[143] & 7) << 4));
    packed[117] = p[144];
    for (int i = 0; i < 10; i++)
      packed[118 + i] = p[145 + i];
  }
} // namespace modulith::fm6
