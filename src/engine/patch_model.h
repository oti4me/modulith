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

#include "module_registry.h"

#include <string>
#include <vector>

class SynthBase;

// The patch structure as module instances (S9, docs/04-modular-architecture.md "Patch
// model"): which instances exist, of which type, under which id. Every control is addressed
// as "<instance id>.<param>": the instance whose id is the longest prefix of the control name
// owns it ("chorus_2_dry_wet" -> "chorus_2.dry_wet"); controls no instance owns belong to the
// global "synth" instance ("volume" -> "synth.volume"). Internally the engine keeps the
// "<id>_<param>" names, so the address is a view, and presets and automation use it.
class PatchModel {
  public:
    struct Instance {
        std::string id;
        const modulith::ModuleType* type;
        std::string name; // display name, e.g. "Reverb 2"
    };

    static constexpr const char* kGlobalId = "synth";

    // Snapshot of the synth's current structure (message thread).
    static PatchModel fromSynth(SynthBase* synth);
    // From a preset's "modules" list (only id and type are needed).
    static PatchModel fromModuleList(const std::vector<std::pair<std::string, std::string>>& id_and_type);

    const std::vector<Instance>& instances() const { return instances_; }
    const Instance* find(const std::string& id) const;

    // "<id>.<param>" for an engine control name.
    std::string addressOf(const std::string& control_name) const;
    // Engine control name for an address; also accepts a plain control name.
    static std::string controlFor(const std::string& address);
    // Instance id owning a control ("synth" for globals).
    std::string ownerOf(const std::string& control_name) const;

  private:
    void add(const std::string& id, const std::string& type_id, const std::string& name);

    std::vector<Instance> instances_;
};
