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

// Generators and the voice pitch node. Parameter wiring mirrors the upstream
// OscillatorModule, SampleModule and SynthVoiceHandler pitch chain.

#include "analog_oscillator.h"
#include "noise_generator.h"
#include "synth_parameters.h"
#include "node_library.h"
#include "node_params.h"

#include "portamento_slope.h"
#include "sample_source.h"
#include "synth_constants.h"
#include "synth_oscillator.h"
#include "wavetable.h"

namespace modulith::graph {
  namespace {
    // ---------------------------------------------------------------- wavetable oscillator
    enum OscParam {
      kWaveFrame,
      kTranspose,
      kTune,
      kUnisonVoices,
      kUnisonDetune,
      kDetunePower,
      kDetuneRange,
      kLevel,
      kPan,
      kPhase,
      kDistortionPhase,
      kRandomPhase,
      kUnisonBlend,
      kStereoSpread,
      kFrameSpread,
      kDistortionSpread,
      kDistortionAmount,
      kSpectralMorphSpread,
      kSpectralMorphAmount,
      kMidiTrack,
      kSmoothInterpolation,
      kSpectralUnison,
      kStackStyle,
      kTransposeQuantize,
      kDistortionType,
      kSpectralMorphType
    };

    const std::vector<ParamSpec>& oscillatorParams() {
      static const std::vector<ParamSpec> params = buildParams("osc_1",
                                                               { control("wave_frame"),
                                                                 audio("transpose"),
                                                                 audio("tune"),
                                                                 control("unison_voices"),
                                                                 control("unison_detune"),
                                                                 control("detune_power"),
                                                                 control("detune_range"),
                                                                 audio("level", true),
                                                                 control("pan"),
                                                                 audio("phase", true),
                                                                 control("distortion_phase"),
                                                                 control("random_phase"),
                                                                 control("unison_blend"),
                                                                 control("stereo_spread"),
                                                                 control("frame_spread"),
                                                                 control("distortion_spread"),
                                                                 control("distortion_amount"),
                                                                 control("spectral_morph_spread"),
                                                                 control("spectral_morph_amount"),
                                                                 plain("midi_track"),
                                                                 plain("smooth_interpolation"),
                                                                 plain("spectral_unison"),
                                                                 plain("stack_style"),
                                                                 plain("transpose_quantize"),
                                                                 plain("distortion_type"),
                                                                 plain("spectral_morph_type") });
      return params;
    }

    class WavetableOscillatorNode : public KernelNode {
      public:
        WavetableOscillatorNode(const NodeType& type, std::string id) :
            KernelNode(type, std::move(id)), wavetable_(std::make_shared<Wavetable>(kNumOscillatorWaveFrames)) { }

        Wavetable* wavetable() { return wavetable_.get(); }

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
          if (index == kGeneratorPitch || source == fm_sources_[index])
            return;
          // The kernel keeps these pointers per clone.
          fm_sources_[index] = source;
          Output* mutable_source = const_cast<Output*>(source);
          for (int pair = 0; pair < kMaxVoicePairs; ++pair) {
            auto* oscillator = static_cast<SynthOscillator*>(kernelFor(pair, 0));
            if (oscillator == nullptr)
              continue;
            if (index == kGeneratorFmA)
              oscillator->setFirstOscillatorOutput(mutable_source);
            else if (index == kGeneratorFmB)
              oscillator->setSecondOscillatorOutput(mutable_source);
            else
              oscillator->setSampleOutput(mutable_source);
          }
        }

      protected:
        void shareStateFrom(Node& primary) override {
          wavetable_ = static_cast<WavetableOscillatorNode&>(primary).wavetable_;
        }

        void build(const PrepareInfo& info) override {
          auto* osc = addKernel(std::make_unique<SynthOscillator>(wavetable_.get()));
          osc->plug(&voice().reset, SynthOscillator::kReset);
          osc->plug(&voice().retrigger, SynthOscillator::kRetrigger);
          osc->plug(&voice().active_mask, SynthOscillator::kActiveVoices);
          bindAudioInput(kGeneratorPitch, osc, SynthOscillator::kMidiNote);
          osc->plug(paramOut(kWaveFrame), SynthOscillator::kWaveFrame);
          osc->plug(paramOut(kMidiTrack), SynthOscillator::kMidiTrack);
          osc->plug(paramOut(kSmoothInterpolation), SynthOscillator::kSmoothlyInterpolate);
          osc->plug(paramOut(kSpectralUnison), SynthOscillator::kSpectralUnison);
          osc->plug(paramOut(kTransposeQuantize), SynthOscillator::kTransposeQuantize);
          osc->plug(paramOut(kTranspose), SynthOscillator::kTranspose);
          osc->plug(paramOut(kTune), SynthOscillator::kTune);
          osc->plug(paramOut(kStackStyle), SynthOscillator::kStackStyle);
          osc->plug(paramOut(kUnisonDetune), SynthOscillator::kUnisonDetune);
          osc->plug(paramOut(kUnisonVoices), SynthOscillator::kUnisonVoices);
          osc->plug(paramOut(kPhase), SynthOscillator::kPhase);
          osc->plug(paramOut(kDistortionPhase), SynthOscillator::kDistortionPhase);
          osc->plug(paramOut(kRandomPhase), SynthOscillator::kRandomPhase);
          osc->plug(paramOut(kUnisonBlend), SynthOscillator::kBlend);
          osc->plug(paramOut(kLevel), SynthOscillator::kAmplitude);
          osc->plug(paramOut(kPan), SynthOscillator::kPan);
          osc->plug(paramOut(kDetunePower), SynthOscillator::kDetunePower);
          osc->plug(paramOut(kDetuneRange), SynthOscillator::kDetuneRange);
          osc->plug(paramOut(kStereoSpread), SynthOscillator::kStereoSpread);
          osc->plug(paramOut(kFrameSpread), SynthOscillator::kUnisonFrameSpread);
          osc->plug(paramOut(kDistortionSpread), SynthOscillator::kUnisonDistortionSpread);
          osc->plug(paramOut(kDistortionType), SynthOscillator::kDistortionType);
          osc->plug(paramOut(kDistortionAmount), SynthOscillator::kDistortionAmount);
          osc->plug(paramOut(kSpectralMorphSpread), SynthOscillator::kUnisonSpectralMorphSpread);
          osc->plug(paramOut(kSpectralMorphType), SynthOscillator::kSpectralMorphType);
          osc->plug(paramOut(kSpectralMorphAmount), SynthOscillator::kSpectralMorphAmount);
          setAudioOutput(kGeneratorLevelled, osc->output(SynthOscillator::kLevelled));
          setAudioOutput(kGeneratorRaw, osc->output(SynthOscillator::kRaw));
          osc->setFirstOscillatorOutput(const_cast<Output*>(Node::silence()));
          osc->setSecondOscillatorOutput(const_cast<Output*>(Node::silence()));
          osc->setSampleOutput(const_cast<Output*>(Node::silence()));
        }

      private:
        std::shared_ptr<Wavetable> wavetable_;
        const Output* fm_sources_[4] = {};
    };

    // ---------------------------------------------------------------- sampler
    enum SampleParam {
      kSampleTranspose,
      kSampleTune,
      kSampleLevel,
      kSamplePan,
      kSampleRandomPhase,
      kSampleLoop,
      kSampleBounce,
      kSampleKeytrack,
      kSampleTransposeQuantize
    };

    const std::vector<ParamSpec>& samplerParams() {
      static const std::vector<ParamSpec> params = buildParams(
          "sample",
          { control("transpose"), control("tune"), audio("level", true), control("pan"), plain("random_phase"),
            plain("loop"), plain("bounce"), plain("keytrack"), plain("transpose_quantize") });
      return params;
    }

    class SamplerNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }

      protected:
        void shareStateFrom(Node& primary) override { primary_ = &static_cast<SamplerNode&>(primary); }

        void build(const PrepareInfo& info) override {
          auto* sampler = addKernel(std::make_unique<SampleSource>());
          sampler_raw_ = sampler;
          if (primary_ && primary_->sampler_raw_)
            sampler->shareSample(*primary_->sampler_raw_);
          sampler->plug(&voice().reset, SampleSource::kReset);
          sampler->plug(&voice().note_count, SampleSource::kNoteCount);
          bindAudioInput(kGeneratorPitch, sampler, SampleSource::kMidi);
          sampler->plug(paramOut(kSampleRandomPhase), SampleSource::kRandomPhase);
          sampler->plug(paramOut(kSampleKeytrack), SampleSource::kKeytrack);
          sampler->plug(paramOut(kSampleLoop), SampleSource::kLoop);
          sampler->plug(paramOut(kSampleBounce), SampleSource::kBounce);
          sampler->plug(paramOut(kSampleTranspose), SampleSource::kTranspose);
          sampler->plug(paramOut(kSampleTransposeQuantize), SampleSource::kTransposeQuantize);
          sampler->plug(paramOut(kSampleTune), SampleSource::kTune);
          sampler->plug(paramOut(kSampleLevel), SampleSource::kLevel);
          sampler->plug(paramOut(kSamplePan), SampleSource::kPan);
          setAudioOutput(kGeneratorLevelled, sampler->output(SampleSource::kLevelled));
          setAudioOutput(kGeneratorRaw, sampler->output(SampleSource::kRaw));
        }

      public:
        Sample* builtSample() { return sampler_raw_ ? sampler_raw_->getSample() : nullptr; }
        // Live: the playback position (with the note count in its whole part).
        int liveOutputs(int slot, const Output** outputs) override {
          auto* sampler = static_cast<SampleSource*>(kernelFor(slot, 0));
          if (!sampler)
            return 0;
          outputs[0] = sampler->getPhaseOutput();
          return 1;
        }

      private:
        SampleSource* sampler_raw_ = nullptr;
        SamplerNode* primary_ = nullptr;
    };

    // ---------------------------------------------------------------- shared by the newer generators
    // Parameters the upstream tables do not have carry their own display details.
    ParamSpec custom(const ValueDetails& details, ParamRate rate = ParamRate::kControl) {
      ParamSpec spec;
      spec.name = details.name;
      spec.min = details.min;
      spec.max = details.max;
      spec.default_value = details.default_value;
      spec.rate = rate;
      spec.details = &details;
      return spec;
    }

    ValueDetails makeDetails(const char* name, mono_float min, mono_float max, mono_float value, mono_float multiply,
                             const char* units, const char* display, const std::string* names = nullptr) {
      ValueDetails details;
      details.name = name;
      details.min = min;
      details.max = max;
      details.default_value = value;
      details.display_multiply = multiply;
      details.value_scale = names || (max - min == 1.0f && multiply == 0.0f) ? ValueDetails::kIndexed : ValueDetails::kLinear;
      if (multiply == 0.0f)
        details.display_multiply = 1.0f;
      details.display_units = units;
      details.display_name = display;
      details.string_lookup = names;
      return details;
    }

    // ---------------------------------------------------------------- classic (analogue) oscillator
    enum AnalogParam {
      kAnalogTranspose,
      kAnalogTune,
      kAnalogLevel,
      kAnalogPan,
      kAnalogTransposeQuantize,
      kAnalogUnisonVoices,
      kAnalogDetunePower,
      kAnalogStereoSpread,
      kAnalogPhase,
      kAnalogRandomPhase,
      kAnalogShape,
      kAnalogWidth,
      kAnalogSync,
      kAnalogSubLevel,
      kAnalogSubOctave,
      kAnalogSubShape,
      kAnalogUnisonDetune
    };

    const std::vector<ParamSpec>& analogParams() {
      static const std::string kShapes[] = { "Saw", "Pulse", "Dual Saw", "Triangle", "Sine" };
      static const std::string kSubOctaves[] = { "-1 Oct", "-2 Oct", "-3 Oct" };
      static const std::string kSubShapes[] = { "Square", "Sine", "Triangle" };
      static const ValueDetails shape = makeDetails("shape", 0, 4, 0, 1, "", "Shape", kShapes);
      static const ValueDetails width = makeDetails("width", 0, 1, 0.5f, 100, "%", "Width");
      static const ValueDetails sync = makeDetails("sync", 0, 1, 0, AnalogOscillator::kMaxSyncSemitones, " semitones", "Sync");
      static const ValueDetails sub_level = makeDetails("sub_level", 0, 1, 0, 100, "%", "Sub");
      static const ValueDetails sub_octave = makeDetails("sub_octave", 0, 2, 0, 1, "", "Sub Octave", kSubOctaves);
      static const ValueDetails sub_shape = makeDetails("sub_shape", 0, 2, 0, 1, "", "Sub Shape", kSubShapes);
      static const ValueDetails detune = makeDetails("unison_detune", 0, 1, 0.2f, 100, "%", "Detune");
      static const std::vector<ParamSpec> params = [] {
        std::vector<ParamSpec> all = buildParams(
            "sample", { control("transpose"), control("tune"), audio("level", true), control("pan"),
                        plain("transpose_quantize") });
        std::vector<ParamSpec> unison = buildParams(
            "osc_1", { plain("unison_voices"), plain("detune_power"), plain("stereo_spread"), plain("phase"),
                       plain("random_phase") });
        all.insert(all.end(), unison.begin(), unison.end());
        for (const ValueDetails* details : { &shape, &width, &sync, &sub_level, &sub_octave, &sub_shape, &detune })
          all.push_back(custom(*details));
        return all;
      }();
      return params;
    }

    class AnalogOscillatorNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }

      protected:
        void build(const PrepareInfo& info) override {
          auto* oscillator = addKernel(std::make_unique<AnalogOscillator>());
          oscillator->plug(&voice().reset, AnalogOscillator::kReset);
          bindAudioInput(kGeneratorPitch, oscillator, AnalogOscillator::kMidi);
          static constexpr int kInputs[] = { AnalogOscillator::kTranspose,     AnalogOscillator::kTune,
                                             AnalogOscillator::kLevel,         AnalogOscillator::kPan,
                                             AnalogOscillator::kTransposeQuantize, AnalogOscillator::kUnisonVoices,
                                             AnalogOscillator::kDetunePower,   AnalogOscillator::kStereoSpread,
                                             AnalogOscillator::kPhase,         AnalogOscillator::kRandomPhase,
                                             AnalogOscillator::kShape,         AnalogOscillator::kWidth,
                                             AnalogOscillator::kSync,          AnalogOscillator::kSubLevel,
                                             AnalogOscillator::kSubOctave,     AnalogOscillator::kSubShape,
                                             AnalogOscillator::kUnisonDetune };
          for (int p = 0; p < static_cast<int>(std::size(kInputs)); ++p)
            oscillator->plug(paramOut(p), kInputs[p]);
          setAudioOutput(kGeneratorLevelled, oscillator->output(AnalogOscillator::kLevelled));
          setAudioOutput(kGeneratorRaw, oscillator->output(AnalogOscillator::kRaw));
        }
    };

    // ---------------------------------------------------------------- noise
    const std::vector<ParamSpec>& noiseParams() {
      static const std::string kTypes[] = { "Coloured", "Stepped", "Smooth" };
      static const ValueDetails type = makeDetails("type", 0, 2, 0, 1, "", "Type", kTypes);
      static const ValueDetails colour = makeDetails("colour", -1, 1, 0, NoiseGenerator::kMaxSlope, " dB/oct", "Colour");
      static const ValueDetails stereo = makeDetails("stereo", 0, 1, 1, 100, "%", "Stereo");
      static const ValueDetails same_seed = makeDetails("same_seed", 0, 1, 0, 0, "", "Same Seed");
      static const std::vector<ParamSpec> params = [] {
        std::vector<ParamSpec> all = buildParams(
            "sample", { control("transpose"), control("tune"), audio("level", true), control("pan"),
                        plain("transpose_quantize") });
        for (const ValueDetails* details : { &type, &colour, &stereo, &same_seed })
          all.push_back(custom(*details));
        return all;
      }();
      return params;
    }

    class NoiseNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }

      protected:
        void build(const PrepareInfo& info) override {
          auto* noise = addKernel(std::make_unique<NoiseGenerator>());
          noise->plug(&voice().reset, NoiseGenerator::kReset);
          bindAudioInput(kGeneratorPitch, noise, NoiseGenerator::kMidi);
          static constexpr int kInputs[] = { NoiseGenerator::kTranspose, NoiseGenerator::kTune,   NoiseGenerator::kLevel,
                                             NoiseGenerator::kPan,       NoiseGenerator::kTransposeQuantize,
                                             NoiseGenerator::kType,      NoiseGenerator::kColour, NoiseGenerator::kStereo,
                                             NoiseGenerator::kSameSeed };
          for (int p = 0; p < static_cast<int>(std::size(kInputs)); ++p)
            noise->plug(paramOut(p), kInputs[p]);
          setAudioOutput(kGeneratorLevelled, noise->output(NoiseGenerator::kLevelled));
          setAudioOutput(kGeneratorRaw, noise->output(NoiseGenerator::kRaw));
        }
    };

    // ---------------------------------------------------------------- voice pitch
    enum VoiceParam {
      kPortamentoTime,
      kPortamentoSlope,
      kPitchBendRange,
      kVoiceTune,
      kVoiceTranspose,
      kPortamentoForce,
      kPortamentoScale
    };

    const std::vector<ParamSpec>& voiceParams() {
      static const std::vector<ParamSpec> params = buildParams(
          "",
          { control("portamento_time"), control("portamento_slope"), control("pitch_bend_range"), control("voice_tune"),
            control("voice_transpose"), plain("portamento_force"), plain("portamento_scale") });
      return params;
    }

    class VoicePitchNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

      protected:
        void build(const PrepareInfo& info) override {
          auto* slope = addKernel(std::make_unique<PortamentoSlope>());
          slope->plug(&voice().last_note, PortamentoSlope::kSource);
          slope->plug(&voice().note, PortamentoSlope::kTarget);
          slope->plug(paramOut(kPortamentoForce), PortamentoSlope::kPortamentoForce);
          slope->plug(paramOut(kPortamentoScale), PortamentoSlope::kPortamentoScale);
          slope->plug(paramOut(kPortamentoTime), PortamentoSlope::kRunSeconds);
          slope->plug(paramOut(kPortamentoSlope), PortamentoSlope::kSlopePower);
          slope->plug(&voice().voice_event, PortamentoSlope::kReset);
          slope->plug(&voice().note_pressed, PortamentoSlope::kNumNotesPressed);
          slope_ = slope->output();
          pitch_ = addControlOutput();
          percentage_ = addControlOutput();
          setAudioOutput(0, pitch_);
          setModOutput(0, percentage_);
        }

        void postProcess(const ProcessContext& context) override {
          const VoiceSignals& v = voice();
          poly_float bent = slope_->buffer[0] + v.pitch_wheel.buffer[0] * paramOut(kPitchBendRange)->buffer[0] +
              v.local_pitch_bend.buffer[0] + paramOut(kVoiceTune)->buffer[0] + paramOut(kVoiceTranspose)->buffer[0];
          pitch_->buffer[0] = bent;
          percentage_->buffer[0] = bent * (1.0f / (kMidiSize - 1));
        }

      private:
        const Output* slope_ = nullptr;
        Output* pitch_ = nullptr;
        Output* percentage_ = nullptr;
    };

    template <typename T>
    std::unique_ptr<Node> create(const NodeType& type, std::string id) {
      return std::make_unique<T>(type, std::move(id));
    }
  } // namespace

  const NodeType& wavetableOscillatorType() {
    static const NodeType type = {
      "gen.wavetable", Polyphony::kPoly, oscillatorParams(), 4, 2, 0, kNoFlags, &create<WavetableOscillatorNode>
    };
    return type;
  }

  const NodeType& samplerType() {
    static const NodeType type = { "gen.sampler", Polyphony::kPoly,    samplerParams(), 1, 2, 0,
                                   kNoFlags,      &create<SamplerNode> };
    return type;
  }

  const NodeType& analogOscillatorType() {
    static const NodeType type = { "gen.analog", Polyphony::kPoly,               analogParams(), 1, 2, 0,
                                   kNoFlags,     &create<AnalogOscillatorNode> };
    return type;
  }

  const NodeType& noiseType() {
    static const NodeType type = { "gen.noise", Polyphony::kPoly,  noiseParams(), 1, 2, 0,
                                   kNoFlags,    &create<NoiseNode> };
    return type;
  }

  const NodeType& voicePitchType() {
    static const NodeType type = { "voice.pitch", Polyphony::kPoly,       voiceParams(), 0, 1, 1,
                                   kNoFlags,      &create<VoicePitchNode> };
    return type;
  }

  Wavetable* nodeWavetable(Node& node) {
    auto* oscillator = dynamic_cast<WavetableOscillatorNode*>(&node);
    return oscillator ? oscillator->wavetable() : nullptr;
  }

  Sample* nodeSample(Node& node) {
    auto* sampler = dynamic_cast<SamplerNode*>(&node);
    return sampler ? sampler->builtSample() : nullptr;
  }
} // namespace modulith::graph
