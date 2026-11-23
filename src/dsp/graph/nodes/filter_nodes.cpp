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

// Filters: one node type per model, poly (a generator insert) and mono (a lane effect).
// Wiring, keytracking and the dry/wet mix mirror the upstream FilterModule, CombModule and
// FormantModule, without keeping every model alive in every voice.

#include "node_library.h"
#include "node_params.h"

#include "comb_filter.h"
#include "digital_svf.h"
#include "diode_filter.h"
#include "dirty_filter.h"
#include "formant_filter.h"
#include "ladder_filter.h"
#include "phaser_filter.h"
#include "sallen_key_filter.h"
#include "utils.h"
#include "vocal_tract.h"

#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace modulith::graph {
  namespace {
    constexpr int kCombFeedbackSamples = 25000;

    enum FilterParam {
      kCutoff,
      kResonance,
      kDrive,
      kBlend,
      kMix,
      kKeytrack,
      kStyle,
      kBlendTranspose,
      kFormantX,
      kFormantY,
      kFormantTranspose,
      kFormantResonance,
      kFormantSpread
    };

    std::vector<ParamSpec> filterParams(Polyphony polyphony) {
      const char* prefix = polyphony == Polyphony::kPoly ? "filter_1" : "filter_fx";
      return buildParams(prefix,
                         { audio("cutoff", true), control("resonance"), control("drive"), control("blend"),
                           control("mix"), control("keytrack"), plain("style"), control("blend_transpose"),
                           audio("formant_x", true), audio("formant_y", true), audio("formant_transpose", true),
                           control("formant_resonance"), control("formant_spread") });
    }

    const char* const kModelIds[2][static_cast<int>(FilterModel::kNumModels)] = {
      { "filter.analog", "filter.dirty", "filter.ladder", "filter.digital", "filter.diode", "filter.formant",
        "filter.comb", "filter.phaser" },
      { "fx.filter.analog", "fx.filter.dirty", "fx.filter.ladder", "fx.filter.digital", "fx.filter.diode",
        "fx.filter.formant", "fx.filter.comb", "fx.filter.phaser" },
    };

    class FilterNode : public KernelNode {
      public:
        FilterNode(const NodeType& type, std::string id, FilterModel model) :
            KernelNode(type, std::move(id)), model_(model) { }

        void setAudioInput(int index, const Output* source) override {
          if (index == kFilterPitch && source == Node::silence())
            source = poly() ? &voice().note : centerNote();
          KernelNode::setAudioInput(index, source);
        }

        void process(const ProcessContext& context) override {
          int slot = context.slot;
          int n = context.num_samples;
          poly_mask reset = poly() ? voice().resetMask() : poly_mask(0);

          // Keytracking adds amount × (note - 60) to the cutoff, interpolated per block.
          poly_float keytrack =
              paramOut(kKeytrack)->buffer[0] * (audioInput(kFilterPitch)->buffer[0] - kMidiTrackCenter);
          poly_float keytrack_start = utils::maskLoad(last_keytrack_[slot], keytrack, reset);
          last_keytrack_[slot] = keytrack;
          poly_float keytrack_delta = (keytrack - keytrack_start) * (1.0f / n);
          const poly_float* cutoff = paramOut(kCutoff)->buffer;
          poly_float* cutoff_total = cutoff_total_->buffer;
          poly_float offset = keytrack_start;
          for (int i = 0; i < n; ++i) {
            offset += keytrack_delta;
            cutoff_total[i] = cutoff[i] + offset;
          }

          int kernel = 0;
          if (model_ == FilterModel::kFormant) {
            mono_float max_style = FormantFilter::kTotalFormantFilters - 1;
            kernel = static_cast<int>(utils::clamp(paramOut(kStyle)->buffer[0][0], 0.0f, max_style));
            if (kernel != last_style_[slot]) {
              kernelFor(slot, kernel)->reset(constants::kFullMask);
              last_style_[slot] = kernel;
            }
          }
          kernelFor(slot, kernel)->process(n);

          // Dry/wet mix.
          poly_float mix = utils::clamp(paramOut(kMix)->buffer[0], 0.0f, 1.0f);
          poly_float current = utils::maskLoad(last_mix_[slot], mix, reset);
          last_mix_[slot] = mix;
          poly_float delta = (mix - current) * (1.0f / n);
          poly_float* out = audioOutput(0)->buffer;
          const poly_float* in = audioInput(kFilterAudio)->buffer;
          for (int i = 0; i < n; ++i) {
            current += delta;
            out[i] = utils::interpolate(in[i], out[i], current);
          }
        }

      protected:
        void build(const PrepareInfo& info) override {
          cutoff_total_ = addAudioBuffer();
          const Output* reset = poly() ? static_cast<const Output*>(&voice().reset) : noTrigger();
          Output* out = Node::audioOutput(0);

          auto standard = [&](Processor* filter) {
            bindAudioInput(kFilterAudio, filter, SynthFilter::kAudio);
            filter->plug(reset, SynthFilter::kReset);
            filter->plug(cutoff_total_, SynthFilter::kMidiCutoff);
            filter->plug(paramOut(kResonance), SynthFilter::kResonance);
            filter->plug(paramOut(kDrive), SynthFilter::kDriveGain);
            filter->plug(paramOut(kBlend), SynthFilter::kPassBlend);
            filter->plug(paramOut(kStyle), SynthFilter::kStyle);
            filter->useOutput(out);
          };

          switch (model_) {
            case FilterModel::kAnalog: standard(addKernel(std::make_unique<SallenKeyFilter>())); break;
            case FilterModel::kDirty: standard(addKernel(std::make_unique<DirtyFilter>())); break;
            case FilterModel::kLadder: standard(addKernel(std::make_unique<LadderFilter>())); break;
            case FilterModel::kDigital: standard(addKernel(std::make_unique<DigitalSvf>())); break;
            case FilterModel::kDiode: standard(addKernel(std::make_unique<DiodeFilter>())); break;
            case FilterModel::kPhaser: {
              auto* filter = addKernel(std::make_unique<PhaserFilter>(false));
              standard(filter);
              filter->plug(paramOut(kBlendTranspose), PhaserFilter::kTranspose);
              break;
            }
            case FilterModel::kComb: {
              auto* filter = addKernel(std::make_unique<CombFilter>(kCombFeedbackSamples));
              bindAudioInput(kFilterAudio, filter, CombFilter::kAudio);
              filter->plug(reset, CombFilter::kReset);
              filter->plug(cutoff_total_, CombFilter::kMidiCutoff);
              filter->plug(paramOut(kStyle), CombFilter::kStyle);
              filter->plug(paramOut(kBlendTranspose), CombFilter::kTranspose);
              filter->plug(paramOut(kBlend), CombFilter::kPassBlend);
              filter->plug(paramOut(kResonance), CombFilter::kResonance);
              filter->useOutput(out);
              break;
            }
            case FilterModel::kFormant: {
              for (int style = 0; style < FormantFilter::kNumFormantStyles; ++style) {
                auto* filter = addKernel(std::make_unique<FormantFilter>(style));
                bindAudioInput(kFilterAudio, filter, FormantFilter::kAudio);
                filter->plug(reset, FormantFilter::kReset);
                filter->plug(paramOut(kFormantSpread), FormantFilter::kSpread);
                filter->plug(paramOut(kFormantX), FormantFilter::kInterpolateX);
                filter->plug(paramOut(kFormantY), FormantFilter::kInterpolateY);
                filter->plug(paramOut(kFormantTranspose), FormantFilter::kTranspose);
                filter->plug(paramOut(kFormantResonance), FormantFilter::kResonance);
                filter->useOutput(out);
              }
              auto* tract = addKernel(std::make_unique<VocalTract>());
              bindAudioInput(kFilterAudio, tract, VocalTract::kAudio);
              tract->plug(reset, VocalTract::kReset);
              tract->plug(paramOut(kBlend), VocalTract::kBlend);
              tract->plug(paramOut(kFormantX), VocalTract::kTonguePosition);
              tract->plug(paramOut(kFormantY), VocalTract::kTongueHeight);
              tract->useOutput(out);
              break;
            }
            default: break;
          }
        }

      private:
        FilterModel model_;
        Output* cutoff_total_ = nullptr;
        std::array<poly_float, kNumStateSlots> last_keytrack_ = {};
        std::array<poly_float, kNumStateSlots> last_mix_ = {};
        std::array<int, kNumStateSlots> last_style_ = {};
    };

    struct FilterTypes {
        std::vector<ParamSpec> params[2];
        NodeType types[2][static_cast<int>(FilterModel::kNumModels)];

        FilterTypes() {
          params[0] = filterParams(Polyphony::kPoly);
          params[1] = filterParams(Polyphony::kMono);
          for (int scope = 0; scope < 2; ++scope) {
            for (int model = 0; model < static_cast<int>(FilterModel::kNumModels); ++model) {
              NodeType& type = types[scope][model];
              type.id = kModelIds[scope][model];
              type.polyphony = scope == 0 ? Polyphony::kPoly : Polyphony::kMono;
              type.params = params[scope];
              type.num_audio_inputs = 2;
              type.num_audio_outputs = 1;
              type.create = &createFor;
            }
          }
        }

        static std::unique_ptr<Node> createFor(const NodeType& type, std::string id);
    };

    FilterTypes& filterTypes() {
      static FilterTypes types;
      return types;
    }

    std::unique_ptr<Node> FilterTypes::createFor(const NodeType& type, std::string id) {
      FilterTypes& all = filterTypes();
      for (int scope = 0; scope < 2; ++scope) {
        for (int model = 0; model < static_cast<int>(FilterModel::kNumModels); ++model) {
          if (&all.types[scope][model] == &type)
            return std::make_unique<FilterNode>(type, std::move(id), static_cast<FilterModel>(model));
        }
      }
      return nullptr;
    }
  } // namespace

  bool filterModelOf(std::string_view type, FilterModel* model) {
    for (int scope = 0; scope < 2; ++scope) {
      for (int i = 0; i < static_cast<int>(FilterModel::kNumModels); ++i) {
        if (type == kModelIds[scope][i]) {
          if (model)
            *model = static_cast<FilterModel>(i);
          return true;
        }
      }
    }
    return false;
  }

  const std::vector<std::string>& filterStyles(FilterModel model) {
    static const std::vector<std::string> standard = { "12dB", "24dB", "Notch Blend", "Notch Spread", "B/P/N" };
    static const std::vector<std::string> diode = { "Low Shelf", "Low Cut" };
    static const std::vector<std::string> formant = { "AOIE", "AIUO" };
    static const std::vector<std::string> comb = { "Low High Comb",    "Low High Flange+",    "Low High Flange-",
                                                   "Band Spread Comb", "Band Spread Flange+", "Band Spread Flange-" };
    static const std::vector<std::string> phaser = { "Positive", "Negative" };
    switch (model) {
      case FilterModel::kDiode: return diode;
      case FilterModel::kFormant: return formant;
      case FilterModel::kComb: return comb;
      case FilterModel::kPhaser: return phaser;
      default: return standard;
    }
  }

  void filterResponse(FilterModel model, const FilterSettings& settings, float* gains, int count) {
    constexpr int kBlocks = 32;
    constexpr int kWarmBlocks = 6;
    constexpr int kLength = kBlocks * kMaxBufferSize;
    constexpr float kImpulse = 0.01f; // quiet, so the saturating models answer as they do to a small signal
    constexpr float kSampleRate = 44100.0f;

    // The formant filter reads its position, transpose and spread every sample.
    Output audio, cutoff, reset, x, y, formant_transpose, spread;
    cr::Output resonance, drive, blend, style, blend_transpose, formant_resonance;
    auto set = [](cr::Output& output, float value) { output.buffer[0] = value; };
    set(resonance, settings.resonance);
    set(drive, settings.drive);
    set(blend, settings.blend);
    set(style, settings.style);
    set(blend_transpose, settings.blend_transpose);
    set(formant_resonance, settings.formant_resonance);
    for (int i = 0; i < kMaxBufferSize; ++i) {
      cutoff.buffer[i] = settings.cutoff;
      x.buffer[i] = settings.formant_x;
      y.buffer[i] = settings.formant_y;
      formant_transpose.buffer[i] = settings.formant_transpose;
      spread.buffer[i] = settings.formant_spread;
    }

    std::unique_ptr<Processor> filter;
    auto standard = [&](Processor* processor) {
      processor->plug(&audio, SynthFilter::kAudio);
      processor->plug(&reset, SynthFilter::kReset);
      processor->plug(&cutoff, SynthFilter::kMidiCutoff);
      processor->plug(&resonance, SynthFilter::kResonance);
      processor->plug(&drive, SynthFilter::kDriveGain);
      processor->plug(&blend, SynthFilter::kPassBlend);
      processor->plug(&style, SynthFilter::kStyle);
    };
    switch (model) {
      case FilterModel::kAnalog: filter = std::make_unique<SallenKeyFilter>(); standard(filter.get()); break;
      case FilterModel::kDirty: filter = std::make_unique<DirtyFilter>(); standard(filter.get()); break;
      case FilterModel::kLadder: filter = std::make_unique<LadderFilter>(); standard(filter.get()); break;
      case FilterModel::kDigital: filter = std::make_unique<DigitalSvf>(); standard(filter.get()); break;
      case FilterModel::kDiode: filter = std::make_unique<DiodeFilter>(); standard(filter.get()); break;
      case FilterModel::kPhaser:
        filter = std::make_unique<PhaserFilter>(false);
        standard(filter.get());
        filter->plug(&blend_transpose, PhaserFilter::kTranspose);
        break;
      case FilterModel::kComb:
        filter = std::make_unique<CombFilter>(kCombFeedbackSamples);
        filter->plug(&audio, CombFilter::kAudio);
        filter->plug(&reset, CombFilter::kReset);
        filter->plug(&cutoff, CombFilter::kMidiCutoff);
        filter->plug(&style, CombFilter::kStyle);
        filter->plug(&blend_transpose, CombFilter::kTranspose);
        filter->plug(&blend, CombFilter::kPassBlend);
        filter->plug(&resonance, CombFilter::kResonance);
        break;
      case FilterModel::kFormant: {
        int which = static_cast<int>(utils::clamp(settings.style, 0.0f, FormantFilter::kNumFormantStyles - 1.0f));
        filter = std::make_unique<FormantFilter>(which);
        filter->plug(&audio, FormantFilter::kAudio);
        filter->plug(&reset, FormantFilter::kReset);
        filter->plug(&spread, FormantFilter::kSpread);
        filter->plug(&x, FormantFilter::kInterpolateX);
        filter->plug(&y, FormantFilter::kInterpolateY);
        filter->plug(&formant_transpose, FormantFilter::kTranspose);
        filter->plug(&formant_resonance, FormantFilter::kResonance);
        break;
      }
      default: break;
    }
    if (!filter) {
      for (int i = 0; i < count; ++i)
        gains[i] = 1.0f;
      return;
    }
    filter->setSampleRate(static_cast<int>(kSampleRate));
    filter->init();
    filter->reset(constants::kFullMask);

    // Silence first, so the coefficients have settled where they are set; then the impulse.
    std::vector<float> answer(kLength, 0.0f);
    for (int block = -kWarmBlocks; block < kBlocks; ++block) {
      audio.buffer[0] = block == 0 ? poly_float(kImpulse) : poly_float(0.0f);
      filter->process(kMaxBufferSize);
      if (block < 0)
        continue;
      const poly_float* out = filter->output(0)->buffer;
      for (int i = 0; i < kMaxBufferSize; ++i) {
        float value = out[i][0];
        answer[static_cast<size_t>(block * kMaxBufferSize + i)] = std::isfinite(value) ? value : 0.0f;
      }
    }
    // What still rings at the end fades out, so cutting it short does not ripple the curve.
    for (int i = kLength / 2; i < kLength; ++i) {
      float t = static_cast<float>(i - kLength / 2) / (kLength / 2);
      answer[static_cast<size_t>(i)] *= 0.5f + 0.5f * std::cos(3.14159265f * t);
    }
    for (int point = 0; point < count; ++point) {
      double frequency = 20.0 * std::pow(1000.0, count > 1 ? static_cast<double>(point) / (count - 1) : 0.0);
      double step = 2.0 * 3.14159265358979 * frequency / kSampleRate;
      double cos_step = std::cos(step), sin_step = std::sin(step);
      double re = 0.0, im = 0.0, c = 1.0, s = 0.0;
      for (int i = 0; i < kLength; ++i) {
        re += answer[static_cast<size_t>(i)] * c;
        im -= answer[static_cast<size_t>(i)] * s;
        double next = c * cos_step - s * sin_step;
        s = s * cos_step + c * sin_step;
        c = next;
      }
      gains[point] = static_cast<float>(std::sqrt(re * re + im * im) / kImpulse);
    }
  }

  const NodeType& filterType(FilterModel model, Polyphony polyphony) {
    return filterTypes().types[polyphony == Polyphony::kPoly ? 0 : 1][static_cast<int>(model)];
  }
} // namespace modulith::graph
