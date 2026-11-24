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

// Two effects that take their character from a wavetable, written for Modulith:
//
// Table Shaper, a distortion: each frame of its table is a transfer curve (input -1 to 1
// across the frame's 2048 samples, the sample's value the output). Frame picks the curve,
// Drive and Bias push the signal along it, Smooth rounds it off, Phase slides it, and past
// its ends the signal is held, wrapped or folded. Anti-aliased with first-order
// antiderivatives (the curve's running integral is kept with it), and 2x more in HQ.
//
// Table Filter, a filter: a frame's harmonics are its response, harmonic 24 at the cutoff.
// Frame morphs between frames, Reso sharpens the response's peaks, Key Trk moves the cutoff
// with the note. The response becomes an FIR kernel (minimum phase, linear phase, or with the
// frame's own phases), run as a partitioned convolution in short blocks; a kernel that
// changes is crossfaded in.
//
// Each comes as a per-voice insert (a generator's row) and a lane effect.

#include "node_library.h"

#include "fourier_transform.h"
#include "synth_constants.h"
#include "synth_parameters.h"
#include "voice_allocator.h"
#include "wavetable.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <deque>
#include <memory>

namespace modulith::graph {
  namespace {
    constexpr double kPi = 3.14159265358979323846;
    constexpr int kCurveSize = Wavetable::kWaveformSize;

    // ---------------------------------------------------------------- parameters
    struct Control {
        const char* name;
        const char* label;
        float min, max, value;
        float multiply;
        const char* units;
        std::vector<std::string> names = {};
    };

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

    template <typename T>
    std::unique_ptr<Node> create(const NodeType& type, std::string id) {
      return std::make_unique<T>(type, std::move(id));
    }

    // A real FFT of 2^bits points (made off the audio thread: see prepare).
    FourierTransform* transformOf(int bits) {
      switch (bits) {
        case 7: return FFT<7>::transform();
        case 8: return FFT<8>::transform();
        case 9: return FFT<9>::transform();
        case 10: return FFT<10>::transform();
        case 11: return FFT<11>::transform();
        case 12: return FFT<12>::transform();
        default: return FFT<13>::transform();
      }
    }
    // How a backend scales: a forward transform multiplies the true spectrum by `forward`, and
    // forward then inverse multiplies a signal by `round_trip` (they differ between backends).
    struct Scaling {
        float forward = 1.0f, round_trip = 1.0f;
    };
    Scaling scalingOf(FourierTransform* fft, int size) {
      std::vector<float> data(static_cast<size_t>(2 * size + 2), 0.0f);
      data[0] = 1.0f;
      fft->transformRealForward(data.data());
      Scaling scaling;
      scaling.forward = std::abs(data[0]) > 1e-12f ? data[0] : 1.0f; // a click's spectrum is flat at 1
      fft->transformRealInverse(data.data());
      scaling.round_trip = std::abs(data[0]) > 1e-12f ? data[0] : 1.0f;
      return scaling;
    }

    // ---------------------------------------------------------------- a node with a table
    class TableNode : public Node {
      public:
        TableNode(const NodeType& type, std::string id) :
            Node(type, std::move(id)), table_(std::make_shared<Wavetable>(kNumOscillatorWaveFrames)),
            generation_(std::make_shared<std::atomic<int>>(0)) { }
        Wavetable* table() { return table_.get(); }
        void tableChanged() { generation_->fetch_add(1, std::memory_order_release); }

      protected:
        void shareStateFrom(Node& primary) override {
          auto& owner = static_cast<TableNode&>(primary);
          table_ = owner.table_;
          generation_ = owner.generation_;
        }
        int generation() const { return generation_->load(std::memory_order_acquire); }
        poly_float value(int index) { return param(index).output()->buffer[0]; }
        mono_float rate() const { return static_cast<mono_float>(prepareInfo().sample_rate * prepareInfo().oversample); }
        poly_mask resetMask() const { return poly() && prepareInfo().voice ? prepareInfo().voice->resetMask() : poly_mask(0); }
        // The slots this object runs (a twin runs only its own voice pairs).
        bool runs(int slot) const { return poly() ? slot < kMaxVoicePairs && ownsPair(slot) : slot == kMonoSlot; }

        std::shared_ptr<Wavetable> table_;
        std::shared_ptr<std::atomic<int>> generation_;
    };

    // ---------------------------------------------------------------- Table Shaper
    enum ShaperParam { kShDrive, kShFrame, kShBias, kShSmooth, kShPhase, kShOverflow, kShDc, kShQuality, kShMix, kNumShaperParams };
    enum Overflow { kHold, kWrap, kFold };

    class TableShaperNode : public TableNode {
      public:
        using TableNode::TableNode;
        enum { kLiveLow, kLiveHigh, kLiveFrame, kNumLive };

        void prepare(const PrepareInfo& info) override {
          Node::prepare(info);
          slots_.clear();
          slots_.resize(kNumStateSlots);
          for (int s = 0; s < kNumStateSlots; ++s) {
            if (!runs(s))
              continue;
            auto slot = std::make_unique<Slot>();
            for (Voice& voice : slot->voices) {
              voice.curve.assign(kCurveSize + 1, 0.0f);
              voice.integral.assign(kCurveSize + 1, 0.0f);
              voice.sums.assign(kCurveSize + 2, 0.0f);
            }
            slots_[static_cast<size_t>(s)] = std::move(slot);
          }
          dc_coefficient_ = static_cast<float>(1.0 - 2.0 * kPi * 8.0 / std::max(1.0f, rate()));
        }

        int liveOutputs(int, const Output** outputs) override {
          for (int i = 0; i < kNumLive; ++i)
            outputs[i] = &live_[i];
          return kNumLive;
        }

        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          const poly_float* in = audioInput(0)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          Slot* slot = context.slot >= 0 && context.slot < kNumStateSlots ? slots_[static_cast<size_t>(context.slot)].get() : nullptr;
          if (!slot) {
            for (int i = 0; i < n; ++i)
              out[i] = in[i];
            return;
          }
          poly_mask reset = resetMask();
          for (int v = 0; v < 2; ++v)
            if (reset[v * 2] != 0 || !slot->started) {
              for (int lane = v * 2; lane < v * 2 + 2; ++lane) {
                slot->last_x[lane] = 0.0f;
                slot->dc_in[lane] = slot->dc_out[lane] = 0.0f;
              }
              slot->voices[v].built = false;
            }

          poly_float drive_db = value(kShDrive), frame = value(kShFrame), bias = value(kShBias), smooth = value(kShSmooth);
          poly_float phase = value(kShPhase), mix = value(kShMix);
          int overflow = std::min(2, std::max(0, static_cast<int>(std::lround(value(kShOverflow)[0]))));
          bool dc = value(kShDc)[0] > 0.5f, hq = value(kShQuality)[0] > 0.5f;

          // The curve each voice plays, built again only when what makes it has changed.
          int now = generation();
          table_->markUsed();
          const Wavetable::WavetableData* data = table_->getAllActiveData();
          for (int v = 0; v < 2; ++v) {
            int lane = v * 2;
            Voice& voice = slot->voices[v];
            float f = std::min(1.0f, std::max(0.0f, frame[lane]));
            float p = phase[lane], s = std::min(1.0f, std::max(0.0f, smooth[lane]));
            if (!voice.built || voice.generation != now || voice.data != data || std::abs(voice.frame - f) > 1e-4f ||
                std::abs(voice.phase - p) > 1e-4f || std::abs(voice.smooth - s) > 1e-4f) {
              build(voice, data, f, p, s);
              voice.generation = now;
              voice.data = data;
              voice.frame = f;
              voice.phase = p;
              voice.smooth = s;
              voice.built = true;
            }
          }
          table_->markUnused();

          // Drive and bias glide across the block.
          float gain_from[4], gain_to[4], bias_from[4], bias_to[4], wet[4];
          for (int lane = 0; lane < 4; ++lane) {
            gain_to[lane] = std::pow(10.0f, drive_db[lane] / 20.0f);
            bias_to[lane] = bias[lane];
            gain_from[lane] = slot->started ? slot->gain[lane] : gain_to[lane];
            bias_from[lane] = slot->started ? slot->bias[lane] : bias_to[lane];
            slot->gain[lane] = gain_to[lane];
            slot->bias[lane] = bias_to[lane];
            wet[lane] = std::min(1.0f, std::max(0.0f, mix[lane]));
          }
          slot->started = true;
          float low[4] = { 1e9f, 1e9f, 1e9f, 1e9f }, high[4] = { -1e9f, -1e9f, -1e9f, -1e9f };
          float step = n > 0 ? 1.0f / static_cast<float>(n) : 0.0f;
          for (int i = 0; i < n; ++i) {
            poly_float result = in[i];
            float t = static_cast<float>(i + 1) * step;
            for (int lane = 0; lane < 4; ++lane) {
              const Voice& voice = slot->voices[lane / 2];
              float dry = in[i][lane];
              float x = dry * (gain_from[lane] + (gain_to[lane] - gain_from[lane]) * t) + bias_from[lane] + (bias_to[lane] - bias_from[lane]) * t;
              low[lane] = std::min(low[lane], x);
              high[lane] = std::max(high[lane], x);
              float y;
              float last = slot->last_x[lane];
              if (hq) {
                float middle = 0.5f * (last + x);
                y = 0.5f * (shaped(voice, last, middle, overflow) + shaped(voice, middle, x, overflow));
              }
              else
                y = shaped(voice, last, x, overflow);
              slot->last_x[lane] = x;
              if (dc) {
                float filtered = y - slot->dc_in[lane] + dc_coefficient_ * slot->dc_out[lane];
                slot->dc_in[lane] = y;
                slot->dc_out[lane] = filtered;
                y = filtered;
              }
              result.set(static_cast<size_t>(lane), dry + (y - dry) * wet[lane]);
            }
            out[i] = result;
          }
          for (int lane = 0; lane < 4; ++lane) {
            live_[kLiveLow].buffer[0].set(static_cast<size_t>(lane), n > 0 ? low[lane] : 0.0f);
            live_[kLiveHigh].buffer[0].set(static_cast<size_t>(lane), n > 0 ? high[lane] : 0.0f);
            live_[kLiveFrame].buffer[0].set(static_cast<size_t>(lane), std::min(1.0f, std::max(0.0f, frame[lane])));
          }
        }

      private:
        struct Voice {
            std::vector<float> curve; // kCurveSize + 1 points, x from -1 to 1
            std::vector<float> integral; // its running integral from -1
            std::vector<float> sums; // scratch for smoothing
            bool built = false;
            int generation = -1;
            const void* data = nullptr;
            float frame = 0.0f, phase = 0.0f, smooth = 0.0f;
        };
        struct Slot {
            Voice voices[2];
            float last_x[4] = {}, dc_in[4] = {}, dc_out[4] = {}, gain[4] = {}, bias[4] = {};
            bool started = false;
        };

        static void build(Voice& voice, const Wavetable::WavetableData* data, float frame, float phase, float smooth) {
          constexpr int size = kCurveSize;
          float* curve = voice.curve.data();
          int frames = data ? std::max(1, data->num_frames) : 0;
          if (frames == 0 || !data->wave_data) {
            for (int i = 0; i <= size; ++i)
              curve[i] = -1.0f + 2.0f * static_cast<float>(i) / size; // straight through
          }
          else {
            float position = frame * static_cast<float>(frames - 1);
            int first = std::min(frames - 1, static_cast<int>(position));
            int second = std::min(frames - 1, first + 1);
            float t = position - static_cast<float>(first);
            const float* a = data->wave_data[first];
            const float* b = data->wave_data[second];
            int shift = static_cast<int>(std::lround(phase * size)) % size;
            shift = (shift + size) % size;
            for (int i = 0; i < size; ++i) {
              int j = (i + shift) & (size - 1);
              curve[i] = a[j] + (b[j] - a[j]) * t;
            }
            curve[size] = curve[size - 1];
          }
          // Smooth: a moving average (from running sums), as wide as Smooth asks.
          int width = static_cast<int>(smooth * smooth * 192.0f);
          if (width > 0) {
            float* sums = voice.sums.data();
            sums[0] = 0.0f;
            for (int i = 0; i <= size; ++i)
              sums[i + 1] = sums[i] + curve[i];
            for (int i = 0; i <= size; ++i) {
              int from = std::max(0, i - width), to = std::min(size, i + width);
              curve[i] = (sums[to + 1] - sums[from]) / static_cast<float>(to - from + 1);
            }
          }
          float dx = 2.0f / size;
          float* integral = voice.integral.data();
          integral[0] = 0.0f;
          for (int i = 0; i < size; ++i)
            integral[i + 1] = integral[i] + 0.5f * (curve[i] + curve[i + 1]) * dx;
        }

        // The curve at x (in -1 to 1) and its integral from -1.
        static double curveAt(const Voice& voice, double x) {
          double u = std::min(static_cast<double>(kCurveSize), std::max(0.0, (x + 1.0) * 0.5 * kCurveSize));
          int i = std::min(kCurveSize - 1, static_cast<int>(u));
          double f = u - i;
          return voice.curve[static_cast<size_t>(i)] + (voice.curve[static_cast<size_t>(i + 1)] - voice.curve[static_cast<size_t>(i)]) * f;
        }
        static double integralAt(const Voice& voice, double x) {
          double u = std::min(static_cast<double>(kCurveSize), std::max(0.0, (x + 1.0) * 0.5 * kCurveSize));
          int i = std::min(kCurveSize - 1, static_cast<int>(u));
          double f = u - i;
          double a = voice.curve[static_cast<size_t>(i)], b = voice.curve[static_cast<size_t>(i + 1)];
          return voice.integral[static_cast<size_t>(i)] + (2.0 / kCurveSize) * (a * f + (b - a) * f * f * 0.5);
        }
        // Over the whole line: past the ends held, wrapped or folded.
        static double valueAt(const Voice& voice, double x, int overflow) {
          if (x >= -1.0 && x <= 1.0)
            return curveAt(voice, x);
          if (overflow == kHold)
            return curveAt(voice, x < 0.0 ? -1.0 : 1.0);
          if (overflow == kWrap) {
            double k = std::floor((x + 1.0) * 0.5);
            return curveAt(voice, x - 2.0 * k);
          }
          double k = std::floor((x + 1.0) * 0.25);
          double r = x + 1.0 - 4.0 * k;
          return curveAt(voice, r < 2.0 ? r - 1.0 : 3.0 - r);
        }
        static double antiderivative(const Voice& voice, double x, int overflow) {
          double total = voice.integral[kCurveSize];
          if (x >= -1.0 && x <= 1.0)
            return integralAt(voice, x);
          if (overflow == kHold)
            return x < -1.0 ? voice.curve[0] * (x + 1.0) : total + voice.curve[kCurveSize] * (x - 1.0);
          if (overflow == kWrap) {
            double k = std::floor((x + 1.0) * 0.5);
            return k * total + integralAt(voice, x - 2.0 * k);
          }
          double k = std::floor((x + 1.0) * 0.25);
          double r = x + 1.0 - 4.0 * k;
          if (r < 2.0)
            return 2.0 * k * total + integralAt(voice, r - 1.0);
          return (2.0 * k + 2.0) * total - integralAt(voice, 3.0 - r);
        }
        // From x0 to x1: the curve's average over the step (first-order antiderivative
        // anti-aliasing), or its value where the step is too small to divide by.
        static float shaped(const Voice& voice, float x0, float x1, int overflow) {
          double d = static_cast<double>(x1) - x0;
          if (std::abs(d) < 1e-5)
            return static_cast<float>(valueAt(voice, 0.5 * (static_cast<double>(x0) + x1), overflow));
          return static_cast<float>((antiderivative(voice, x1, overflow) - antiderivative(voice, x0, overflow)) / d);
        }

        std::vector<std::unique_ptr<Slot>> slots_;
        float dc_coefficient_ = 0.999f;
        cr::Output live_[kNumLive];
    };

    // ---------------------------------------------------------------- Table Filter
    enum FilterParam { kFiCutoff, kFiFrame, kFiReso, kFiKeytrack, kFiDrive, kFiPhase, kFiMix, kNumFilterParams };
    enum PhaseMode { kMinimum, kLinear, kOriginal };

    // Block and kernel lengths for a rate: a block of 64 samples and a kernel of 1024 at 48 kHz,
    // twice and four times that at the higher rates (so the times stay about the same).
    int filterScale(double rate) { return rate > 100000.0 ? 4 : rate > 50000.0 ? 2 : 1; }

    class TableFilterNode : public TableNode {
      public:
        using TableNode::TableNode;
        enum { kLiveFrame, kLiveCutoff, kNumLive };

        void prepare(const PrepareInfo& info) override {
          Node::prepare(info);
          int scale = filterScale(rate());
          block_ = 64 * scale;
          kernel_ = 1024 * scale;
          partitions_ = kernel_ / block_;
          int block_bits = 7 + (scale == 4 ? 2 : scale == 2 ? 1 : 0);
          block_fft_ = transformOf(block_bits);
          design_fft_ = transformOf(block_bits + 4);
          // Spectra multiplied then inverted come back scaled by forward * round trip; a true
          // spectrum inverted, by round trip / forward.
          Scaling block = scalingOf(block_fft_, 2 * block_), design = scalingOf(design_fft_, 2 * kernel_);
          block_gain_ = 1.0f / (block.forward * block.round_trip);
          design_gain_ = design.forward / design.round_trip;
          design_forward_ = 1.0f / design.forward;
          bins_ = block_ + 1;
          delay_size_ = block_ + kernel_ / 2 + 1;
          scratch_.assign(static_cast<size_t>(4 * block_ + 4), 0.0f);
          old_scratch_.assign(static_cast<size_t>(4 * block_ + 4), 0.0f);
          accumulate_.assign(static_cast<size_t>(bins_), std::complex<float>());
          bins_scratch_.assign(static_cast<size_t>(kernel_ + 1), std::complex<float>());
          design_.assign(static_cast<size_t>(4 * kernel_ + 4), 0.0f);
          magnitude_.assign(static_cast<size_t>(kernel_ + 1), 0.0f);
          taps_.assign(static_cast<size_t>(kernel_), 0.0f);
          slots_.clear();
          slots_.resize(kNumStateSlots);
          for (int s = 0; s < kNumStateSlots; ++s) {
            if (!runs(s))
              continue;
            auto slot = std::make_unique<Slot>();
            for (int lane = 0; lane < 4; ++lane) {
              slot->input[lane].assign(static_cast<size_t>(block_), 0.0f);
              slot->previous[lane].assign(static_cast<size_t>(block_), 0.0f);
              slot->output[lane].assign(static_cast<size_t>(block_), 0.0f);
              slot->spectra[lane].assign(static_cast<size_t>(partitions_ * bins_ * 2), 0.0f);
              slot->delay[lane].assign(static_cast<size_t>(delay_size_), 0.0f);
            }
            for (int v = 0; v < 2; ++v)
              for (int k = 0; k < 2; ++k)
                slot->kernels[v][k].assign(static_cast<size_t>(partitions_ * bins_ * 2), 0.0f);
            slots_[static_cast<size_t>(s)] = std::move(slot);
          }
        }

        int liveOutputs(int, const Output** outputs) override {
          for (int i = 0; i < kNumLive; ++i)
            outputs[i] = &live_[i];
          return kNumLive;
        }

        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          const poly_float* in = audioInput(0)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          Slot* slot = context.slot >= 0 && context.slot < kNumStateSlots ? slots_[static_cast<size_t>(context.slot)].get() : nullptr;
          if (!slot) {
            for (int i = 0; i < n; ++i)
              out[i] = in[i];
            return;
          }
          poly_float notes = poly() && numAudioInputs() > 1 && audioInput(1) != Node::silence() ? audioInput(1)->buffer[0] : poly_float(60.0f);
          poly_float cutoff = value(kFiCutoff), frame = value(kFiFrame), reso = value(kFiReso), keytrack = value(kFiKeytrack);
          poly_float drive_db = value(kFiDrive), mix = value(kFiMix);
          int mode = std::min(2, std::max(0, static_cast<int>(std::lround(value(kFiPhase)[0]))));
          int latency = block_ + (mode == kMinimum ? 0 : kernel_ / 2);

          poly_mask reset = resetMask();
          for (int v = 0; v < 2; ++v)
            if (reset[v * 2] != 0 || !slot->started)
              clearVoice(*slot, v);
          slot->started = true;

          // A new kernel when the response has moved enough (and not too often); the first,
          // or one after a reset, at once.
          int now = generation();
          float hz[2];
          for (int v = 0; v < 2; ++v) {
            int lane = v * 2;
            float note = cutoff[lane] + std::min(1.0f, std::max(0.0f, keytrack[lane])) * (notes[lane] - 60.0f);
            hz[v] = std::min(0.45f * rate(), std::max(5.0f, 440.0f * std::pow(2.0f, (note - 69.0f) / 12.0f)));
            Design& design = slot->design[v];
            float f = std::min(1.0f, std::max(0.0f, frame[lane])), r = std::min(1.0f, std::max(0.0f, reso[lane]));
            bool changed = !design.ready || design.generation != now || design.mode != mode || std::abs(design.frame - f) > 1e-3f ||
                std::abs(design.reso - r) > 1e-3f || std::abs(std::log2(design.hz / hz[v])) > 0.003f;
            design.since += n;
            if (!changed || design.fading)
              continue;
            if (design.ready && design.since < 4 * block_)
              continue;
            bool immediate = !design.ready;
            int into = immediate ? design.current : 1 - design.current;
            table_->markUsed();
            makeKernel(*slot, v, into, table_->getAllActiveData(), hz[v], f, r, mode);
            table_->markUnused();
            design.ready = true;
            design.generation = now;
            design.mode = mode;
            design.frame = f;
            design.reso = r;
            design.hz = hz[v];
            design.since = 0;
            design.fading = !immediate;
          }

          float gain_from[4], gain_to[4], wet[4];
          for (int lane = 0; lane < 4; ++lane) {
            gain_to[lane] = std::pow(10.0f, std::max(0.0f, drive_db[lane]) / 20.0f);
            gain_from[lane] = slot->drive_set ? slot->drive[lane] : gain_to[lane];
            slot->drive[lane] = gain_to[lane];
            wet[lane] = std::min(1.0f, std::max(0.0f, mix[lane]));
          }
          slot->drive_set = true;
          float step = n > 0 ? 1.0f / static_cast<float>(n) : 0.0f;
          for (int i = 0; i < n; ++i) {
            poly_float result = in[i];
            float t = static_cast<float>(i + 1) * step;
            int at = slot->position;
            for (int lane = 0; lane < 4; ++lane) {
              float dry = in[i][lane];
              float g = gain_from[lane] + (gain_to[lane] - gain_from[lane]) * t;
              float x = g > 1.0001f ? std::tanh(g * dry) : dry;
              slot->input[lane][static_cast<size_t>(at)] = x;
              // The dry signal as late as the filtered one, for Mix.
              std::vector<float>& delay = slot->delay[lane];
              delay[static_cast<size_t>(slot->delay_at)] = dry;
              int read = (slot->delay_at - latency + delay_size_ * 2) % delay_size_;
              float late = delay[static_cast<size_t>(read)];
              float filtered = slot->output[lane][static_cast<size_t>(at)];
              // In Minimum the kernel's own delay is part of its sound; in Linear and Original
              // the filtered signal comes `kernel / 2` later: the output queue already holds it.
              result.set(static_cast<size_t>(lane), late + (filtered - late) * wet[lane]);
            }
            slot->delay_at = (slot->delay_at + 1) % delay_size_;
            out[i] = result;
            if (++slot->position == block_) {
              slot->position = 0;
              runBlock(*slot);
            }
          }
          for (int lane = 0; lane < 4; ++lane) {
            live_[kLiveFrame].buffer[0].set(static_cast<size_t>(lane), std::min(1.0f, std::max(0.0f, frame[lane])));
            live_[kLiveCutoff].buffer[0].set(static_cast<size_t>(lane), hz[lane / 2]);
          }
        }

      private:
        struct Design {
            bool ready = false, fading = false;
            int current = 0, generation = -1, mode = -1, since = 0;
            float frame = 0.0f, reso = 0.0f, hz = 1000.0f;
        };
        struct Slot {
            std::vector<float> input[4], previous[4], output[4];
            std::vector<float> spectra[4]; // the input blocks' spectra, newest at `head`
            std::vector<float> delay[4];
            std::vector<float> kernels[2][2]; // per voice: two kernels' partition spectra
            Design design[2];
            int head = 0, position = 0, delay_at = 0;
            float drive[4] = {};
            bool drive_set = false, started = false;
        };

        void clearVoice(Slot& slot, int v) {
          for (int lane = v * 2; lane < v * 2 + 2; ++lane) {
            std::fill(slot.input[lane].begin(), slot.input[lane].end(), 0.0f);
            std::fill(slot.previous[lane].begin(), slot.previous[lane].end(), 0.0f);
            std::fill(slot.output[lane].begin(), slot.output[lane].end(), 0.0f);
            std::fill(slot.spectra[lane].begin(), slot.spectra[lane].end(), 0.0f);
            std::fill(slot.delay[lane].begin(), slot.delay[lane].end(), 0.0f);
          }
          slot.design[v].ready = false;
          slot.design[v].fading = false;
        }

        // One block in, one block out (overlap-save over the kernel's partitions).
        void runBlock(Slot& slot) {
          int m = 2 * block_;
          float* buffer = scratch_.data();
          slot.head = (slot.head + 1) % partitions_;
          for (int lane = 0; lane < 4; ++lane) {
            std::copy(slot.previous[lane].begin(), slot.previous[lane].end(), buffer);
            std::copy(slot.input[lane].begin(), slot.input[lane].end(), buffer + block_);
            std::fill(buffer + m, buffer + 2 * m, 0.0f);
            block_fft_->transformRealForward(buffer);
            float* spectrum = slot.spectra[lane].data() + static_cast<size_t>(slot.head * bins_ * 2);
            unpack(buffer, spectrum, m);
            std::swap(slot.previous[lane], slot.input[lane]);
          }
          float* old_buffer = old_scratch_.data();
          for (int lane = 0; lane < 4; ++lane) {
            Design& design = slot.design[lane / 2];
            std::vector<float>& out = slot.output[lane];
            if (!design.fading) {
              convolve(slot, lane, slot.kernels[lane / 2][design.current], buffer);
              std::copy(buffer + block_, buffer + m, out.begin());
              continue;
            }
            // From the kernel it had into the new one across this block.
            convolve(slot, lane, slot.kernels[lane / 2][1 - design.current], buffer);
            convolve(slot, lane, slot.kernels[lane / 2][design.current], old_buffer);
            for (int i = 0; i < block_; ++i) {
              float w = static_cast<float>(i + 1) / static_cast<float>(block_);
              out[static_cast<size_t>(i)] = old_buffer[block_ + i] + (buffer[block_ + i] - old_buffer[block_ + i]) * w;
            }
          }
          for (Design& design : slot.design)
            if (design.fading) {
              design.current = 1 - design.current;
              design.fading = false;
            }
        }

        // The sum over partitions of input spectra times kernel spectra, back to time: the
        // block's output in buffer[block .. 2 block).
        void convolve(const Slot& slot, int lane, const std::vector<float>& kernel, float* buffer) {
          int m = 2 * block_;
          std::fill(buffer, buffer + 2 * m, 0.0f);
          std::vector<std::complex<float>>& sum = accumulate_;
          if (static_cast<int>(sum.size()) < bins_)
            return; // (sized in prepare)
          std::fill(sum.begin(), sum.begin() + bins_, std::complex<float>());
          const float* spectra = slot.spectra[lane].data();
          for (int p = 0; p < partitions_; ++p) {
            int block = ((slot.head - p) % partitions_ + partitions_) % partitions_;
            const float* x = spectra + static_cast<size_t>(block * bins_ * 2);
            const float* h = kernel.data() + static_cast<size_t>(p * bins_ * 2);
            for (int k = 0; k < bins_; ++k) {
              float xr = x[2 * k], xi = x[2 * k + 1], hr = h[2 * k], hi = h[2 * k + 1];
              sum[static_cast<size_t>(k)] += std::complex<float>(xr * hr - xi * hi, xr * hi + xi * hr);
            }
          }
          pack(sum.data(), buffer, m);
          block_fft_->transformRealInverse(buffer);
          for (int i = block_; i < m; ++i)
            buffer[i] *= block_gain_;
        }

        // The transform's packing (Nyquist at data[size], data[1] zero) to and from bins 0..size/2.
        static void unpack(const float* data, float* bins, int size) {
          int half = size / 2;
          bins[0] = data[0];
          bins[1] = 0.0f;
          for (int k = 1; k < half; ++k) {
            bins[2 * k] = data[2 * k];
            bins[2 * k + 1] = data[2 * k + 1];
          }
          bins[2 * half] = data[size];
          bins[2 * half + 1] = 0.0f;
        }
        static void pack(const std::complex<float>* bins, float* data, int size) {
          int half = size / 2;
          data[0] = bins[0].real();
          data[1] = 0.0f;
          for (int k = 1; k < half; ++k) {
            data[2 * k] = bins[k].real();
            data[2 * k + 1] = bins[k].imag();
          }
          data[size] = bins[half].real();
          data[size + 1] = 0.0f;
        }

        // The response for voice `v` from the table, made a kernel, its partitions' spectra
        // written to kernel set `into`.
        void makeKernel(Slot& slot, int v, int into, const Wavetable::WavetableData* data, float hz, float frame, float reso, int mode) {
          int design_size = 2 * kernel_;
          int half = kernel_; // design bins 0..half
          float* magnitude = magnitude_.data();
          int frames = data ? std::max(1, data->num_frames) : 0;
          constexpr int kTop = Wavetable::kNumHarmonics - 1;
          float position = frame * static_cast<float>(std::max(0, frames - 1));
          int first = std::min(std::max(0, frames - 1), static_cast<int>(position));
          int second = std::min(std::max(0, frames - 1), first + 1);
          float t = position - static_cast<float>(first);
          auto level = [&](int frame_index, int harmonic) {
            const float* amplitudes = reinterpret_cast<const float*>(data->frequency_amplitudes[frame_index]);
            return amplitudes[2 * std::min(kTop, std::max(1, harmonic))];
          };
          auto at = [&](int harmonic) { return level(first, harmonic) + (level(second, harmonic) - level(first, harmonic)) * t; };
          float bin_hz = rate() / static_cast<float>(design_size);
          float per_bin = 24.0f * bin_hz / hz; // harmonics a design bin spans
          float peak = 0.0f;
          for (int k = 0; k <= half; ++k) {
            float value = 1.0f;
            if (frames > 0 && data->frequency_amplitudes) {
              float h = 24.0f * static_cast<float>(k) * bin_hz / hz;
              if (per_bin > 1.5f) {
                // Several harmonics in this bin: their power, averaged.
                int from = std::max(1, static_cast<int>(std::ceil(h - 0.5f * per_bin)));
                int to = std::min(kTop, static_cast<int>(std::floor(h + 0.5f * per_bin)));
                double power = 0.0;
                int count = 0;
                for (int harmonic = from; harmonic <= to; ++harmonic, ++count) {
                  float a = at(harmonic);
                  power += static_cast<double>(a) * a;
                }
                value = count > 0 ? static_cast<float>(std::sqrt(power / count)) : at(std::min(kTop, std::max(1, static_cast<int>(h))));
              }
              else {
                float hh = std::min(static_cast<float>(kTop), std::max(1.0f, h));
                int below = static_cast<int>(hh);
                float f = hh - static_cast<float>(below);
                value = at(below) + (at(std::min(kTop, below + 1)) - at(below)) * f;
              }
            }
            magnitude[k] = std::max(0.0f, value);
            peak = std::max(peak, magnitude[k]);
          }
          float sharpen = 1.0f + 4.0f * reso;
          for (int k = 0; k <= half; ++k) {
            float m = peak > 1e-12f ? magnitude[k] / peak : 1.0f;
            magnitude[k] = std::pow(std::max(m, 1e-6f), sharpen);
          }

          float* work = design_.data();
          std::fill(design_.begin(), design_.end(), 0.0f);
          float* taps = taps_.data();
          if (mode == kMinimum) {
            // The real cepstrum of the log magnitude, folded onto positive time, back to a
            // spectrum and exponentiated: the minimum-phase response with that magnitude.
            std::vector<std::complex<float>>& bins = bins_scratch_;
            for (int k = 0; k <= half; ++k)
              bins[static_cast<size_t>(k)] = std::complex<float>(std::log(magnitude[k]), 0.0f);
            pack(bins.data(), work, design_size);
            design_fft_->transformRealInverse(work);
            for (int i = 0; i < design_size; ++i)
              work[i] *= design_gain_;
            for (int i = 1; i < half; ++i)
              work[i] *= 2.0f;
            for (int i = half + 1; i < design_size; ++i)
              work[i] = 0.0f;
            std::fill(work + design_size, work + 2 * design_size, 0.0f);
            design_fft_->transformRealForward(work);
            unpackComplex(work, bins.data(), design_size);
            for (int k = 0; k <= half; ++k)
              bins[static_cast<size_t>(k)] = std::exp(bins[static_cast<size_t>(k)] * design_forward_);
            std::fill(design_.begin(), design_.end(), 0.0f);
            pack(bins.data(), work, design_size);
            design_fft_->transformRealInverse(work);
            int fade = kernel_ / 4;
            for (int i = 0; i < kernel_; ++i) {
              float w = 1.0f;
              if (i >= kernel_ - fade) {
                float u = static_cast<float>(i - (kernel_ - fade)) / static_cast<float>(fade);
                w = 0.5f + 0.5f * std::cos(static_cast<float>(kPi) * u);
              }
              taps[i] = work[i] * design_gain_ * w;
            }
          }
          else {
            // Linear: the magnitude delayed by half the kernel; Original: with the frame's own
            // phase at each harmonic as well.
            std::vector<std::complex<float>>& bins = bins_scratch_;
            for (int k = 0; k <= half; ++k) {
              float angle = -static_cast<float>(kPi) * static_cast<float>(k) * static_cast<float>(kernel_) / static_cast<float>(design_size);
              if (mode == kOriginal && frames > 0 && data->phases) {
                int harmonic = std::min(kTop, std::max(1, static_cast<int>(std::lround(24.0f * static_cast<float>(k) * bin_hz / hz))));
                angle += reinterpret_cast<const float*>(data->phases[first])[2 * harmonic];
              }
              bins[static_cast<size_t>(k)] = std::polar(magnitude[k], angle);
            }
            pack(bins.data(), work, design_size);
            design_fft_->transformRealInverse(work);
            for (int i = 0; i < kernel_; ++i) {
              float w = 0.5f - 0.5f * std::cos(2.0f * static_cast<float>(kPi) * (static_cast<float>(i) + 0.5f) / static_cast<float>(kernel_));
              taps[i] = work[i] * design_gain_ * w;
            }
          }

          // Partitions of the kernel, each to its spectrum.
          std::vector<float>& kernel = slot.kernels[v][into];
          int m = 2 * block_;
          float* buffer = scratch_.data();
          for (int p = 0; p < partitions_; ++p) {
            std::fill(buffer, buffer + 2 * m, 0.0f);
            std::copy(taps + p * block_, taps + (p + 1) * block_, buffer);
            block_fft_->transformRealForward(buffer);
            unpack(buffer, kernel.data() + static_cast<size_t>(p * bins_ * 2), m);
          }
        }

        static void unpackComplex(const float* data, std::complex<float>* bins, int size) {
          int half = size / 2;
          bins[0] = std::complex<float>(data[0], 0.0f);
          for (int k = 1; k < half; ++k)
            bins[k] = std::complex<float>(data[2 * k], data[2 * k + 1]);
          bins[half] = std::complex<float>(data[size], 0.0f);
        }

      private:
        int block_ = 64, kernel_ = 1024, partitions_ = 16, bins_ = 65, delay_size_ = 1;
        FourierTransform* block_fft_ = nullptr;
        FourierTransform* design_fft_ = nullptr;
        float block_gain_ = 1.0f, design_gain_ = 1.0f, design_forward_ = 1.0f;
        std::vector<float> scratch_, old_scratch_, design_, magnitude_, taps_;
        std::vector<std::complex<float>> accumulate_, bins_scratch_;
        std::vector<std::unique_ptr<Slot>> slots_;
        cr::Output live_[kNumLive];
    };

    const std::vector<Control>& shaperControls() {
      static const std::vector<Control> controls = {
        { "drive", "Drive", -12.0f, 36.0f, 0.0f, 1.0f, " dB" },
        { "frame", "Frame", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
        { "bias", "Bias", -1.0f, 1.0f, 0.0f, 100.0f, "%" },
        { "smooth", "Smooth", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
        { "phase", "Phase", -0.5f, 0.5f, 0.0f, 360.0f, "°" },
        { "overflow", "Overflow", 0.0f, 2.0f, 0.0f, 1.0f, "", { "Hold", "Wrap", "Fold" } },
        { "dc", "DC Filter", 0.0f, 1.0f, 1.0f, 1.0f, "", { "Off", "On" } },
        { "quality", "Quality", 0.0f, 1.0f, 0.0f, 1.0f, "", { "Standard", "HQ" } },
        { "mix", "Mix", 0.0f, 1.0f, 1.0f, 100.0f, "%" },
      };
      return controls;
    }
    const std::vector<Control>& filterControls() {
      static const std::vector<Control> controls = {
        { "cutoff", "Cutoff", 8.0f, 136.0f, 83.21f, 1.0f, " semitones" },
        { "frame", "Frame", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
        { "reso", "Reso", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
        { "keytrack", "Key Trk", 0.0f, 1.0f, 0.0f, 100.0f, "%" },
        { "drive", "Drive", 0.0f, 24.0f, 0.0f, 1.0f, " dB" },
        { "phase", "Phase", 0.0f, 2.0f, 0.0f, 1.0f, "", { "Minimum", "Linear", "Original" } },
        { "mix", "Mix", 0.0f, 1.0f, 1.0f, 100.0f, "%" },
      };
      return controls;
    }

    std::unique_ptr<Node> createFilter(const NodeType& type, std::string id) {
      auto node = std::make_unique<TableFilterNode>(type, std::move(id));
      return node;
    }
  } // namespace

  const NodeType& tableShaperType(Polyphony polyphony) {
    static const NodeType poly = { "insert.tableshaper", Polyphony::kPoly, specs(shaperControls()), 1, 1, 0, kNoFlags, &create<TableShaperNode> };
    static const NodeType mono = { "fx.tableshaper", Polyphony::kMono, specs(shaperControls()), 1, 1, 0, kNoFlags, &create<TableShaperNode> };
    return polyphony == Polyphony::kPoly ? poly : mono;
  }

  const NodeType& tableFilterType(Polyphony polyphony) {
    static const NodeType poly = { "insert.tablefilter", Polyphony::kPoly, specs(filterControls()), 2, 1, 0, kNoFlags, &createFilter };
    static const NodeType mono = { "fx.tablefilter", Polyphony::kMono, specs(filterControls()), 1, 1, 0, kNoFlags, &createFilter };
    return polyphony == Polyphony::kPoly ? poly : mono;
  }

  Wavetable* nodeEffectTable(Node& node) {
    auto* holder = dynamic_cast<TableNode*>(&node);
    return holder ? holder->table() : nullptr;
  }

  void effectTableChanged(Node& node) {
    if (auto* holder = dynamic_cast<TableNode*>(&node))
      holder->tableChanged();
  }

  int tableFilterLatencySamples(float phase_choice, double rate) {
    int scale = filterScale(rate);
    int mode = std::min(2, std::max(0, static_cast<int>(std::lround(phase_choice))));
    return 64 * scale + (mode == kMinimum ? 0 : 512 * scale);
  }
} // namespace modulith::graph
