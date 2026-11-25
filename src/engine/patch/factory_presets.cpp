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

#include "fm6_voice.h"
#include "preset_library.h"

#include <array>
#include <map>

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

    // ---------------------------------------------------------------- six-operator voices
    // One operator: envelope rates and levels, output level, frequency (coarse, fine, detune
    // 0..14 with 7 centred, fixed or ratio), and its sensitivities and keyboard scaling.
    struct Op {
        std::array<int, 4> rate = { 99, 99, 99, 99 };
        std::array<int, 4> level = { 99, 99, 99, 0 };
        int output = 0;
        int coarse = 1;
        int fine = 0;
        int detune = 7;
        int velocity = 0; // 0..7
        int rate_scaling = 0; // 0..7
        int amp_mod = 0; // 0..3
        int break_point = 39; // C3
        int left_depth = 0, right_depth = 0; // 0..99
        int left_curve = 0, right_curve = 0; // 0 -lin, 1 -exp, 2 +exp, 3 +lin
        bool fixed = false;
    };

    struct VoiceSpec {
        const char* name;
        int algorithm = 1; // 1..32
        int feedback = 0;
        std::array<Op, 6> ops; // operator 1 first
        int lfo_speed = 35, lfo_delay = 0, lfo_pitch = 0, lfo_amp = 0, lfo_wave = 4, pitch_sensitivity = 3;
        bool lfo_sync = false;
    };

    Fm6Voice voiceOf(const VoiceSpec& spec) {
      Fm6Voice voice = fm6::initVoice();
      for (int n = 1; n <= 6; ++n) {
        const Op& op = spec.ops[static_cast<size_t>(n - 1)];
        uint8_t* o = voice.data() + (6 - n) * 21;
        for (int i = 0; i < 4; ++i) {
          o[i] = static_cast<uint8_t>(op.rate[static_cast<size_t>(i)]);
          o[4 + i] = static_cast<uint8_t>(op.level[static_cast<size_t>(i)]);
        }
        o[8] = static_cast<uint8_t>(op.break_point);
        o[9] = static_cast<uint8_t>(op.left_depth);
        o[10] = static_cast<uint8_t>(op.right_depth);
        o[11] = static_cast<uint8_t>(op.left_curve);
        o[12] = static_cast<uint8_t>(op.right_curve);
        o[13] = static_cast<uint8_t>(op.rate_scaling);
        o[14] = static_cast<uint8_t>(op.amp_mod);
        o[15] = static_cast<uint8_t>(op.velocity);
        o[16] = static_cast<uint8_t>(op.output);
        o[17] = op.fixed ? 1 : 0;
        o[18] = static_cast<uint8_t>(op.coarse);
        o[19] = static_cast<uint8_t>(op.fine);
        o[20] = static_cast<uint8_t>(op.detune);
      }
      for (int i = 0; i < 4; ++i) {
        voice[static_cast<size_t>(126 + i)] = 99;
        voice[static_cast<size_t>(130 + i)] = 50; // no pitch movement
      }
      voice[134] = static_cast<uint8_t>(spec.algorithm - 1);
      voice[135] = static_cast<uint8_t>(spec.feedback);
      voice[136] = 1;
      voice[137] = static_cast<uint8_t>(spec.lfo_speed);
      voice[138] = static_cast<uint8_t>(spec.lfo_delay);
      voice[139] = static_cast<uint8_t>(spec.lfo_pitch);
      voice[140] = static_cast<uint8_t>(spec.lfo_amp);
      voice[141] = spec.lfo_sync ? 1 : 0;
      voice[142] = static_cast<uint8_t>(spec.lfo_wave);
      voice[143] = static_cast<uint8_t>(spec.pitch_sensitivity);
      voice[144] = 24;
      setFm6VoiceName(voice, spec.name);
      voice[155] = 0x3f;
      fm6::sanitise(voice.data());
      return voice;
    }

    // ---------------------------------------------------------------- the set
    std::vector<SynthPreset> makePresets() {
      std::vector<SynthPreset> presets;
      auto keep = [&presets](const std::string& folder, const std::string& phrase, Maker& maker) {
        presets.push_back({ folder, phrase, maker.patch });
      };

      {
        // Three two-operator stacks: a body, a bright tine (a high ratio struck hard, gone in
        // a moment) and a slightly detuned second body for width. Harder notes bark.
        VoiceSpec spec;
        spec.name = "TINE PIANO";
        spec.algorithm = 5;
        spec.ops[0] = { { 96, 25, 25, 67 }, { 99, 75, 0, 0 }, 99, 1, 0, 7, 2, 3, 0, 48, 0, 10, 0, 1 };
        spec.ops[1] = { { 95, 50, 35, 78 }, { 99, 50, 0, 0 }, 74, 1, 0, 7, 6, 3 };
        spec.ops[2] = { { 98, 40, 30, 70 }, { 99, 60, 0, 0 }, 84, 1, 0, 7, 3, 3, 0, 48, 0, 15, 0, 1 };
        spec.ops[3] = { { 99, 80, 45, 80 }, { 99, 0, 0, 0 }, 60, 14, 0, 7, 7, 4 };
        spec.ops[4] = { { 94, 30, 25, 65 }, { 99, 70, 0, 0 }, 76, 1, 0, 10, 1, 3 };
        spec.ops[5] = { { 90, 40, 30, 70 }, { 99, 40, 0, 0 }, 55, 1, 0, 4, 4, 3 };
        Maker m("Tine Electric Piano", { "keys", "electric piano", "fm", "classic" },
                "Six-operator FM electric piano: play harder for the bark of the tine. Mod wheel: vibrato.");
        m.patch.voice.polyphony = 16;
        m.patch.voice.oversampling = 1;
        m.generator("gen.fm6").state = fm6VoiceToState(voiceOf(spec));
        m.ownEnvelope(0.68f);
        m.effect("fx.chorus", { { "dry_wet", 0.25f }, { "mod_depth", 0.35f } });
        m.effect("fx.reverb", { { "size", 0.3f }, { "decay_time", -1.0f }, { "dry_wet", 0.15f } });
        keep("Electric Pianos", "keys", m);
      }
      {
        // Bell partials from ratios that are not whole numbers (3.5 and 7.5 against the body),
        // ringing on after the key.
        VoiceSpec spec;
        spec.name = "GLASS BELL";
        spec.algorithm = 5;
        spec.ops[0] = { { 99, 30, 20, 52 }, { 99, 80, 0, 0 }, 95, 1, 0, 7, 2, 2 };
        spec.ops[1] = { { 99, 35, 20, 55 }, { 99, 70, 0, 0 }, 70, 3, 17, 7, 5, 2 };
        spec.ops[2] = { { 99, 40, 25, 55 }, { 99, 70, 0, 0 }, 82, 2, 0, 7, 2, 2 };
        spec.ops[3] = { { 99, 45, 25, 58 }, { 99, 60, 0, 0 }, 58, 7, 7, 9, 5, 2 };
        spec.ops[4] = { { 99, 60, 30, 58 }, { 99, 40, 0, 0 }, 66, 4, 0, 10, 2, 3 };
        spec.ops[5] = { { 99, 99, 99, 99 }, { 0, 0, 0, 0 }, 0, 1 };
        Maker m("Glass Bells", { "mallets", "bell", "fm", "bright" },
                "Six-operator FM bells: partials at uneven ratios, ringing on after the key.");
        m.patch.voice.polyphony = 16;
        m.patch.voice.oversampling = 1;
        m.generator("gen.fm6").state = fm6VoiceToState(voiceOf(spec));
        m.ownEnvelope(1.0f);
        m.effect("fx.reverb", { { "size", 0.7f }, { "decay_time", 1.5f }, { "dry_wet", 0.3f } });
        keep("Mallets & Bells", "keys", m);
      }
      return presets;
    }
  } // namespace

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
