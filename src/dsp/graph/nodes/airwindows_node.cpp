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


// The Airwindows effect: one of the effects in third_party/airwindows (Chris Johnson's, MIT),
// chosen by a parameter, with its own controls on ten generic parameters. The effects keep
// the numbers Surge XT gave them, so a patch from either synth names the same effect.

#include "node_library.h"

#include "airwindows/AirWinBaseClass.h"
#include "synth_parameters.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace modulith::graph {
  namespace {
    constexpr int kControls = kAirwindowsControls;

    enum AirwindowsParam {
      kAlgorithm,
      kMix,
      kFirstControl
    };

    // Read once, off the audio thread.
    const std::vector<AirWinBaseClass::Registration>& registry() {
      static const std::vector<AirWinBaseClass::Registration> all = AirWinBaseClass::pluginRegistry();
      return all;
    }

    std::vector<AirwindowsInfo> readAlgorithms() {
      std::vector<AirwindowsInfo> result;
      for (const AirWinBaseClass::Registration& entry : registry()) {
        AirwindowsInfo info;
        info.name = entry.name;
        info.group = entry.groupName;
        info.order = entry.displayOrder;
        std::unique_ptr<AirWinBaseClass> effect = entry.create(entry.id, 48000.0, 2);
        int count = std::min(effect->paramCount, kControls);
        for (int i = 0; i < count; ++i) {
          char text[256] = {};
          effect->getParameterName(i, text);
          info.params.emplace_back(text);
          info.defaults.push_back(effect->getParameter(i));
        }
        result.push_back(std::move(info));
      }
      return result;
    }

    const std::vector<ParamSpec>& airwindowsParams() {
      static const std::vector<std::string> names = [] {
        std::vector<std::string> all;
        for (const AirwindowsInfo& info : airwindowsAlgorithms())
          all.push_back(info.name);
        return all;
      }();
      static const std::vector<ValueDetails> details = [] {
        std::vector<ValueDetails> all(kFirstControl + kControls);
        static const std::string control_names[kControls] = { "control_1", "control_2", "control_3", "control_4",
                                                              "control_5", "control_6", "control_7", "control_8",
                                                              "control_9", "control_10" };
        static const std::string control_labels[kControls] = { "Control 1", "Control 2", "Control 3", "Control 4",
                                                               "Control 5", "Control 6", "Control 7", "Control 8",
                                                               "Control 9", "Control 10" };
        auto fill = [](ValueDetails& d, const std::string& name, float min, float max, float value, const std::string& label) {
          d.name = name;
          d.min = min;
          d.max = max;
          d.default_value = value;
          d.display_multiply = 100.0f;
          d.value_scale = ValueDetails::kLinear;
          d.display_units = "%";
          d.display_name = label;
        };
        static const std::string algorithm_name = "algorithm", algorithm_label = "Effect", mix_name = "mix", mix_label = "Mix";
        fill(all[kAlgorithm], algorithm_name, 0.0f, static_cast<float>(names.size() - 1),
             static_cast<float>(kAirwindowsDefault), algorithm_label);
        all[kAlgorithm].value_scale = ValueDetails::kIndexed;
        all[kAlgorithm].display_multiply = 1.0f;
        all[kAlgorithm].display_units = "";
        all[kAlgorithm].string_lookup = names.data();
        fill(all[kMix], mix_name, 0.0f, 1.0f, 1.0f, mix_label);
        for (int i = 0; i < kControls; ++i)
          fill(all[kFirstControl + i], control_names[i], 0.0f, 1.0f, 0.5f, control_labels[i]);
        return all;
      }();
      static const std::vector<ParamSpec> params = [] {
        std::vector<ParamSpec> all;
        for (const ValueDetails& d : details) {
          ParamSpec spec;
          spec.name = d.name;
          spec.min = d.min;
          spec.max = d.max;
          spec.default_value = d.default_value;
          spec.rate = ParamRate::kControl;
          spec.smooth = false;
          spec.details = &d;
          all.push_back(spec);
        }
        return all;
      }();
      return params;
    }

    class AirwindowsNode : public Node {
      public:
        using Node::Node;

        // Every effect is made here, off the audio thread, so choosing another one while
        // playing allocates nothing.
        void prepare(const PrepareInfo& info) override {
          Node::prepare(info);
          double rate = static_cast<double>(info.sample_rate) * info.oversample;
          effects_.clear();
          for (const AirWinBaseClass::Registration& entry : registry())
            effects_.push_back(entry.create(entry.id, rate, 2));
          sent_.assign(effects_.size(), {});
          for (auto& values : sent_)
            values.fill(-1.0f);
          for (auto& channel : in_)
            channel.assign(kMaxBlockSamples, 0.0f);
          for (auto& channel : out_)
            channel.assign(kMaxBlockSamples, 0.0f);
        }

        void process(const ProcessContext& context) override {
          int n = std::min(context.num_samples, kMaxBlockSamples);
          const poly_float* in = audioInput(0)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          int count = static_cast<int>(effects_.size());
          int index = static_cast<int>(std::lround(param(kAlgorithm).output()->buffer[0][0]));
          if (count == 0 || index < 0 || index >= count) {
            for (int i = 0; i < n; ++i)
              out[i] = in[i];
            return;
          }
          AirWinBaseClass& effect = *effects_[static_cast<size_t>(index)];
          std::array<float, kControls>& sent = sent_[static_cast<size_t>(index)];
          int controls = std::min(effect.paramCount, kControls);
          for (int i = 0; i < controls; ++i) {
            float value = std::min(1.0f, std::max(0.0f, param(kFirstControl + i).output()->buffer[0][0]));
            if (value != sent[static_cast<size_t>(i)]) {
              effect.setParameter(i, value);
              sent[static_cast<size_t>(i)] = value;
            }
          }
          // A few of the effects need a signal that never falls to a denormal.
          float floor = effect.denormBeforeProcess ? 1e-15f : 0.0f;
          for (int i = 0; i < n; ++i) {
            in_[0][static_cast<size_t>(i)] = in[i][0] + floor;
            in_[1][static_cast<size_t>(i)] = in[i][1] + floor;
          }
          float* ins[2] = { in_[0].data(), in_[1].data() };
          float* outs[2] = { out_[0].data(), out_[1].data() };
          effect.processReplacing(ins, outs, n);
          float mix = std::min(1.0f, std::max(0.0f, param(kMix).output()->buffer[0][0]));
          for (int i = 0; i < n; ++i) {
            float left = out_[0][static_cast<size_t>(i)], right = out_[1][static_cast<size_t>(i)];
            // An effect that misbehaves must not take the lane with it.
            if (!std::isfinite(left) || !std::isfinite(right))
              left = right = 0.0f;
            poly_float wet(left, right, left, right);
            out[i] = in[i] + (wet - in[i]) * mix;
            // What went in and what the effect made of it, for the editor's display.
            int at = (tap_at_.load(std::memory_order_relaxed) + 1) & (kTap - 1);
            tap_[0][static_cast<size_t>(at)].store(in[i][0], std::memory_order_relaxed);
            tap_[1][static_cast<size_t>(at)].store(in[i][1], std::memory_order_relaxed);
            tap_[2][static_cast<size_t>(at)].store(left, std::memory_order_relaxed);
            tap_[3][static_cast<size_t>(at)].store(right, std::memory_order_relaxed);
            tap_at_.store(at, std::memory_order_release);
          }
        }

        // The newest `count` samples (oldest first): input left and right, effect left and right.
        void readTap(int count, float* const* into) const {
          count = std::min(count, kTap);
          int newest = tap_at_.load(std::memory_order_acquire);
          for (int i = 0; i < count; ++i) {
            int at = (newest - count + 1 + i + kTap) & (kTap - 1);
            for (int c = 0; c < 4; ++c)
              into[c][i] = tap_[c][static_cast<size_t>(at)].load(std::memory_order_relaxed);
          }
        }
        static constexpr int kTap = 4096;

      private:
        std::array<std::array<std::atomic<float>, kTap>, 4> tap_ = {};
        std::atomic<int> tap_at_{ 0 };
        std::vector<std::unique_ptr<AirWinBaseClass>> effects_;
        std::vector<std::array<float, kControls>> sent_; // what each effect was last told
        std::array<std::vector<float>, 2> in_, out_;
    };

    std::unique_ptr<Node> createAirwindows(const NodeType& type, std::string id) {
      return std::make_unique<AirwindowsNode>(type, std::move(id));
    }
  } // namespace

  const std::vector<AirwindowsInfo>& airwindowsAlgorithms() {
    static const std::vector<AirwindowsInfo> all = readAlgorithms();
    return all;
  }

  std::string airwindowsDisplay(int algorithm, int control, float value) {
    // One of each effect, used only to ask how it shows a value (never processed).
    static std::vector<std::unique_ptr<AirWinBaseClass>> probes = [] {
      std::vector<std::unique_ptr<AirWinBaseClass>> all;
      for (const AirWinBaseClass::Registration& entry : registry())
        all.push_back(entry.create(entry.id, 48000.0, 2));
      return all;
    }();
    if (algorithm < 0 || algorithm >= static_cast<int>(probes.size()) || control < 0 ||
        control >= probes[static_cast<size_t>(algorithm)]->paramCount)
      return {};
    AirWinBaseClass& probe = *probes[static_cast<size_t>(algorithm)];
    char text[256] = {}, unit[256] = {};
    probe.getParameterDisplay(control, text, value, true);
    probe.getParameterLabel(control, unit);
    std::string result(text);
    if (unit[0] != 0)
      result += std::string(" ") + unit;
    return result;
  }

  bool airwindowsTap(Node& node, int count, float* const* into) {
    auto* effect = dynamic_cast<AirwindowsNode*>(&node);
    if (!effect)
      return false;
    effect->readTap(count, into);
    return true;
  }

  const NodeType& airwindowsType() {
    static const NodeType type = { "fx.airwindows", Polyphony::kMono, airwindowsParams(), 1, 1, 0, kNoFlags,
                                   &createAirwindows };
    return type;
  }
} // namespace modulith::graph
