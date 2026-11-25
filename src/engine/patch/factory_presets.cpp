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

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>

namespace modulith::patch {
  namespace {
    // A preset being made: the init patch with helpers for its generators, envelope, effects,
    // modulators, routings and macros.
    struct Maker {
        Patch patch = initPatch();

        Maker(const std::string& name, std::vector<std::string> tags, const std::string& comments) {
          patch.name = name;
          patch.author = "Modulith";
          patch.tags = std::move(tags);
          patch.comments = comments;
        }
        Chain& chain() { return patch.chains[0]; }
        static void set(Module& module, const std::map<std::string, float>& params) {
          for (const auto& [name, value] : params)
            module.params[name] = value;
        }
        // The first generator, replaced by one of `type`. Returns its id.
        std::string generator(const std::string& type, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, type);
          set(module, params);
          chain().sources[0] = module;
          return module.id;
        }
        // Another generator in the same chain (under the same envelope and inserts).
        std::string layer(const std::string& type, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, type);
          set(module, params);
          chain().sources.push_back(module);
          return module.id;
        }
        Module* find(const std::string& id) {
          for (Module& module : chain().sources)
            if (module.id == id)
              return &module;
          return nullptr;
        }
        void fm6(const std::string& id, const Fm6Voice& voice) {
          if (Module* module = find(id))
            module->state = fm6VoiceToState(voice);
        }
        // The generator makes its own envelope (FM operators): no amp routing, a fixed level.
        void ownEnvelope(float gain) {
          std::string target = chain().id + ".gain";
          std::erase_if(patch.routings, [&target](const Routing& routing) { return routing.target == target; });
          std::erase_if(patch.modulators, [](const Module& module) { return module.type == "mod.envelope"; });
          chain().output.params["gain"] = gain;
        }
        // The amp envelope (the init patch's Envelope 1 on the chain's level). Times are the
        // envelope's own scale: seconds to the quarter power (0.84 is half a second).
        void amp(const std::map<std::string, float>& params) {
          for (Module& module : patch.modulators)
            if (module.type == "mod.envelope") {
              set(module, params);
              return;
            }
        }
        std::string insert(const std::string& type, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, type);
          set(module, params);
          chain().inserts.push_back(module);
          return module.id;
        }
        std::string effect(const std::string& type, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, type);
          set(module, params);
          patch.lanes[0].effects.push_back(module);
          return module.id;
        }
        // An LFO per voice, free running at `hertz` (its own scale is log2 of hertz).
        std::string lfo(float hertz, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, "mod.lfo", "LFO " + std::to_string(patch.modulators.size() + 1));
          module.params["sync"] = 0.0f; // seconds, not tempo
          module.params["frequency"] = std::log2(hertz);
          set(module, params);
          patch.modulators.push_back(module);
          return module.id;
        }
        std::string route(const std::string& source, const std::string& target, float amount, bool bipolar = false,
                          bool stereo = false) {
          Routing routing;
          routing.id = patch.newId("r");
          routing.source = source;
          routing.target = target;
          routing.amount = amount;
          routing.bipolar = bipolar;
          routing.stereo = stereo;
          patch.routings.push_back(routing);
          return routing.id;
        }
        // Macro `index` (1..16), named, at `value`, driving each (target, amount).
        void macro(int index, const std::string& name, float value, std::vector<std::pair<std::string, float>> targets) {
          Module& macro = patch.macros[static_cast<size_t>(index - 1)];
          macro.name = name;
          macro.params["value"] = value;
          for (const auto& [target, amount] : targets)
            route(macro.id, target, amount);
        }
        // Common touches.
        void keys(int polyphony = 16) {
          patch.voice.polyphony = polyphony;
          patch.voice.oversampling = 1;
        }
        // Auto-pan or tremolo: an LFO on the chain's level (stereo: opposite on the right, so
        // it pans). Returns the routing, for a macro to scale.
        std::string tremolo(float hertz, float depth, bool pan) {
          std::string wobble = lfo(hertz);
          return route(wobble, chain().id + ".gain", depth, true, pan);
        }
        // The preset's level, by `db` (measured with the audition: peaks kept near -1.5 dB, the
        // keys phrase near -16 LUFS). Scales the chain's level and everything modulating it.
        void level(float db) {
          float scale = std::pow(10.0f, db / 20.0f);
          std::string target = chain().id + ".gain";
          bool driven = false;
          std::vector<std::string> depths; // "<routing>.amount" of each routing on the level
          for (Routing& routing : patch.routings) {
            if (routing.target == target) {
              routing.amount *= scale;
              depths.push_back(routing.id + ".amount");
              for (const Module& module : patch.modulators)
                driven = driven || (module.id == routing.source && module.type == "mod.envelope");
            }
          }
          // A macro setting a tremolo's depth scales with it.
          for (Routing& routing : patch.routings)
            if (std::find(depths.begin(), depths.end(), routing.target) != depths.end())
              routing.amount *= scale;
          if (!driven || chain().output.params.count("gain") > 0)
            chain().output.params["gain"] = (chain().output.params.count("gain") ? chain().output.params["gain"] : 1.0f) * scale;
        }
        // A safety limiter on the master (for instruments with sharp, loud attacks).
        void limiter(float threshold) {
          Module module = makeModule(patch, "fx.limiter");
          module.params["threshold"] = threshold;
          module.params["ceiling"] = -1.0f;
          patch.master.effects.push_back(module);
        }
        std::string reverb(float size, float decay, float mix, const std::map<std::string, float>& more = {}) {
          std::map<std::string, float> params = { { "size", size }, { "decay_time", decay }, { "dry_wet", mix } };
          for (const auto& [name, value] : more)
            params[name] = value;
          return effect("fx.reverb", params);
        }
    };

    // A voice from our six-operator banks (fm6_banks.cpp), by name.
    Fm6Voice bankVoice(const char* name) {
      std::optional<Fm6Voice> voice = fm6::factoryVoiceNamed(name);
      return voice ? *voice : fm6::initVoice();
    }

    std::string param(const std::string& id, const char* name) { return id + "." + name; }

    // ---------------------------------------------------------------- phase 1: keys
    void electricPianos(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker& m) { out.push_back({ "Electric Pianos", "keys", m.patch }); };
      {
        Maker m("Tine Electric Piano", { "keys", "electric piano", "fm", "classic" },
                "The classic tine piano: play harder for the bark. Macros: Bark, Tremolo, Chorus, Room. Mod wheel: vibrato.");
        m.keys();
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("TINE PIANO"));
        m.ownEnvelope(0.68f);
        std::string trem = m.tremolo(4.5f, 0.0f, true);
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.25f }, { "mod_depth", 0.35f } });
        std::string room = m.reverb(0.3f, -1.0f, 0.15f);
        m.macro(1, "Bark", 0.0f, { { param(fm, "brightness"), 0.35f } });
        m.macro(2, "Tremolo", 0.0f, { { trem + ".amount", 0.3f } });
        m.macro(3, "Chorus", 0.4f, { { param(chorus, "dry_wet"), 0.5f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.35f } });
        m.level(-1.0f);
        keep(m);
      }
      {
        Maker m("Midnight Suitcase", { "keys", "electric piano", "fm", "soft", "autopan" },
                "A soft tine piano drifting left and right, the way an old suitcase amp pans. Macros: Pan Depth, Pan Speed, "
                "Warmth, Room.");
        m.keys();
        std::string fm = m.generator("gen.fm6", { { "brightness", -0.15f } });
        m.fm6(fm, bankVoice("SOFT EP"));
        m.ownEnvelope(0.72f);
        std::string pan = m.tremolo(3.2f, 0.28f, true);
        std::string room = m.reverb(0.35f, -0.6f, 0.18f, { { "high_shelf_gain", -3.0f } });
        std::string wobble_lfo = m.patch.routings.back().source;
        m.macro(1, "Pan Depth", 0.6f, { { pan + ".amount", 0.25f } });
        m.macro(2, "Pan Speed", 0.3f, { { param(wobble_lfo, "frequency"), 0.12f } });
        m.macro(3, "Warmth", 0.5f, { { param(fm, "brightness"), -0.3f } });
        m.macro(4, "Room", 0.4f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-1.5f);
        m.limiter(-3.0f);
        keep(m);
      }
      {
        Maker m("Barking Dog", { "keys", "electric piano", "fm", "funk", "driven" },
                "Hit it hard and it growls: a bright tine piano into a little valve drive. Macros: Bark, Drive, Tremolo, Room.");
        m.keys();
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("BARK EP"));
        m.ownEnvelope(0.55f);
        std::string drive = m.insert("insert.distortion", { { "drive", 6.0f }, { "mix", 0.7f }, { "type", 0.0f } });
        std::string trem = m.tremolo(5.0f, 0.0f, false);
        std::string room = m.reverb(0.25f, -1.4f, 0.12f);
        m.macro(1, "Bark", 0.3f, { { param(fm, "brightness"), 0.35f } });
        m.macro(2, "Drive", 0.3f, { { param(drive, "drive"), 0.25f } });
        m.macro(3, "Tremolo", 0.0f, { { trem + ".amount", 0.3f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-3.5f);
        keep(m);
      }
      {
        Maker m("Reed Lounge", { "keys", "electric piano", "fm", "reed", "vintage" },
                "A reedy electric piano with its built-in tremolo, a touch of grit, and a small lounge around it. Macros: "
                "Tremolo, Grit, Tone, Room.");
        m.keys();
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("REED EP"));
        m.ownEnvelope(0.62f);
        std::string grit = m.insert("insert.distortion", { { "drive", 3.0f }, { "mix", 0.5f } });
        std::string trem = m.tremolo(5.5f, 0.12f, false);
        std::string eq = m.effect("fx.eq", { { "high_gain", -2.0f }, { "band_gain", 2.0f }, { "band_cutoff", 76.0f } });
        std::string room = m.reverb(0.28f, -1.2f, 0.16f);
        m.macro(1, "Tremolo", 0.4f, { { trem + ".amount", 0.3f } });
        m.macro(2, "Grit", 0.2f, { { param(grit, "drive"), 0.3f } });
        m.macro(3, "Tone", 0.5f, { { param(fm, "brightness"), 0.4f }, { param(eq, "high_gain"), 0.15f } });
        m.macro(4, "Room", 0.35f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-0.9f);
        m.limiter(-3.0f);
        keep(m);
      }
      {
        Maker m("Crystal Keys", { "keys", "electric piano", "fm", "bell", "ambient" },
                "Tines with glass in them: a bell partial over the piano, chorus, and a long shimmering space. Macros: "
                "Glass, Chorus, Echo, Space.");
        m.keys();
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("GLASS EP"));
        m.ownEnvelope(0.7f);
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.35f }, { "mod_depth", 0.5f } });
        std::string echo = m.effect("fx.delay", { { "tempo", 8.0f }, { "feedback", 0.35f }, { "dry_wet", 0.12f }, { "style", 2.0f },
                                                 { "filter_cutoff", 72.0f } });
        std::string space = m.reverb(0.75f, 1.2f, 0.28f, { { "chorus_amount", 0.5f } });
        m.macro(1, "Glass", 0.4f, { { param(fm, "brightness"), 0.4f } });
        m.macro(2, "Chorus", 0.5f, { { param(chorus, "dry_wet"), 0.5f } });
        m.macro(3, "Echo", 0.3f, { { param(echo, "dry_wet"), 0.3f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.4f } });
        m.level(2.1f);
        keep(m);
      }
      {
        Maker m("Dream Tines", { "keys", "electric piano", "fm", "dreamy", "wide" },
                "A tine piano floating in echoes and a big soft room, slowly breathing in width. Macros: Bark, Motion, "
                "Echo, Space.");
        m.keys();
        std::string fm = m.generator("gen.fm6", { { "brightness", -0.1f } });
        m.fm6(fm, bankVoice("TINE PIANO"));
        m.ownEnvelope(0.62f);
        std::string pan = m.tremolo(0.35f, 0.12f, true);
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.4f }, { "mod_depth", 0.6f }, { "frequency", -4.0f } });
        std::string echo = m.effect("fx.delay", { { "tempo", 8.0f }, { "feedback", 0.5f }, { "dry_wet", 0.22f }, { "style", 2.0f },
                                                 { "filter_cutoff", 68.0f } });
        std::string space = m.reverb(0.85f, 1.8f, 0.32f, { { "high_shelf_gain", -3.0f } });
        m.macro(1, "Bark", 0.2f, { { param(fm, "brightness"), 0.35f } });
        m.macro(2, "Motion", 0.5f, { { pan + ".amount", 0.2f }, { param(chorus, "dry_wet"), 0.3f } });
        m.macro(3, "Echo", 0.5f, { { param(echo, "dry_wet"), 0.35f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.4f } });
        m.level(1.6f);
        keep(m);
      }
      {
        Maker m("Dusty Keys", { "keys", "electric piano", "fm", "lofi", "tape" },
                "A worn tape of a soft electric piano: the pitch wanders, the top is rolled off, a little hiss of grit. "
                "Macros: Wobble, Grit, Tone, Room.");
        m.keys();
        std::string fm = m.generator("gen.fm6", { { "brightness", -0.25f } });
        m.fm6(fm, bankVoice("SOFT EP"));
        m.ownEnvelope(0.75f);
        std::string wow = m.lfo(0.6f, { { "smooth_time", -3.0f } });
        std::string wobble = m.route(wow, param(fm, "tune"), 0.0f, true);
        std::string grit = m.insert("insert.distortion", { { "drive", 4.0f }, { "mix", 0.4f }, { "type", 3.0f } });
        std::string tone = m.effect("fx.eq", { { "high_cutoff", 96.0f }, { "high_gain", -9.0f }, { "low_gain", 2.0f } });
        std::string room = m.reverb(0.3f, -1.0f, 0.15f);
        m.macro(1, "Wobble", 0.4f, { { wobble + ".amount", 0.03f } });
        m.macro(2, "Grit", 0.3f, { { param(grit, "mix"), 0.4f } });
        m.macro(3, "Tone", 0.3f, { { param(tone, "high_gain"), 0.25f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-4.5f);
        keep(m);
      }
      {
        Maker m("Phase Funk", { "keys", "electric piano", "fm", "funk", "phaser" },
                "Seventies funk: a barking tine piano through a slow, deep phaser. Macros: Phase, Phase Speed, Bark, Drive.");
        m.keys();
        std::string fm = m.generator("gen.fm6", { { "brightness", 0.15f } });
        m.fm6(fm, bankVoice("BARK EP"));
        m.ownEnvelope(0.58f);
        std::string drive = m.insert("insert.distortion", { { "drive", 2.0f }, { "mix", 0.5f } });
        std::string phaser = m.effect("fx.phaser", { { "sync", 0.0f }, { "frequency", -2.0f }, { "feedback", 0.55f }, { "dry_wet", 0.6f },
                                                    { "center", 76.0f } });
        std::string room = m.reverb(0.25f, -1.4f, 0.1f);
        (void)room;
        m.macro(1, "Phase", 0.6f, { { param(phaser, "dry_wet"), 0.4f } });
        m.macro(2, "Phase Speed", 0.3f, { { param(phaser, "frequency"), 0.3f } });
        m.macro(3, "Bark", 0.3f, { { param(fm, "brightness"), 0.35f } });
        m.macro(4, "Drive", 0.2f, { { param(drive, "drive"), 0.25f } });
        m.level(2.4f);
        keep(m);
      }
    }

    void pianos(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker& m) { out.push_back({ "Pianos", "keys", m.patch }); };
      {
        Maker m("Felt Upright", { "keys", "piano", "fm", "felt", "intimate" },
                "An upright with felt between the hammers and the strings: soft, close and warm. Macros: Felt, Hammer, "
                "Width, Room.");
        m.keys();
        std::string fm = m.generator("gen.fm6", { { "brightness", -0.45f }, { "time", 0.1f } });
        m.fm6(fm, bankVoice("FM PIANO"));
        m.ownEnvelope(0.85f);
        std::string felt = m.effect("fx.eq", { { "high_cutoff", 92.0f }, { "high_gain", -6.0f }, { "low_gain", 1.5f } });
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.0f }, { "mod_depth", 0.2f } });
        std::string room = m.reverb(0.22f, -1.6f, 0.16f);
        m.macro(1, "Felt", 0.6f, { { param(fm, "brightness"), -0.3f }, { param(felt, "high_gain"), -0.15f } });
        m.macro(2, "Hammer", 0.3f, { { param(fm, "brightness"), 0.25f } });
        m.macro(3, "Width", 0.2f, { { param(chorus, "dry_wet"), 0.4f } });
        m.macro(4, "Room", 0.35f, { { param(room, "dry_wet"), 0.3f } });
        m.level(0.9f);
        keep(m);
      }
      {
        Maker m("Concert Spark", { "keys", "piano", "fm", "bright", "hall" },
                "A bright concert piano in a hall, the top end singing. Macros: Brightness, Sustain, Hall, Width.");
        m.keys();
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("BRIGHT PNO"));
        m.ownEnvelope(0.8f);
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.12f }, { "mod_depth", 0.2f } });
        std::string hall = m.reverb(0.7f, 0.8f, 0.24f);
        m.macro(1, "Brightness", 0.5f, { { param(fm, "brightness"), 0.3f } });
        m.macro(2, "Sustain", 0.3f, { { param(fm, "time"), 0.4f } });
        m.macro(3, "Hall", 0.5f, { { param(hall, "dry_wet"), 0.35f } });
        m.macro(4, "Width", 0.3f, { { param(chorus, "dry_wet"), 0.3f } });
        m.level(3.2f);
        keep(m);
      }
      {
        Maker m("Saloon Doors", { "keys", "piano", "fm", "honky tonk", "detuned" },
                "An old upright nobody has tuned in years, in a wooden room. Macros: Out of Tune, Brightness, Wobble, Room.");
        m.keys();
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("HONKY PNO"));
        m.ownEnvelope(0.85f);
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.2f }, { "mod_depth", 0.3f }, { "frequency", -3.5f } });
        std::string room = m.reverb(0.2f, -1.8f, 0.14f, { { "high_shelf_gain", -2.0f } });
        m.macro(1, "Out of Tune", 0.5f, { { param(chorus, "mod_depth"), 0.5f } });
        m.macro(2, "Brightness", 0.5f, { { param(fm, "brightness"), 0.3f } });
        m.macro(3, "Wobble", 0.3f, { { param(chorus, "dry_wet"), 0.4f } });
        m.macro(4, "Room", 0.35f, { { param(room, "dry_wet"), 0.3f } });
        m.level(0.7f);
        keep(m);
      }
      {
        Maker m("Struck Strings", { "keys", "piano", "physical", "acoustic" },
                "A piano made from strings and a hammer: two slightly detuned strings, stiff enough to stretch their "
                "partials, struck an eighth of the way along, through a wooden body. Harder is brighter. Macros: Stiffness, "
                "Hammer, Body, Room.");
        m.keys();
        std::string str = m.generator("gen.string", { { "exciter_type", 1.0f }, { "exciter", 0.8f }, { "decay", 0.82f },
                                                     { "damping", 0.45f }, { "detune", 0.08f }, { "balance", 0.5f },
                                                     { "stiffness", 0.22f }, { "pick_position", 0.25f }, { "body", 0.35f } });
        m.amp({ { "attack", 0.0f }, { "decay", 2.2f }, { "sustain", 1.0f }, { "release", 0.8f } });
        m.patch.voice.velocity_track = 0.75f;
        m.route("voice.velocity", param(str, "damping"), -0.3f);
        std::string room = m.reverb(0.4f, -0.4f, 0.2f);
        m.macro(1, "Stiffness", 0.25f, { { param(str, "stiffness"), 0.5f } });
        m.macro(2, "Hammer", 0.5f, { { param(str, "damping"), -0.3f } });
        m.macro(3, "Body", 0.35f, { { param(str, "body"), 0.6f } });
        m.macro(4, "Room", 0.4f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-5.0f);
        m.limiter(-6.0f);
        keep(m);
      }
      {
        Maker m("Toy Box Piano", { "keys", "piano", "physical", "toy", "bright" },
                "A child's piano: little metal rods struck by plastic hammers. Macros: Hardness, Ring, Tone, Space.");
        m.keys();
        std::string bar = m.generator("gen.modal", { { "transpose", 12.0f }, { "body", 9.0f }, { "hardness", 0.85f }, { "decay", 0.45f },
                                                    { "damping", 0.3f }, { "position", 0.2f }, { "noise", 0.05f }, { "modes", 12.0f } });
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", 0.7f } });
        m.patch.voice.velocity_track = 0.6f;
        m.route("voice.velocity", param(bar, "hardness"), 0.15f);
        std::string space = m.reverb(0.3f, -1.0f, 0.18f);
        m.macro(1, "Hardness", 0.5f, { { param(bar, "hardness"), 0.3f } });
        m.macro(2, "Ring", 0.3f, { { param(bar, "decay"), 0.4f } });
        m.macro(3, "Tone", 0.5f, { { param(bar, "position"), 0.3f } });
        m.macro(4, "Space", 0.4f, { { param(space, "dry_wet"), 0.35f } });
        m.level(-1.5f);
        m.limiter(-4.0f);
        keep(m);
      }
      {
        Maker m("Bolts and Felt", { "keys", "piano", "physical", "prepared", "experimental" },
                "A prepared piano: bolts between the strings make them clang, felt mutes them, a bell rings under. Macros: "
                "Bolts, Mute, Bell, Room.");
        m.keys();
        std::string str = m.generator("gen.string", { { "exciter_type", 1.0f }, { "exciter", 0.75f }, { "decay", 0.7f },
                                                     { "damping", 0.5f }, { "detune", 0.15f }, { "stiffness", 0.75f },
                                                     { "pick_position", 0.3f }, { "body", 0.3f } });
        std::string bell = m.layer("gen.modal", { { "body", 5.0f }, { "inharmonic", 0.4f }, { "decay", 0.4f }, { "level", 0.35f },
                                                 { "hardness", 0.7f }, { "noise", 0.0f } });
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", 0.75f } });
        m.patch.voice.velocity_track = 0.7f;
        std::string room = m.reverb(0.35f, -0.6f, 0.2f);
        m.macro(1, "Bolts", 0.5f, { { param(str, "stiffness"), 0.25f } });
        m.macro(2, "Mute", 0.3f, { { param(str, "damping"), 0.3f }, { param(str, "decay"), -0.3f } });
        m.macro(3, "Bell", 0.4f, { { param(bell, "level"), 0.4f } });
        m.macro(4, "Room", 0.4f, { { param(room, "dry_wet"), 0.3f } });
        m.level(0.0f);
        m.limiter(-6.0f);
        keep(m);
      }
      {
        Maker m("Electric Grand", { "keys", "piano", "fm", "eighties", "chorus" },
                "A stage grand with pickups: a bright, slightly metallic piano with chorus, made for ballads and rock. "
                "Macros: Brightness, Chorus, Body, Room.");
        m.keys();
        std::string fm = m.generator("gen.fm6", { { "brightness", 0.2f } });
        m.fm6(fm, bankVoice("BRIGHT PNO"));
        m.ownEnvelope(0.72f);
        std::string body = m.effect("fx.eq", { { "band_cutoff", 70.0f }, { "band_gain", 2.5f }, { "low_gain", -2.0f } });
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.35f }, { "mod_depth", 0.45f } });
        std::string room = m.reverb(0.4f, -0.4f, 0.18f);
        m.macro(1, "Brightness", 0.5f, { { param(fm, "brightness"), 0.3f } });
        m.macro(2, "Chorus", 0.6f, { { param(chorus, "dry_wet"), 0.5f } });
        m.macro(3, "Body", 0.4f, { { param(body, "band_gain"), 0.2f } });
        m.macro(4, "Room", 0.4f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-1.4f);
        keep(m);
      }
      {
        Maker m("Night Ballad", { "keys", "piano", "fm", "soft", "ambient" },
                "A soft piano late at night, in a long dark room with quiet echoes. Macros: Softness, Echo, Space, Sustain.");
        m.keys();
        std::string fm = m.generator("gen.fm6", { { "brightness", -0.3f }, { "time", 0.2f } });
        m.fm6(fm, bankVoice("FM PIANO"));
        m.ownEnvelope(0.85f);
        std::string echo = m.effect("fx.delay", { { "tempo", 7.0f }, { "feedback", 0.4f }, { "dry_wet", 0.12f }, { "style", 2.0f },
                                                 { "filter_cutoff", 64.0f } });
        std::string space = m.reverb(0.8f, 1.5f, 0.3f, { { "high_shelf_gain", -4.0f } });
        m.macro(1, "Softness", 0.5f, { { param(fm, "brightness"), -0.3f } });
        m.macro(2, "Echo", 0.4f, { { param(echo, "dry_wet"), 0.3f } });
        m.macro(3, "Space", 0.5f, { { param(space, "dry_wet"), 0.4f } });
        m.macro(4, "Sustain", 0.3f, { { param(fm, "time"), 0.4f } });
        m.level(1.4f);
        keep(m);
      }
    }

    // Organs: a rotating speaker made from a chorus (its rate on the Rotor macro), a tremolo and
    // a pan, all speeding up together.
    void rotor(Maker& m, float slow, std::vector<std::pair<std::string, float>>& rotor_targets) {
      std::string chorus = m.effect("fx.chorus", { { "sync", 0.0f }, { "frequency", std::log2(slow) }, { "dry_wet", 0.45f },
                                                  { "mod_depth", 0.55f }, { "voices", 2.0f } });
      std::string horn = m.lfo(slow * 1.1f);
      std::string pan = m.route(horn, m.chain().id + ".gain", 0.1f, true, true);
      (void)pan;
      // Slow (0.8 Hz) to fast (about 6.5 Hz): three octaves of the rate.
      rotor_targets.push_back({ param(chorus, "frequency"), 3.0f / 9.0f });
      rotor_targets.push_back({ param(horn, "frequency"), 3.0f / 16.0f });
    }

    void organs(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker& m) { out.push_back({ "Organs", "keys", m.patch }); };
      auto drawbars = [](const char* voice, Maker& m, float gain, std::map<std::string, float> params = {}) {
        m.keys();
        std::string fm = m.generator("gen.fm6", params);
        m.fm6(fm, bankVoice(voice));
        m.ownEnvelope(gain);
        return fm;
      };
      {
        Maker m("Smoky Drawbars", { "keys", "organ", "fm", "drawbar", "rotary" },
                "Full drawbars through a spinning speaker and a warm valve drive. Rotor takes it from slow to fast. Macros: "
                "Rotor, Drive, Top, Room.");
        drawbars("FULL ORGAN", m, 0.5f);
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 100.0f }, { "high_gain", -4.0f }, { "band_cutoff", 98.0f }, { "band_gain", -3.0f } });
        std::string drive = m.insert("insert.distortion", { { "drive", 5.0f }, { "mix", 0.6f } });
        std::vector<std::pair<std::string, float>> spin;
        rotor(m, 0.8f, spin);
        std::string room = m.reverb(0.3f, -1.0f, 0.14f);
        m.macro(1, "Rotor", 0.0f, spin);
        m.macro(2, "Drive", 0.3f, { { param(drive, "drive"), 0.25f } });
        m.macro(3, "Top", 0.5f, { { param(tone, "high_gain"), 0.27f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-2.7f);
        keep(m);
      }
      {
        Maker m("Jazz Club", { "keys", "organ", "fm", "jazz", "percussion" },
                "The trio organ: three drawbars and the percussive click of the third harmonic, a slow rotor, a small club. "
                "Macros: Rotor, Click, Drive, Room.");
        drawbars("JAZZ ORGAN", m, 0.55f);
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 100.0f }, { "high_gain", -4.0f }, { "band_cutoff", 98.0f }, { "band_gain", -3.0f } });
        std::string drive = m.insert("insert.distortion", { { "drive", 2.0f }, { "mix", 0.4f } });
        std::vector<std::pair<std::string, float>> spin;
        rotor(m, 0.8f, spin);
        std::string room = m.reverb(0.22f, -1.4f, 0.12f);
        m.macro(1, "Rotor", 0.0f, spin);
        m.macro(2, "Click", 0.5f, { { param(tone, "band_gain"), 0.2f } });
        m.macro(3, "Drive", 0.2f, { { param(drive, "drive"), 0.25f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        m.level(1.0f);
        keep(m);
      }
      {
        Maker m("Gospel Sunday", { "keys", "organ", "fm", "gospel", "driven" },
                "Everything out: full drawbars, a hot drive and the rotor already spinning fast. Macros: Rotor, Drive, Top, "
                "Room.");
        drawbars("FULL ORGAN", m, 0.42f, { { "brightness", 0.15f } });
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 100.0f }, { "high_gain", -4.0f }, { "band_cutoff", 98.0f }, { "band_gain", -3.0f } });
        std::string drive = m.insert("insert.distortion", { { "drive", 10.0f }, { "mix", 0.7f } });
        std::vector<std::pair<std::string, float>> spin;
        rotor(m, 0.8f, spin);
        std::string room = m.reverb(0.45f, -0.4f, 0.2f);
        m.macro(1, "Rotor", 1.0f, spin);
        m.macro(2, "Drive", 0.5f, { { param(drive, "drive"), 0.25f } });
        m.macro(3, "Top", 0.6f, { { param(tone, "high_gain"), 0.27f } });
        m.macro(4, "Room", 0.4f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-6.9f);
        keep(m);
      }
      {
        Maker m("Stone Chapel", { "keys", "organ", "fm", "pipe", "church" },
                "Pipes in a stone chapel: they speak slowly and the room holds every chord. Macros: Mixture, Swell, Space, "
                "Air.");
        drawbars("CHURCH ORG", m, 0.55f);
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 100.0f }, { "high_gain", -4.0f }, { "band_cutoff", 98.0f }, { "band_gain", -3.0f } });
        std::string space = m.reverb(0.95f, 2.6f, 0.38f, { { "pre_low_cutoff", 20.0f } });
        std::string air = m.effect("fx.eq", { { "high_gain", 0.0f }, { "high_cutoff", 104.0f } });
        m.macro(1, "Mixture", 0.4f, { { param(tone, "high_gain"), 0.3f } });
        m.macro(2, "Swell", 0.8f, { { param(m.chain().id, "gain"), 0.15f } });
        m.macro(3, "Space", 0.6f, { { param(space, "dry_wet"), 0.4f } });
        m.macro(4, "Air", 0.3f, { { param(air, "high_gain"), 0.2f } });
        m.level(5.1f);
        keep(m);
      }
      {
        Maker m("Paris Musette", { "keys", "accordion", "fm", "reed", "folk" },
                "An accordion with its reeds tuned a little apart, the sound of a Paris café. Macros: Bellows, Reeds, Tone, "
                "Room.");
        std::string fm = drawbars("ACCORDION", m, 0.5f, { { "time", -0.1f } });
        std::string bellows = m.tremolo(5.8f, 0.04f, false);
        std::string reeds = m.effect("fx.chorus", { { "dry_wet", 0.3f }, { "mod_depth", 0.3f }, { "frequency", -2.0f }, { "voices", 2.0f } });
        std::string room = m.reverb(0.25f, -1.2f, 0.14f);
        m.macro(1, "Bellows", 0.3f, { { bellows + ".amount", 0.1f } });
        m.macro(2, "Reeds", 0.5f, { { param(reeds, "dry_wet"), 0.4f }, { param(reeds, "mod_depth"), 0.3f } });
        m.macro(3, "Tone", 0.5f, { { param(fm, "brightness"), -0.2f } });
        m.macro(4, "Room", 0.35f, { { param(room, "dry_wet"), 0.3f } });
        m.level(1.0f);
        keep(m);
      }
      {
        Maker m("Harmonium Dust", { "keys", "organ", "fm", "reed", "drone" },
                "A pump organ in an old hall: the reeds take a moment to breathe in, and a dusty room hangs on. Macros: "
                "Breath, Reeds, Space, Wobble.");
        std::string fm = drawbars("REED ORGAN", m, 0.5f, { { "time", 0.4f } });
        std::string wow = m.lfo(0.4f);
        std::string wobble = m.route(wow, param(fm, "tune"), 0.0f, true);
        std::string space = m.reverb(0.7f, 1.2f, 0.3f, { { "high_shelf_gain", -3.0f } });
        m.macro(1, "Breath", 0.5f, { { param(fm, "time"), 0.4f } });
        m.macro(2, "Reeds", 0.5f, { { param(fm, "brightness"), 0.3f } });
        m.macro(3, "Space", 0.5f, { { param(space, "dry_wet"), 0.4f } });
        m.macro(4, "Wobble", 0.2f, { { wobble + ".amount", 0.02f } });
        m.level(3.4f);
        keep(m);
      }
      {
        Maker m("Garage Combo", { "keys", "organ", "fm", "sixties", "vibrato" },
                "A sixties combo organ: thin and buzzy, with its quick vibrato and a fuzzy little amp. Macros: Vibrato, "
                "Fuzz, Buzz, Room.");
        std::string fm = drawbars("SOFT ORGAN", m, 0.45f, { { "brightness", 0.35f } });
        std::string tone = m.insert("insert.eq", { { "band_cutoff", 90.0f }, { "band_gain", -4.0f } });
        std::string vib = m.lfo(6.5f);
        std::string vibrato = m.route(vib, param(fm, "tune"), 0.0f, true);
        std::string fuzz = m.insert("insert.distortion", { { "drive", 9.0f }, { "mix", 0.5f }, { "type", 1.0f } });
        std::string room = m.reverb(0.25f, -1.4f, 0.12f);
        m.macro(1, "Vibrato", 0.5f, { { vibrato + ".amount", 0.08f } });
        m.macro(2, "Fuzz", 0.4f, { { param(fuzz, "mix"), 0.4f } });
        m.macro(3, "Buzz", 0.5f, { { param(tone, "band_gain"), 0.27f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-2.1f);
        keep(m);
      }
      {
        Maker m("Click and Purr", { "keys", "organ", "fm", "percussion", "rotary" },
                "Percussive drawbars that click on every note and purr through a slow rotor. Macros: Rotor, Click, Drive, "
                "Room.");
        drawbars("PERC ORGAN", m, 0.55f);
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 100.0f }, { "high_gain", -4.0f }, { "band_cutoff", 98.0f }, { "band_gain", -3.0f } });
        std::string drive = m.insert("insert.distortion", { { "drive", 3.0f }, { "mix", 0.5f } });
        std::vector<std::pair<std::string, float>> spin;
        rotor(m, 0.8f, spin);
        std::string room = m.reverb(0.28f, -1.2f, 0.14f);
        m.macro(1, "Rotor", 0.0f, spin);
        m.macro(2, "Click", 0.5f, { { param(tone, "band_gain"), 0.2f } });
        m.macro(3, "Drive", 0.3f, { { param(drive, "drive"), 0.25f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        m.level(-1.8f);
        keep(m);
      }
    }

    // ---------------------------------------------------------------- the set
    std::vector<SynthPreset> makePresets() {
      std::vector<SynthPreset> presets;
      electricPianos(presets);
      pianos(presets);
      organs(presets);
      {
        // Phase 3 (mallets) will join it.
        Maker m("Glass Bells", { "mallets", "bell", "fm", "bright" },
                "Six-operator FM bells: partials at uneven ratios, ringing on after the key. Macros: Shine, Space.");
        m.keys();
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("GLASS BELL"));
        m.ownEnvelope(1.0f);
        std::string space = m.reverb(0.7f, 1.5f, 0.3f);
        m.macro(1, "Shine", 0.5f, { { param(fm, "brightness"), 0.35f } });
        m.macro(2, "Space", 0.5f, { { param(space, "dry_wet"), 0.4f } });
        m.level(3.5f);
        presets.push_back({ "Mallets & Bells", "keys", m.patch });
      }
      return presets;
    }
  } // namespace

  Patch fm6VoicePatch(const Fm6Voice& voice, const std::string& name) {
    Maker m(name, { "fm" }, "");
    m.patch.voice.polyphony = 16;
    m.patch.voice.oversampling = 1;
    std::string fm = m.generator("gen.fm6");
    m.fm6(fm, voice);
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
