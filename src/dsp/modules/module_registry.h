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

#pragma once

#include "synth_constants.h"

#include <string>
#include <vector>

namespace modulith {

  class Output;
  class SynthModule;

  enum class ModuleCategory {
    kGenerator,
    kFilter,
    kEffect,
    kModulator,
    kControl,
    kGlobal
  };
  enum class ModulePolyphony {
    kPoly,
    kMono
  };

  // What a module factory may plug into (S9).
  struct ModuleContext {
      const Output* beats_per_second = nullptr;
      const Output* keytrack = nullptr;
  };

  // A static module type description (docs/04-modular-architecture.md, "Module type").
  // Instances of a type are named "<prefix>" (classic single instance), "<prefix>_<n>"
  // (numbered instances) and own the parameters "<instance id>_<param>", addressed as
  // "<instance id>.<param>" in the patch model.
  struct ModuleType {
      std::string id; // "fx.reverb", "gen.wavetable", "mod.lfo"
      std::string display_name; // "Reverb"
      ModuleCategory category;
      ModulePolyphony polyphony;
      std::string prefix; // instance id stem: "reverb", "osc", "lfo"
      int classic_instances; // instances in the classic patch (osc: 3, fx: 1)
      bool numbered_classic; // classic instance ids are "<prefix>_<n>" (osc_1) rather than "<prefix>"
      bool dynamic; // instances can be added and removed at runtime
      int effect_kind = -1; // constants::Effect for "fx.*" types
      SynthModule* (*create)(const ModuleContext& context, const std::string& instance_id) = nullptr;
  };

  class ModuleRegistry {
    public:
      static const ModuleRegistry& instance();

      const std::vector<ModuleType>& types() const { return types_; }
      const ModuleType* find(const std::string& id) const;
      const ModuleType* effectType(constants::Effect kind) const;

    private:
      ModuleRegistry();

      std::vector<ModuleType> types_;
  };
} // namespace modulith
