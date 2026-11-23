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


// Further lane effects, written for Modulith: a three-band parametric EQ, a conditioner
// (two bells and a limiter), a frequency shifter, a rotary speaker, a ring modulator, an
// eleven-band graphic EQ, a mid/side tool, a comb bank and a resonator bank. Their feature
// sets follow the Surge XT effects of the same kind, so its patches have somewhere to land;
// the code is our own. Each is stereo, on a lane or the master.

#include "node_library.h"

#include "synth_parameters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>

namespace modulith::graph {
  namespace {
    constexpr double kPi = 3.14159265358979323846;

    // ---------------------------------------------------------------- parameters
    struct Control {
        const char* name;
        const char* label;
        float min, max, value;
        float multiply; // display = value * multiply
        const char* units;
        std::vector<std::string> names = {}; // choices, for an indexed control
    };

    // Specs with their display details, kept for the life of the program.
    const std::vector<ParamSpec>& specs(const std::vector<Control>& controls) {
      static std::deque<std::vector<ParamSpec>> all_specs;
      static std::deque<std::vector<ValueDetails>> all_details;
      static std::deque<std::vector<std::string>> all_names;
      all_details.emplace_back(controls.size());
      all_specs.emplace_back();
      std::vector<ValueDetails>& details = all_details.back();
      for (size_t i = 0; i < controls.size(); ++i) {
        const Control& c = controls[i];
        ValueDetails& d = details[i];
        d.name = c.name;
        d.min = c.min;
        d.max = c.max;
        d.default_value = c.value;
        d.display_multiply = c.multiply;
        d.display_units = c.units;
        d.display_name = c.label;
        d.value_scale = c.names.empty() ? ValueDetails::kLinear : ValueDetails::kIndexed;
        if (!c.names.empty()) {
          all_names.push_back(c.names);
          d.string_lookup = all_names.back().data();
        }
        ParamSpec spec;
        spec.name = c.name;
        spec.min = c.min;
        spec.max = c.max;
        spec.default_value = c.value;
        spec.rate = ParamRate::kControl;
        spec.details = &d;
        all_specs.back().push_back(spec);
      }
      return all_specs.back();
    }

    double hertz(double midi_note) {
      return 440.0 * std::pow(2.0, (midi_note - 69.0) / 12.0);
    }
    double gainOf(double decibels) {
      return std::pow(10.0, decibels / 20.0);
    }

    // ---------------------------------------------------------------- building blocks
    // An RBJ biquad, one channel.
    struct Biquad {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void reset() { z1 = z2 = 0; }
        double run(double x) {
          double y = b0 * x + z1;
          z1 = b1 * x - a1 * y + z2;
          z2 = b2 * x - a2 * y;
          return y;
        }
        void set(double nb0, double nb1, double nb2, double na0, double na1, double na2) {
          b0 = nb0 / na0;
          b1 = nb1 / na0;
          b2 = nb2 / na0;
          a1 = na1 / na0;
          a2 = na2 / na0;
        }
        // A bell: `width` octaves wide, `decibels` high.
        void bell(double frequency, double width, double decibels, double rate) {
          double w = 2.0 * kPi * std::min(frequency, rate * 0.45) / rate;
          double a = std::pow(10.0, decibels / 40.0);
          double alpha = std::sin(w) * std::sinh(std::log(2.0) * 0.5 * std::max(0.05, width) * w / std::sin(w));
          set(1 + alpha * a, -2 * std::cos(w), 1 - alpha * a, 1 + alpha / a, -2 * std::cos(w), 1 - alpha / a);
        }
        void lowPass(double frequency, double q, double rate) {
          double w = 2.0 * kPi * std::min(frequency, rate * 0.45) / rate, alpha = std::sin(w) / (2 * q), c = std::cos(w);
          set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
        }
        void highPass(double frequency, double q, double rate) {
          double w = 2.0 * kPi * std::min(frequency, rate * 0.45) / rate, alpha = std::sin(w) / (2 * q), c = std::cos(w);
          set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
        }
    };

    // A state-variable filter with low, band and high outputs.
    struct Svf {
        double ic1 = 0, ic2 = 0, g = 0, k = 1, low = 0, band = 0, high = 0;
        void set(double frequency, double q, double rate) {
          g = std::tan(kPi * std::min(frequency, rate * 0.45) / rate);
          k = 1.0 / std::max(0.3, q);
        }
        void run(double x) {
          double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
          double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
          ic1 = 2 * v1 - ic1;
          ic2 = 2 * v2 - ic2;
          low = v2;
          band = v1;
          high = x - k * v1 - v2;
        }
    };

    // A delay line read at a fractional distance back.
    struct Delay {
        std::vector<float> data;
        int at = 0;
        void resize(int samples) {
          data.assign(static_cast<size_t>(std::max(4, samples)), 0.0f);
          at = 0;
        }
        void write(float x) {
          data[static_cast<size_t>(at)] = x;
          at = (at + 1) % static_cast<int>(data.size());
        }
        float read(double back) const {
          int size = static_cast<int>(data.size());
          back = std::min(std::max(1.0, back), size - 2.0);
          double position = at - back;
          while (position < 0)
            position += size;
          int i = static_cast<int>(position);
          float t = static_cast<float>(position - i);
          return data[static_cast<size_t>(i % size)] * (1 - t) + data[static_cast<size_t>((i + 1) % size)] * t;
        }
    };

    // ---------------------------------------------------------------- the common frame
    class StereoEffect : public Node {
      public:
        using Node::Node;

        void prepare(const PrepareInfo& info) override {
          Node::prepare(info);
          rate_ = static_cast<double>(info.sample_rate) * info.oversample;
          left_.assign(kMaxBlockSamples, 0.0f);
          right_.assign(kMaxBlockSamples, 0.0f);
          setup();
        }

        void process(const ProcessContext& context) override {
          int n = std::min(context.num_samples, kMaxBlockSamples);
          const poly_float* in = audioInput(0)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          for (int i = 0; i < n; ++i) {
            left_[static_cast<size_t>(i)] = in[i][0];
            right_[static_cast<size_t>(i)] = in[i][1];
          }
          run(left_.data(), right_.data(), n);
          for (int i = 0; i < n; ++i) {
            float l = left_[static_cast<size_t>(i)], r = right_[static_cast<size_t>(i)];
            if (!std::isfinite(l) || !std::isfinite(r)) {
              l = r = 0.0f;
              setup(); // whatever went wrong inside is cleared
            }
            out[i] = poly_float(l, r, l, r);
          }
        }

      protected:
        // Allocates and clears state (off the audio thread, and again after a fault).
        virtual void setup() { }
        // Processes `n` frames in place.
        virtual void run(float* left, float* right, int n) = 0;
        float value(int index) { return param(index).output()->buffer[0][0]; }
        double rate() const { return rate_; }

      private:
        double rate_ = 48000.0;
        std::vector<float> left_, right_;
    };

    // ---------------------------------------------------------------- parametric EQ
    class ParametricNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;

      protected:
        void run(float* left, float* right, int n) override {
          for (int band = 0; band < 3; ++band) {
            double gain = value(band * 3), frequency = hertz(value(band * 3 + 1)), width = value(band * 3 + 2);
            for (int c = 0; c < 2; ++c)
              bands_[band][c].bell(frequency, width, gain, rate());
          }
          float out = static_cast<float>(gainOf(value(9)));
          for (int i = 0; i < n; ++i) {
            double l = left[i], r = right[i];
            for (int band = 0; band < 3; ++band) {
              l = bands_[band][0].run(l);
              r = bands_[band][1].run(r);
            }
            left[i] = static_cast<float>(l) * out;
            right[i] = static_cast<float>(r) * out;
          }
        }
        void setup() override {
          for (auto& band : bands_)
            for (Biquad& filter : band)
              filter.reset();
        }

      private:
        Biquad bands_[3][2];
    };

    // ---------------------------------------------------------------- graphic EQ
    class GraphicNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;

      protected:
        void run(float* left, float* right, int n) override {
          static const double kFrequencies[11] = { 30, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000 };
          for (int band = 0; band < 11; ++band)
            for (int c = 0; c < 2; ++c)
              bands_[band][c].bell(kFrequencies[band], 0.5, value(band), rate());
          float out = static_cast<float>(gainOf(value(11)));
          for (int i = 0; i < n; ++i) {
            double l = left[i], r = right[i];
            for (int band = 0; band < 11; ++band) {
              l = bands_[band][0].run(l);
              r = bands_[band][1].run(r);
            }
            left[i] = static_cast<float>(l) * out;
            right[i] = static_cast<float>(r) * out;
          }
        }
        void setup() override {
          for (auto& band : bands_)
            for (Biquad& filter : band)
              filter.reset();
        }

      private:
        Biquad bands_[11][2];
    };

    // ---------------------------------------------------------------- conditioner
    // Bass and treble bells, width and balance, then a limiter: the threshold is how far the
    // signal is pushed up into a ceiling at full scale.
    class ConditionerNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;
        enum { kBass, kTreble, kWidth, kBalance, kThreshold, kAttack, kRelease, kGain };

      protected:
        void run(float* left, float* right, int n) override {
          for (int c = 0; c < 2; ++c) {
            bass_[c].bell(440.0 * std::pow(2.0, -2.5), 2.0, value(kBass), rate());
            treble_[c].bell(440.0 * std::pow(2.0, 4.75), 2.0, value(kTreble), rate());
          }
          double width = std::min(1.0f, std::max(-1.0f, value(kWidth))), balance = value(kBalance);
          double push = gainOf(-value(kThreshold));
          double gain_left = push * std::min(1.0, 1.0 - balance), gain_right = push * std::min(1.0, 1.0 + balance);
          double scale = 48000.0 / rate();
          double am = std::pow(2.0, 4.0 * value(kAttack)), rm = std::pow(2.0, 4.0 * value(kRelease));
          double attack = std::min(1.0, 0.001 * am * am * scale * 48.0), release = std::min(1.0, 0.0001 * rm * rm * scale);
          float out = static_cast<float>(gainOf(value(kGain)));
          for (int i = 0; i < n; ++i) {
            double l = treble_[0].run(bass_[0].run(left[i])), r = treble_[1].run(bass_[1].run(right[i]));
            double mid = 0.5 * (l + r), side = 0.5 * (l - r) * (1.0 + width);
            l = (mid + side) * gain_left;
            r = (mid - side) * gain_right;
            double peak = std::max(1.0, std::max(std::abs(l), std::abs(r)));
            fast_ += attack * (peak - fast_);
            slow_ += release * (fast_ - slow_);
            if (fast_ > slow_)
              slow_ = fast_;
            double gain = 1.0 / std::max(1.0, slow_);
            left[i] = static_cast<float>(std::min(1.0, std::max(-1.0, l * gain))) * out;
            right[i] = static_cast<float>(std::min(1.0, std::max(-1.0, r * gain))) * out;
          }
        }
        void setup() override {
          for (int c = 0; c < 2; ++c) {
            bass_[c].reset();
            treble_[c].reset();
          }
          fast_ = slow_ = 1.0;
        }

      private:
        Biquad bass_[2], treble_[2];
        double fast_ = 1.0, slow_ = 1.0;
    };

    // ---------------------------------------------------------------- frequency shifter
    // Each channel is turned into a pair 90 degrees apart (two all-pass chains) and
    // multiplied by a rotating pair: every partial moves by the same number of Hertz.
    class ShifterNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;
        enum { kShift, kRight, kDelay, kFeedback, kMix };

      protected:
        struct Hilbert {
            double x[2][4][2] = {}, y[2][4][2] = {}, held = 0;
            void run(double in, double& real, double& imaginary) {
              static const double kA[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
              static const double kB[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
              double a = in, b = in;
              for (int s = 0; s < 4; ++s) {
                double ca = kA[s] * kA[s], cb = kB[s] * kB[s];
                double ya = ca * (a + y[0][s][1]) - x[0][s][1];
                x[0][s][1] = x[0][s][0];
                x[0][s][0] = a;
                y[0][s][1] = y[0][s][0];
                y[0][s][0] = ya;
                a = ya;
                double yb = cb * (b + y[1][s][1]) - x[1][s][1];
                x[1][s][1] = x[1][s][0];
                x[1][s][0] = b;
                y[1][s][1] = y[1][s][0];
                y[1][s][0] = yb;
                b = yb;
              }
              real = held; // the first chain runs a sample behind
              held = a;
              imaginary = b;
            }
        };

        void run(float* left, float* right, int n) override {
          double shift = value(kShift), right_ratio = value(kRight);
          double step[2] = { 2.0 * kPi * shift / rate(), 2.0 * kPi * shift * right_ratio / rate() };
          double delay = std::max(1.0, static_cast<double>(value(kDelay)) * rate());
          float feedback = std::min(0.98f, std::max(0.0f, value(kFeedback))), mix = value(kMix);
          for (int i = 0; i < n; ++i) {
            float dry[2] = { left[i], right[i] }, wet[2];
            for (int c = 0; c < 2; ++c) {
              double in = dry[c] + feedback * line_[c].read(delay);
              double real = 0, imaginary = 0;
              hilbert_[c].run(in, real, imaginary);
              phase_[c] += step[c];
              if (phase_[c] > kPi)
                phase_[c] -= 2.0 * kPi;
              else if (phase_[c] < -kPi)
                phase_[c] += 2.0 * kPi;
              wet[c] = static_cast<float>(real * std::cos(phase_[c]) - imaginary * std::sin(phase_[c]));
              line_[c].write(wet[c]);
            }
            left[i] = dry[0] + (wet[0] - dry[0]) * mix;
            right[i] = dry[1] + (wet[1] - dry[1]) * mix;
          }
        }
        void setup() override {
          for (int c = 0; c < 2; ++c) {
            hilbert_[c] = Hilbert();
            line_[c].resize(static_cast<int>(rate() * 2.1));
            phase_[c] = 0;
          }
        }

      private:
        Hilbert hilbert_[2];
        Delay line_[2];
        double phase_[2] = {};
    };

    // ---------------------------------------------------------------- rotary speaker
    // The signal is split at 800 Hz. The top goes to a horn that turns: its distance changes
    // (pitch wavers) and it faces each side in turn (level wavers, opposite on the two
    // sides). The bottom goes to a slower rotor that only changes level.
    class RotaryNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;
        enum { kRate, kRotor, kDoppler, kTremolo, kDrive, kWidth, kMix };

      protected:
        void run(float* left, float* right, int n) override {
          double horn_step = 2.0 * kPi * std::pow(2.0, value(kRate)) / rate();
          double rotor_step = horn_step * value(kRotor);
          double doppler = value(kDoppler), tremolo = value(kTremolo), drive = value(kDrive);
          float width = value(kWidth), mix = value(kMix);
          double pole = std::exp(-2.0 * kPi * 800.0 / rate());
          for (int i = 0; i < n; ++i) {
            double in = 0.5 * (left[i] + right[i]);
            if (drive > 0.001)
              in = std::tanh(in * (1.0 + 8.0 * drive)) / (1.0 + 2.0 * drive);
            low_ = in + pole * (low_ - in);
            double high = in - low_;
            horn_ += horn_step;
            rotor_ += rotor_step;
            if (horn_ > 2.0 * kPi)
              horn_ -= 2.0 * kPi;
            if (rotor_ > 2.0 * kPi)
              rotor_ -= 2.0 * kPi;
            line_.write(static_cast<float>(high));
            // Up to half a millisecond nearer or further, a quarter turn apart on the two sides.
            double centre = 0.0012 * rate(), swing = 0.0005 * rate() * doppler;
            double horn_left = line_.read(centre + swing * std::sin(horn_));
            double horn_right = line_.read(centre + swing * std::sin(horn_ + kPi * 0.5));
            horn_left *= 1.0 - tremolo * 0.5 * (1.0 + std::cos(horn_));
            horn_right *= 1.0 - tremolo * 0.5 * (1.0 - std::cos(horn_));
            double bass_left = low_ * (1.0 - tremolo * 0.25 * (1.0 + std::cos(rotor_)));
            double bass_right = low_ * (1.0 - tremolo * 0.25 * (1.0 - std::cos(rotor_)));
            double l = horn_left + bass_left, r = horn_right + bass_right;
            double mid = 0.5 * (l + r), side = 0.5 * (l - r) * width;
            left[i] += (static_cast<float>(mid + side) - left[i]) * mix;
            right[i] += (static_cast<float>(mid - side) - right[i]) * mix;
          }
        }
        void setup() override {
          line_.resize(static_cast<int>(rate() * 0.01));
          low_ = horn_ = rotor_ = 0;
        }

      private:
        Delay line_;
        double low_ = 0, horn_ = 0, rotor_ = 0;
    };

    // ---------------------------------------------------------------- ring modulator
    class RingModNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;

      protected:
        void run(float* left, float* right, int n) override {
          double step = 2.0 * kPi * hertz(value(0)) / rate();
          float mix = value(1);
          for (int i = 0; i < n; ++i) {
            phase_ += step;
            if (phase_ > 2.0 * kPi)
              phase_ -= 2.0 * kPi;
            float carrier = static_cast<float>(std::sin(phase_));
            left[i] += (left[i] * carrier - left[i]) * mix;
            right[i] += (right[i] * carrier - right[i]) * mix;
          }
        }
        void setup() override { phase_ = 0; }

      private:
        double phase_ = 0;
    };

    // ---------------------------------------------------------------- mid/side tool
    class MidSideNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;

      protected:
        void run(float* left, float* right, int n) override {
          float mid_gain = static_cast<float>(gainOf(value(0))), side_gain = static_cast<float>(gainOf(value(1)));
          float balance = value(2);
          float gain_left = std::min(1.0f, 1.0f - balance), gain_right = std::min(1.0f, 1.0f + balance);
          for (int i = 0; i < n; ++i) {
            float mid = 0.5f * (left[i] + right[i]) * mid_gain, side = 0.5f * (left[i] - right[i]) * side_gain;
            left[i] = (mid + side) * gain_left;
            right[i] = (mid - side) * gain_right;
          }
        }
    };

    // ---------------------------------------------------------------- comb bank
    // Three tuned combs fed by the signal (and some noise): the second and third sit a
    // number of semitones from the first and can be panned.
    class CombulatorNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;
        enum { kNoise, kFrequency, kOffset2, kOffset3, kFeedback, kTone, kGain1, kGain2, kGain3, kPan2, kPan3, kMix };

      protected:
        void run(float* left, float* right, int n) override {
          double base = hertz(value(kFrequency));
          double frequency[3] = { base, base * std::pow(2.0, value(kOffset2) / 12.0), base * std::pow(2.0, value(kOffset3) / 12.0) };
          double length[3];
          for (int c = 0; c < 3; ++c)
            length[c] = rate() / std::min(std::max(20.0, frequency[c]), rate() * 0.45);
          double feedback = std::min(0.985, std::max(-0.985, static_cast<double>(value(kFeedback))));
          // Tone: down from the middle darkens what goes round, up thins it.
          double tone = value(kTone);
          double pole = std::exp(-2.0 * kPi * (tone < 0 ? 12000.0 * std::pow(0.02, -tone) : 12000.0) / rate());
          double thin = tone > 0 ? std::exp(-2.0 * kPi * 20.0 * std::pow(100.0, tone) / rate()) : 0.0;
          float gains[3] = { value(kGain1), value(kGain2), value(kGain3) };
          for (float& g : gains)
            g = g * g * g;
          float pans[3] = { 0.0f, value(kPan2), value(kPan3) };
          float noise_mix = value(kNoise), mix = value(kMix);
          for (int i = 0; i < n; ++i) {
            seed_ = seed_ * 1664525u + 1013904223u;
            float noise = (static_cast<float>(seed_ >> 8) / 8388608.0f - 1.0f) * 0.25f;
            double in = 0.5 * (left[i] + right[i]) * (1.0 - noise_mix) + noise * noise_mix;
            double out_left = 0, out_right = 0;
            for (int c = 0; c < 3; ++c) {
              double back = comb_[c].read(length[c]);
              dark_[c] = back + pole * (dark_[c] - back);
              double round = dark_[c];
              if (thin > 0) {
                low_[c] = round + thin * (low_[c] - round);
                round -= low_[c];
              }
              double y = in + feedback * round;
              comb_[c].write(static_cast<float>(std::tanh(y)));
              out_left += y * gains[c] * std::min(1.0f, 1.0f - pans[c]);
              out_right += y * gains[c] * std::min(1.0f, 1.0f + pans[c]);
            }
            left[i] += (static_cast<float>(out_left) * 0.5f - left[i]) * mix;
            right[i] += (static_cast<float>(out_right) * 0.5f - right[i]) * mix;
          }
        }
        void setup() override {
          for (int c = 0; c < 3; ++c) {
            comb_[c].resize(static_cast<int>(rate() / 18.0));
            dark_[c] = low_[c] = 0;
          }
        }

      private:
        Delay comb_[3];
        double dark_[3] = {}, low_[3] = {};
        uint32_t seed_ = 12345u;
    };

    // ---------------------------------------------------------------- resonator bank
    class ResonatorNode : public StereoEffect {
      public:
        using StereoEffect::StereoEffect;
        enum { kMode = 9, kGain = 10, kMix = 11 };

      protected:
        void run(float* left, float* right, int n) override {
          float gains[3];
          for (int band = 0; band < 3; ++band) {
            double resonance = value(band * 3 + 1);
            for (int c = 0; c < 2; ++c)
              bands_[band][c].set(hertz(value(band * 3)), 0.5 + resonance * resonance * 40.0, rate());
            float g = value(band * 3 + 2);
            gains[band] = g * g * g;
          }
          int mode = static_cast<int>(std::lround(value(kMode)));
          float out = static_cast<float>(gainOf(value(kGain))), mix = value(kMix);
          for (int i = 0; i < n; ++i) {
            float in[2] = { left[i], right[i] }, wet[2] = { 0.0f, 0.0f };
            for (int c = 0; c < 2; ++c) {
              for (int band = 0; band < 3; ++band) {
                Svf& filter = bands_[band][c];
                filter.run(in[c]);
                double picked = mode == 0 ? filter.low : mode == 3 ? filter.high : mode == 2 ? filter.band + filter.low + filter.high - in[c] * 0.0 : filter.band;
                if (mode == 2)
                  picked = filter.band * filter.k + (filter.low + filter.high) * 0.5; // band with the notch mixed in
                wet[c] += static_cast<float>(picked) * gains[band];
              }
              wet[c] *= out;
            }
            left[i] += (wet[0] - left[i]) * mix;
            right[i] += (wet[1] - right[i]) * mix;
          }
        }
        void setup() override {
          for (auto& band : bands_)
            for (Svf& filter : band)
              filter = Svf();
        }

      private:
        Svf bands_[3][2];
    };

    // ---------------------------------------------------------------- limiter
    // A look-ahead limiter. The signal is pushed up by the threshold and held under the
    // ceiling: the gain each sample needs is held for the look-ahead time and then averaged
    // over it, so the gain has come down smoothly by the time the (delayed) peak arrives.
    // With no look-ahead the gain drops at once, and nothing is delayed.
    class LimiterNode : public StereoEffect {
      public:
        LimiterNode(const NodeType& type, std::string id) : StereoEffect(type, std::move(id)) { }
        enum { kThreshold, kCeiling, kRelease, kLookahead };
        enum { kLiveInput, kLiveOutput, kLiveReduction, kNumLive };

        int liveOutputs(int, const Output** outputs) override {
          for (int i = 0; i < kNumLive; ++i)
            outputs[i] = &live_[i];
          return kNumLive;
        }

      protected:
        void setup() override {
          int most = static_cast<int>(std::ceil(limiterLookaheadMs(2.0f) * 0.001 * rate())) + 4;
          for (int c = 0; c < 2; ++c)
            delay_[c].assign(static_cast<size_t>(most), 0.0f);
          held_.assign(static_cast<size_t>(most), 1.0f);
          queue_.assign(static_cast<size_t>(most), 0);
          mins_.assign(static_cast<size_t>(most), 1.0);
          ahead_ = -1;
          clearState();
        }

        void run(float* left, float* right, int n) override {
          int size = static_cast<int>(held_.size());
          int ahead = std::min(size - 2, static_cast<int>(std::lround(limiterLookaheadMs(value(kLookahead)) * 0.001 * rate())));
          if (ahead != ahead_) {
            ahead_ = ahead;
            clearState();
          }
          double push = gainOf(-value(kThreshold));
          double ceiling = gainOf(value(kCeiling));
          // Release: the time to recover most of the way.
          double seconds = std::max(0.001, static_cast<double>(value(kRelease)));
          double release = 1.0 - std::exp(-1.0 / (seconds * rate()));
          float peak_in = 0.0f, peak_out = 0.0f, least = 1.0f;
          for (int i = 0; i < n; ++i) {
            double l = left[i] * push, r = right[i] * push;
            double peak = std::max(std::abs(l), std::abs(r));
            peak_in = std::max(peak_in, static_cast<float>(peak));
            // Down at once, back up at the release rate.
            double needed = peak > ceiling ? ceiling / peak : 1.0;
            envelope_ = std::min(needed, envelope_ + (1.0 - envelope_) * release);
            double gain = envelope_;
            if (ahead_ > 0) {
              // The lowest of the last `ahead_ + 1` values (indices kept in rising order of
              // value), then its average over the last `ahead_`.
              int window = ahead_ + 1;
              while (count_ > 0 && held_[static_cast<size_t>(queue_[static_cast<size_t>((first_ + count_ - 1) % size)])] >= envelope_)
                count_--;
              held_[static_cast<size_t>(at_)] = static_cast<float>(envelope_);
              queue_[static_cast<size_t>((first_ + count_) % size)] = at_;
              count_++;
              while (count_ > 1 && distance(queue_[static_cast<size_t>(first_)], at_, size) >= window) {
                first_ = (first_ + 1) % size;
                count_--;
              }
              double lowest = held_[static_cast<size_t>(queue_[static_cast<size_t>(first_)])];
              sum_ += lowest - mins_[static_cast<size_t>(min_at_)];
              mins_[static_cast<size_t>(min_at_)] = lowest;
              min_at_ = (min_at_ + 1) % ahead_;
              gain = std::min(1.0, sum_ / ahead_);
              // The signal from `ahead_` samples ago.
              int read = (at_ - ahead_ + size) % size;
              double dl = delay_[0][static_cast<size_t>(read)], dr = delay_[1][static_cast<size_t>(read)];
              delay_[0][static_cast<size_t>(at_)] = static_cast<float>(l);
              delay_[1][static_cast<size_t>(at_)] = static_cast<float>(r);
              at_ = (at_ + 1) % size;
              l = dl;
              r = dr;
            }
            // Rounding in the running sum must never let a sample past the ceiling.
            l = std::min(ceiling, std::max(-ceiling, l * gain));
            r = std::min(ceiling, std::max(-ceiling, r * gain));
            left[i] = static_cast<float>(l);
            right[i] = static_cast<float>(r);
            peak_out = std::max(peak_out, static_cast<float>(std::max(std::abs(l), std::abs(r))));
            least = std::min(least, static_cast<float>(gain));
          }
          live_[kLiveInput].buffer[0] = peak_in;
          live_[kLiveOutput].buffer[0] = peak_out;
          live_[kLiveReduction].buffer[0] = least;
        }

      private:
        static int distance(int from, int to, int size) { return (to - from + size) % size; }
        void clearState() {
          for (int c = 0; c < 2; ++c)
            std::fill(delay_[c].begin(), delay_[c].end(), 0.0f);
          std::fill(held_.begin(), held_.end(), 1.0f);
          std::fill(mins_.begin(), mins_.end(), 1.0);
          sum_ = static_cast<double>(std::max(1, ahead_));
          at_ = first_ = count_ = min_at_ = 0;
          envelope_ = 1.0;
        }

        std::vector<float> delay_[2];
        std::vector<float> held_; // the gain each recent sample needs
        std::vector<int> queue_; // indices into held_, lowest first
        std::vector<double> mins_; // the windowed lowest, for averaging
        double sum_ = 1.0;
        double envelope_ = 1.0;
        int ahead_ = -1;
        int at_ = 0, first_ = 0, count_ = 0, min_at_ = 0;
        cr::Output live_[kNumLive];
    };

    // ---------------------------------------------------------------- step modulator
    // A row of values stepped through in time with the host: a modulation source (not an
    // effect; it is here for the parameter helpers). Each has its own rate and number of
    // steps, so several turn against each other.
    class StepsNode : public Node {
      public:
        using Node::Node;
        enum { kRate, kSteps, kBipolar, kSmooth, kFirstStep };

        void correctToTime(double seconds) override { seconds_ = seconds; }

        void process(const ProcessContext& context) override {
          auto value = [&](int index) { return param(index).output()->buffer[0][0]; };
          int steps = std::min(kMaxSequenceSteps, std::max(1, static_cast<int>(std::lround(value(kSteps)))));
          double beats = seconds_ * prepareInfo().beats_per_second->buffer[0][0];
          double bar = prepareInfo().beats_per_bar ? prepareInfo().beats_per_bar->buffer[0][0] : 4.0;
          double position = beats / sequenceRateBeats(value(kRate), bar);
          double whole = std::floor(position);
          int step = static_cast<int>(std::fmod(whole, steps));
          if (step < 0)
            step += steps;
          float now = std::min(1.0f, std::max(0.0f, value(kFirstStep + step)));
          float before = std::min(1.0f, std::max(0.0f, value(kFirstStep + (step + steps - 1) % steps)));
          // Smooth: the start of each step glides in from the one before.
          float smooth = std::min(1.0f, std::max(0.0f, value(kSmooth)));
          float along = static_cast<float>(position - whole);
          float out = smooth > 0.001f && along < smooth ? before + (now - before) * (along / smooth) : now;
          if (value(kBipolar) >= 0.5f)
            out = out * 2.0f - 1.0f;
          value_.buffer[0] = out;
          step_.buffer[0] = static_cast<float>(step);
        }
        const Output* modOutput(int) const override { return &value_; }
        // Live: the value, and the step it is on.
        int liveOutputs(int, const Output** outputs) override {
          outputs[0] = &value_;
          outputs[1] = &step_;
          return 2;
        }

      private:
        double seconds_ = 0.0;
        cr::Output value_, step_;
    };

    std::vector<Control> stepsControls() {
      static std::deque<std::string> names;
      std::vector<Control> all = {
        { "rate", "Rate", 0.0f, 10.0f, 2.0f, 1.0f, "",
          { "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4T", "1/4", "1/2", "1 bar", "2 bars", "4 bars" } },
        { "steps", "Steps", 1.0f, static_cast<float>(kMaxSequenceSteps), 16.0f, 1.0f, "" },
        { "bipolar", "Bipolar", 0.0f, 1.0f, 0.0f, 1.0f, "", { "Off", "On" } },
        { "smooth", "Smooth", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
      };
      if (names.empty())
        for (int i = 0; i < kMaxSequenceSteps; ++i)
          names.push_back("step_" + std::to_string(i + 1));
      for (int i = 0; i < kMaxSequenceSteps; ++i)
        all.push_back({ names[static_cast<size_t>(i)].c_str(), names[static_cast<size_t>(i)].c_str(), 0.0f, 1.0f, 0.5f, 100.0f, "%" });
      return all;
    }

    template <typename T>
    std::unique_ptr<Node> make(const NodeType& type, std::string id) {
      return std::make_unique<T>(type, std::move(id));
    }

    template <typename T>
    NodeType type(const char* id, const std::vector<Control>& controls) {
      return { id, Polyphony::kMono, specs(controls), 1, 1, 0, kNoFlags, &make<T> };
    }

    std::vector<Control> parametricControls() {
      std::vector<Control> all;
      static const char* const kNames[] = { "gain_1", "freq_1", "width_1", "gain_2", "freq_2", "width_2", "gain_3", "freq_3", "width_3" };
      static const char* const kLabels[] = { "Gain 1", "Freq 1", "Width 1", "Gain 2", "Freq 2", "Width 2", "Gain 3", "Freq 3", "Width 3" };
      static const float kNotes[] = { 39.0f, 75.0f, 123.0f };
      for (int band = 0; band < 3; ++band) {
        all.push_back({ kNames[band * 3], kLabels[band * 3], -24.0f, 24.0f, 0.0f, 1.0f, " dB" });
        all.push_back({ kNames[band * 3 + 1], kLabels[band * 3 + 1], 8.0f, 136.0f, kNotes[band], 1.0f, " semitones" });
        all.push_back({ kNames[band * 3 + 2], kLabels[band * 3 + 2], 0.1f, 5.0f, 2.0f, 1.0f, " oct" });
      }
      all.push_back({ "gain", "Output", -24.0f, 24.0f, 0.0f, 1.0f, " dB" });
      return all;
    }

    std::vector<Control> graphicControls() {
      static const char* const kNames[] = { "band_1", "band_2", "band_3", "band_4", "band_5", "band_6", "band_7", "band_8", "band_9", "band_10", "band_11" };
      static const char* const kLabels[] = { "30", "60", "120", "250", "500", "1k", "2k", "4k", "8k", "12k", "16k" };
      std::vector<Control> all;
      for (int band = 0; band < 11; ++band)
        all.push_back({ kNames[band], kLabels[band], -24.0f, 24.0f, 0.0f, 1.0f, " dB" });
      all.push_back({ "gain", "Output", -24.0f, 24.0f, 0.0f, 1.0f, " dB" });
      return all;
    }

    std::vector<Control> resonatorControls() {
      static const char* const kNames[] = { "freq_1", "res_1", "gain_1", "freq_2", "res_2", "gain_2", "freq_3", "res_3", "gain_3" };
      static const char* const kLabels[] = { "Freq 1", "Res 1", "Gain 1", "Freq 2", "Res 2", "Gain 2", "Freq 3", "Res 3", "Gain 3" };
      static const float kNotes[] = { 50.4f, 77.0f, 104.9f };
      std::vector<Control> all;
      for (int band = 0; band < 3; ++band) {
        all.push_back({ kNames[band * 3], kLabels[band * 3], 8.0f, 136.0f, kNotes[band], 1.0f, " semitones" });
        all.push_back({ kNames[band * 3 + 1], kLabels[band * 3 + 1], 0.0f, 1.0f, 0.75f, 100.0f, "%" });
        all.push_back({ kNames[band * 3 + 2], kLabels[band * 3 + 2], 0.0f, 1.0f, 0.7937f, 100.0f, "%" });
      }
      all.push_back({ "mode", "Mode", 0.0f, 3.0f, 1.0f, 1.0f, "", { "Low Pass", "Band Pass", "Band + Notch", "High Pass" } });
      all.push_back({ "gain", "Output", -24.0f, 24.0f, 0.0f, 1.0f, " dB" });
      all.push_back({ "mix", "Mix", 0.0f, 1.0f, 1.0f, 100.0f, "%" });
      return all;
    }
  } // namespace

  double sequenceRateBeats(float choice, double beats_per_bar) {
    // In quarter notes: 1/32, 1/16 triplet, 1/16, 1/8 triplet, 1/8, 1/4 triplet, 1/4, 1/2, then
    // one, two and four bars.
    static const double kBeats[] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 1.0, 2.0 };
    int index = std::min(10, std::max(0, static_cast<int>(std::lround(choice))));
    if (index >= 8)
      return std::max(0.25, beats_per_bar) * (index == 8 ? 1.0 : index == 9 ? 2.0 : 4.0);
    return kBeats[index];
  }

  const NodeType& stepsType() {
    static const NodeType steps = { "mod.steps", Polyphony::kMono, specs(stepsControls()), 0, 0, 1, kNoFlags, &make<StepsNode> };
    return steps;
  }

  float limiterLookaheadMs(float choice) {
    static const float kTimes[] = { 0.0f, 1.5f, 5.0f };
    return kTimes[std::min(2, std::max(0, static_cast<int>(std::lround(choice))))];
  }

  const NodeType& limiterType() {
    static const NodeType limiter = type<LimiterNode>(
        "fx.limiter", { { "threshold", "Threshold", -24.0f, 0.0f, 0.0f, 1.0f, " dB" },
                        { "ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, 1.0f, " dB" },
                        { "release", "Release", 0.005f, 1.0f, 0.08f, 1000.0f, " ms" },
                        { "lookahead", "Look-ahead", 0.0f, 2.0f, 2.0f, 1.0f, "", { "0 ms", "1.5 ms", "5 ms" } } });
    return limiter;
  }

  const std::vector<ExtraEffect>& extraEffects() {
    static const std::vector<ExtraEffect> all = [] {
      static const NodeType parametric = type<ParametricNode>("fx.parametric", parametricControls());
      static const NodeType graphic = type<GraphicNode>("fx.graphic", graphicControls());
      static const NodeType conditioner = type<ConditionerNode>(
          "fx.conditioner", { { "bass", "Bass", -12.0f, 12.0f, 0.0f, 1.0f, " dB" },
                              { "treble", "Treble", -12.0f, 12.0f, 0.0f, 1.0f, " dB" },
                              { "width", "Width", -1.0f, 1.0f, 0.0f, 100.0f, "%" },
                              { "balance", "Balance", -1.0f, 1.0f, 0.0f, 100.0f, "%" },
                              { "threshold", "Threshold", -48.0f, 0.0f, 0.0f, 1.0f, " dB" },
                              { "attack", "Attack", -1.0f, 1.0f, 0.0f, 100.0f, "%" },
                              { "release", "Release", -1.0f, 1.0f, 0.0f, 100.0f, "%" },
                              { "gain", "Output", -48.0f, 0.0f, 0.0f, 1.0f, " dB" } });
      static const NodeType shifter = type<ShifterNode>(
          "fx.shifter", { { "shift", "Shift", -1000.0f, 1000.0f, 0.0f, 1.0f, " Hz" },
                          { "right", "Right", -1.0f, 1.0f, 1.0f, 100.0f, "%" },
                          { "delay", "Delay", 0.0f, 2.0f, 0.0f, 1.0f, " secs" },
                          { "feedback", "Feedback", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
                          { "mix", "Mix", 0.0f, 1.0f, 1.0f, 100.0f, "%" } });
      static const NodeType rotary = type<RotaryNode>(
          "fx.rotary", { { "rate", "Horn Rate", -7.0f, 9.0f, 2.5f, 1.0f, "" },
                         { "rotor", "Rotor Rate", 0.0f, 2.0f, 0.7f, 100.0f, "%" },
                         { "doppler", "Doppler", 0.0f, 1.0f, 0.25f, 100.0f, "%" },
                         { "tremolo", "Tremolo", 0.0f, 1.0f, 0.5f, 100.0f, "%" },
                         { "drive", "Drive", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
                         { "width", "Width", 0.0f, 2.0f, 1.0f, 100.0f, "%" },
                         { "mix", "Mix", 0.0f, 1.0f, 1.0f, 100.0f, "%" } });
      static const NodeType ring = type<RingModNode>(
          "fx.ringmod", { { "frequency", "Carrier", 8.0f, 136.0f, 60.0f, 1.0f, " semitones" },
                          { "mix", "Mix", 0.0f, 1.0f, 1.0f, 100.0f, "%" } });
      static const NodeType mid_side = type<MidSideNode>(
          "fx.midside", { { "mid", "Mid", -48.0f, 12.0f, 0.0f, 1.0f, " dB" },
                          { "side", "Side", -48.0f, 12.0f, 0.0f, 1.0f, " dB" },
                          { "balance", "Balance", -1.0f, 1.0f, 0.0f, 100.0f, "%" } });
      static const NodeType combs = type<CombulatorNode>(
          "fx.combs", { { "noise", "Noise", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
                        { "frequency", "Centre", 8.0f, 136.0f, 60.0f, 1.0f, " semitones" },
                        { "offset_2", "Offset 2", -60.0f, 60.0f, 0.25f, 1.0f, " semitones" },
                        { "offset_3", "Offset 3", -60.0f, 60.0f, -0.25f, 1.0f, " semitones" },
                        { "feedback", "Feedback", -1.0f, 1.0f, 0.75f, 100.0f, "%" },
                        { "tone", "Tone", -1.0f, 1.0f, 0.0f, 100.0f, "%" },
                        { "gain_1", "Comb 1", 0.0f, 1.0f, 0.7937f, 100.0f, "%" },
                        { "gain_2", "Comb 2", 0.0f, 1.0f, 0.7937f, 100.0f, "%" },
                        { "gain_3", "Comb 3", 0.0f, 1.0f, 0.7937f, 100.0f, "%" },
                        { "pan_2", "Pan 2", -1.0f, 1.0f, 0.25f, 100.0f, "%" },
                        { "pan_3", "Pan 3", -1.0f, 1.0f, -0.25f, 100.0f, "%" },
                        { "mix", "Mix", 0.0f, 1.0f, 1.0f, 100.0f, "%" } });
      static const NodeType resonator = type<ResonatorNode>("fx.resonator", resonatorControls());
      return std::vector<ExtraEffect>{
        { &parametric, "Parametric EQ" }, { &graphic, "Graphic EQ" },     { &conditioner, "Conditioner" },
        { &shifter, "Frequency Shifter" }, { &rotary, "Rotary Speaker" }, { &ring, "Ring Modulator" },
        { &mid_side, "Mid/Side" },         { &combs, "Comb Bank" },       { &resonator, "Resonator" },
      };
    }();
    return all;
  }
} // namespace modulith::graph
