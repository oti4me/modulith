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

// Mixing: gain, pan (balance) and mute, per voice (the end of a generator chain) or mono
// (a lane fader).

#include "node_library.h"

#include "synth_constants.h"
#include "synth_parameters.h"
#include "utils.h"

#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace modulith::graph {
  namespace {
    const ValueDetails kGainDetails = { "gain", 0,  0.0f,   2.0f,   1.0f, 0.0f, 1.0f, ValueDetails::kLinear,
                                        false,  "", "Gain", nullptr };
    const ValueDetails kPanDetails = { "pan", 0,   -1.0f, 1.0f,   0.0f, 0.0f, 100.0f, ValueDetails::kLinear,
                                       false, "%", "Pan", nullptr };
    const ValueDetails kMuteDetails = { "mute", 0,  0.0f,   1.0f,   0.0f, 0.0f, 1.0f, ValueDetails::kIndexed,
                                        false,  "", "Mute", nullptr };

    enum GainParam {
      kGain,
      kPan,
      kMute
    };

    const std::vector<ParamSpec>& gainParams() {
      static const std::vector<ParamSpec> params = [] {
        std::vector<ParamSpec> specs(3);
        specs[kGain] = { "gain", 0.0f, 2.0f, 1.0f, ParamRate::kAudio, true };
        specs[kGain].details = &kGainDetails;
        specs[kPan] = { "pan", -1.0f, 1.0f, 0.0f, ParamRate::kControl, false };
        specs[kPan].details = &kPanDetails;
        specs[kMute] = { "mute", 0.0f, 1.0f, 0.0f, ParamRate::kControl, false };
        specs[kMute].details = &kMuteDetails;
        return specs;
      }();
      return params;
    }

    class GainNode : public Node {
      public:
        using Node::Node;

        void process(const ProcessContext& context) override {
          int slot = context.slot;
          int n = context.num_samples;
          poly_float pan = utils::clamp(param(kPan).output()->buffer[0], -1.0f, 1.0f);
          poly_float left = utils::clamp(poly_float(1.0f) - pan, 0.0f, 1.0f);
          poly_float right = utils::clamp(pan + 1.0f, 0.0f, 1.0f);
          poly_float balance = utils::maskLoad(left, right, constants::kRightMask);
          poly_float mute = param(kMute).output()->buffer[0];
          poly_float target =
              balance * utils::maskLoad(poly_float(1.0f), poly_float(0.0f), poly_float::greaterThan(mute, 0.5f));

          poly_mask reset = poly() ? prepareInfo().voice->resetMask() : poly_mask(0);
          poly_float current = utils::maskLoad(last_[slot], target, reset);
          last_[slot] = target;
          poly_float delta = (target - current) * (1.0f / n);

          const poly_float* in = audioInput(0)->buffer;
          const poly_float* gain = param(kGain).output()->buffer;
          poly_float* out = audioOutput(0)->buffer;
          for (int i = 0; i < n; ++i) {
            current += delta;
            out[i] = in[i] * gain[i] * current;
          }
        }

      private:
        std::array<poly_float, kNumStateSlots> last_ = {};
    };

    std::unique_ptr<Node> createGain(const NodeType& type, std::string id) {
      auto node = std::make_unique<GainNode>(type, std::move(id));
      return node;
    }
    // Sums up to kSumInputs per-voice signals (a chain's sources).
    constexpr int kSumInputs = 8;

    class SumNode : public Node {
      public:
        using Node::Node;

        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          poly_float* out = audioOutput(0)->buffer;
          bool first = true;
          for (int input = 0; input < kSumInputs; ++input) {
            const Output* source = audioInput(input);
            if (source == Node::silence())
              continue;
            const poly_float* in = source->buffer;
            if (first) {
              utils::copyBuffer(out, in, n);
              first = false;
            }
            else {
              for (int i = 0; i < n; ++i)
                out[i] += in[i];
            }
          }
          if (first)
            utils::zeroBuffer(out, n);
        }
    };

    std::unique_ptr<Node> createSum(const NodeType& type, std::string id) {
      return std::make_unique<SumNode>(type, std::move(id));
    }

    // ---------------------------------------------------------------- the effect plugin's ends
    // fx.input: the audio coming into the plugin (Modulith FX), through a gain. Live outputs:
    // its peaks over the last block (left in lane 0, right in lane 1).
    const ValueDetails kInputGainDetails = { "gain", 0, -24.0f, 24.0f, 0.0f, 0.0f, 1.0f, ValueDetails::kLinear,
                                             false, " dB", "Input", nullptr };
    class PluginInputNode : public Node {
      public:
        using Node::Node;
        int liveOutputs(int, const Output** outputs) override {
          outputs[0] = &peak_;
          return 1;
        }
        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          poly_float* out = audioOutput(0)->buffer;
          const Output* in = prepareInfo().audio_input;
          float target = std::pow(10.0f, param(0).output()->buffer[0][0] / 20.0f);
          float from = started_ ? gain_ : target;
          started_ = true;
          gain_ = target;
          float peak_l = 0.0f, peak_r = 0.0f;
          for (int i = 0; i < n; ++i) {
            float g = from + (target - from) * static_cast<float>(i + 1) / static_cast<float>(n);
            poly_float x = in ? in->buffer[i] * g : poly_float(0.0f);
            out[i] = x;
            peak_l = std::max(peak_l, std::abs(x[0]));
            peak_r = std::max(peak_r, std::abs(x[1]));
          }
          peak_.buffer[0] = poly_float(peak_l, peak_r, peak_l, peak_r);
        }

      private:
        float gain_ = 1.0f;
        bool started_ = false;
        cr::Output peak_;
    };

    // fx.mix: the lanes' output (audio input 0) and the plugin's input (input 1, the dry
    // signal, delayed by what the lanes delay it) blended by Mix.
    const ValueDetails kMixDetails = { "mix", 0, 0.0f, 1.0f, 1.0f, 0.0f, 100.0f, ValueDetails::kLinear,
                                       false, "%", "Mix", nullptr };
    constexpr int kMixDelaySize = 1 << 16;
    class MixNode : public Node {
      public:
        using Node::Node;
        void prepare(const PrepareInfo& info) override {
          Node::prepare(info);
          dry_.assign(kMixDelaySize, poly_float(0.0f));
          at_ = 0;
        }
        void setDelay(int samples) { delay_.store(std::min(kMixDelaySize - 1, std::max(0, samples)), std::memory_order_relaxed); }
        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          const poly_float* wet = audioInput(0)->buffer;
          const poly_float* dry = audioInput(1)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          float target = std::min(1.0f, std::max(0.0f, param(0).output()->buffer[0][0]));
          float from = started_ ? mix_ : target;
          started_ = true;
          mix_ = target;
          int delay = delay_.load(std::memory_order_relaxed);
          if (dry_.empty()) {
            for (int i = 0; i < n; ++i)
              out[i] = wet[i];
            return;
          }
          for (int i = 0; i < n; ++i) {
            dry_[static_cast<size_t>(at_)] = dry[i];
            poly_float late = dry_[static_cast<size_t>((at_ - delay + kMixDelaySize) & (kMixDelaySize - 1))];
            at_ = (at_ + 1) & (kMixDelaySize - 1);
            float m = from + (target - from) * static_cast<float>(i + 1) / static_cast<float>(n);
            out[i] = late + (wet[i] - late) * m;
          }
        }

      private:
        std::vector<poly_float> dry_;
        int at_ = 0;
        std::atomic<int> delay_{ 0 };
        float mix_ = 1.0f;
        bool started_ = false;
    };

    const std::vector<ParamSpec>& singleParam(const ValueDetails& details) {
      static std::vector<std::vector<ParamSpec>> all; // (two, made once each)
      ParamSpec spec;
      spec.name = details.name;
      spec.min = details.min;
      spec.max = details.max;
      spec.default_value = details.default_value;
      spec.rate = ParamRate::kControl;
      spec.details = &details;
      all.reserve(4);
      all.push_back({ spec });
      return all.back();
    }

    template <typename T>
    std::unique_ptr<Node> createPlain(const NodeType& type, std::string id) {
      return std::make_unique<T>(type, std::move(id));
    }
  } // namespace

  const NodeType& sumType() {
    static const NodeType type = { "mix.sum", Polyphony::kPoly, {}, kSumInputs, 1, 0, kNoFlags, &createSum };
    return type;
  }

  const NodeType& gainType(Polyphony polyphony) {
    static const NodeType poly = { "mix.gain", Polyphony::kPoly, gainParams(), 1, 1, 0, kNoFlags, &createGain };
    static const NodeType mono = { "fx.gain", Polyphony::kMono, gainParams(), 1, 1, 0, kNoFlags, &createGain };
    return polyphony == Polyphony::kPoly ? poly : mono;
  }

  const NodeType& pluginInputType() {
    static const std::vector<ParamSpec>& params = singleParam(kInputGainDetails);
    static const NodeType type = { "fx.input", Polyphony::kMono, params, 0, 1, 0, kNoFlags, &createPlain<PluginInputNode> };
    return type;
  }

  const NodeType& dryWetType() {
    static const std::vector<ParamSpec>& params = singleParam(kMixDetails);
    static const NodeType type = { "fx.mix", Polyphony::kMono, params, 2, 1, 0, kNoFlags, &createPlain<MixNode> };
    return type;
  }

  void setDryDelay(Node& node, int samples) {
    if (auto* mix = dynamic_cast<MixNode*>(&node))
      mix->setDelay(samples);
  }
} // namespace modulith::graph
