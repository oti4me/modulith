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

// Builds parameter schemas for node types from the upstream parameter tables (ranges,
// defaults and display metadata), so values keep their meaning.

#pragma once

#include "param.h"

#include <initializer_list>
#include <string>
#include <vector>

namespace modulith::graph {
  struct ParamDef {
      const char* name;
      ParamRate rate = ParamRate::kControl;
      bool smooth = false;
      // A modulation control: control-rate values get the upstream value curve after
      // modulation. Plain controls (switches, types) are read raw.
      bool curve = true;
  };

  constexpr ParamDef control(const char* name) {
    return { name, ParamRate::kControl, false, true };
  }
  constexpr ParamDef smoothControl(const char* name) {
    return { name, ParamRate::kControl, true, true };
  }
  constexpr ParamDef audio(const char* name, bool smooth = false) {
    return { name, ParamRate::kAudio, smooth, false };
  }
  constexpr ParamDef plain(const char* name) {
    return { name, ParamRate::kControl, false, false };
  }

  // `upstream_prefix` names the upstream group instance whose details are copied, e.g.
  // "osc_1" ("osc_1_level"), or "" for un-prefixed names.
  std::vector<ParamSpec> buildParams(const std::string& upstream_prefix, std::initializer_list<ParamDef> defs);

  // The upstream tempo-sync switch (TempoChooser): free frequency, tempo-synced
  // (straight/dotted/triplet) or keytracked.
  poly_float tempoFrequency(poly_float free_frequency, poly_float tempo_index, poly_float sync,
                            poly_float beats_per_second, poly_float midi, poly_float keytrack_transpose,
                            poly_float keytrack_tune);
} // namespace modulith::graph
