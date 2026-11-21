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

#include "module_registry.h"

#include "chorus_module.h"
#include "compressor_module.h"
#include "delay_module.h"
#include "distortion_module.h"
#include "equalizer_module.h"
#include "filter_fx_module.h"
#include "flanger_module.h"
#include "phaser_module.h"
#include "reverb_module.h"

namespace modulith {

  namespace {
    ModuleType effect(const char* id, const char* name, constants::Effect kind, const char* prefix,
                      SynthModule* (*create)(const ModuleContext&, const std::string&)) {
      ModuleType type{ id, name, ModuleCategory::kEffect, ModulePolyphony::kMono, prefix, 1, false, true };
      type.effect_kind = kind;
      type.create = create;
      return type;
    }

    ModuleType fixed(const char* id, const char* name, ModuleCategory category, ModulePolyphony polyphony,
                     const char* prefix, int classic_instances, bool numbered) {
      return { id, name, category, polyphony, prefix, classic_instances, numbered, false };
    }
  } // namespace

  ModuleRegistry::ModuleRegistry() {
    using namespace constants;
    // Effects, in constants::Effect order (dynamic since S8).
    types_.push_back(effect("fx.chorus", "Chorus", kChorus, "chorus",
                            [](const ModuleContext& c, const std::string& id) -> SynthModule* {
                              return new ChorusModule(c.beats_per_second, id);
                            }));
    types_.push_back(
        effect("fx.compressor", "Compressor", kCompressor, "compressor",
               [](const ModuleContext&, const std::string& id) -> SynthModule* { return new CompressorModule(id); }));
    types_.push_back(
        effect("fx.delay", "Delay", kDelay, "delay", [](const ModuleContext& c, const std::string& id) -> SynthModule* {
          return new DelayModule(c.beats_per_second, id);
        }));
    types_.push_back(
        effect("fx.distortion", "Distortion", kDistortion, "distortion",
               [](const ModuleContext&, const std::string& id) -> SynthModule* { return new DistortionModule(id); }));
    types_.push_back(effect("fx.eq", "EQ", kEq, "eq", [](const ModuleContext&, const std::string& id) -> SynthModule* {
      return new EqualizerModule(id);
    }));
    types_.push_back(effect("fx.filter", "Filter", kFilterFx, "filter_fx",
                            [](const ModuleContext& c, const std::string& id) -> SynthModule* {
                              return new FilterFxModule(c.keytrack, id);
                            }));
    types_.push_back(effect("fx.flanger", "Flanger", kFlanger, "flanger",
                            [](const ModuleContext& c, const std::string& id) -> SynthModule* {
                              return new FlangerModule(c.beats_per_second, id);
                            }));
    types_.push_back(effect("fx.phaser", "Phaser", kPhaser, "phaser",
                            [](const ModuleContext& c, const std::string& id) -> SynthModule* {
                              return new PhaserModule(c.beats_per_second, id);
                            }));
    types_.push_back(
        effect("fx.reverb", "Reverb", kReverb, "reverb",
               [](const ModuleContext&, const std::string& id) -> SynthModule* { return new ReverbModule(id); }));

    // Fixed instances of the classic patch (dynamic in later stages).
    types_.push_back(fixed("gen.wavetable", "Oscillator", ModuleCategory::kGenerator, ModulePolyphony::kPoly, "osc",
                           kNumOscillators, true));
    types_.push_back(
        fixed("gen.sampler", "Sampler", ModuleCategory::kGenerator, ModulePolyphony::kPoly, "sample", 1, false));
    types_.push_back(fixed("filter.classic", "Filter", ModuleCategory::kFilter, ModulePolyphony::kPoly, "filter",
                           kNumFilters, true));
    types_.push_back(
        fixed("mod.lfo", "LFO", ModuleCategory::kModulator, ModulePolyphony::kPoly, "lfo", kNumLfos, true));
    types_.push_back(
        fixed("mod.env", "Envelope", ModuleCategory::kModulator, ModulePolyphony::kPoly, "env", kNumEnvelopes, true));
    types_.push_back(fixed("mod.random", "Random", ModuleCategory::kModulator, ModulePolyphony::kPoly, "random",
                           kNumRandomLfos, true));
    types_.push_back(fixed("mod.connection", "Modulation", ModuleCategory::kControl, ModulePolyphony::kPoly,
                           "modulation", kClassicModulationConnections, true));
    types_.push_back(
        fixed("synth.global", "Synth", ModuleCategory::kGlobal, ModulePolyphony::kMono, "synth", 1, false));
    ModuleType lane = fixed("mix.lane", "Lane", ModuleCategory::kGlobal, ModulePolyphony::kMono, "lane", 0, true);
    lane.dynamic = true; // S11: effect lanes beside the master chain
    types_.push_back(lane);
  }

  const ModuleRegistry& ModuleRegistry::instance() {
    static const ModuleRegistry registry;
    return registry;
  }

  const ModuleType* ModuleRegistry::find(const std::string& id) const {
    for (const ModuleType& type : types_) {
      if (type.id == id)
        return &type;
    }
    return nullptr;
  }

  const ModuleType* ModuleRegistry::effectType(constants::Effect kind) const {
    for (const ModuleType& type : types_) {
      if (type.effect_kind == kind)
        return &type;
    }
    return nullptr;
  }
} // namespace modulith
