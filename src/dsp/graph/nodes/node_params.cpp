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

#include "node_params.h"

#include "synth_constants.h"
#include "synth_parameters.h"
#include "utils.h"

namespace modulith::graph {
  namespace {
    // Namespace scope: no static-init guard on the audio thread.
    const poly_float kDottedRatio = 2.0f / 3.0f;
    const poly_float kTripletRatio = 3.0f / 2.0f;

    ParamScale scaleFor(const ValueDetails& details) {
      switch (details.value_scale) {
        case ValueDetails::kQuadratic: return ParamScale::kSquare;
        case ValueDetails::kCubic: return ParamScale::kCube;
        case ValueDetails::kQuartic: return ParamScale::kQuart;
        case ValueDetails::kExponential: return ParamScale::kExponential;
        case ValueDetails::kSquareRoot: return ParamScale::kSquareRoot;
        default: return ParamScale::kNone;
      }
    }
  } // namespace

  std::vector<ParamSpec> buildParams(const std::string& upstream_prefix, std::initializer_list<ParamDef> defs) {
    const ParameterRegistry& registry = ParameterRegistry::classic();
    std::vector<ParamSpec> specs;
    specs.reserve(defs.size());
    for (const ParamDef& def : defs) {
      std::string upstream = upstream_prefix.empty() ? def.name : upstream_prefix + "_" + def.name;
      MODULITH_ASSERT(registry.isParameter(upstream));
      const ValueDetails& details = registry.getDetails(upstream);
      ParamSpec spec;
      spec.name = def.name;
      spec.min = details.min;
      spec.max = details.max;
      spec.default_value = details.default_value;
      spec.rate = def.rate;
      spec.smooth = def.smooth;
      if (def.curve && def.rate == ParamRate::kControl) {
        spec.scale = scaleFor(details);
        spec.scale_offset = details.post_offset;
      }
      spec.details = &details;
      specs.push_back(std::move(spec));
    }
    return specs;
  }

  poly_float tempoFrequency(poly_float free_frequency, poly_float tempo_index, poly_float sync,
                            poly_float beats_per_second, poly_float midi, poly_float keytrack_transpose,
                            poly_float keytrack_tune) {
    // Matches TempoChooser::process.
    constexpr float kFrequencyMode = 0.0f;
    constexpr float kDottedMode = 2.0f;
    constexpr float kTripletMode = 3.0f;
    constexpr float kKeytrackMode = 4.0f;

    poly_float tempo = utils::clamp(tempo_index, 0.0f, constants::kNumSyncedFrequencyRatios - 1);
    poly_int index = utils::toInt(tempo + 0.3f);
    poly_float tempo_value = 0.0f;
    for (int i = 0; i < poly_float::kSize; ++i)
      tempo_value.set(i, constants::kSyncedFrequencyRatios[index[i]]);
    tempo_value *= beats_per_second;

    poly_mask triplet_mask = poly_float::equal(sync, kTripletMode);
    poly_mask dotted_mask = poly_float::equal(sync, kDottedMode) & ~triplet_mask;
    poly_float triplet_mult = utils::maskLoad(1.0f, kTripletRatio, triplet_mask);
    poly_float dotted_mult = utils::maskLoad(1.0f, kDottedRatio, dotted_mask);
    poly_float tempo_adjusted = triplet_mult * dotted_mult * tempo_value;

    poly_mask frequency_mask = poly_float::equal(sync, kFrequencyMode);
    poly_mask keytrack_mask = poly_float::equal(sync, kKeytrackMode);
    poly_float keytrack_frequency = utils::midiNoteToFrequency(keytrack_transpose + keytrack_tune + midi);
    poly_float result = utils::maskLoad(tempo_adjusted, free_frequency, frequency_mask);
    return utils::maskLoad(result, keytrack_frequency, keytrack_mask);
  }
} // namespace modulith::graph
