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

#include "factory_sounds.h"

#include "base64.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace modulith::patch {
  namespace {
    constexpr int kRate = 32000;
    constexpr double kTwoPi = 6.283185307179586;

    // A small, repeatable random source (the same sounds on every machine).
    struct Random {
        uint32_t state;
        explicit Random(uint32_t seed) : state(seed) { }
        double next() { // 0..1
          state = state * 1664525u + 1013904223u;
          return static_cast<double>(state >> 8) / 16777216.0;
        }
        double between(double low, double high) { return low + (high - low) * next(); }
        double noise() { return next() * 2.0 - 1.0; }
    };

    // A one-pole low-pass and a resonant band-pass, for shaping noise.
    struct LowPass {
        double y = 0.0, a = 0.0;
        LowPass(double hertz) { a = std::exp(-kTwoPi * hertz / kRate); }
        double operator()(double x) { return y = x + (y - x) * a; }
    };
    struct BandPass {
        double b0 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
        void set(double hertz, double q) {
          double w = kTwoPi * std::min(hertz, kRate * 0.45) / kRate;
          double alpha = std::sin(w) / (2.0 * q);
          double a0 = 1.0 + alpha;
          b0 = alpha / a0;
          a1 = 2.0 * std::cos(w) / a0;
          a2 = -(1.0 - alpha) / a0;
        }
        double operator()(double x) {
          double y = b0 * x + z1;
          z1 = a1 * y + z2;
          z2 = -b0 * x + a2 * y;
          return y;
        }
    };

    // Peak-normalised to -3 dBFS, the ends faded so a loop does not click, as sample state.
    json toSample(std::vector<double> samples, const char* name) {
      size_t fade = static_cast<size_t>(kRate / 50);
      for (size_t i = 0; i < fade && i < samples.size(); ++i) {
        double g = static_cast<double>(i) / fade;
        samples[i] *= g;
        samples[samples.size() - 1 - i] *= g;
      }
      double peak = 1e-9;
      for (double s : samples)
        peak = std::max(peak, std::abs(s));
      double gain = 0.707 / peak;
      std::vector<int16_t> pcm(samples.size());
      for (size_t i = 0; i < samples.size(); ++i)
        pcm[i] = static_cast<int16_t>(std::lround(std::clamp(samples[i] * gain, -1.0, 1.0) * 32767.0));
      json state;
      state["name"] = name;
      state["length"] = static_cast<int>(pcm.size());
      state["sample_rate"] = kRate;
      state["samples"] = base64::encode(pcm.data(), pcm.size() * sizeof(int16_t));
      return state;
    }
  } // namespace

  json rainSound() {
    const int length = kRate * 4;
    std::vector<double> out(static_cast<size_t>(length), 0.0);
    Random random(1234u);
    // The wash: noise, softened and a little hissy.
    LowPass soft(5200.0), body(900.0);
    for (int i = 0; i < length; ++i) {
      double n = random.noise();
      out[static_cast<size_t>(i)] = soft(n) * 0.18 + body(n) * 0.1;
    }
    // Drops: short ringing blips at random pitches, many small and a few close.
    int drops = 4 * 55;
    for (int d = 0; d < drops; ++d) {
      int at = static_cast<int>(random.between(0, length - kRate / 10));
      double hertz = random.between(1800.0, 6500.0);
      double decay = random.between(0.004, 0.018);
      double level = std::pow(random.next(), 2.5) * 0.9 + 0.05;
      for (int i = 0; i < kRate / 20 && at + i < length; ++i) {
        double t = static_cast<double>(i) / kRate;
        double ring = std::sin(kTwoPi * hertz * (1.0 + 0.6 * t / decay * 0.1) * t) * std::exp(-t / decay);
        double tick = i < 6 ? random.noise() * 0.5 : 0.0;
        out[static_cast<size_t>(at + i)] += (ring + tick) * level * 0.35;
      }
    }
    return toSample(out, "Rain (made in code)");
  }

  json streamSound() {
    const int length = kRate * 4;
    std::vector<double> out(static_cast<size_t>(length), 0.0);
    Random random(98765u);
    // The flow: noise through a few resonances that wander, like water finding its way.
    BandPass bands[4];
    double centres[4] = { 420.0, 760.0, 1300.0, 2300.0 };
    LowPass rumble(260.0);
    for (int i = 0; i < length; ++i) {
      if (i % 64 == 0)
        for (int b = 0; b < 4; ++b) {
          double t = static_cast<double>(i) / kRate;
          double wander = 1.0 + 0.25 * std::sin(kTwoPi * (0.3 + 0.17 * b) * t + b) + 0.1 * random.noise();
          bands[b].set(centres[b] * wander, 6.0);
        }
      double n = random.noise();
      double flow = 0.0;
      for (int b = 0; b < 4; ++b)
        flow += bands[b](n) * (0.5 - b * 0.08);
      out[static_cast<size_t>(i)] = flow * 0.6 + rumble(n) * 0.25;
    }
    // Bubbles: a blip that rises as it pops.
    int bubbles = 4 * 30;
    for (int k = 0; k < bubbles; ++k) {
      int at = static_cast<int>(random.between(0, length - kRate / 8));
      double start = random.between(300.0, 900.0);
      double rise = random.between(1.5, 3.5);
      double decay = random.between(0.015, 0.05);
      double level = random.between(0.1, 0.6);
      double phase = 0.0;
      for (int i = 0; i < kRate / 8 && at + i < length; ++i) {
        double t = static_cast<double>(i) / kRate;
        phase += kTwoPi * start * (1.0 + rise * t / (decay * 3.0)) / kRate;
        out[static_cast<size_t>(at + i)] += std::sin(phase) * std::exp(-t / decay) * level * 0.4;
      }
    }
    return toSample(out, "Stream (made in code)");
  }

  json fireSound() {
    const int length = kRate * 4;
    std::vector<double> out(static_cast<size_t>(length), 0.0);
    Random random(424242u);
    // The roar: deep noise that swells a little.
    LowPass roar(180.0), roar2(420.0);
    for (int i = 0; i < length; ++i) {
      double t = static_cast<double>(i) / kRate;
      double swell = 0.7 + 0.3 * std::sin(kTwoPi * 0.4 * t) * std::sin(kTwoPi * 0.13 * t + 1.0);
      double n = random.noise();
      out[static_cast<size_t>(i)] = (roar(n) * 1.6 + roar2(n) * 0.3) * swell;
    }
    // Crackles: sharp little clicks, in bursts; now and then a louder pop.
    int crackles = 4 * 90;
    for (int k = 0; k < crackles; ++k) {
      int at = static_cast<int>(random.between(0, length - kRate / 50));
      bool pop = random.next() < 0.06;
      double level = pop ? random.between(0.7, 1.0) : std::pow(random.next(), 2.0) * 0.6;
      double decay = pop ? random.between(0.004, 0.012) : random.between(0.0006, 0.003);
      double last = 0.0;
      for (int i = 0; i < kRate / 50 && at + i < length; ++i) {
        double t = static_cast<double>(i) / kRate;
        double n = random.noise();
        double bright = n - last; // high-passed, so it snaps
        last = n;
        out[static_cast<size_t>(at + i)] += bright * std::exp(-t / decay) * level * 0.6;
      }
    }
    return toSample(out, "Fire (made in code)");
  }

  json birdsSound() {
    const int length = kRate * 6;
    std::vector<double> out(static_cast<size_t>(length), 0.0);
    Random random(31337u);
    double at = 0.15;
    while (at < 5.6) {
      int kind = static_cast<int>(random.next() * 3.0);
      double base = random.between(2400.0, 4200.0);
      double phase = 0.0;
      if (kind == 0) {
        // A chirp: a quick sweep up then down.
        double length_s = random.between(0.06, 0.14);
        for (int i = 0; i < static_cast<int>(length_s * kRate); ++i) {
          double t = static_cast<double>(i) / kRate / length_s;
          double hertz = base * (1.0 + 0.5 * std::sin(3.14159 * t));
          phase += kTwoPi * hertz / kRate;
          double env = std::sin(3.14159 * t);
          size_t index = static_cast<size_t>(at * kRate) + static_cast<size_t>(i);
          if (index < out.size())
            out[index] += std::sin(phase) * env * env * 0.6;
        }
        at += length_s + random.between(0.05, 0.25);
      }
      else if (kind == 1) {
        // A trill: notes repeated fast with a warble.
        int notes = 4 + static_cast<int>(random.next() * 6.0);
        for (int n = 0; n < notes; ++n) {
          double note_s = 0.045;
          for (int i = 0; i < static_cast<int>(note_s * kRate); ++i) {
            double t = static_cast<double>(i) / kRate;
            double hertz = base * (1.0 + 0.12 * std::sin(kTwoPi * 60.0 * t)) * (n % 2 ? 1.08 : 1.0);
            phase += kTwoPi * hertz / kRate;
            double env = std::sin(3.14159 * t / note_s);
            size_t index = static_cast<size_t>((at + n * 0.06) * kRate) + static_cast<size_t>(i);
            if (index < out.size())
              out[index] += std::sin(phase) * env * 0.45;
          }
        }
        at += notes * 0.06 + random.between(0.2, 0.6);
      }
      else {
        // A call: two falling notes.
        for (int n = 0; n < 2; ++n) {
          double note_s = 0.18;
          double from = base * (n == 0 ? 1.1 : 0.85);
          for (int i = 0; i < static_cast<int>(note_s * kRate); ++i) {
            double t = static_cast<double>(i) / kRate / note_s;
            double hertz = from * (1.0 - 0.25 * t);
            phase += kTwoPi * hertz / kRate;
            double env = std::sin(3.14159 * t) * (1.0 - 0.3 * t);
            size_t index = static_cast<size_t>((at + n * 0.24) * kRate) + static_cast<size_t>(i);
            if (index < out.size())
              out[index] += std::sin(phase) * env * 0.5;
          }
        }
        at += 0.5 + random.between(0.3, 0.8);
      }
    }
    // A breath of air under them, so the gaps are not dead.
    LowPass air(2500.0);
    for (double& s : out)
      s += air(random.noise()) * 0.01;
    return toSample(out, "Birds (made in code)");
  }

  json chimesSound() {
    const int length = kRate * 6;
    std::vector<double> out(static_cast<size_t>(length), 0.0);
    Random random(777u);
    // Five tubes tuned to a pentatonic set, each with a tube's uneven partials.
    const double tubes[] = { 523.25, 587.33, 659.26, 783.99, 880.0 };
    const double partials[] = { 1.0, 2.76, 5.40, 8.93 };
    const double weights[] = { 1.0, 0.5, 0.25, 0.12 };
    double at = 0.05;
    while (at < 5.0) {
      double hertz = tubes[static_cast<int>(random.next() * 5.0) % 5];
      double level = random.between(0.3, 1.0);
      for (int p = 0; p < 4; ++p) {
        double decay = 2.2 / (1.0 + p * 1.5);
        double f = hertz * partials[p];
        for (int i = 0; i < static_cast<int>(decay * 4.0 * kRate); ++i) {
          size_t index = static_cast<size_t>(at * kRate) + static_cast<size_t>(i);
          if (index >= out.size())
            break;
          double t = static_cast<double>(i) / kRate;
          out[index] += std::sin(kTwoPi * f * t) * std::exp(-t / decay) * weights[p] * level * 0.3;
        }
      }
      at += random.between(0.15, 0.9);
    }
    return toSample(out, "Wind Chimes (made in code)");
  }
} // namespace modulith::patch
