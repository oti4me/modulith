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
#include "fm6_generator.h"
#include "noise_generator.h"
#include "simple_generators.h"
#include "synth_parameters.h"
#include "node_library.h"
#include "node_params.h"
#include "operators.h"

#include "portamento_slope.h"
#include "sample_source.h"
#include "synth_constants.h"
#include "synth_oscillator.h"
#include "wavetable.h"

#include <atomic>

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
          if (index == kGeneratorPitch || index >= kGeneratorPhaseMod || source == fm_sources_[index])
            return;
          // The kernel keeps these pointers per clone.
          fm_sources_[index] = source;
          Output* mutable_source = const_cast<Output*>(source);
          for (int pair = 0; pair < kMaxVoicePairs; ++pair) {
            auto* oscillator = static_cast<SynthOscillator*>(kernelFor(pair, kOscillatorKernel));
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
          // Before the oscillator: what drives its phase and pitch, added to its own settings
          // (it reads both at audio rate).
          auto* phase = addKernel(std::make_unique<Add>());
          phase->plug(paramOut(kPhase), 0);
          bindAudioInput(kGeneratorPhaseMod, phase, 1);
          auto* tune = addKernel(std::make_unique<Add>());
          tune->plug(paramOut(kTune), 0);
          bindAudioInput(kGeneratorPitchMod, tune, 1);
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
          osc->plug(tune, SynthOscillator::kTune);
          osc->plug(paramOut(kStackStyle), SynthOscillator::kStackStyle);
          osc->plug(paramOut(kUnisonDetune), SynthOscillator::kUnisonDetune);
          osc->plug(paramOut(kUnisonVoices), SynthOscillator::kUnisonVoices);
          osc->plug(phase, SynthOscillator::kPhase);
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
        static constexpr int kOscillatorKernel = 2; // after the two adders
        std::shared_ptr<Wavetable> wavetable_;
        const Output* fm_sources_[4] = {};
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
          oscillator->setQuiet(Node::silence());
          bindAudioInput(kGeneratorPitchMod, oscillator, AnalogOscillator::kPitchMod);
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

    // ---------------------------------------------------------------- generators on the shared frame
    // The parameters every one of them starts with (GeneratorKernel's common inputs), then
    // its own, in its kernel's input order.
    std::vector<ParamSpec> framedParams(std::initializer_list<const ValueDetails*> own,
                                        std::initializer_list<ParamDef> unison = {}) {
      std::vector<ParamSpec> all = buildParams(
          "sample",
          { control("transpose"), control("tune"), audio("level", true), control("pan"), plain("transpose_quantize") });
      for (const ValueDetails* details : own)
        all.push_back(custom(*details));
      if (unison.size() > 0) {
        std::vector<ParamSpec> extra = buildParams("osc_1", unison);
        all.insert(all.end(), extra.begin(), extra.end());
      }
      return all;
    }

    template <typename Kernel>
    class FramedGeneratorNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }

      protected:
        void build(const PrepareInfo& info) override {
          auto* kernel = addKernel(std::make_unique<Kernel>());
          built_ = kernel;
          kernel->plug(&voice().reset, GeneratorKernel::kReset);
          bindAudioInput(kGeneratorPitch, kernel, GeneratorKernel::kMidi);
          kernel->setQuiet(Node::silence());
          bindAudioInput(kGeneratorPhaseMod, kernel, GeneratorKernel::kPhaseMod);
          bindAudioInput(kGeneratorPitchMod, kernel, GeneratorKernel::kPitchMod);
          // Parameter p feeds kernel input kTranspose + p.
          for (int p = 0; p < numParams(); ++p)
            kernel->plug(paramOut(p), GeneratorKernel::kTranspose + p);
          setAudioOutput(kGeneratorLevelled, kernel->output(GeneratorKernel::kLevelled));
          setAudioOutput(kGeneratorRaw, kernel->output(GeneratorKernel::kRaw));
        }
        // The kernel build() made, for a subclass with more to plug in.
        Kernel* built() { return built_; }

      private:
        Kernel* built_ = nullptr;
    };

    // ---------------------------------------------------------------- sampler
    const std::vector<ParamSpec>& samplerParams() {
      static const std::string kModes[] = { "One Shot", "Loop", "Ping-Pong", "Reverse" };
      static const ValueDetails mode = makeDetails("mode", 0, 3, 1, 1, "", "Mode", kModes);
      static const ValueDetails start = makeDetails("start", 0, 1, 0, 100, "%", "Start");
      static const ValueDetails loop_start = makeDetails("loop_start", 0, 1, 0, 100, "%", "Loop Start");
      static const ValueDetails loop_end = makeDetails("loop_end", 0, 1, 1, 100, "%", "Loop End");
      static const ValueDetails crossfade = makeDetails("crossfade", 0, 1, 0, 100, "%", "X-Fade");
      static const ValueDetails root = makeDetails("root", 0, 127, 60, 1, "", "Root");
      static const ValueDetails voices = makeDetails("unison_voices", 1, 8, 1, 1, "v", "Voices");
      static const ValueDetails detune = makeDetails("unison_detune", 0, 1, 0.2f, 100, "%", "Detune");
      static const ValueDetails snap = makeDetails("snap", 0, 1, 0, 0, "", "Snap To Zero");
      static const std::vector<ParamSpec> params = [] {
        // In SamplerKernel's input order, from kTranspose.
        std::vector<ParamSpec> all =
            framedParams({ &mode, &start, &loop_start, &loop_end, &crossfade, &root, &voices, &detune, &snap });
        std::vector<ParamSpec> upstream = buildParams("sample", { plain("keytrack"), plain("random_phase") });
        all.insert(all.end(), upstream.begin(), upstream.end());
        return all;
      }();
      return params;
    }

    // A node that plays a sample (the editor and the builder reach it through this).
    class SampleHolder {
      public:
        virtual ~SampleHolder() = default;
        virtual Sample* builtSample() = 0;
    };

    class SamplerNode : public KernelNode, public SampleHolder {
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
          auto* sampler = addKernel(std::make_unique<SamplerKernel>());
          sampler_raw_ = sampler;
          if (primary_ && primary_->sampler_raw_)
            sampler->shareSample(*primary_->sampler_raw_);
          sampler->plug(&voice().reset, SamplerKernel::kReset);
          sampler->plug(&voice().note_count, SamplerKernel::kNoteCount);
          bindAudioInput(kGeneratorPitch, sampler, SamplerKernel::kMidi);
          sampler->setQuiet(Node::silence());
          bindAudioInput(kGeneratorPitchMod, sampler, SamplerKernel::kPitchMod);
          for (int p = 0; p < numParams(); ++p)
            sampler->plug(paramOut(p), SamplerKernel::kTranspose + p);
          setAudioOutput(kGeneratorLevelled, sampler->output(SamplerKernel::kLevelled));
          setAudioOutput(kGeneratorRaw, sampler->output(SamplerKernel::kRaw));
        }

      public:
        Sample* builtSample() override { return sampler_raw_ ? sampler_raw_->getSample() : nullptr; }
        // Live: the playback position (with the note count in its whole part).
        int liveOutputs(int slot, const Output** outputs) override {
          auto* sampler = static_cast<SamplerKernel*>(kernelFor(slot, 0));
          if (!sampler)
            return 0;
          outputs[0] = sampler->getPhaseOutput();
          return 1;
        }

      private:
        SamplerKernel* sampler_raw_ = nullptr;
        SamplerNode* primary_ = nullptr;
    };

    // ---------------------------------------------------------------- granular
    const std::vector<ParamSpec>& grainParams() {
      static const ValueDetails grains = makeDetails("grains", 1, 96, 24, 1, "", "Grains");
      static const ValueDetails shape = makeDetails("shape", 0, 1, 0.8f, 100, "%", "Shape");
      static const ValueDetails position = makeDetails("position", 0, 1, 0.25f, 100, "%", "Position");
      static const ValueDetails size = makeDetails("size", 0, 1, 0.55f, 100, "%", "Size");
      static const ValueDetails density = makeDetails("density", 0, 1, 0.7f, 100, "%", "Density");
      static const ValueDetails spray = makeDetails("spray", 0, 1, 0.1f, 100, "%", "Spray");
      static const ValueDetails pitch_random = makeDetails("pitch_random", 0, 1, 0, 100, "%", "Pitch Rnd");
      static const ValueDetails pan_random = makeDetails("pan_random", 0, 1, 0.5f, 100, "%", "Pan Rnd");
      static const ValueDetails tempo_sync = makeDetails("tempo_sync", 0, 1, 0, 0, "", "Tempo Sync");
      static const ValueDetails reverse = makeDetails("reverse", 0, 1, 0, 0, "", "Reverse");
      static const ValueDetails freeze = makeDetails("freeze", 0, 1, 1, 0, "", "Freeze");
      static const ValueDetails size_random = makeDetails("size_random", 0, 1, 0, 100, "%", "Size Rnd");
      static const ValueDetails level_random = makeDetails("level_random", 0, 1, 0, 100, "%", "Level Rnd");
      static const ValueDetails direction_random = makeDetails("direction_random", 0, 1, 0, 100, "%", "Direction Rnd");
      static const ValueDetails scan = makeDetails("scan", -4, 4, 1, 100, "%", "Scan");
      static const ValueDetails size_sync = makeDetails("size_sync", 0, 1, 0, 0, "", "Size Sync");
      static const ValueDetails voices = makeDetails("unison_voices", 1, 8, 1, 1, "v", "Voices");
      static const ValueDetails detune = makeDetails("unison_detune", 0, 1, 0.2f, 100, "%", "Detune");
      static const ValueDetails filter = makeDetails("filter", 0, 1, 1, 100, "%", "Filter");
      static const ValueDetails resonance = makeDetails("resonance", 0, 1, 0, 100, "%", "Reso");
      static const ValueDetails filter_random = makeDetails("filter_random", 0, 1, 0, 100, "%", "Filter Rnd");
      static const std::string kSampleModes[] = { "First Sample", "Round Robin", "Random" };
      static const ValueDetails loop = makeDetails("loop", 0, 1, 0, 0, "", "Loop");
      static const ValueDetails loop_start = makeDetails("loop_start", 0, 1, 0, 100, "%", "Loop Start");
      static const ValueDetails loop_end = makeDetails("loop_end", 0, 1, 1, 100, "%", "Loop End");
      static const ValueDetails sample_mode = makeDetails("sample_mode", 0, 2, 1, 1, "", "Samples", kSampleModes);
      static const std::vector<ParamSpec> params =
          framedParams({ &grains, &shape, &position, &size, &density, &spray, &pitch_random, &pan_random, &tempo_sync,
                         &reverse, &freeze, &size_random, &level_random, &direction_random, &scan, &size_sync, &voices,
                         &detune, &filter, &resonance, &filter_random, &loop, &loop_start, &loop_end, &sample_mode });
      return params;
    }

    class GrainNode : public KernelNode, public SampleHolder {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }
        Sample* builtSample() override { return grains_raw_ ? grains_raw_->getSample() : nullptr; }
        GrainGenerator* grains() { return grains_raw_; }
        // Live: where grains are being taken from (with the note count in its whole part).
        int liveOutputs(int slot, const Output** outputs) override {
          auto* grains = static_cast<GrainGenerator*>(kernelFor(slot, 0));
          if (!grains)
            return 0;
          outputs[0] = grains->getPhaseOutput();
          return 1;
        }

      protected:
        void shareStateFrom(Node& primary) override { primary_ = &static_cast<GrainNode&>(primary); }

        void build(const PrepareInfo& info) override {
          auto* grains = addKernel(std::make_unique<GrainGenerator>());
          grains_raw_ = grains;
          if (primary_ && primary_->grains_raw_)
            grains->shareSample(*primary_->grains_raw_);
          grains->plug(&voice().reset, GrainGenerator::kReset);
          grains->plug(&voice().note_count, GrainGenerator::kNoteCount);
          grains->plug(info.beats_per_second, GrainGenerator::kBps);
          bindAudioInput(kGeneratorPitch, grains, GrainGenerator::kMidi);
          grains->setQuiet(Node::silence());
          bindAudioInput(kGeneratorPitchMod, grains, GrainGenerator::kPitchMod);
          for (int p = 0; p < numParams(); ++p)
            grains->plug(paramOut(p), GrainGenerator::kTranspose + p);
          setAudioOutput(kGeneratorLevelled, grains->output(GrainGenerator::kLevelled));
          setAudioOutput(kGeneratorRaw, grains->output(GrainGenerator::kRaw));
        }

      private:
        GrainGenerator* grains_raw_ = nullptr;
        GrainNode* primary_ = nullptr;
    };

    // ---------------------------------------------------------------- harmonic
    const std::vector<ParamSpec>& harmonicParams() {
      static const std::string kCounts[] = { "8 Partials", "16 Partials", "32 Partials", "64 Partials" };
      static const ValueDetails partials = makeDetails("partials", 0, 3, 3, 1, "", "Partials", kCounts);
      static const ValueDetails tilt = makeDetails("tilt", -1, 1, 0, 100, "%", "Tilt");
      static const ValueDetails odd_even = makeDetails("odd_even", -1, 1, 0, 100, "%", "Odd / Even");
      static const ValueDetails stretch = makeDetails("stretch", -1, 1, 0, 100, "%", "Stretch");
      static const ValueDetails morph = makeDetails("morph", 0, 1, 0, 100, "%", "Morph");
      static const std::vector<ParamSpec> params = framedParams({ &partials, &tilt, &odd_even, &stretch, &morph });
      return params;
    }

    class HarmonicNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }
        PartialSets* sets() { return harmonic_raw_ ? harmonic_raw_->sets() : nullptr; }

      protected:
        void shareStateFrom(Node& primary) override { primary_ = &static_cast<HarmonicNode&>(primary); }

        void build(const PrepareInfo& info) override {
          auto* harmonic = addKernel(std::make_unique<HarmonicGenerator>());
          harmonic_raw_ = harmonic;
          if (primary_ && primary_->harmonic_raw_)
            harmonic->shareSets(*primary_->harmonic_raw_);
          harmonic->plug(&voice().reset, HarmonicGenerator::kReset);
          bindAudioInput(kGeneratorPitch, harmonic, HarmonicGenerator::kMidi);
          for (int p = 0; p < numParams(); ++p)
            harmonic->plug(paramOut(p), HarmonicGenerator::kTranspose + p);
          setAudioOutput(kGeneratorLevelled, harmonic->output(HarmonicGenerator::kLevelled));
          setAudioOutput(kGeneratorRaw, harmonic->output(HarmonicGenerator::kRaw));
        }

      private:
        HarmonicGenerator* harmonic_raw_ = nullptr;
        HarmonicNode* primary_ = nullptr;
    };

    // ---------------------------------------------------------------- multisample
    const std::vector<ParamSpec>& multiParams() {
      static const ValueDetails start = makeDetails("start", 0, 1, 0, 100, "%", "Start");
      static const ValueDetails release = makeDetails("release", 0, 1, 0.6f, 100, "%", "Release");
      static const ValueDetails velocity_level = makeDetails("velocity_level", 0, 1, 0.7f, 100, "%", "Vel Level");
      static const ValueDetails velocity_layer = makeDetails("velocity_layer", 0, 1, 1, 100, "%", "Vel Layer");
      static const ValueDetails round_robin = makeDetails("round_robin", 0, 1, 1, 0, "", "Round Robin");
      static const ValueDetails loop = makeDetails("loop", 0, 1, 1, 0, "", "Loop");
      static const std::vector<ParamSpec> params =
          framedParams({ &start, &release, &velocity_level, &velocity_layer, &round_robin, &loop });
      return params;
    }

    class MultisampleNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }
        MultisampleKernel::Slot* slot() { return multi_raw_ ? multi_raw_->slot().get() : nullptr; }

      protected:
        void shareStateFrom(Node& primary) override { primary_ = &static_cast<MultisampleNode&>(primary); }

        void build(const PrepareInfo& info) override {
          auto* multi = addKernel(std::make_unique<MultisampleKernel>());
          multi_raw_ = multi;
          if (primary_ && primary_->multi_raw_)
            multi->shareSlot(*primary_->multi_raw_);
          multi->plug(&voice().reset, MultisampleKernel::kReset);
          multi->plug(&voice().velocity, MultisampleKernel::kVelocity);
          multi->plug(&voice().voice_event, MultisampleKernel::kEvent);
          bindAudioInput(kGeneratorPitch, multi, MultisampleKernel::kMidi);
          multi->setQuiet(Node::silence());
          bindAudioInput(kGeneratorPitchMod, multi, MultisampleKernel::kPitchMod);
          for (int p = 0; p < numParams(); ++p)
            multi->plug(paramOut(p), MultisampleKernel::kTranspose + p);
          setAudioOutput(kGeneratorLevelled, multi->output(MultisampleKernel::kLevelled));
          setAudioOutput(kGeneratorRaw, multi->output(MultisampleKernel::kRaw));
        }

      private:
        MultisampleKernel* multi_raw_ = nullptr;
        MultisampleNode* primary_ = nullptr;
    };

    // ---------------------------------------------------------------- spectral
    const std::vector<ParamSpec>& spectralParams() {
      static const ValueDetails position = makeDetails("position", 0, 1, 0, 100, "%", "Position");
      static const ValueDetails speed = makeDetails("speed", -2, 2, 1, 100, "%", "Speed");
      static const ValueDetails harmonics = makeDetails("harmonics", 1, 64, 48, 1, "", "Harmonics");
      static const ValueDetails formant = makeDetails("formant", -1, 1, 0, 12, " st", "Formant");
      static const ValueDetails smear = makeDetails("smear", 0, 1, 0.2f, 100, "%", "Smear");
      static const ValueDetails noise = makeDetails("noise", 0, 1, 0, 100, "%", "Noise");
      static const ValueDetails freeze = makeDetails("freeze", 0, 1, 0, 0, "", "Freeze");
      static const ValueDetails transients = makeDetails("transients", 0, 1, 1, 0, "", "Transients");
      static const ValueDetails loop = makeDetails("loop", 0, 1, 1, 0, "", "Loop");
      static const std::vector<ParamSpec> params =
          framedParams({ &position, &speed, &harmonics, &formant, &smear, &noise, &freeze, &transients, &loop });
      return params;
    }

    class SpectralNode : public KernelNode, public SampleHolder {
      public:
        using KernelNode::KernelNode;

        void setAudioInput(int index, const Output* source) override {
          if (index == kGeneratorPitch && source == Node::silence())
            source = &voice().note;
          KernelNode::setAudioInput(index, source);
        }
        Sample* builtSample() override { return spectral_raw_ ? spectral_raw_->getSample() : nullptr; }
        SpectralGenerator::Slot* slot() { return spectral_raw_ ? spectral_raw_->slot().get() : nullptr; }
        int liveOutputs(int slot, const Output** outputs) override {
          auto* spectral = static_cast<SpectralGenerator*>(kernelFor(slot, 0));
          if (!spectral)
            return 0;
          outputs[0] = spectral->getPhaseOutput();
          return 1;
        }

      protected:
        void shareStateFrom(Node& primary) override { primary_ = &static_cast<SpectralNode&>(primary); }

        void build(const PrepareInfo& info) override {
          auto* spectral = addKernel(std::make_unique<SpectralGenerator>());
          spectral_raw_ = spectral;
          if (primary_ && primary_->spectral_raw_)
            spectral->share(*primary_->spectral_raw_);
          spectral->plug(&voice().reset, SpectralGenerator::kReset);
          spectral->plug(&voice().note_count, SpectralGenerator::kNoteCount);
          bindAudioInput(kGeneratorPitch, spectral, SpectralGenerator::kMidi);
          for (int p = 0; p < numParams(); ++p)
            spectral->plug(paramOut(p), SpectralGenerator::kTranspose + p);
          setAudioOutput(kGeneratorLevelled, spectral->output(SpectralGenerator::kLevelled));
          setAudioOutput(kGeneratorRaw, spectral->output(SpectralGenerator::kRaw));
        }

      private:
        SpectralGenerator* spectral_raw_ = nullptr;
        SpectralNode* primary_ = nullptr;
    };

    // ---------------------------------------------------------------- audio input
    const std::vector<ParamSpec>& inputParams() {
      static const std::string kChannels[] = { "Left + Right", "Left", "Right", "Mono" };
      static const ValueDetails channel = makeDetails("channel", 0, 3, 0, 1, "", "Channel", kChannels);
      static const ValueDetails gain = makeDetails("gain", 0, 4, 1, 100, "%", "Gain");
      static const ValueDetails low_cut = makeDetails("low_cut", 0, 1, 0, 100, "%", "Low Cut");
      static const ValueDetails high_cut = makeDetails("high_cut", 0, 1, 1, 100, "%", "High Cut");
      // The frame's pitch settings stay (unused), so the parameters line up with the kernel.
      static const std::vector<ParamSpec> params = framedParams({ &channel, &gain, &low_cut, &high_cut });
      return params;
    }

    class InputNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

      protected:
        void build(const PrepareInfo& info) override {
          auto* in = addKernel(std::make_unique<InputGenerator>());
          in->plug(&voice().reset, InputGenerator::kReset);
          in->plug(info.audio_input, InputGenerator::kAudio);
          for (int p = 0; p < numParams(); ++p)
            in->plug(paramOut(p), InputGenerator::kTranspose + p);
          setAudioOutput(kGeneratorLevelled, in->output(InputGenerator::kLevelled));
          setAudioOutput(kGeneratorRaw, in->output(InputGenerator::kRaw));
        }
    };

    const std::vector<ParamSpec>& twistParams() {
      static const std::string kModels[] = { "Waveforms",      "Waveshaper",       "2-Op FM",        "Formants",
                                             "Harmonics",      "Wavetable",        "Chords",         "Speech",
                                             "Swarm",          "Tuned Noise",      "Particles",      "Plucked String",
                                             "Struck Bar",     "Kick",             "Snare",          "Hi-Hat",
                                             "Filtered Waves", "Phase Distortion", "6-Op FM 1",      "6-Op FM 2",
                                             "6-Op FM 3",      "Wave Terrain",     "String Machine", "Chiptune" };
      static const ValueDetails model = makeDetails("model", 0, 23, 0, 1, "", "Model", kModels);
      static const ValueDetails harmonics = makeDetails("harmonics", 0, 1, 0.5f, 100, "%", "Harmonics");
      static const ValueDetails timbre = makeDetails("timbre", 0, 1, 0.5f, 100, "%", "Timbre");
      static const ValueDetails morph = makeDetails("morph", 0, 1, 0.5f, 100, "%", "Morph");
      static const ValueDetails aux_mix = makeDetails("aux_mix", 0, 1, 0, 100, "%", "Aux Mix");
      // How much the struck models (string, bar, drums) hear velocity: off keeps their fixed accent.
      static const ValueDetails velocity = makeDetails("velocity", 0, 1, 0, 100, "%", "Velocity");
      static const std::vector<ParamSpec> params =
          framedParams({ &model, &harmonics, &timbre, &morph, &aux_mix, &velocity });
      return params;
    }

    // Twist also hears the key come up (its six-operator models release then) and velocity.
    class TwistNode : public FramedGeneratorNode<TwistGenerator> {
      public:
        using FramedGeneratorNode<TwistGenerator>::FramedGeneratorNode;

      protected:
        void build(const PrepareInfo& info) override {
          FramedGeneratorNode<TwistGenerator>::build(info);
          built()->plug(&this->voice().voice_event, TwistGenerator::kEvent);
          built()->plug(&this->voice().velocity, TwistGenerator::kVelocity);
        }
    };

    const std::vector<ParamSpec>& stringParams() {
      static const std::string kExciters[] = { "Pluck", "Strike", "Bow", "Burst" };
      static const ValueDetails exciter_type = makeDetails("exciter_type", 0, 3, 0, 1, "", "Exciter", kExciters);
      static const ValueDetails exciter = makeDetails("exciter", 0, 1, 0.7f, 100, "%", "Exciter Level");
      static const ValueDetails decay = makeDetails("decay", 0, 1, 0.6f, 100, "%", "Decay");
      static const ValueDetails damping = makeDetails("damping", 0, 1, 0.35f, 100, "%", "Damping");
      static const ValueDetails detune = makeDetails("detune", -1, 1, 0, 50, " cents", "Detune");
      static const ValueDetails balance = makeDetails("balance", 0, 1, 0.5f, 100, "%", "Balance");
      static const ValueDetails stiffness = makeDetails("stiffness", 0, 1, 0, 100, "%", "Stiffness");
      static const ValueDetails pick_position = makeDetails("pick_position", 0, 1, 0, 100, "%", "Pick Position");
      static const ValueDetails body = makeDetails("body", 0, 1, 0, 100, "%", "Body");
      static const std::vector<ParamSpec> params = framedParams(
          { &exciter_type, &exciter, &decay, &damping, &detune, &balance, &stiffness, &pick_position, &body });
      return params;
    }

    const std::vector<ParamSpec>& fmParams() {
      static const std::string kAlgorithms[] = { "Parallel", "Chain", "Split" };
      static const ValueDetails algorithm = makeDetails("algorithm", 0, 2, 0, 1, "", "Wiring", kAlgorithms);
      static const ValueDetails m1_amount = makeDetails("m1_amount", 0, 1, 0.5f, 100, "%", "M1");
      static const ValueDetails m1_ratio = makeDetails("m1_ratio", 0.5f, 16, 2, 1, "x", "M1 Ratio");
      static const ValueDetails m2_amount = makeDetails("m2_amount", 0, 1, 0, 100, "%", "M2");
      static const ValueDetails m2_ratio = makeDetails("m2_ratio", 0.5f, 16, 3, 1, "x", "M2 Ratio");
      static const ValueDetails m3_amount = makeDetails("m3_amount", 0, 1, 0, 100, "%", "M3");
      static const ValueDetails m3_frequency = makeDetails("m3_frequency", 0, 1, 0.5f, 1, "", "M3 Frequency");
      static const ValueDetails feedback = makeDetails("feedback", 0, 1, 0, 100, "%", "Feedback");
      static const std::vector<ParamSpec> params = framedParams(
          { &algorithm, &m1_amount, &m1_ratio, &m2_amount, &m2_ratio, &m3_amount, &m3_frequency, &feedback });
      return params;
    }

    // ---------------------------------------------------------------- six-operator FM
    // The voice patch (operators, envelopes, algorithm, LFO) is the module's state; these are
    // the performance controls around it.
    const std::vector<ParamSpec>& fm6Params() {
      static const ValueDetails wheel_pitch = makeDetails("wheel_pitch", 0, 1, 0.5f, 100, "%", "Wheel Pitch");
      static const ValueDetails wheel_amp = makeDetails("wheel_amp", 0, 1, 0, 100, "%", "Wheel Amp");
      static const ValueDetails wheel_eg = makeDetails("wheel_eg", 0, 1, 0, 100, "%", "Wheel EG Bias");
      static const ValueDetails pressure_pitch = makeDetails("pressure_pitch", 0, 1, 0, 100, "%", "Pressure Pitch");
      static const ValueDetails pressure_amp = makeDetails("pressure_amp", 0, 1, 0, 100, "%", "Pressure Amp");
      static const ValueDetails pressure_eg = makeDetails("pressure_eg", 0, 1, 0, 100, "%", "Pressure EG Bias");
      static const ValueDetails brightness = makeDetails("brightness", -1, 1, 0, 100, "%", "Brightness");
      static const ValueDetails time = makeDetails("time", -1, 1, 0, 100, "%", "Time");
      static const std::vector<ParamSpec> params = framedParams(
          { &wheel_pitch, &wheel_amp, &wheel_eg, &pressure_pitch, &pressure_amp, &pressure_eg, &brightness, &time });
      return params;
    }

    // Plays the module's patch; hears key up, velocity, the wheel and pressure; keeps a
    // released voice alive until its carriers' envelopes have finished.
    class Fm6Node : public FramedGeneratorNode<Fm6Generator> {
      public:
        Fm6Node(const NodeType& type, std::string id) :
            FramedGeneratorNode<Fm6Generator>(type, std::move(id)), patch_(std::make_shared<Fm6Patch>()) { }

        std::shared_ptr<Fm6Patch> patch() const { return patch_; }
        poly_mask activeMask(int pair) const override { return active_[static_cast<size_t>(pair)]; }

      protected:
        void shareStateFrom(Node& primary) override { patch_ = static_cast<Fm6Node&>(primary).patch_; }

        void build(const PrepareInfo& info) override {
          FramedGeneratorNode<Fm6Generator>::build(info);
          Fm6Generator* kernel = built();
          kernel->setPatch(patch_);
          kernel->plug(&this->voice().voice_event, Fm6Generator::kEvent);
          kernel->plug(&this->voice().velocity, Fm6Generator::kVelocity);
          kernel->plug(&this->voice().mod_wheel, Fm6Generator::kModWheel);
          kernel->plug(&this->voice().aftertouch, Fm6Generator::kPressure);
          kernel->plug(&this->voice().active_mask, Fm6Generator::kActive);
          kernel->plug(&this->voice().held, Fm6Generator::kHeld);
        }

        void postProcess(const ProcessContext& context) override {
          auto* kernel = static_cast<Fm6Generator*>(kernelFor(context.slot, 0));
          active_[static_cast<size_t>(context.slot)] = kernel ? kernel->playing() : poly_mask(0);
        }

      private:
        std::shared_ptr<Fm6Patch> patch_;
        std::array<poly_mask, kMaxVoicePairs> active_ = {};
    };

    const std::vector<ParamSpec>& sineParams() {
      // Our six, then Surge XT's further shapes by its own numbering (2 to 29 in its menu).
      static const std::string kShapes[] = { "Sine", "Half Sine", "Abs Sine", "Quarter", "Pulse Sine", "Double",
                                             "Shape 2", "Shape 3", "Shape 4", "Shape 5", "Shape 6", "Shape 7", "Shape 8", "Shape 9", "Shape 10", "Shape 11", "Shape 12", "Shape 13", "Shape 14", "Shape 15", "Shape 16", "Shape 17", "Shape 18", "Shape 19", "Shape 20", "Shape 21", "Shape 22", "Shape 23", "Shape 24", "Shape 25", "Shape 26", "Shape 27", "Shape 28", "Shape 29" };
      static const ValueDetails shape = makeDetails("shape", 0, 33, 0, 1, "", "Shape", kShapes);
      static const ValueDetails feedback = makeDetails("feedback", 0, 1, 0, 100, "%", "Feedback");
      static const ValueDetails low_cut = makeDetails("low_cut", 0, 1, 0, 100, "%", "Low Cut");
      static const ValueDetails high_cut = makeDetails("high_cut", 0, 1, 1, 100, "%", "High Cut");
      static const ValueDetails voices = makeDetails("unison_voices", 1, 16, 1, 1, "v", "Voices");
      static const ValueDetails detune = makeDetails("unison_detune", 0, 1, 0.2f, 100, "%", "Detune");
      static const std::vector<ParamSpec> params = framedParams({ &shape, &feedback, &low_cut, &high_cut, &voices, &detune });
      return params;
    }

    const std::vector<ParamSpec>& aliasParams() {
      static const std::string kShapes[] = { "Saw", "Pulse", "Triangle", "Sine", "Noise" };
      static const ValueDetails shape = makeDetails("shape", 0, 4, 0, 1, "", "Shape", kShapes);
      static const ValueDetails wrap = makeDetails("wrap", 0, 1, 0, 100, "%", "Wrap");
      static const ValueDetails mask = makeDetails("mask", 0, 1, 0, 255, "", "Mask");
      static const ValueDetails threshold = makeDetails("threshold", 0, 1, 0.5f, 100, "%", "Threshold");
      static const ValueDetails bitcrush = makeDetails("bitcrush", 0, 1, 0, 100, "%", "Bitcrush");
      static const ValueDetails voices = makeDetails("unison_voices", 1, 16, 1, 1, "v", "Voices");
      static const ValueDetails detune = makeDetails("unison_detune", 0, 1, 0.2f, 100, "%", "Detune");
      static const std::vector<ParamSpec> params =
          framedParams({ &shape, &wrap, &mask, &threshold, &bitcrush, &voices, &detune });
      return params;
    }

    const std::vector<ParamSpec>& modalParams() {
      static const std::string kBodies[] = { "String",  "Bar",        "Plate",     "Membrane", "Tube",
                                             "Bell",    "Marimba",    "Vibraphone", "Xylophone", "Kalimba" };
      static const std::string kExciters[] = { "Mallet", "Noise", "Bow" };
      static const ValueDetails body = makeDetails("body", 0, 9, 1, 1, "", "Body", kBodies);
      static const ValueDetails exciter_type = makeDetails("exciter_type", 0, 2, 0, 1, "", "Exciter", kExciters);
      static const ValueDetails modes = makeDetails("modes", 1, 24, 16, 1, "", "Modes");
      static const ValueDetails hardness = makeDetails("hardness", 0, 1, 0.6f, 100, "%", "Hardness");
      static const ValueDetails position = makeDetails("position", 0, 1, 0.3f, 100, "%", "Position");
      static const ValueDetails decay = makeDetails("decay", 0, 1, 0.6f, 100, "%", "Decay");
      static const ValueDetails damping = makeDetails("damping", 0, 1, 0.4f, 100, "%", "Damping");
      static const ValueDetails inharmonic = makeDetails("inharmonic", 0, 1, 0, 100, "%", "Inharm");
      static const ValueDetails noise = makeDetails("noise", 0, 1, 0.1f, 100, "%", "Noise");
      static const ValueDetails sustain = makeDetails("sustain", 0, 1, 0, 0, "", "Sustain");
      static const std::vector<ParamSpec> params = framedParams(
          { &body, &exciter_type, &modes, &hardness, &position, &decay, &damping, &inharmonic, &noise, &sustain });
      return params;
    }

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
      "gen.wavetable", Polyphony::kPoly, oscillatorParams(), kNumGeneratorInputs, 2, 0, kNoFlags, &create<WavetableOscillatorNode>
    };
    return type;
  }

  const NodeType& samplerType() {
    static const NodeType type = { "gen.sampler", Polyphony::kPoly,    samplerParams(), kNumGeneratorInputs, 2, 0,
                                   kNoFlags,      &create<SamplerNode> };
    return type;
  }

  const NodeType& analogOscillatorType() {
    static const NodeType type = { "gen.analog", Polyphony::kPoly,               analogParams(), kNumGeneratorInputs, 2, 0,
                                   kNoFlags,     &create<AnalogOscillatorNode> };
    return type;
  }

  const NodeType& noiseType() {
    static const NodeType type = { "gen.noise", Polyphony::kPoly,  noiseParams(), kNumGeneratorInputs, 2, 0,
                                   kNoFlags,    &create<NoiseNode> };
    return type;
  }

  const NodeType& stringType() {
    static const NodeType type = { "gen.string", Polyphony::kPoly, stringParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<FramedGeneratorNode<StringGenerator>> };
    return type;
  }

  const NodeType& fmType() {
    static const NodeType type = { "gen.fm", Polyphony::kPoly, fmParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<FramedGeneratorNode<FmGenerator>> };
    return type;
  }

  const NodeType& fm6Type() {
    static const NodeType type = { "gen.fm6", Polyphony::kPoly, fm6Params(), kNumGeneratorInputs, 2, 0, kVoiceLifetime,
                                   &create<Fm6Node> };
    return type;
  }

  std::shared_ptr<Fm6Patch> nodeFm6Patch(Node& node) {
    auto* fm = dynamic_cast<Fm6Node*>(&node);
    return fm ? fm->patch() : nullptr;
  }

  const NodeType& sineType() {
    static const NodeType type = { "gen.sine", Polyphony::kPoly, sineParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<FramedGeneratorNode<SineGenerator>> };
    return type;
  }

  const NodeType& aliasType() {
    static const NodeType type = { "gen.alias", Polyphony::kPoly, aliasParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<FramedGeneratorNode<AliasGenerator>> };
    return type;
  }

  const NodeType& grainType() {
    static const NodeType type = { "gen.grain", Polyphony::kPoly, grainParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<GrainNode> };
    return type;
  }

  const NodeType& harmonicType() {
    static const NodeType type = { "gen.harmonic", Polyphony::kPoly, harmonicParams(), kNumGeneratorInputs, 2, 0,
                                   kNoFlags, &create<HarmonicNode> };
    return type;
  }

  const NodeType& multiType() {
    static const NodeType type = { "gen.multi", Polyphony::kPoly, multiParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<MultisampleNode> };
    return type;
  }

  const NodeType& spectralType() {
    static const NodeType type = { "gen.spectral", Polyphony::kPoly, spectralParams(), kNumGeneratorInputs, 2, 0,
                                   kNoFlags, &create<SpectralNode> };
    return type;
  }

  const NodeType& inputType() {
    static const NodeType type = { "gen.input", Polyphony::kPoly, inputParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<InputNode> };
    return type;
  }

  const NodeType& twistType() {
    static const NodeType type = { "gen.twist", Polyphony::kPoly, twistParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<TwistNode> };
    return type;
  }

  const NodeType& modalType() {
    static const NodeType type = { "gen.modal", Polyphony::kPoly, modalParams(), kNumGeneratorInputs, 2, 0, kNoFlags,
                                   &create<FramedGeneratorNode<ModalGenerator>> };
    return type;
  }

  // ---------------------------------------------------------------- one generator driving another
  namespace {
    class DriveNode : public Node {
      public:
        using Node::Node;

        void setRows(const DriveRow* rows, int count) {
          for (int r = 0; r < kMaxDrives; ++r) {
            targets_[r].store(r < count ? rows[r].target : kDrivePhase, std::memory_order_relaxed);
            amounts_[r].store(r < count ? utils::clamp(rows[r].amount, 0.0f, 1.0f) : 0.0f, std::memory_order_relaxed);
          }
        }

      protected:
        // The rows are set on the node itself; its twins (the voices other contexts run)
        // read them from there, or those voices would go undriven.
        void shareStateFrom(Node& primary) override { rows_ = &static_cast<DriveNode&>(primary); }

      public:
        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          poly_float* outs[kNumDriveTargets] = { audioOutput(kDrivePhase)->buffer, audioOutput(kDrivePitch)->buffer,
                                                 audioOutput(kDriveLevel)->buffer };
          utils::zeroBuffer(outs[kDrivePhase], n);
          utils::zeroBuffer(outs[kDrivePitch], n);
          poly_float* level = outs[kDriveLevel];
          for (int i = 0; i < n; ++i)
            level[i] = 1.0f;
          for (int r = 0; r < kMaxDrives; ++r) {
            const Output* source = audioInput(r);
            int target = utils::iclamp(rows_->targets_[r].load(std::memory_order_relaxed), 0, kNumDriveTargets - 1);
            // The amount glides over the block; a changed target starts from nothing.
            mono_float amount = rows_->amounts_[r].load(std::memory_order_relaxed);
            mono_float from = last_target_[context.slot][r] == target ? last_amount_[context.slot][r] : 0.0f;
            last_amount_[context.slot][r] = amount;
            last_target_[context.slot][r] = target;
            if (source == Node::silence() || (amount == 0.0f && from == 0.0f))
              continue;
            const poly_float* in = source->buffer;
            mono_float step = (amount - from) / n;
            if (target == kDriveLevel) {
              // Ring modulation, mixed in: none of it leaves the level alone.
              for (int i = 0; i < n; ++i) {
                from += step;
                level[i] *= poly_float(1.0f - from) + in[i] * from;
              }
            }
            else {
              mono_float depth = target == kDrivePhase ? kDrivePhaseCycles : kDrivePitchSemitones;
              poly_float* out = outs[target];
              for (int i = 0; i < n; ++i) {
                from += step;
                out[i] += in[i] * (from * from * depth);
              }
            }
          }
          for (int i = 0; i < n; ++i)
            level[i] -= 1.0f;
        }

      private:
        DriveNode* rows_ = this;
        std::atomic<int> targets_[kMaxDrives] = {};
        std::atomic<mono_float> amounts_[kMaxDrives] = {};
        mono_float last_amount_[kNumStateSlots][kMaxDrives] = {};
        int last_target_[kNumStateSlots][kMaxDrives] = {};
    };

    class RingNode : public Node {
      public:
        using Node::Node;

        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          const poly_float* in = audioInput(0)->buffer;
          const poly_float* gain = audioInput(1)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          for (int i = 0; i < n; ++i)
            out[i] = in[i] * (gain[i] + 1.0f);
        }
    };
  } // namespace

  const NodeType& driveType() {
    static const NodeType type = { "gen.drive", Polyphony::kPoly, {}, kMaxDrives, kNumDriveTargets, 0, kNoFlags,
                                   &create<DriveNode> };
    return type;
  }

  void setDriveRows(Node& node, const DriveRow* rows, int count) {
    if (auto* drive = dynamic_cast<DriveNode*>(&node))
      drive->setRows(rows, count);
  }

  const NodeType& ringType() {
    static const NodeType type = { "gen.ring", Polyphony::kPoly, {}, 2, 1, 0, kNoFlags, &create<RingNode> };
    return type;
  }

  unsigned driveTargets(std::string_view type) {
    const unsigned phase = 1u << kDrivePhase, pitch = 1u << kDrivePitch, level = 1u << kDriveLevel;
    if (type == "gen.fm6")
      return pitch | level;
    if (type == "gen.wavetable" || type == "gen.fm" || type == "gen.sine" || type == "gen.alias")
      return phase | pitch | level;
    if (type == "gen.analog" || type == "gen.sampler" || type == "gen.grain" || type == "gen.multi")
      return pitch | level;
    return level;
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
    auto* holder = dynamic_cast<SampleHolder*>(&node);
    return holder ? holder->builtSample() : nullptr;
  }

  void setNodeMultisample(Node& node, std::shared_ptr<const MultisampleData> data) {
    auto* multi = dynamic_cast<MultisampleNode*>(&node);
    if (multi && multi->slot())
      multi->slot()->data = std::move(data);
  }

  std::shared_ptr<const MultisampleData> nodeMultisample(Node& node) {
    auto* multi = dynamic_cast<MultisampleNode*>(&node);
    return multi && multi->slot() ? multi->slot()->data : nullptr;
  }

  void analyseSpectral(Node& node) {
    auto* spectral = dynamic_cast<SpectralNode*>(&node);
    Sample* sample = spectral ? spectral->builtSample() : nullptr;
    if (!sample || !spectral->slot())
      return;
    spectral->slot()->data = SpectralData::analyse(sample->buffer(), sample->originalLength(), sample->sampleRate());
  }

  Sample* nodeSampleSlot(Node& node, int slot) {
    auto* grains = dynamic_cast<GrainNode*>(&node);
    if (!grains)
      return slot == 0 ? nodeSample(node) : nullptr;
    if (!grains->grains() || slot < 0 || slot >= GrainGenerator::kNumSlots)
      return nullptr;
    return slot == 0 || (grains->grains()->filled() & (1u << slot)) ? grains->grains()->getSample(slot) : nullptr;
  }

  Sample* nodeSampleSlotForLoading(Node& node, int slot) {
    auto* grains = dynamic_cast<GrainNode*>(&node);
    if (!grains || !grains->grains() || slot < 0 || slot >= GrainGenerator::kNumSlots)
      return nullptr;
    return grains->grains()->getSample(slot);
  }

  void setNodeSampleSlots(Node& node, unsigned filled) {
    auto* grains = dynamic_cast<GrainNode*>(&node);
    if (grains && grains->grains())
      grains->grains()->setFilled(filled);
  }

  PartialSets* nodePartials(Node& node) {
    auto* harmonic = dynamic_cast<HarmonicNode*>(&node);
    return harmonic ? harmonic->sets() : nullptr;
  }
} // namespace modulith::graph
