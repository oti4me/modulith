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

#include "node_library.h"

#include <vector>

namespace modulith::graph {
  namespace {
    const std::vector<const NodeType*>& registry() {
      static const std::vector<const NodeType*> types = [] {
        std::vector<const NodeType*> all = {
          &wavetableOscillatorType(),
          &samplerType(),
          &analogOscillatorType(),
          &noiseType(),
          &stringType(),
          &fmType(),
          &fm6Type(),
          &sineType(),
          &aliasType(),
          &modalType(),
          &grainType(),
          &twistType(),
          &inputType(),
          &multiType(),
          &spectralType(),
          &harmonicType(),
          &voicePitchType(),
          &envelopeType(),
          &lfoType(Polyphony::kPoly),
          &lfoType(Polyphony::kMono),
          &randomType(Polyphony::kPoly),
          &randomType(Polyphony::kMono),
          &macroType(),
          &chorusType(),
          &compressorType(),
          &delayType(),
          &distortionType(),
          &equalizerType(),
          &flangerType(),
          &phaserType(),
          &reverbType(),
          &distortionType(Polyphony::kPoly),
          &equalizerType(Polyphony::kPoly),
          &gainType(Polyphony::kPoly),
          &gainType(Polyphony::kMono),
          &sumType(),
          &pluginInputType(),
          &dryWetType(),
          &ampType(),
          &airwindowsType(),
          &limiterType(),
          &tableShaperType(Polyphony::kPoly),
          &tableShaperType(Polyphony::kMono),
          &tableFilterType(Polyphony::kPoly),
          &tableFilterType(Polyphony::kMono),
          &stepsType(),
          &filterBlockType(),
        };
        for (const ExtraEffect& extra : extraEffects())
          all.push_back(extra.type);
        for (int model = 0; model < static_cast<int>(FilterModel::kNumModels); ++model) {
          all.push_back(&filterType(static_cast<FilterModel>(model), Polyphony::kPoly));
          all.push_back(&filterType(static_cast<FilterModel>(model), Polyphony::kMono));
        }
        return all;
      }();
      return types;
    }
  } // namespace

  const NodeType* findNodeType(std::string_view id) {
    for (const NodeType* type : registry()) {
      if (type->id == id)
        return type;
    }
    return nullptr;
  }

  std::span<const NodeType* const> allNodeTypes() {
    return registry();
  }

  std::shared_ptr<Node> createNode(const NodeType& type, std::string id) {
    return std::shared_ptr<Node>(type.create(type, std::move(id)));
  }
} // namespace modulith::graph
