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

#include "factory_presets.h"

#include "fm6/fm6_banks.h"
#include "fm6_voice.h"
#include "preset_library.h"

#include <array>
#include <map>
#include <optional>

namespace modulith::patch {
  namespace {
    // A preset being made: the init patch with helpers for its generator and its effects.
    struct Maker {
        Patch patch = initPatch();

        Maker(const std::string& name, std::vector<std::string> tags, const std::string& comments) {
          patch.name = name;
          patch.author = "Modulith";
          patch.tags = std::move(tags);
          patch.comments = comments;
        }
        Chain& chain() { return patch.chains[0]; }
        // The first generator, replaced by one of `type`.
        Module& generator(const std::string& type, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, type);
          for (const auto& [name, value] : params)
            module.params[name] = value;
          chain().sources[0] = module;
          return chain().sources[0];
        }
        // The generator makes its own envelope (FM operators): no amp routing, a fixed level.
        void ownEnvelope(float gain) {
          std::string target = chain().id + ".gain";
          std::erase_if(patch.routings, [&target](const Routing& routing) { return routing.target == target; });
          std::erase_if(patch.modulators, [](const Module& module) { return module.type == "mod.envelope"; });
          chain().output.params["gain"] = gain;
        }
        Module& effect(const std::string& type, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, type);
          for (const auto& [name, value] : params)
            module.params[name] = value;
          patch.lanes[0].effects.push_back(module);
          return patch.lanes[0].effects.back();
        }
    };

    // A voice from our six-operator banks (fm6_banks.cpp), by name.
    Fm6Voice bankVoice(const char* name) {
      std::optional<Fm6Voice> voice = fm6::factoryVoiceNamed(name);
      return voice ? *voice : fm6::initVoice();
    }

    // ---------------------------------------------------------------- the set
    std::vector<SynthPreset> makePresets() {
      std::vector<SynthPreset> presets;
      auto keep = [&presets](const std::string& folder, const std::string& phrase, Maker& maker) {
        presets.push_back({ folder, phrase, maker.patch });
      };

      {
        Maker m("Tine Electric Piano", { "keys", "electric piano", "fm", "classic" },
                "Six-operator FM electric piano: play harder for the bark of the tine. Mod wheel: vibrato.");
        m.patch.voice.polyphony = 16;
        m.patch.voice.oversampling = 1;
        m.generator("gen.fm6").state = fm6VoiceToState(bankVoice("TINE PIANO"));
        m.ownEnvelope(0.68f);
        m.effect("fx.chorus", { { "dry_wet", 0.25f }, { "mod_depth", 0.35f } });
        m.effect("fx.reverb", { { "size", 0.3f }, { "decay_time", -1.0f }, { "dry_wet", 0.15f } });
        keep("Electric Pianos", "keys", m);
      }
      {
        Maker m("Glass Bells", { "mallets", "bell", "fm", "bright" },
                "Six-operator FM bells: partials at uneven ratios, ringing on after the key.");
        m.patch.voice.polyphony = 16;
        m.patch.voice.oversampling = 1;
        m.generator("gen.fm6").state = fm6VoiceToState(bankVoice("GLASS BELL"));
        m.ownEnvelope(1.0f);
        m.effect("fx.reverb", { { "size", 0.7f }, { "decay_time", 1.5f }, { "dry_wet", 0.3f } });
        keep("Mallets & Bells", "keys", m);
      }
      return presets;
    }
  } // namespace

  Patch fm6VoicePatch(const Fm6Voice& voice, const std::string& name) {
    Maker m(name, { "fm" }, "");
    m.patch.voice.polyphony = 16;
    m.patch.voice.oversampling = 1;
    m.generator("gen.fm6").state = fm6VoiceToState(voice);
    m.ownEnvelope(0.8f);
    return m.patch;
  }

  const std::vector<SynthPreset>& factorySynthPresets() {
    static const std::vector<SynthPreset> presets = makePresets();
    return presets;
  }

  int installFactorySynthPresets(const juce::File& root) {
    std::vector<FactoryPreset> set;
    for (const SynthPreset& preset : factorySynthPresets())
      set.push_back({ preset.folder, &preset.patch });
    return installFactorySet(root, set);
  }
} // namespace modulith::patch
