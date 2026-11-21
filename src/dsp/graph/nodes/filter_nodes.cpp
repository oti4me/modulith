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

  const NodeType& filterType(FilterModel model, Polyphony polyphony) {
    return filterTypes().types[polyphony == Polyphony::kPoly ? 0 : 1][static_cast<int>(model)];
  }
} // namespace modulith::graph
