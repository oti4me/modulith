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

#include "graph_test_nodes.h"

#include "poly_utils.h"
#include "voice_allocator.h"

namespace modulith::graph::test {
  namespace {
    class CountingNode : public Node {
      public:
        using Node::Node;
        long long processed = 0;
    };

    const ParamSpec kToneParams[] = { { "level", 0.0f, 1.0f, 0.0f, ParamRate::kAudio } };
    const ParamSpec kGainParams[] = { { "gain", 0.0f, 1.0f, 1.0f, ParamRate::kAudio } };
    const ParamSpec kValueParams[] = { { "value", 0.0f, 1.0f, 0.0f, ParamRate::kControl } };
    const ParamSpec kEnvelopeParams[] = { { "release", 0.0f, 100000.0f, 0.0f, ParamRate::kControl } };

    class ToneNode : public CountingNode {
      public:
        using CountingNode::CountingNode;
        void process(const ProcessContext& context) override {
          processed += context.num_samples;
          const poly_float* level = param(0).output()->buffer;
          poly_float* out = audioOutput(0)->buffer;
          for (int i = 0; i < context.num_samples; ++i)
            out[i] = level[i];
        }
    };

    class GainNode : public CountingNode {
      public:
        using CountingNode::CountingNode;
        void process(const ProcessContext& context) override {
          processed += context.num_samples;
          const poly_float* gain = param(0).output()->buffer;
          const poly_float* in = audioInput(0)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          for (int i = 0; i < context.num_samples; ++i)
            out[i] = in[i] * gain[i];
        }
    };

    class ValueNode : public CountingNode {
      public:
        using CountingNode::CountingNode;
        void process(const ProcessContext& context) override {
          processed += context.num_samples;
          value_.buffer[0] = param(0).output()->buffer[0];
        }
        const Output* modOutput(int index) const override { return &value_; }

      private:
        cr::Output value_;
    };

    class NoteNode : public CountingNode {
      public:
        using CountingNode::CountingNode;
        void process(const ProcessContext& context) override {
          processed += context.num_samples;
          value_.buffer[0] = prepareInfo().voice->note.trigger_value * (1.0f / 128.0f);
        }
        const Output* modOutput(int index) const override { return &value_; }

      private:
        cr::Output value_;
    };

    class EnvelopeNode : public CountingNode {
      public:
        using CountingNode::CountingNode;

        void process(const ProcessContext& context) override {
          processed += context.num_samples;
          const VoiceSignals& voice = *prepareInfo().voice;
          int pair = context.slot;
          poly_mask on = voice.voice_event.trigger_mask & poly_float::equal(voice.voice_event.trigger_value, kVoiceOn);
          poly_mask off =
              voice.voice_event.trigger_mask & poly_float::equal(voice.voice_event.trigger_value, kVoiceOff);
          mono_float release = param(0).output()->buffer[0][0];
          for (int lane = 0; lane < poly_float::kSize; ++lane) {
            if (on[lane]) {
              held_[pair][lane] = true;
              remaining_[pair][lane] = release;
            }
            else if (off[lane])
              held_[pair][lane] = false;
            else if (!held_[pair][lane])
              remaining_[pair][lane] = std::max(0.0f, remaining_[pair][lane] - context.num_samples);
          }
          poly_float value = 0.0f;
          for (int lane = 0; lane < poly_float::kSize; ++lane)
            value.set(lane, (held_[pair][lane] || remaining_[pair][lane] > 0.0f) ? 1.0f : 0.0f);
          value_.buffer[0] = value;
          active_[pair] = poly_float::equal(value, 1.0f);
        }

        const Output* modOutput(int index) const override { return &value_; }
        poly_mask activeMask(int pair) const override { return active_[pair]; }

      private:
        cr::Output value_;
        bool held_[kNumStateSlots][poly_float::kSize] = {};
        mono_float remaining_[kNumStateSlots][poly_float::kSize] = {};
        poly_mask active_[kNumStateSlots] = {};
    };

    template <typename T>
    std::unique_ptr<Node> create(const NodeType& type, std::string id) {
      return std::make_unique<T>(type, std::move(id));
    }
  } // namespace

  const NodeType kTone = { "test.tone", Polyphony::kPoly, kToneParams, 0, 1, 0, kNoFlags, &create<ToneNode> };
  const NodeType kPolyGain = { "test.gain", Polyphony::kPoly, kGainParams, 1, 1, 0, kNoFlags, &create<GainNode> };
  const NodeType kMonoGain = { "test.mono_gain", Polyphony::kMono, kGainParams, 1, 1, 0, kNoFlags, &create<GainNode> };
  const NodeType kGlobalValue = { "test.global_value", Polyphony::kMono, kValueParams, 0, 0, 1, kNoFlags,
                                  &create<ValueNode> };
  const NodeType kVoiceValue = { "test.voice_value", Polyphony::kPoly,  kValueParams, 0, 0, 1,
                                 kNoFlags,           &create<ValueNode> };
  const NodeType kNoteValue = { "test.note", Polyphony::kPoly, {}, 0, 0, 1, kNoFlags, &create<NoteNode> };
  const NodeType kTestEnvelope = { "test.envelope", Polyphony::kPoly,     kEnvelopeParams, 0, 0, 1,
                                   kVoiceLifetime,  &create<EnvelopeNode> };

  long long processedSamples(const Node& node) {
    return static_cast<const CountingNode&>(node).processed;
  }
} // namespace modulith::graph::test
