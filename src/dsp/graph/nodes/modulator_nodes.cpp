/* Copyright 2013-2019 Matt Tytel, 2026 Modulith contributors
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

// Modulators: envelope, LFO and random (per voice or global), and macros. Wiring mirrors the
// upstream EnvelopeModule, LfoModule and RandomLfoModule; the tempo-sync switch is computed
// inline.

#include "node_library.h"
#include "node_params.h"

#include "envelope.h"
#include "operators.h"
#include "line_generator.h"
#include "random_lfo.h"
#include "synth_lfo.h"
#include "utils.h"

#include <array>

namespace modulith::graph {
  namespace {

    // ---------------------------------------------------------------- envelope
    enum EnvParam {
      kEnvDelay,
      kEnvAttack,
      kEnvHold,
      kEnvDecay,
      kEnvSustain,
      kEnvRelease,
      kEnvAttackPower,
      kEnvDecayPower,
      kEnvReleasePower
    };

    const std::vector<ParamSpec>& envelopeParams() {
      static const std::vector<ParamSpec> params =
          buildParams("env_1",
                      { control("delay"), control("attack"), control("hold"), control("decay"), control("sustain"),
                        control("release"), plain("attack_power"), plain("decay_power"), plain("release_power") });
      return params;
    }

    class EnvelopeNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        poly_mask activeMask(int pair) const override { return active_[pair]; }

      protected:
        void build(const PrepareInfo& info) override {
          auto* envelope = addKernel(std::make_unique<Envelope>());
          // Audio rate, so any envelope can shape a level without stepping.
          envelope->setControlRate(false);
          envelope->plug(&voice().retrigger, Envelope::kTrigger);
          envelope->plug(paramOut(kEnvDelay), Envelope::kDelay);
          envelope->plug(paramOut(kEnvAttack), Envelope::kAttack);
          envelope->plug(paramOut(kEnvHold), Envelope::kHold);
          envelope->plug(paramOut(kEnvDecay), Envelope::kDecay);
          envelope->plug(paramOut(kEnvSustain), Envelope::kSustain);
          envelope->plug(paramOut(kEnvRelease), Envelope::kRelease);
          envelope->plug(paramOut(kEnvAttackPower), Envelope::kAttackPower);
          envelope->plug(paramOut(kEnvDecayPower), Envelope::kDecayPower);
          envelope->plug(paramOut(kEnvReleasePower), Envelope::kReleasePower);
          value_ = envelope->output(Envelope::kValue);
          setModOutput(0, value_);
        }

        void postProcess(const ProcessContext& context) override {
          active_[context.slot] = ~utils::getSilentMask(value_->buffer, context.num_samples);
        }

      public:
        // Live: level, then phase (the stage in its whole part, progress in its fraction).
        int liveOutputs(int slot, const Output** outputs) override {
          Processor* envelope = kernelFor(slot, 0);
          if (!envelope)
            return 0;
          outputs[0] = envelope->output(Envelope::kValue);
          outputs[1] = envelope->output(Envelope::kPhase);
          return 2;
        }

      private:
        const Output* value_ = nullptr;
        std::array<poly_mask, kNumStateSlots> active_ = {};
    };

    // ---------------------------------------------------------------- amp envelope
    // A generator's own envelope: the same envelope as the modulator, multiplying the
    // generator's signal after its inserts. While it runs it keeps the voice alive.
    class AmpNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        poly_mask activeMask(int pair) const override { return active_[pair]; }

      protected:
        void build(const PrepareInfo& info) override {
          auto* envelope = addKernel(std::make_unique<Envelope>());
          envelope->setControlRate(false);
          envelope->plug(&voice().retrigger, Envelope::kTrigger);
          envelope->plug(paramOut(kEnvDelay), Envelope::kDelay);
          envelope->plug(paramOut(kEnvAttack), Envelope::kAttack);
          envelope->plug(paramOut(kEnvHold), Envelope::kHold);
          envelope->plug(paramOut(kEnvDecay), Envelope::kDecay);
          envelope->plug(paramOut(kEnvSustain), Envelope::kSustain);
          envelope->plug(paramOut(kEnvRelease), Envelope::kRelease);
          envelope->plug(paramOut(kEnvAttackPower), Envelope::kAttackPower);
          envelope->plug(paramOut(kEnvDecayPower), Envelope::kDecayPower);
          envelope->plug(paramOut(kEnvReleasePower), Envelope::kReleasePower);
          value_ = envelope->output(Envelope::kValue);
          auto* multiply = addKernel(std::make_unique<Multiply>());
          bindAudioInput(0, multiply, 0);
          multiply->plug(envelope->output(Envelope::kValue), 1);
          setAudioOutput(0, multiply->output());
        }

        void postProcess(const ProcessContext& context) override {
          active_[context.slot] = ~utils::getSilentMask(value_->buffer, context.num_samples);
        }

      public:
        int liveOutputs(int slot, const Output** outputs) override {
          Processor* envelope = kernelFor(slot, 0);
          if (!envelope)
            return 0;
          outputs[0] = envelope->output(Envelope::kValue);
          outputs[1] = envelope->output(Envelope::kPhase);
          return 2;
        }

      private:
        const Output* value_ = nullptr;
        std::array<poly_mask, kNumStateSlots> active_ = {};
    };

    // ---------------------------------------------------------------- LFO
    enum LfoParam {
      kLfoFrequency,
      kLfoPhase,
      kLfoFade,
      kLfoDelay,
      kLfoStereo,
      kLfoSmoothTime,
      kLfoTempo,
      kLfoKeytrackTranspose,
      kLfoKeytrackTune,
      kLfoSyncType,
      kLfoSmoothMode,
      kLfoSync
    };

    const std::vector<ParamSpec>& lfoParams() {
      static const std::vector<ParamSpec> params =
          buildParams("lfo_1",
                      { control("frequency"), control("phase"), control("fade_time"), control("delay_time"),
                        control("stereo"), control("smooth_time"), control("tempo"), control("keytrack_transpose"),
                        control("keytrack_tune"), plain("sync_type"), plain("smooth_mode"), plain("sync") });
      return params;
    }

    class LfoNode : public KernelNode {
      public:
        LfoNode(const NodeType& type, std::string id) :
            KernelNode(type, std::move(id)), shape_(std::make_shared<LineGenerator>()) {
          shape_->initTriangle();
        }

        LineGenerator* shape() { return shape_.get(); }

        void setAudioInput(int index, const Output* source) override {
          if (source == Node::silence())
            source = poly() ? &voice().note : centerNote();
          KernelNode::setAudioInput(index, source);
        }

      protected:
        void shareStateFrom(Node& primary) override { shape_ = static_cast<LfoNode&>(primary).shape_; }

        void build(const PrepareInfo& info) override {
          frequency_ = addControlOutput();
          lfo_ = addKernel(std::make_unique<SynthLfo>(shape_.get()));
          SynthLfo* lfo = lfo_;
          lfo->plug(poly() ? static_cast<const Output*>(&voice().retrigger) : noTrigger(), SynthLfo::kNoteTrigger);
          lfo->plug(poly() ? static_cast<const Output*>(&voice().note_count) : zero(), SynthLfo::kNoteCount);
          lfo->plug(frequency_, SynthLfo::kFrequency);
          lfo->plug(paramOut(kLfoPhase), SynthLfo::kPhase);
          lfo->plug(paramOut(kLfoStereo), SynthLfo::kStereoPhase);
          lfo->plug(paramOut(kLfoSyncType), SynthLfo::kSyncType);
          lfo->plug(paramOut(kLfoSmoothMode), SynthLfo::kSmoothMode);
          lfo->plug(paramOut(kLfoFade), SynthLfo::kFade);
          lfo->plug(paramOut(kLfoSmoothTime), SynthLfo::kSmoothTime);
          lfo->plug(paramOut(kLfoDelay), SynthLfo::kDelay);
          setModOutput(0, lfo->output(SynthLfo::kValue));
        }

        void preProcess(const ProcessContext& context) override {
          frequency_->buffer[0] = tempoFrequency(
              paramOut(kLfoFrequency)->buffer[0], paramOut(kLfoTempo)->buffer[0], paramOut(kLfoSync)->buffer[0],
              prepareInfo().beats_per_second->buffer[0], audioInput(0)->buffer[0],
              paramOut(kLfoKeytrackTranspose)->buffer[0], paramOut(kLfoKeytrackTune)->buffer[0]);
        }

      public:
        // Clones share the prototype's sync time.
        void correctToTime(double seconds) override {
          if (lfo_)
            lfo_->correctToTime(seconds);
        }
        // Live: value, phase through the shape, frequency.
        int liveOutputs(int slot, const Output** outputs) override {
          Processor* lfo = kernelFor(slot, 0);
          if (!lfo)
            return 0;
          outputs[0] = lfo->output(SynthLfo::kValue);
          outputs[1] = lfo->output(SynthLfo::kOscPhase);
          outputs[2] = lfo->output(SynthLfo::kOscFrequency);
          return 3;
        }

      private:
        std::shared_ptr<LineGenerator> shape_;
        SynthLfo* lfo_ = nullptr;
        Output* frequency_ = nullptr;
    };

    // ---------------------------------------------------------------- random
    enum RandomParam {
      kRandomFrequency,
      kRandomTempo,
      kRandomKeytrackTranspose,
      kRandomKeytrackTune,
      kRandomStyle,
      kRandomStereo,
      kRandomSyncType,
      kRandomSync
    };

    const std::vector<ParamSpec>& randomParams() {
      static const std::vector<ParamSpec> params =
          buildParams("random_1",
                      { control("frequency"), control("tempo"), control("keytrack_transpose"), control("keytrack_tune"),
                        plain("style"), plain("stereo"), plain("sync_type"), plain("sync") });
      return params;
    }

    class RandomNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (source == Node::silence())
            source = poly() ? &voice().note : centerNote();
          KernelNode::setAudioInput(index, source);
        }

      protected:
        void build(const PrepareInfo& info) override {
          frequency_ = addControlOutput();
          random_ = addKernel(std::make_unique<RandomLfo>());
          RandomLfo* random = random_;
          random->plug(poly() ? static_cast<const Output*>(&voice().retrigger) : noTrigger(), RandomLfo::kReset);
          random->plug(frequency_, RandomLfo::kFrequency);
          random->plug(paramOut(kRandomStyle), RandomLfo::kStyle);
          random->plug(paramOut(kRandomStereo), RandomLfo::kStereo);
          random->plug(paramOut(kRandomSyncType), RandomLfo::kSync);
          setModOutput(0, random->output());
        }

        void preProcess(const ProcessContext& context) override {
          frequency_->buffer[0] = tempoFrequency(
              paramOut(kRandomFrequency)->buffer[0], paramOut(kRandomTempo)->buffer[0],
              paramOut(kRandomSync)->buffer[0], prepareInfo().beats_per_second->buffer[0], audioInput(0)->buffer[0],
              paramOut(kRandomKeytrackTranspose)->buffer[0], paramOut(kRandomKeytrackTune)->buffer[0]);
        }

      public:
        void correctToTime(double seconds) override {
          if (random_)
            random_->correctToTime(seconds);
        }
        // Live: the value.
        int liveOutputs(int slot, const Output** outputs) override {
          Processor* random = kernelFor(slot, 0);
          if (!random)
            return 0;
          outputs[0] = random->output();
          return 1;
        }

      private:
        RandomLfo* random_ = nullptr;
        Output* frequency_ = nullptr;
    };

    // ---------------------------------------------------------------- macro
    const std::vector<ParamSpec>& macroParams() {
      static const std::vector<ParamSpec> params = [] {
        std::vector<ParamSpec> specs = buildParams("", { plain("macro_control_1") });
        specs[0].name = "value";
        return specs;
      }();
      return params;
    }

    class MacroNode : public Node {
      public:
        using Node::Node;
        void process(const ProcessContext& context) override { value_.buffer[0] = param(0).output()->buffer[0]; }
        const Output* modOutput(int index) const override { return &value_; }

      private:
        cr::Output value_;
    };

    template <typename T>
    std::unique_ptr<Node> create(const NodeType& type, std::string id) {
      return std::make_unique<T>(type, std::move(id));
    }
  } // namespace

  const NodeType& envelopeType() {
    static const NodeType type = { "mod.envelope", Polyphony::kPoly,     envelopeParams(), 0, 0, 1,
                                   kVoiceLifetime, &create<EnvelopeNode> };
    return type;
  }

  const NodeType& ampType() {
    static const NodeType type = { "mix.amp", Polyphony::kPoly, envelopeParams(), 1, 1, 0, kVoiceLifetime, &create<AmpNode> };
    return type;
  }

  const NodeType& lfoType(Polyphony scope) {
    static const NodeType poly = { "mod.lfo", Polyphony::kPoly, lfoParams(), 1, 0, 1, kNoFlags, &create<LfoNode> };
    static const NodeType mono = {
      "mod.lfo.global", Polyphony::kMono, lfoParams(), 1, 0, 1, kNoFlags, &create<LfoNode>
    };
    return scope == Polyphony::kPoly ? poly : mono;
  }

  const NodeType& randomType(Polyphony scope) {
    static const NodeType poly = { "mod.random", Polyphony::kPoly,   randomParams(), 1, 0, 1,
                                   kNoFlags,     &create<RandomNode> };
    static const NodeType mono = { "mod.random.global", Polyphony::kMono, randomParams(), 1, 0, 1, kNoFlags,
                                   &create<RandomNode> };
    return scope == Polyphony::kPoly ? poly : mono;
  }

  const NodeType& macroType() {
    static const NodeType type = {
      "mod.macro", Polyphony::kMono, macroParams(), 0, 0, 1, kNoFlags, &create<MacroNode>
    };
    return type;
  }

  ::LineGenerator* nodeLfoShape(Node& node) {
    auto* lfo = dynamic_cast<LfoNode*>(&node);
    return lfo ? lfo->shape() : nullptr;
  }
} // namespace modulith::graph
