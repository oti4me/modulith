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
} // namespace modulith::graph
