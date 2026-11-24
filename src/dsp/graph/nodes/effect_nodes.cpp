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

// Effects (mono, lane): chorus, compressor, delay, distortion, equalizer, flanger, phaser
// and reverb. Processing mirrors the upstream *Module::processWithInput functions; the
// tempo-sync switches are computed inline.

#include "node_library.h"
#include "node_params.h"

#include "compressor.h"
#include "delay.h"
#include "digital_svf.h"
#include "distortion.h"
#include "futils.h"
#include "phaser.h"
#include "reverb.h"
#include "synth_constants.h"
#include "utils.h"

#include <array>

namespace modulith::graph {
  namespace {
    // A mono effect: audio input 0 → audio output 0.
    class EffectNode : public KernelNode {
      public:
        using KernelNode::KernelNode;

      protected:
        const poly_float* in() const { return audioInput(0)->buffer; }
        poly_float* out() { return audioOutput(0)->buffer; }
        mono_float sampleRate() const { return prepareInfo().sample_rate * prepareInfo().oversample; }
        poly_float value(int param) { return paramOut(param)->buffer[0]; }
        poly_float synced(int frequency, int tempo, int sync) {
          return tempoFrequency(value(frequency), value(tempo), value(sync), prepareInfo().beats_per_second->buffer[0],
                                0.0f, 0.0f, 0.0f);
        }
        Output* constant(mono_float value) {
          Output* output = addControlOutput();
          output->buffer[0] = value;
          return output;
        }
    };

    // ---------------------------------------------------------------- chorus
    enum ChorusParam {
      kChorusFrequency,
      kChorusTempo,
      kChorusFeedback,
      kChorusWet,
      kChorusCutoff,
      kChorusSpread,
      kChorusModDepth,
      kChorusDelay1,
      kChorusDelay2,
      kChorusVoices,
      kChorusSync
    };

    class ChorusNode : public EffectNode {
      public:
        static constexpr mono_float kMaxChorusModulation = 0.03f;
        static constexpr mono_float kMaxChorusDelay = 0.08f;
        static constexpr int kMaxDelayPairs = 4;

        using EffectNode::EffectNode;

        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          const poly_float* audio_in = in();
          poly_float* audio_out = out();

          poly_float frequency = synced(kChorusFrequency, kChorusTempo, kChorusSync);
          last_frequency_ = frequency;
          phase_ = utils::mod(phase_ + (frequency * n) * (1.0f / sampleRate()));

          for (int s = 0; s < n; ++s) {
            poly_float sample = audio_in[s] & constants::kFirstMask;
            audio_out[s] = sample + utils::swapVoices(sample);
          }

          int num_voices = static_cast<int>(value(kChorusVoices)[0]);
          num_voices = utils::iclamp(num_voices, 0, kMaxDelayPairs);
          for (int i = last_num_voices_; i < num_voices; ++i)
            delays_[i]->reset(constants::kFullMask);
          last_num_voices_ = num_voices;

          poly_float delay_time = utils::maskLoad(value(kChorusDelay2), value(kChorusDelay1), constants::kFirstMask);
          poly_float average_delay = (delay_time + utils::swapVoices(delay_time)) * 0.5f;
          for (int i = 0; i < num_voices; ++i) {
            float pair_offset = i * 0.25f / num_voices;
            poly_float right_offset = poly_float(0.25f) & constants::kRightMask;
            poly_float phase = phase_ + right_offset + (poly_float(0.5f) & ~constants::kFirstMask) + pair_offset;
            poly_float mod_depth = value(kChorusModDepth) * kMaxChorusModulation;
            poly_float mod = utils::sin(phase * kPi * 2.0f) * 0.5f + 1.0f;
            float delay_t = i > 0 ? i / (num_voices - 1.0f) : 0.0f;
            poly_float delay = mod * mod_depth + utils::interpolate(delay_time, average_delay, delay_t);
            delay_frequencies_[i]->buffer[0] = poly_float(1.0f) / utils::max(0.00001f, delay);
            delays_[i]->processWithInput(audio_out, n);
          }

          poly_float current_wet = wet_;
          poly_float current_dry = dry_;
          poly_float wet_value = utils::clamp(value(kChorusWet), 0.0f, 1.0f);
          wet_ = futils::equalPowerFade(wet_value);
          dry_ = futils::equalPowerFadeInverse(wet_value);
          mono_float tick = 1.0f / n;
          poly_float delta_wet = (wet_ - current_wet) * tick;
          poly_float delta_dry = (dry_ - current_dry) * tick;

          utils::zeroBuffer(audio_out, n);
          for (int i = 0; i < num_voices; ++i) {
            const poly_float* delay_out = delays_[i]->output()->buffer;
            for (int s = 0; s < n; ++s) {
              poly_float sample_out = delay_out[s] * 0.5f;
              audio_out[s] += sample_out + utils::swapVoices(sample_out);
            }
          }
          for (int s = 0; s < n; ++s) {
            current_dry += delta_dry;
            current_wet += delta_wet;
            audio_out[s] = current_dry * audio_in[s] + current_wet * audio_out[s];
          }
        }

      protected:
        void build(const PrepareInfo& info) override {
          const Output* style = constant(MultiDelay::kMono);
          int max_samples = kMaxChorusDelay * kMaxSampleRate + 1;
          for (int i = 0; i < kMaxDelayPairs; ++i) {
            delay_frequencies_[i] = addControlOutput();
            auto* delay = addKernel(std::make_unique<MultiDelay>(max_samples));
            delay->plug(delay_frequencies_[i], MultiDelay::kFrequency);
            delay->plug(paramOut(kChorusFeedback), MultiDelay::kFeedback);
            delay->plug(one(), MultiDelay::kWet);
            delay->plug(paramOut(kChorusCutoff), MultiDelay::kFilterCutoff);
            delay->plug(paramOut(kChorusSpread), MultiDelay::kFilterSpread);
            delay->plug(style, MultiDelay::kStyle);
            delays_[i] = delay;
          }
        }

      public:
        // Live: one over each delay line's time, four lanes a pair.
        int liveOutputs(int, const Output** outputs) override {
          for (int i = 0; i < kMaxDelayPairs; ++i)
            outputs[i] = delay_frequencies_[i];
          return delay_frequencies_[0] ? kMaxDelayPairs : 0;
        }

      private:
        std::array<MultiDelay*, kMaxDelayPairs> delays_ = {};
        std::array<Output*, kMaxDelayPairs> delay_frequencies_ = {};
        poly_float phase_ = 0.0f;
        poly_float wet_ = 0.0f;
        poly_float dry_ = 0.0f;
        int last_num_voices_ = 0;
        poly_float last_frequency_ = 0.0f;

      public:
        void correctToTime(double seconds) override {
          phase_ = utils::getCycleOffsetFromSeconds(seconds, last_frequency_);
        }
    };

    // ---------------------------------------------------------------- compressor
    enum CompressorParam {
      kCompAttack,
      kCompRelease,
      kCompLowGain,
      kCompBandGain,
      kCompHighGain,
      kCompMix,
      kCompEnabledBands,
      kCompLowUpperRatio,
      kCompBandUpperRatio,
      kCompHighUpperRatio,
      kCompLowLowerRatio,
      kCompBandLowerRatio,
      kCompHighLowerRatio,
      kCompLowUpperThreshold,
      kCompBandUpperThreshold,
      kCompHighUpperThreshold,
      kCompLowLowerThreshold,
      kCompBandLowerThreshold,
      kCompHighLowerThreshold
    };

    class CompressorNode : public EffectNode {
      public:
        using EffectNode::EffectNode;
        void process(const ProcessContext& context) override {
          compressor_->processWithInput(in(), context.num_samples);
        }
        // Live: mean-squared level of each band going in (low, band, high), then coming out.
        int liveOutputs(int, const Output** outputs) override {
          if (!compressor_)
            return 0;
          static constexpr int kMeters[] = { MultibandCompressor::kLowInputMeanSquared,
                                             MultibandCompressor::kBandInputMeanSquared,
                                             MultibandCompressor::kHighInputMeanSquared,
                                             MultibandCompressor::kLowOutputMeanSquared,
                                             MultibandCompressor::kBandOutputMeanSquared,
                                             MultibandCompressor::kHighOutputMeanSquared };
          for (int i = 0; i < 6; ++i)
            outputs[i] = compressor_->output(kMeters[i]);
          return 6;
        }

      protected:
        void build(const PrepareInfo& info) override {
          compressor_ = addKernel(std::make_unique<MultibandCompressor>());
          compressor_->useOutput(Node::audioOutput(0), 0);
          static constexpr int kInputs[] = { MultibandCompressor::kAttack,
                                             MultibandCompressor::kRelease,
                                             MultibandCompressor::kLowOutputGain,
                                             MultibandCompressor::kBandOutputGain,
                                             MultibandCompressor::kHighOutputGain,
                                             MultibandCompressor::kMix,
                                             MultibandCompressor::kEnabledBands,
                                             MultibandCompressor::kLowUpperRatio,
                                             MultibandCompressor::kBandUpperRatio,
                                             MultibandCompressor::kHighUpperRatio,
                                             MultibandCompressor::kLowLowerRatio,
                                             MultibandCompressor::kBandLowerRatio,
                                             MultibandCompressor::kHighLowerRatio,
                                             MultibandCompressor::kLowUpperThreshold,
                                             MultibandCompressor::kBandUpperThreshold,
                                             MultibandCompressor::kHighUpperThreshold,
                                             MultibandCompressor::kLowLowerThreshold,
                                             MultibandCompressor::kBandLowerThreshold,
                                             MultibandCompressor::kHighLowerThreshold };
          for (int p = 0; p < static_cast<int>(std::size(kInputs)); ++p)
            compressor_->plug(paramOut(p), kInputs[p]);
        }

      private:
        MultibandCompressor* compressor_ = nullptr;
    };

    // ---------------------------------------------------------------- delay
    enum DelayParam {
      kDelayFrequency,
      kDelayTempo,
      kDelayAuxFrequency,
      kDelayAuxTempo,
      kDelayFeedback,
      kDelayWet,
      kDelayFilterCutoff,
      kDelayFilterSpread,
      kDelayStyle,
      kDelaySync,
      kDelayAuxSync
    };

    class DelayNode : public EffectNode {
      public:
        static constexpr mono_float kMaxDelayTime = 4.0f;
        using EffectNode::EffectNode;

        void prepare(const PrepareInfo& info) override {
          EffectNode::prepare(info);
          delay_->setMaxSamples(kMaxDelayTime * info.sample_rate * info.oversample);
        }

        void process(const ProcessContext& context) override {
          frequency_->buffer[0] = synced(kDelayFrequency, kDelayTempo, kDelaySync);
          frequency_aux_->buffer[0] = synced(kDelayAuxFrequency, kDelayAuxTempo, kDelayAuxSync);
          delay_->processWithInput(in(), context.num_samples);
        }

      protected:
        void build(const PrepareInfo& info) override {
          frequency_ = addControlOutput();
          frequency_aux_ = addControlOutput();
          delay_ = addKernel(std::make_unique<StereoDelay>(kMaxDelayTime * info.sample_rate * info.oversample));
          delay_->useOutput(Node::audioOutput(0));
          delay_->plug(frequency_, StereoDelay::kFrequency);
          delay_->plug(frequency_aux_, StereoDelay::kFrequencyAux);
          delay_->plug(paramOut(kDelayFeedback), StereoDelay::kFeedback);
          delay_->plug(paramOut(kDelayWet), StereoDelay::kWet);
          delay_->plug(paramOut(kDelayStyle), StereoDelay::kStyle);
          delay_->plug(paramOut(kDelayFilterCutoff), StereoDelay::kFilterCutoff);
          delay_->plug(paramOut(kDelayFilterSpread), StereoDelay::kFilterSpread);
        }

      private:
        StereoDelay* delay_ = nullptr;
        Output* frequency_ = nullptr;
        Output* frequency_aux_ = nullptr;
    };

    // ---------------------------------------------------------------- distortion
    enum DistortionParam {
      kDistDrive,
      kDistMix,
      kDistFilterCutoff,
      kDistFilterResonance,
      kDistFilterBlend,
      kDistType,
      kDistFilterOrder
    };

    class DistortionNode : public EffectNode {
      public:
        using EffectNode::EffectNode;

        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          int slot = context.slot;
          Processor* distortion = kernelFor(slot, 0);
          Processor* filter = kernelFor(slot, 1);
          mono_float order = value(kDistFilterOrder)[0];
          if (order < 1.0f)
            distortion->processWithInput(in(), n);
          else if (order > 1.0f) {
            distortion->processWithInput(in(), n);
            filter->processWithInput(out(), n);
          }
          else {
            filter->processWithInput(in(), n);
            distortion->processWithInput(out(), n);
          }

          poly_mask reset = poly() ? voice().resetMask() : poly_mask(0);
          poly_float mix = utils::clamp(value(kDistMix), 0.0f, 1.0f);
          poly_float current = utils::maskLoad(mix_[slot], mix, reset);
          mix_[slot] = mix;
          poly_float delta = (mix - current) * (1.0f / n);
          poly_float* audio_out = out();
          const poly_float* audio_in = in();
          for (int i = 0; i < n; ++i) {
            current += delta;
            audio_out[i] = utils::interpolate(audio_in[i], audio_out[i], current);
          }
        }

      protected:
        void build(const PrepareInfo& info) override {
          distortion_ = addKernel(std::make_unique<Distortion>());
          distortion_->setPerVoice(poly());
          distortion_->useOutput(Node::audioOutput(0));
          distortion_->plug(paramOut(kDistType), Distortion::kType);
          distortion_->plug(paramOut(kDistDrive), Distortion::kDrive);
          filter_ = addKernel(std::make_unique<DigitalSvf>());
          filter_->useOutput(Node::audioOutput(0));
          filter_->plug(paramOut(kDistFilterCutoff), DigitalSvf::kMidiCutoff);
          filter_->plug(paramOut(kDistFilterResonance), DigitalSvf::kResonance);
          filter_->plug(paramOut(kDistFilterBlend), DigitalSvf::kPassBlend);
          filter_->setDriveCompensation(false);
          filter_->setBasic(true);
        }

      private:
        Distortion* distortion_ = nullptr;
        DigitalSvf* filter_ = nullptr;
        std::array<poly_float, kNumStateSlots> mix_ = {};
    };

    // ---------------------------------------------------------------- equalizer
    enum EqParam {
      kEqLowCutoff,
      kEqBandCutoff,
      kEqHighCutoff,
      kEqLowResonance,
      kEqBandResonance,
      kEqHighResonance,
      kEqLowGain,
      kEqBandGain,
      kEqHighGain,
      kEqLowMode,
      kEqBandMode,
      kEqHighMode
    };

    class EqualizerNode : public EffectNode {
      public:
        using EffectNode::EffectNode;

        void process(const ProcessContext& context) override {
          int n = context.num_samples;
          int slot = context.slot;
          Processor* low = kernelFor(slot, value(kEqLowMode)[0] ? 0 : 1);
          Processor* band = kernelFor(slot, value(kEqBandMode)[0] ? 3 : 2);
          Processor* high = kernelFor(slot, value(kEqHighMode)[0] ? 4 : 5);
          low->processWithInput(in(), n);
          band->processWithInput(low->output()->buffer, n);
          high->processWithInput(band->output()->buffer, n);
        }

      protected:
        void build(const PrepareInfo& info) override {
          const Output* pass = constant(DigitalSvf::k12Db);
          const Output* notch_style = constant(DigitalSvf::kNotchPassSwap);
          const Output* shelving = constant(DigitalSvf::kShelving);
          const Output* blend_two = constant(2.0f);

          auto make = [&](bool basic) {
            auto* filter = addKernel(std::make_unique<DigitalSvf>());
            if (basic) {
              filter->setDriveCompensation(false);
              filter->setBasic(true);
            }
            return filter;
          };
          high_pass_ = make(true);
          low_shelf_ = make(false);
          band_shelf_ = make(false);
          notch_ = make(true);
          low_pass_ = make(true);
          high_shelf_ = make(false);
          low_pass_->useOutput(Node::audioOutput(0));
          high_shelf_->useOutput(Node::audioOutput(0));

          high_pass_->plug(pass, DigitalSvf::kStyle);
          high_pass_->plug(blend_two, DigitalSvf::kPassBlend);
          high_pass_->plug(paramOut(kEqLowCutoff), DigitalSvf::kMidiCutoff);
          high_pass_->plug(paramOut(kEqLowResonance), DigitalSvf::kResonance);
          low_shelf_->plug(shelving, DigitalSvf::kStyle);
          low_shelf_->plug(zero(), DigitalSvf::kPassBlend);
          low_shelf_->plug(paramOut(kEqLowCutoff), DigitalSvf::kMidiCutoff);
          low_shelf_->plug(paramOut(kEqLowResonance), DigitalSvf::kResonance);
          low_shelf_->plug(paramOut(kEqLowGain), DigitalSvf::kGain);
          band_shelf_->plug(shelving, DigitalSvf::kStyle);
          band_shelf_->plug(one(), DigitalSvf::kPassBlend);
          band_shelf_->plug(paramOut(kEqBandCutoff), DigitalSvf::kMidiCutoff);
          band_shelf_->plug(paramOut(kEqBandResonance), DigitalSvf::kResonance);
          band_shelf_->plug(paramOut(kEqBandGain), DigitalSvf::kGain);
          notch_->plug(notch_style, DigitalSvf::kStyle);
          notch_->plug(one(), DigitalSvf::kPassBlend);
          notch_->plug(paramOut(kEqBandCutoff), DigitalSvf::kMidiCutoff);
          notch_->plug(paramOut(kEqBandResonance), DigitalSvf::kResonance);
          low_pass_->plug(pass, DigitalSvf::kStyle);
          low_pass_->plug(zero(), DigitalSvf::kPassBlend);
          low_pass_->plug(paramOut(kEqHighCutoff), DigitalSvf::kMidiCutoff);
          low_pass_->plug(paramOut(kEqHighResonance), DigitalSvf::kResonance);
          high_shelf_->plug(shelving, DigitalSvf::kStyle);
          high_shelf_->plug(blend_two, DigitalSvf::kPassBlend);
          high_shelf_->plug(paramOut(kEqHighCutoff), DigitalSvf::kMidiCutoff);
          high_shelf_->plug(paramOut(kEqHighResonance), DigitalSvf::kResonance);
          high_shelf_->plug(paramOut(kEqHighGain), DigitalSvf::kGain);
        }

      private:
        DigitalSvf* high_pass_ = nullptr;
        DigitalSvf* low_shelf_ = nullptr;
        DigitalSvf* band_shelf_ = nullptr;
        DigitalSvf* notch_ = nullptr;
        DigitalSvf* low_pass_ = nullptr;
        DigitalSvf* high_shelf_ = nullptr;
    };

    // ---------------------------------------------------------------- flanger
    enum FlangerParam {
      kFlangerFrequency,
      kFlangerTempo,
      kFlangerCenter,
      kFlangerFeedback,
      kFlangerWet,
      kFlangerModDepth,
      kFlangerPhaseOffset,
      kFlangerSync
    };

    class FlangerNode : public EffectNode {
      public:
        static constexpr mono_float kModulationDelayBuffer = 0.0005f;
        static constexpr int kMaxSamples = 40000;
        using EffectNode::EffectNode;

        void process(const ProcessContext& context) override {
          static constexpr float kMaxFrequency = 20000.0f;
          int n = context.num_samples;
          poly_float frequency = synced(kFlangerFrequency, kFlangerTempo, kFlangerSync);
          last_frequency_ = frequency;
          phase_ = utils::mod(phase_ + (frequency * n) / sampleRate());
          poly_float phase_offset = value(kFlangerPhaseOffset);
          poly_float right_offset = phase_offset & constants::kRightMask;
          poly_float phase_total = phase_ - phase_offset / 2.0f + right_offset;
          poly_float mod = value(kFlangerModDepth) * (utils::triangleWave(phase_total) * 2.0f - 1.0f) + 1.0f;
          poly_float delay = poly_float(1.0f) / utils::midiNoteToFrequency(value(kFlangerCenter));
          delay = (delay - kModulationDelayBuffer) * mod + kModulationDelayBuffer;
          delay_frequency_->buffer[0] = poly_float(1.0f) / utils::max(delay, 1.0f / kMaxFrequency);
          delay_->processWithInput(in(), n);
        }

      protected:
        void build(const PrepareInfo& info) override {
          delay_frequency_ = addControlOutput();
          delay_ = addKernel(std::make_unique<StereoDelay>(kMaxSamples));
          delay_->useOutput(Node::audioOutput(0));
          delay_->plug(delay_frequency_, StereoDelay::kFrequency);
          delay_->plug(paramOut(kFlangerFeedback), StereoDelay::kFeedback);
          delay_->plug(paramOut(kFlangerWet), StereoDelay::kWet);
          delay_->plug(constant(StereoDelay::kClampedUnfiltered), StereoDelay::kStyle);
        }

      public:
        // Live: the comb's frequency (one over the swept delay).
        int liveOutputs(int, const Output** outputs) override {
          outputs[0] = delay_frequency_;
          return delay_frequency_ ? 1 : 0;
        }

      private:
        StereoDelay* delay_ = nullptr;
        Output* delay_frequency_ = nullptr;
        poly_float phase_ = 0.0f;
        poly_float last_frequency_ = 0.0f;

      public:
        void correctToTime(double seconds) override {
          phase_ = utils::getCycleOffsetFromSeconds(seconds, last_frequency_);
        }
    };

    // ---------------------------------------------------------------- phaser
    enum PhaserParam {
      kPhaserFrequency,
      kPhaserTempo,
      kPhaserFeedback,
      kPhaserWet,
      kPhaserCenter,
      kPhaserModDepth,
      kPhaserPhaseOffset,
      kPhaserBlend,
      kPhaserSync
    };

    class PhaserNode : public EffectNode {
      public:
        using EffectNode::EffectNode;

        void process(const ProcessContext& context) override {
          rate_->buffer[0] = synced(kPhaserFrequency, kPhaserTempo, kPhaserSync);
          phaser_->processWithInput(in(), context.num_samples);
        }

        void correctToTime(double seconds) override {
          if (phaser_)
            phaser_->correctToTime(seconds);
        }

      protected:
        void build(const PrepareInfo& info) override {
          rate_ = addControlOutput();
          cutoff_ = addControlOutput();
          phaser_ = addKernel(std::make_unique<Phaser>());
          phaser_->useOutput(Node::audioOutput(0), Phaser::kAudioOutput);
          phaser_->useOutput(cutoff_, Phaser::kCutoffOutput);
          phaser_->plug(rate_, Phaser::kRate);
          phaser_->plug(paramOut(kPhaserWet), Phaser::kMix);
          phaser_->plug(paramOut(kPhaserFeedback), Phaser::kFeedbackGain);
          phaser_->plug(paramOut(kPhaserCenter), Phaser::kCenter);
          phaser_->plug(paramOut(kPhaserModDepth), Phaser::kModDepth);
          phaser_->plug(paramOut(kPhaserPhaseOffset), Phaser::kPhaseOffset);
          phaser_->plug(paramOut(kPhaserBlend), Phaser::kBlend);
        }

      public:
        // Live: the swept cutoff, as a MIDI note.
        int liveOutputs(int, const Output** outputs) override {
          outputs[0] = cutoff_;
          return cutoff_ ? 1 : 0;
        }

      private:
        Phaser* phaser_ = nullptr;
        Output* rate_ = nullptr;
        Output* cutoff_ = nullptr;
    };

    // ---------------------------------------------------------------- reverb
    class ReverbNode : public EffectNode {
      public:
        using EffectNode::EffectNode;
        void process(const ProcessContext& context) override { reverb_->processWithInput(in(), context.num_samples); }

      protected:
        void build(const PrepareInfo& info) override {
          reverb_ = addKernel(std::make_unique<Reverb>());
          reverb_->useOutput(Node::audioOutput(0));
          static constexpr int kInputs[] = { Reverb::kDecayTime, Reverb::kPreLowCutoff, Reverb::kPreHighCutoff,
                                             Reverb::kLowCutoff, Reverb::kLowGain,      Reverb::kHighCutoff,
                                             Reverb::kHighGain,  Reverb::kChorusAmount, Reverb::kChorusFrequency,
                                             Reverb::kSize,      Reverb::kDelay,        Reverb::kWet };
          for (int p = 0; p < static_cast<int>(std::size(kInputs)); ++p)
            reverb_->plug(paramOut(p), kInputs[p]);
        }

      private:
        Reverb* reverb_ = nullptr;
    };

    template <typename T>
    std::unique_ptr<Node> create(const NodeType& type, std::string id) {
      return std::make_unique<T>(type, std::move(id));
    }

    template <typename T, Polyphony kPolyphony = Polyphony::kMono>
    const NodeType& effect(const char* id, const std::vector<ParamSpec>& params) {
      static const NodeType type = { id, kPolyphony, params, 1, 1, 0, kNoFlags, &create<T> };
      return type;
    }

    const std::vector<ParamSpec>& distortionParams() {
      static const std::vector<ParamSpec> params =
          buildParams("distortion",
                      { audio("drive", true), control("mix"), audio("filter_cutoff", true), control("filter_resonance"),
                        control("filter_blend"), plain("type"), plain("filter_order") });
      return params;
    }

    const std::vector<ParamSpec>& equalizerParams() {
      static const std::vector<ParamSpec> params = buildParams(
          "eq",
          { audio("low_cutoff", true), audio("band_cutoff", true), audio("high_cutoff", true), control("low_resonance"),
            control("band_resonance"), control("high_resonance"), control("low_gain"), control("band_gain"),
            control("high_gain"), plain("low_mode"), plain("band_mode"), plain("high_mode") });
      return params;
    }
  } // namespace

  const NodeType& chorusType() {
    static const std::vector<ParamSpec> params =
        buildParams("chorus",
                    { control("frequency"), control("tempo"), control("feedback"), control("dry_wet"),
                      control("cutoff"), control("spread"), control("mod_depth"), control("delay_1"),
                      control("delay_2"), plain("voices"), plain("sync") });
    return effect<ChorusNode>("fx.chorus", params);
  }

  const NodeType& compressorType() {
    static const std::vector<ParamSpec> params = buildParams(
        "compressor",
        { control("attack"), control("release"), control("low_gain"), control("band_gain"), control("high_gain"),
          control("mix"), plain("enabled_bands"), plain("low_upper_ratio"), plain("band_upper_ratio"),
          plain("high_upper_ratio"), plain("low_lower_ratio"), plain("band_lower_ratio"), plain("high_lower_ratio"),
          plain("low_upper_threshold"), plain("band_upper_threshold"), plain("high_upper_threshold"),
          plain("low_lower_threshold"), plain("band_lower_threshold"), plain("high_lower_threshold") });
    return effect<CompressorNode>("fx.compressor", params);
  }

  const NodeType& delayType() {
    static const std::vector<ParamSpec> params =
        buildParams("delay",
                    { control("frequency"), control("tempo"), control("aux_frequency"), control("aux_tempo"),
                      control("feedback"), control("dry_wet"), control("filter_cutoff"), control("filter_spread"),
                      plain("style"), plain("sync"), plain("aux_sync") });
    return effect<DelayNode>("fx.delay", params);
  }

  const NodeType& distortionType(Polyphony polyphony) {
    if (polyphony == Polyphony::kPoly)
      return effect<DistortionNode, Polyphony::kPoly>("insert.distortion", distortionParams());
    return effect<DistortionNode>("fx.distortion", distortionParams());
  }

  const NodeType& equalizerType(Polyphony polyphony) {
    if (polyphony == Polyphony::kPoly)
      return effect<EqualizerNode, Polyphony::kPoly>("insert.eq", equalizerParams());
    return effect<EqualizerNode>("fx.eq", equalizerParams());
  }

  const NodeType& flangerType() {
    static const std::vector<ParamSpec> params =
        buildParams("flanger",
                    { control("frequency"), control("tempo"), control("center"), control("feedback"),
                      control("dry_wet"), control("mod_depth"), control("phase_offset"), plain("sync") });
    return effect<FlangerNode>("fx.flanger", params);
  }

  const NodeType& phaserType() {
    static const std::vector<ParamSpec> params = buildParams(
        "phaser",
        { control("frequency"), control("tempo"), control("feedback"), control("dry_wet"), audio("center", true),
          control("mod_depth"), control("phase_offset"), control("blend"), plain("sync") });
    return effect<PhaserNode>("fx.phaser", params);
  }

  const NodeType& reverbType() {
    static const std::vector<ParamSpec> params = buildParams(
        "reverb",
        { control("decay_time"), control("pre_low_cutoff"), control("pre_high_cutoff"), control("low_shelf_cutoff"),
          control("low_shelf_gain"), control("high_shelf_cutoff"), control("high_shelf_gain"), control("chorus_amount"),
          control("chorus_frequency"), control("size"), control("delay"), control("dry_wet") });
    return effect<ReverbNode>("fx.reverb", params);
  }
} // namespace modulith::graph
