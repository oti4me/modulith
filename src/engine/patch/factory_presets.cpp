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
#include "factory_sounds.h"
#include "fm6_voice.h"
#include "shape_library.h"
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
        // The preset's level, by `db` (see adjustLevel).
        void level(float db);
        // A safety limiter on the master (for instruments with sharp, loud attacks).
        void limiter(float threshold);
        // Also takes off any DC (a lopsided pulse wave leaves some): a gentle low cut.
        void lowCut() { insert("insert.eq", { { "low_mode", 1.0f }, { "low_cutoff", 20.0f } }); }
        // An envelope of its own (a filter's, say) on `target`, `amount` of its range.
        std::string envelope(const std::string& target, float amount, const std::map<std::string, float>& params) {
          Module module = makeModule(patch, "mod.envelope", "Envelope " + std::to_string(patch.modulators.size() + 1));
          set(module, params);
          patch.modulators.push_back(module);
          route(module.id, target, amount);
          return module.id;
        }
        // One of our wavetables in a wavetable oscillator.
        void wavetable(const std::string& id, const std::string& table) {
          if (Module* module = find(id))
            if (auto state = factoryTableState(LibraryKind::kWavetables, table)) {
              module->state = *state;
              module->state["library"] = table;
            }
        }
        void sample(const std::string& id, const json& state) {
          if (Module* module = find(id))
            module->state = state;
        }
        // One voice at a time, gliding between held notes (`glide` in the voice's scale: -10 off,
        // about -4.5 a quick slide, -2.5 a slow one).
        void mono(float glide) {
          patch.voice.polyphony = 1;
          patch.voice.legato = true;
          patch.voice.pitch.params["portamento_time"] = glide;
        }
        // Vibrato that the mod wheel brings in: an LFO on `tune_param` whose depth is the wheel's.
        std::string wheelVibrato(const std::string& tune_param, float hertz, float depth) {
          std::string wobble = lfo(hertz);
          std::string vibrato = route(wobble, tune_param, 0.0f, true);
          route("voice.mod_wheel", vibrato + ".amount", depth);
          return vibrato;
        }
        // A filter insert (a model's type id).
        std::string filter(const std::string& type, float cutoff, float resonance, const std::map<std::string, float>& more = {}) {
          std::map<std::string, float> params = { { "cutoff", cutoff }, { "resonance", resonance } };
          for (const auto& [name, value] : more)
            params[name] = value;
          return insert(type, params);
        }
        std::string reverb(float size, float decay, float mix, const std::map<std::string, float>& more = {}) {
          std::map<std::string, float> params = { { "size", size }, { "decay_time", decay }, { "dry_wet", mix } };
          for (const auto& [name, value] : more)
            params[name] = value;
          return effect("fx.reverb", params);
        }
    };

    // A patch's level by `db` (measured with the audition: peaks kept near -1.5 dB, the phrase
    // near -16 LUFS). Scales the chain's level and everything modulating it; when an envelope
    // drives the level, a boost goes first into the generators' own levels (heard squared),
    // which have room the chain's level may not.
    void adjustLevel(Patch& patch, float db) {
      Chain& chain = patch.chains[0];
      float scale = std::pow(10.0f, db / 20.0f);
      std::string target = chain.id + ".gain";
      bool driven = false;
      for (const Routing& routing : patch.routings)
        if (routing.target == target)
          for (const Module& module : patch.modulators)
            driven = driven || (module.id == routing.source && module.type == "mod.envelope");
      if (driven && scale > 1.0f) {
        float room = scale;
        for (const Module& source : chain.sources) {
          auto found = source.params.find("level");
          float level = found == source.params.end() ? 0.7071f : found->second;
          room = std::min(room, 1.0f / std::max(1e-3f, level * level));
        }
        for (Module& source : chain.sources) {
          auto found = source.params.find("level");
          float level = found == source.params.end() ? 0.7071f : found->second;
          source.params["level"] = level * std::sqrt(room);
        }
        scale /= room;
      }
      std::vector<std::string> depths; // "<routing>.amount" of each routing on the level
      for (Routing& routing : patch.routings) {
        if (routing.target == target) {
          routing.amount *= scale;
          depths.push_back(routing.id + ".amount");
        }
      }
      // A macro setting a tremolo's depth scales with it.
      for (Routing& routing : patch.routings)
        if (std::find(depths.begin(), depths.end(), routing.target) != depths.end())
          routing.amount *= scale;
      if (chain.output.params.count("gain"))
        chain.output.params["gain"] *= scale;
    }

    void addLimiter(Patch& patch, float threshold) {
      Module module = makeModule(patch, "fx.limiter");
      module.params["threshold"] = threshold;
      module.params["ceiling"] = -1.0f;
      patch.master.effects.push_back(module);
    }

    void Maker::level(float db) { adjustLevel(patch, db); }
    void Maker::limiter(float threshold) { addLimiter(patch, threshold); }

    // A voice from our six-operator banks (fm6_banks.cpp), by name.
    Fm6Voice bankVoice(const char* name) {
      std::optional<Fm6Voice> voice = fm6::factoryVoiceNamed(name);
      return voice ? *voice : fm6::initVoice();
    }

    std::string param(const std::string& id, const char* name) { return id + "." + name; }
    // An envelope time in the envelope's own scale (seconds to the quarter power).
    float secs(float seconds) { return std::pow(std::max(0.0f, seconds), 0.25f); }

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

    // ---------------------------------------------------------------- phase 5: sampled pianos
    // The FreePats "Upright Piano KW" (CC0), installed under Multisamples/Factory by the install
    // script (scripts/fetch-samples.sh fetches it). Without it these presets are silent.
    constexpr const char* kUprightSfz = "Factory/Upright Piano KW/UprightPianoKW-20220221.sfz";

    void sampledPianos(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker& m) { out.push_back({ "Pianos", "keys", m.patch }); };
      auto upright = [](Maker& m, float release) {
        m.keys(24);
        std::string piano = m.generator("gen.multi", { { "release", release }, { "velocity_level", 0.75f }, { "velocity_layer", 1.0f },
                                                      { "loop", 1.0f }, { "level", 0.85f } });
        if (Module* module = m.find(piano))
          module->state = json{ { "sfz", kUprightSfz } };
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", secs(1.5f) } });
        return piano;
      };
      {
        Maker m("Living Room Upright", { "keys", "piano", "sampled", "acoustic", "natural" },
                "A real upright recorded in a living room (the FreePats Upright Piano KW, public domain): two velocity "
                "layers, close and honest. Macros: Brightness, Release, Width, Room.");
        std::string piano = upright(m, 0.55f);
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 100.0f }, { "high_gain", 0.0f } });
        std::string width = m.effect("fx.chorus", { { "dry_wet", 0.0f }, { "mod_depth", 0.15f } });
        std::string room = m.reverb(0.3f, -1.0f, 0.14f);
        m.macro(1, "Brightness", 0.5f, { { param(tone, "high_gain"), 0.3f } });
        m.macro(2, "Release", 0.4f, { { param(piano, "release"), 0.3f } });
        m.macro(3, "Width", 0.2f, { { param(width, "dry_wet"), 0.4f } });
        m.macro(4, "Room", 0.35f, { { param(room, "dry_wet"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Late Night Upright", { "keys", "piano", "sampled", "soft", "intimate" },
                "The same living-room upright, darker and softer, with a long quiet room and a faint echo: for playing "
                "after midnight. Macros: Softness, Release, Echo, Space.");
        std::string piano = upright(m, 0.7f);
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 94.0f }, { "high_gain", -7.0f }, { "low_gain", 1.5f } });
        std::string echo = m.effect("fx.delay", { { "tempo", 7.0f }, { "feedback", 0.35f }, { "dry_wet", 0.08f }, { "style", 2.0f },
                                                 { "filter_cutoff", 62.0f } });
        std::string space = m.reverb(0.75f, 1.2f, 0.26f, { { "high_shelf_gain", -4.0f } });
        m.macro(1, "Softness", 0.5f, { { param(tone, "high_gain"), -0.25f } });
        m.macro(2, "Release", 0.5f, { { param(piano, "release"), 0.3f } });
        m.macro(3, "Echo", 0.3f, { { param(echo, "dry_wet"), 0.25f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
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

    // ---------------------------------------------------------------- phase 2: basses
    // A subtractive voice: oscillator(s) into a filter that an envelope opens, velocity opening
    // it further. Returns the filter's id.
    std::string analogVoice(Maker& m, const std::string& osc, const std::string& filter_type, float cutoff, float resonance,
                            float env_amount, float env_decay, float env_sustain, std::map<std::string, float> filter_more = {}) {
      std::string filter = m.filter(filter_type, cutoff, resonance, filter_more);
      m.envelope(param(filter, "cutoff"), env_amount,
                 { { "attack", secs(0.001f) }, { "decay", secs(env_decay) }, { "sustain", env_sustain }, { "release", secs(0.25f) } });
      m.route("voice.velocity", param(filter, "cutoff"), 0.08f);
      (void)osc;
      return filter;
    }

    void basses(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker& m) { out.push_back({ "Basses", "bass", m.patch }); };
      {
        Maker m("Deep Ocean Sub", { "bass", "sub", "analog", "mono" },
                "A round sine sub with a growl you can open, gliding between held notes. Macros: Growl, Sub, Glide, Drive.");
        std::string osc = m.generator("gen.analog", { { "shape", 3.0f }, { "sub_level", 0.6f }, { "sub_shape", 1.0f } });
        std::string filter = analogVoice(m, osc, "filter.ladder", 62.0f, 0.2f, 0.12f, 0.3f, 0.3f, { { "style", 1.0f }, { "keytrack", 0.5f } });
        m.amp({ { "attack", secs(0.003f) }, { "decay", secs(1.0f) }, { "sustain", 1.0f }, { "release", secs(0.12f) } });
        m.mono(-5.0f);
        m.patch.voice.velocity_track = 0.3f;
        std::string drive = m.insert("insert.distortion", { { "drive", 2.0f }, { "mix", 0.5f } });
        m.macro(1, "Growl", 0.2f, { { param(filter, "cutoff"), 0.25f } });
        m.macro(2, "Sub", 0.6f, { { param(osc, "sub_level"), 0.4f } });
        m.macro(3, "Glide", 0.3f, { { param(m.patch.voice.pitch.id, "portamento_time"), 0.25f } });
        m.macro(4, "Drive", 0.2f, { { param(drive, "drive"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Acid Rain", { "bass", "acid", "analog", "mono", "resonant" },
                "A squelchy acid line: saw into a screaming diode ladder that snaps shut. Hit harder for more squelch. "
                "Macros: Cutoff, Resonance, Squelch, Drive.");
        std::string osc = m.generator("gen.analog", { { "shape", 0.0f } });
        std::string filter = analogVoice(m, osc, "filter.diode", 58.0f, 0.78f, 0.38f, 0.18f, 0.0f, { { "style", 1.0f } });
        std::string squelch = m.patch.routings[m.patch.routings.size() - 2].id; // the filter envelope's routing
        m.route("voice.velocity", squelch + ".amount", 0.15f);
        m.amp({ { "attack", secs(0.001f) }, { "decay", secs(0.4f) }, { "sustain", 0.6f }, { "release", secs(0.08f) } });
        m.mono(-5.5f);
        std::string drive = m.insert("insert.distortion", { { "drive", 8.0f }, { "mix", 0.5f } });
        std::string echo = m.effect("fx.delay", { { "tempo", 9.0f }, { "feedback", 0.3f }, { "dry_wet", 0.1f }, { "filter_cutoff", 70.0f } });
        (void)echo;
        m.macro(1, "Cutoff", 0.3f, { { param(filter, "cutoff"), 0.25f } });
        m.macro(2, "Resonance", 0.5f, { { param(filter, "resonance"), 0.25f } });
        m.macro(3, "Squelch", 0.4f, { { squelch + ".amount", 0.25f } });
        m.macro(4, "Drive", 0.3f, { { param(drive, "drive"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Fat Ladder", { "bass", "analog", "classic", "mono" },
                "The classic: two saws and a square sub through a warm 24 dB ladder with a quick pluck of envelope. "
                "Macros: Cutoff, Envelope, Sub, Glide.");
        std::string osc = m.generator("gen.analog", { { "shape", 2.0f }, { "sub_level", 0.45f }, { "sub_shape", 0.0f } });
        std::string filter = analogVoice(m, osc, "filter.ladder", 55.0f, 0.3f, 0.3f, 0.35f, 0.2f, { { "style", 1.0f }, { "keytrack", 0.4f } });
        std::string env = m.patch.routings[m.patch.routings.size() - 2].id;
        m.amp({ { "attack", secs(0.002f) }, { "decay", secs(1.0f) }, { "sustain", 0.9f }, { "release", secs(0.1f) } });
        m.mono(-6.0f);
        m.patch.voice.velocity_track = 0.3f;
        m.macro(1, "Cutoff", 0.3f, { { param(filter, "cutoff"), 0.25f } });
        m.macro(2, "Envelope", 0.4f, { { env + ".amount", 0.2f } });
        m.macro(3, "Sub", 0.5f, { { param(osc, "sub_level"), 0.4f } });
        m.macro(4, "Glide", 0.2f, { { param(m.patch.voice.pitch.id, "portamento_time"), 0.25f } });
        keep(m);
      }
      {
        Maker m("Slap Machine", { "bass", "fm", "slap", "funk" },
                "A slapped and popped electric bass in six-operator FM: the harder you hit, the more it pops. Macros: Pop, "
                "Thumb, Drive, Room.");
        m.keys(4);
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("SLAP BASS"));
        m.ownEnvelope(0.8f);
        std::string tone = m.insert("insert.eq", { { "low_gain", 2.0f }, { "band_cutoff", 64.0f }, { "band_gain", -2.0f } });
        std::string drive = m.insert("insert.distortion", { { "drive", 2.0f }, { "mix", 0.4f } });
        std::string room = m.reverb(0.2f, -2.0f, 0.08f);
        m.macro(1, "Pop", 0.4f, { { param(fm, "brightness"), 0.35f } });
        m.macro(2, "Thumb", 0.5f, { { param(tone, "low_gain"), 0.2f } });
        m.macro(3, "Drive", 0.2f, { { param(drive, "drive"), 0.3f } });
        m.macro(4, "Room", 0.2f, { { param(room, "dry_wet"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Jazz Upright", { "bass", "physical", "acoustic", "upright" },
                "A plucked upright: a string pulled near its end, through a big wooden body. Macros: Pluck, Body, Ring, "
                "Room.");
        m.keys(4);
        std::string str = m.generator("gen.string", { { "transpose", -12.0f }, { "exciter_type", 0.0f }, { "exciter", 0.75f },
                                                     { "decay", 0.62f }, { "damping", 0.55f }, { "pick_position", 0.2f },
                                                     { "body", 0.6f }, { "detune", 0.0f } });
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", secs(0.15f) } });
        m.patch.voice.velocity_track = 0.6f;
        m.route("voice.velocity", param(str, "damping"), -0.2f);
        std::string room = m.reverb(0.22f, -1.6f, 0.1f);
        m.macro(1, "Pluck", 0.4f, { { param(str, "damping"), -0.3f } });
        m.macro(2, "Body", 0.6f, { { param(str, "body"), 0.4f } });
        m.macro(3, "Ring", 0.3f, { { param(str, "decay"), 0.3f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Reese Tunnel", { "bass", "analog", "reese", "dnb", "moving" },
                "Two saws drifting against each other under a slowly moving low pass: the bass of a dark tunnel. Macros: "
                "Detune, Cutoff, Movement, Drive.");
        std::string osc = m.generator("gen.analog", { { "shape", 0.0f }, { "unison_voices", 2.0f }, { "unison_detune", 0.25f },
                                                     { "stereo_spread", 0.6f } });
        std::string filter = m.filter("filter.analog", 70.0f, 0.25f, { { "style", 1.0f } });
        std::string sweep = m.lfo(0.15f);
        std::string movement = m.route(sweep, param(filter, "cutoff"), 0.08f, true);
        m.amp({ { "attack", secs(0.004f) }, { "sustain", 1.0f }, { "release", secs(0.15f) } });
        m.mono(-4.5f);
        std::string drive = m.insert("insert.distortion", { { "drive", 6.0f }, { "mix", 0.5f } });
        m.macro(1, "Detune", 0.3f, { { param(osc, "unison_detune"), 0.3f } });
        m.macro(2, "Cutoff", 0.4f, { { param(filter, "cutoff"), 0.2f } });
        m.macro(3, "Movement", 0.5f, { { movement + ".amount", 0.12f } });
        m.macro(4, "Drive", 0.3f, { { param(drive, "drive"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Pluck Punch", { "bass", "fm", "pluck", "tight" },
                "A tight, punchy plucked bass for busy lines, a little driven. Macros: Punch, Length, Drive, Tone.");
        m.keys(4);
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("PLUCK BASS"));
        m.ownEnvelope(0.8f);
        std::string drive = m.insert("insert.distortion", { { "drive", 4.0f }, { "mix", 0.5f } });
        std::string tone = m.insert("insert.eq", { { "high_gain", 0.0f } });
        m.macro(1, "Punch", 0.4f, { { param(fm, "brightness"), 0.35f } });
        m.macro(2, "Length", 0.3f, { { param(fm, "time"), 0.4f } });
        m.macro(3, "Drive", 0.3f, { { param(drive, "drive"), 0.3f } });
        m.macro(4, "Tone", 0.5f, { { param(tone, "high_gain"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Wobble Lab", { "bass", "wavetable", "wobble", "dubstep" },
                "An FM wavetable through a low pass that an LFO wobbles; Rate sets how fast. Macros: Rate, Depth, Growl, "
                "Drive.");
        std::string osc = m.generator("gen.wavetable", { { "transpose", -12.0f }, { "wave_frame", 64.0f } });
        m.wavetable(osc, "factory/Digital/FM 2:1");
        std::string filter = m.filter("filter.analog", 64.0f, 0.45f, { { "style", 1.0f } });
        std::string wob = m.lfo(2.0f);
        std::string wobble = m.route(wob, param(filter, "cutoff"), 0.22f, true);
        m.amp({ { "attack", secs(0.003f) }, { "sustain", 1.0f }, { "release", secs(0.12f) } });
        m.mono(-6.0f);
        std::string drive = m.insert("insert.distortion", { { "drive", 9.0f }, { "mix", 0.6f } });
        m.macro(1, "Rate", 0.3f, { { param(wob, "frequency"), 0.2f } });
        m.macro(2, "Depth", 0.6f, { { wobble + ".amount", 0.15f } });
        m.macro(3, "Growl", 0.4f, { { param(osc, "wave_frame"), 0.5f } });
        m.macro(4, "Drive", 0.4f, { { param(drive, "drive"), 0.3f } });
        keep(m);
      }
    }

    // ---------------------------------------------------------------- phase 2: leads
    void leads(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker& m) { out.push_back({ "Leads", "lead", m.patch }); };
      {
        Maker m("Solar Saw", { "lead", "analog", "supersaw", "bright" },
                "Seven saws wide and bright, gliding, with the wheel bringing in vibrato and an echo trailing. Macros: "
                "Width, Cutoff, Echo, Glide.");
        std::string osc = m.generator("gen.analog", { { "shape", 0.0f }, { "unison_voices", 7.0f }, { "unison_detune", 0.3f } });
        std::string filter = analogVoice(m, osc, "filter.analog", 96.0f, 0.15f, 0.12f, 0.5f, 0.5f);
        m.amp({ { "attack", secs(0.005f) }, { "sustain", 1.0f }, { "release", secs(0.25f) } });
        m.mono(-5.5f);
        m.wheelVibrato(param(osc, "tune"), 5.5f, 0.15f);
        std::string echo = m.effect("fx.delay", { { "tempo", 8.0f }, { "feedback", 0.35f }, { "dry_wet", 0.18f }, { "style", 2.0f } });
        std::string room = m.reverb(0.4f, -0.5f, 0.12f);
        (void)room;
        m.macro(1, "Width", 0.4f, { { param(osc, "unison_detune"), 0.3f } });
        m.macro(2, "Cutoff", 0.5f, { { param(filter, "cutoff"), 0.15f } });
        m.macro(3, "Echo", 0.4f, { { param(echo, "dry_wet"), 0.3f } });
        m.macro(4, "Glide", 0.3f, { { param(m.patch.voice.pitch.id, "portamento_time"), 0.25f } });
        keep(m);
      }
      {
        Maker m("Hollow Pulse", { "lead", "analog", "pulse", "pwm" },
                "A pulse whose width breathes slowly, hollow and woody. Macros: Width, Motion, Cutoff, Space.");
        std::string osc = m.generator("gen.analog", { { "shape", 1.0f }, { "width", 0.3f } });
        std::string filter = analogVoice(m, osc, "filter.analog", 90.0f, 0.2f, 0.1f, 0.4f, 0.6f);
        std::string pwm = m.lfo(0.8f);
        std::string motion = m.route(pwm, param(osc, "width"), 0.15f, true);
        m.amp({ { "attack", secs(0.01f) }, { "sustain", 1.0f }, { "release", secs(0.2f) } });
        m.mono(-6.0f);
        m.wheelVibrato(param(osc, "tune"), 5.0f, 0.12f);
        std::string space = m.reverb(0.5f, 0.0f, 0.18f);
        m.macro(1, "Width", 0.3f, { { param(osc, "width"), 0.4f } });
        m.macro(2, "Motion", 0.5f, { { motion + ".amount", 0.2f } });
        m.macro(3, "Cutoff", 0.5f, { { param(filter, "cutoff"), 0.15f } });
        m.macro(4, "Space", 0.4f, { { param(space, "dry_wet"), 0.3f } });
        m.lowCut();
        keep(m);
      }
      {
        Maker m("Whistle in the Wind", { "lead", "fm", "whistle", "airy" },
                "A pure whistle with a slow vibrato, in an open valley. Macros: Breath, Vibrato, Echo, Space.");
        m.keys(1);
        m.mono(-5.0f);
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("WHISTLE"));
        m.ownEnvelope(0.7f);
        std::string noise = m.layer("gen.noise", { { "level", 0.12f }, { "colour", 0.3f } });
        std::string echo = m.effect("fx.delay", { { "tempo", 7.0f }, { "feedback", 0.4f }, { "dry_wet", 0.15f }, { "style", 2.0f } });
        std::string space = m.reverb(0.8f, 1.2f, 0.25f);
        std::string vibrato = m.route(m.lfo(5.0f), param(fm, "tune"), 0.0f, true);
        m.macro(1, "Breath", 0.3f, { { param(noise, "level"), 0.2f } });
        m.macro(2, "Vibrato", 0.3f, { { vibrato + ".amount", 0.06f } });
        m.macro(3, "Echo", 0.4f, { { param(echo, "dry_wet"), 0.3f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Sync Scream", { "lead", "analog", "sync", "aggressive" },
                "Hard sync swept by an envelope on every note, screaming as it opens. Macros: Sync, Sweep, Drive, Echo.");
        std::string osc = m.generator("gen.analog", { { "shape", 0.0f }, { "sync", 0.2f } });
        std::string sweep = m.envelope(param(osc, "sync"), 0.5f, { { "attack", secs(0.001f) }, { "decay", secs(0.6f) }, { "sustain", 0.2f },
                                                                  { "release", secs(0.3f) } });
        std::string sweep_routing = m.patch.routings.back().id;
        (void)sweep;
        std::string filter = m.filter("filter.analog", 110.0f, 0.1f);
        (void)filter;
        m.amp({ { "attack", secs(0.003f) }, { "sustain", 1.0f }, { "release", secs(0.2f) } });
        m.mono(-5.5f);
        m.wheelVibrato(param(osc, "tune"), 5.5f, 0.12f);
        std::string drive = m.insert("insert.distortion", { { "drive", 5.0f }, { "mix", 0.4f } });
        std::string echo = m.effect("fx.delay", { { "tempo", 8.0f }, { "feedback", 0.3f }, { "dry_wet", 0.12f } });
        m.macro(1, "Sync", 0.3f, { { param(osc, "sync"), 0.4f } });
        m.macro(2, "Sweep", 0.5f, { { sweep_routing + ".amount", 0.3f } });
        m.macro(3, "Drive", 0.3f, { { param(drive, "drive"), 0.3f } });
        m.macro(4, "Echo", 0.3f, { { param(echo, "dry_wet"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Glass Lead", { "lead", "fm", "metallic", "bright" },
                "A bright, glassy FM lead that rings like struck metal, with a long echo. Macros: Shine, Vibrato, Echo, "
                "Space.");
        m.keys(1);
        m.mono(-5.5f);
        std::string fm = m.generator("gen.fm6");
        m.fm6(fm, bankVoice("METAL LEAD"));
        m.ownEnvelope(0.7f);
        std::string echo = m.effect("fx.delay", { { "tempo", 7.0f }, { "feedback", 0.45f }, { "dry_wet", 0.2f }, { "style", 2.0f } });
        std::string space = m.reverb(0.6f, 0.6f, 0.18f);
        std::string vibrato = m.route(m.lfo(5.5f), param(fm, "tune"), 0.0f, true);
        m.macro(1, "Shine", 0.4f, { { param(fm, "brightness"), 0.35f } });
        m.macro(2, "Vibrato", 0.2f, { { vibrato + ".amount", 0.06f } });
        m.macro(3, "Echo", 0.5f, { { param(echo, "dry_wet"), 0.3f } });
        m.macro(4, "Space", 0.4f, { { param(space, "dry_wet"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Mono Bite", { "lead", "analog", "classic", "mono" },
                "A biting monophonic lead: saw and square through a ladder that snaps open, legato and gliding. Macros: "
                "Cutoff, Bite, Glide, Drive.");
        std::string osc = m.generator("gen.analog", { { "shape", 0.0f }, { "sub_level", 0.3f }, { "sub_shape", 0.0f } });
        std::string filter = analogVoice(m, osc, "filter.ladder", 70.0f, 0.4f, 0.3f, 0.25f, 0.35f, { { "style", 1.0f }, { "keytrack", 0.6f } });
        std::string bite = m.patch.routings[m.patch.routings.size() - 2].id;
        m.amp({ { "attack", secs(0.002f) }, { "sustain", 1.0f }, { "release", secs(0.15f) } });
        m.mono(-5.0f);
        m.wheelVibrato(param(osc, "tune"), 5.5f, 0.12f);
        std::string drive = m.insert("insert.distortion", { { "drive", 4.0f }, { "mix", 0.5f } });
        m.macro(1, "Cutoff", 0.4f, { { param(filter, "cutoff"), 0.2f } });
        m.macro(2, "Bite", 0.5f, { { bite + ".amount", 0.2f } });
        m.macro(3, "Glide", 0.3f, { { param(m.patch.voice.pitch.id, "portamento_time"), 0.25f } });
        m.macro(4, "Drive", 0.3f, { { param(drive, "drive"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Talking Lead", { "lead", "wavetable", "vowel", "formant" },
                "A lead that speaks: vowels sweep as each note opens, and the wheel moves them by hand. Macros: Vowel, "
                "Talk, Bite, Space.");
        std::string osc = m.generator("gen.wavetable", { { "wave_frame", 0.0f } });
        m.wavetable(osc, "factory/Vocal/Vowels");
        std::string talk = m.envelope(param(osc, "wave_frame"), 0.6f, { { "attack", secs(0.25f) }, { "decay", secs(0.8f) }, { "sustain", 0.4f },
                                                                       { "release", secs(0.3f) } });
        std::string talk_routing = m.patch.routings.back().id;
        (void)talk;
        m.route("voice.mod_wheel", param(osc, "wave_frame"), 0.5f);
        std::string filter = m.filter("filter.formant", 80.0f, 0.4f);
        m.amp({ { "attack", secs(0.01f) }, { "sustain", 1.0f }, { "release", secs(0.2f) } });
        m.mono(-5.0f);
        std::string space = m.reverb(0.45f, -0.2f, 0.16f);
        m.macro(1, "Vowel", 0.2f, { { param(osc, "wave_frame"), 0.4f } });
        m.macro(2, "Talk", 0.5f, { { talk_routing + ".amount", 0.3f } });
        m.macro(3, "Bite", 0.4f, { { param(filter, "formant_resonance"), 0.5f } });
        m.macro(4, "Space", 0.4f, { { param(space, "dry_wet"), 0.3f } });
        keep(m);
      }
      {
        Maker m("Chip Hero", { "lead", "chiptune", "8-bit", "retro" },
                "An eight-bit hero's tune: a crushed square with a quick vibrato. Macros: Crush, Duty, Vibrato, Echo.");
        std::string osc = m.generator("gen.alias", { { "shape", 1.0f }, { "bitcrush", 0.3f }, { "threshold", 0.5f } });
        m.amp({ { "attack", 0.0f }, { "decay", secs(0.3f) }, { "sustain", 0.8f }, { "release", secs(0.05f) } });
        m.mono(-8.0f);
        std::string vib = m.lfo(7.0f);
        std::string vibrato = m.route(vib, param(osc, "tune"), 0.02f, true);
        std::string echo = m.effect("fx.delay", { { "tempo", 9.0f }, { "feedback", 0.3f }, { "dry_wet", 0.15f } });
        m.macro(1, "Crush", 0.3f, { { param(osc, "bitcrush"), 0.4f } });
        m.macro(2, "Duty", 0.5f, { { param(osc, "threshold"), 0.4f } });
        m.macro(3, "Vibrato", 0.3f, { { vibrato + ".amount", 0.05f } });
        m.macro(4, "Echo", 0.4f, { { param(echo, "dry_wet"), 0.3f } });
        m.lowCut();
        keep(m);
      }
    }

    // ---------------------------------------------------------------- phase 2: strings and choir
    // A six-operator preset with the usual space around it and four macros.
    struct FmPad {
        const char* name;
        const char* voice;
        std::vector<std::string> tags;
        const char* comments;
        float brightness = 0.0f, time = 0.0f, gain = 0.7f;
        float chorus = 0.0f, reverb_size = 0.6f, reverb_decay = 0.8f, reverb_mix = 0.22f;
        float echo = 0.0f;
        int polyphony = 16;
        float glide = 0.0f; // 0: polyphonic
        const char* macro1 = "Brightness";
    };
    Maker fmPad(const FmPad& spec) {
      Maker m(spec.name, spec.tags, spec.comments);
      m.keys(spec.polyphony);
      if (spec.glide != 0.0f)
        m.mono(spec.glide);
      std::string fm = m.generator("gen.fm6", { { "brightness", spec.brightness }, { "time", spec.time } });
      m.fm6(fm, bankVoice(spec.voice));
      m.ownEnvelope(spec.gain);
      std::string chorus = m.effect("fx.chorus", { { "dry_wet", spec.chorus }, { "mod_depth", 0.45f } });
      std::string echo = m.effect("fx.delay", { { "tempo", 7.0f }, { "feedback", 0.4f }, { "dry_wet", spec.echo }, { "style", 2.0f },
                                               { "filter_cutoff", 68.0f } });
      std::string space = m.reverb(spec.reverb_size, spec.reverb_decay, spec.reverb_mix);
      m.macro(1, spec.macro1, 0.5f, { { param(fm, "brightness"), 0.35f } });
      m.macro(2, "Swell", 0.3f, { { param(fm, "time"), 0.4f } });
      m.macro(3, "Width", 0.4f, { { param(chorus, "dry_wet"), 0.5f } });
      m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
      (void)echo;
      return m;
    }

    void stringsChoir(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker&& m) { out.push_back({ "Strings & Choir", "pad", m.patch }); };
      keep(fmPad({ "Silk Ensemble", "STRINGS", { "strings", "ensemble", "fm", "lush" },
                   "A full string section, bowing softly in a warm hall. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f,
                   0.7f, 0.25f, 0.65f, 0.9f, 0.24f }));
      keep(fmPad({ "Cathedral Strings", "SLOW STRGS", { "strings", "slow", "fm", "cinematic" },
                   "Strings that rise slowly into a vast stone space. Macros: Brightness, Swell, Width, Space.", -0.1f, -0.15f,
                   0.72f, 0.3f, 0.9f, 2.2f, 0.34f }));
      {
        Maker m("String Machine 77", { "strings", "analog", "ensemble", "vintage" },
                "A seventies string machine: divided saws through a lush three-phase chorus. Macros: Brightness, Attack, "
                "Ensemble, Space.");
        m.keys();
        std::string osc = m.generator("gen.analog", { { "shape", 2.0f }, { "unison_voices", 3.0f }, { "unison_detune", 0.15f } });
        std::string filter = m.filter("filter.analog", 92.0f, 0.1f, { { "keytrack", 0.3f } });
        m.amp({ { "attack", secs(0.25f) }, { "sustain", 1.0f }, { "release", secs(0.8f) } });
        std::string ensemble = m.effect("fx.chorus", { { "dry_wet", 0.55f }, { "mod_depth", 0.7f }, { "voices", 3.0f }, { "frequency", -1.0f } });
        std::string space = m.reverb(0.6f, 0.8f, 0.22f);
        std::string attack;
        for (const Module& mod : m.patch.modulators)
          if (mod.type == "mod.envelope")
            attack = mod.id;
        m.macro(1, "Brightness", 0.5f, { { param(filter, "cutoff"), 0.15f } });
        m.macro(2, "Attack", 0.3f, { { param(attack, "attack"), 0.25f } });
        m.macro(3, "Ensemble", 0.5f, { { param(ensemble, "dry_wet"), 0.4f } });
        m.macro(4, "Space", 0.4f, { { param(space, "dry_wet"), 0.35f } });
        out.push_back({ "Strings & Choir", "pad", m.patch });
      }
      keep(fmPad({ "Cello Section", "LOW STRING", { "strings", "low", "fm", "warm" },
                   "Cellos and basses together, deep and warm. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f, 0.72f,
                   0.2f, 0.55f, 0.6f, 0.2f }));
      keep(fmPad({ "Solo Violin", "SOLO VIOLN", { "strings", "solo", "fm", "expressive" },
                   "A single violin, legato: slide between held notes, and the wheel deepens the vibrato. Macros: Bow, "
                   "Swell, Width, Space.", 0.0f, 0.0f, 0.72f, 0.1f, 0.5f, 0.6f, 0.2f, 0.0f, 1, -4.5f, "Bow" }));
      keep(fmPad({ "Choir of Glass", "CHOIR AAH", { "choir", "voices", "fm", "ethereal" },
                   "A choir singing ah, far off in a glassy hall. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f, 0.75f,
                   0.35f, 0.8f, 1.6f, 0.3f, 0.08f }));
      keep(fmPad({ "Ooh Voices", "VOICE OOH", { "choir", "voices", "fm", "soft" },
                   "Soft voices singing ooh, close and warm. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f, 0.7f, 0.3f,
                   0.6f, 0.9f, 0.24f }));
      {
        Maker m("Vowel Choir", { "choir", "wavetable", "vowel", "moving" },
                "A wordless choir drifting from vowel to vowel. Macros: Vowel, Drift, Brightness, Space.");
        m.keys();
        std::string osc = m.generator("gen.wavetable", { { "unison_voices", 4.0f }, { "unison_detune", 1.5f } });
        m.wavetable(osc, "factory/Vocal/Vowels High");
        std::string drift = m.lfo(0.12f);
        std::string drifting = m.route(drift, param(osc, "wave_frame"), 0.25f, true);
        std::string filter = m.filter("filter.analog", 100.0f, 0.1f);
        m.amp({ { "attack", secs(0.4f) }, { "sustain", 1.0f }, { "release", secs(1.0f) } });
        std::string space = m.reverb(0.8f, 1.4f, 0.3f);
        m.macro(1, "Vowel", 0.4f, { { param(osc, "wave_frame"), 0.5f } });
        m.macro(2, "Drift", 0.5f, { { drifting + ".amount", 0.3f } });
        m.macro(3, "Brightness", 0.5f, { { param(filter, "cutoff"), 0.15f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        out.push_back({ "Strings & Choir", "pad", m.patch });
      }
    }

    // ---------------------------------------------------------------- phase 2: brass and winds
    // Brass and winds also answer a breath controller (CC 2): it brightens them as you blow.
    Maker fmWind(const FmPad& spec) {
      Maker m = fmPad(spec);
      for (const Module& module : m.chain().sources)
        if (module.type == "gen.fm6")
          m.route("voice.breath", param(module.id, "brightness"), 0.3f);
      return m;
    }

    void brassWinds(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker&& m) { out.push_back({ "Brass & Winds", "lead", m.patch }); };
      keep(fmWind({ "Brass Section", "BRASS SECT", { "brass", "section", "fm", "bold" },
                    "A full brass section that swells as it opens, a little flat at the start like real players. A breath "
                    "controller brightens it. Macros: Blare, Swell, Width, Space.", 0.0f, 0.0f, 0.7f, 0.15f, 0.5f, 0.4f, 0.18f,
                    0.0f, 16, 0.0f, "Blare" }));
      keep(fmWind({ "Muted Trumpet", "TRUMPET", { "brass", "trumpet", "fm", "jazz" },
                    "A trumpet with the mute in, legato, in a smoky club. Macros: Blare, Swell, Width, Space.", -0.2f, 0.0f,
                    0.7f, 0.0f, 0.3f, -0.8f, 0.14f, 0.0f, 1, -5.5f, "Blare" }));
      keep(fmWind({ "French Horns", "SOFT HORNS", { "brass", "horns", "fm", "cinematic" },
                    "Horns in a hall, round and noble. Macros: Blare, Swell, Width, Space.", 0.0f, 0.0f, 0.7f, 0.1f, 0.75f,
                    1.2f, 0.28f, 0.0f, 16, 0.0f, "Blare" }));
      keep(fmWind({ "Trombone Slide", "TROMBONE", { "brass", "trombone", "fm", "glide" },
                    "A trombone that slides between held notes. Macros: Blare, Swell, Width, Space.", 0.0f, 0.0f, 0.72f, 0.0f,
                    0.4f, 0.0f, 0.16f, 0.0f, 1, -3.5f, "Blare" }));
      keep(fmWind({ "Brass Stabs", "BRASS STAB", { "brass", "stab", "fm", "funk" },
                    "Short, punchy brass hits for funk and pop. Macros: Blare, Length, Width, Space.", 0.1f, 0.0f, 0.7f, 0.1f,
                    0.35f, -0.6f, 0.14f, 0.0f, 16, 0.0f, "Blare" }));
      keep(fmWind({ "Night Flute", "FLUTE", { "winds", "flute", "fm", "breathy" },
                    "A breathy flute at night, legato, with a soft echo. Macros: Air, Swell, Width, Space.", 0.0f, 0.0f, 0.72f,
                    0.0f, 0.6f, 0.9f, 0.22f, 0.12f, 1, -5.5f, "Air" }));
      keep(fmWind({ "Clarinet Smoke", "CLARINET", { "winds", "clarinet", "fm", "woody" },
                    "A woody clarinet, hollow and close. Macros: Reed, Swell, Width, Space.", 0.0f, 0.0f, 0.72f, 0.0f, 0.35f,
                    -0.4f, 0.16f, 0.0f, 1, -5.5f, "Reed" }));
      keep(fmWind({ "Tenor Sax", "SAX", { "winds", "sax", "fm", "soulful" },
                    "A soulful tenor that starts a little under the note and growls when pushed. Macros: Growl, Swell, "
                    "Width, Space.", 0.0f, 0.0f, 0.72f, 0.0f, 0.35f, -0.4f, 0.16f, 0.0f, 1, -5.0f, "Growl" }));
    }

    // ---------------------------------------------------------------- phase 3: plucked
    void plucked(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker&& m) { out.push_back({ "Plucked", "pluck", m.patch }); };
      keep(fmPad({ "Nylon Evening", "NYLON GTR", { "plucked", "guitar", "fm", "nylon" },
                   "A nylon-string guitar on a warm evening. Macros: Brightness, Sustain, Width, Space.", 0.0f, 0.0f, 0.75f,
                   0.1f, 0.3f, -0.8f, 0.14f }));
      {
        Maker m("Steel Morning", { "plucked", "guitar", "physical", "steel" },
                "A steel-string guitar made from a plucked string and a wooden body: pick it near the bridge for twang. "
                "Macros: Pick Position, Body, Ring, Room.");
        m.keys(8);
        std::string str = m.generator("gen.string", { { "exciter_type", 0.0f }, { "exciter", 0.7f }, { "decay", 0.72f },
                                                     { "damping", 0.25f }, { "pick_position", 0.25f }, { "body", 0.45f },
                                                     { "stiffness", 0.08f }, { "detune", 0.05f } });
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", secs(0.35f) } });
        m.patch.voice.velocity_track = 0.6f;
        m.route("voice.velocity", param(str, "damping"), -0.15f);
        std::string room = m.reverb(0.3f, -1.0f, 0.14f);
        m.macro(1, "Pick Position", 0.25f, { { param(str, "pick_position"), 0.6f } });
        m.macro(2, "Body", 0.45f, { { param(str, "body"), 0.5f } });
        m.macro(3, "Ring", 0.4f, { { param(str, "decay"), 0.25f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        out.push_back({ "Plucked", "pluck", m.patch });
      }
      keep(fmPad({ "Harp of Light", "HARP", { "plucked", "harp", "fm", "ethereal" },
                   "A concert harp in a shining hall. Macros: Brightness, Sustain, Width, Space.", 0.0f, 0.0f, 0.72f, 0.15f,
                   0.75f, 1.2f, 0.28f }));
      keep(fmPad({ "Zither Garden", "ZITHER", { "plucked", "zither", "fm", "eastern" },
                   "A plucked zither in a quiet garden, each note bending as it sounds. Macros: Brightness, Sustain, Width, "
                   "Space.", 0.0f, 0.0f, 0.72f, 0.0f, 0.5f, 0.4f, 0.2f, 0.1f }));
      keep(fmPad({ "Sitar Haze", "SITAR", { "plucked", "sitar", "fm", "buzz" },
                   "A buzzing sitar drifting in echoes. Macros: Buzz, Sustain, Width, Space.", 0.0f, 0.0f, 0.68f, 0.1f, 0.5f,
                   0.4f, 0.2f, 0.18f, 16, 0.0f, "Buzz" }));
      keep(fmPad({ "Pizzicato Hall", "PIZZICATO", { "plucked", "strings", "fm", "pizzicato" },
                   "A string section plucking in a concert hall. Macros: Brightness, Sustain, Width, Space.", 0.0f, 0.0f, 0.72f,
                   0.1f, 0.7f, 0.9f, 0.26f }));
      {
        Maker m("Porch Twang", { "plucked", "banjo", "physical", "bright" },
                "A bright, twangy plucked string on the porch, harder plucks ringing out. Macros: Twang, Damping, Pluck, "
                "Room.");
        m.keys(8);
        std::string tw = m.generator("gen.twist", { { "model", 11.0f }, { "harmonics", 0.6f }, { "timbre", 0.7f }, { "morph", 0.4f },
                                                   { "velocity", 0.8f } });
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", secs(0.4f) } });
        std::string room = m.reverb(0.25f, -1.2f, 0.12f);
        m.macro(1, "Twang", 0.5f, { { param(tw, "timbre"), 0.3f } });
        m.macro(2, "Damping", 0.4f, { { param(tw, "morph"), 0.4f } });
        m.macro(3, "Pluck", 0.5f, { { param(tw, "harmonics"), 0.3f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        out.push_back({ "Plucked", "pluck", m.patch });
      }
      {
        Maker m("Kalimba Sun", { "plucked", "kalimba", "physical", "warm" },
                "Thumb-plucked steel tines on a wooden box, warm and round. Macros: Hardness, Ring, Tone, Space.");
        m.keys(12);
        std::string tine = m.generator("gen.modal", { { "body", 9.0f }, { "hardness", 0.45f }, { "decay", 0.55f }, { "damping", 0.35f },
                                                     { "position", 0.15f }, { "noise", 0.04f }, { "modes", 8.0f } });
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", secs(0.8f) } });
        m.patch.voice.velocity_track = 0.6f;
        m.route("voice.velocity", param(tine, "hardness"), 0.2f);
        std::string space = m.reverb(0.4f, -0.4f, 0.18f);
        m.macro(1, "Hardness", 0.4f, { { param(tine, "hardness"), 0.3f } });
        m.macro(2, "Ring", 0.4f, { { param(tine, "decay"), 0.3f } });
        m.macro(3, "Tone", 0.4f, { { param(tine, "position"), 0.3f } });
        m.macro(4, "Space", 0.4f, { { param(space, "dry_wet"), 0.3f } });
        out.push_back({ "Plucked", "pluck", m.patch });
      }
    }

    // ---------------------------------------------------------------- phase 3: mallets and bells
    void mallets(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker&& m, const char* phrase = "pluck") { out.push_back({ "Mallets & Bells", phrase, m.patch }); };
      // A tuned bar from the modal generator: body (marimba 6, vibraphone 7, xylophone 8).
      auto bar = [](const char* name, std::vector<std::string> tags, const char* comments, float body, float decay, float hardness,
                    float transpose) {
        Maker m(name, std::move(tags), comments);
        m.keys(16);
        std::string mallet = m.generator("gen.modal", { { "body", body }, { "decay", decay }, { "hardness", hardness },
                                                       { "position", 0.12f }, { "damping", 0.3f }, { "noise", 0.03f },
                                                       { "modes", 10.0f }, { "transpose", transpose } });
        m.amp({ { "attack", 0.0f }, { "sustain", 1.0f }, { "release", secs(1.2f) } });
        m.patch.voice.velocity_track = 0.65f;
        m.route("voice.velocity", param(mallet, "hardness"), 0.2f);
        return std::make_pair(std::move(m), mallet);
      };
      {
        auto [m, mallet] = bar("Rosewood Marimba", { "mallets", "marimba", "physical", "warm" },
                               "Rosewood bars tuned so their overtones fall two octaves and more above, struck with yarn mallets. "
                               "Macros: Mallet, Ring, Tone, Room.", 6.0f, 0.5f, 0.45f, 0.0f);
        std::string room = m.reverb(0.35f, -0.6f, 0.16f);
        m.macro(1, "Mallet", 0.4f, { { param(mallet, "hardness"), 0.35f } });
        m.macro(2, "Ring", 0.4f, { { param(mallet, "decay"), 0.3f } });
        m.macro(3, "Tone", 0.4f, { { param(mallet, "position"), 0.3f } });
        m.macro(4, "Room", 0.4f, { { param(room, "dry_wet"), 0.3f } });
        keep(std::move(m));
      }
      {
        auto [m, mallet] = bar("Midnight Vibes", { "mallets", "vibraphone", "physical", "jazz" },
                               "Aluminium bars that ring on, with the motor's tremolo turning. Macros: Motor, Mallet, Ring, Room.",
                               7.0f, 0.75f, 0.4f, 0.0f);
        std::string motor = m.tremolo(5.0f, 0.0f, false);
        std::string room = m.reverb(0.4f, -0.2f, 0.18f);
        m.macro(1, "Motor", 0.5f, { { motor + ".amount", 0.25f } });
        m.macro(2, "Mallet", 0.4f, { { param(mallet, "hardness"), 0.35f } });
        m.macro(3, "Ring", 0.5f, { { param(mallet, "decay"), 0.25f } });
        m.macro(4, "Room", 0.4f, { { param(room, "dry_wet"), 0.3f } });
        keep(std::move(m));
      }
      {
        auto [m, mallet] = bar("Xylo Pop", { "mallets", "xylophone", "physical", "bright" },
                               "Bright, short xylophone bars struck with hard mallets. Macros: Mallet, Ring, Tone, Room.", 8.0f,
                               0.32f, 0.75f, 12.0f);
        std::string room = m.reverb(0.3f, -1.0f, 0.14f);
        m.macro(1, "Mallet", 0.5f, { { param(mallet, "hardness"), 0.3f } });
        m.macro(2, "Ring", 0.3f, { { param(mallet, "decay"), 0.3f } });
        m.macro(3, "Tone", 0.4f, { { param(mallet, "position"), 0.3f } });
        m.macro(4, "Room", 0.3f, { { param(room, "dry_wet"), 0.3f } });
        keep(std::move(m));
      }
      {
        // Its partials are all heard, so Brightness is an EQ's treble.
        Maker m = fmPad({ "Tubular Hall", "TUBULAR", { "mallets", "bells", "fm", "orchestral" },
                          "Orchestral chimes ringing in a hall. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f, 0.7f, 0.0f, 0.8f,
                          1.4f, 0.28f });
        std::string tone = m.insert("insert.eq", { { "high_cutoff", 98.0f }, { "high_gain", -4.0f } });
        for (Routing& routing : m.patch.routings)
          if (routing.source == m.patch.macros[0].id) {
            routing.target = param(tone, "high_gain");
            routing.amount = 0.27f;
          }
        keep(std::move(m), "keys");
      }
      keep(fmPad({ "Celesta Dust", "CELESTA", { "mallets", "celesta", "fm", "magical" },
                   "A celesta, sparkling and soft, as in a winter ballet. Macros: Brightness, Ring, Width, Space.", 0.0f, 0.0f,
                   0.72f, 0.15f, 0.65f, 0.9f, 0.24f }),
           "keys");
      keep(fmPad({ "Music Box Lullaby", "MUSIC BOX", { "mallets", "music box", "fm", "delicate" },
                   "A music box winding down in a quiet nursery, a soft echo behind it. Macros: Brightness, Ring, Width, Space.",
                   0.0f, 0.0f, 0.72f, 0.1f, 0.55f, 0.6f, 0.22f, 0.15f }),
           "keys");
      keep(fmPad({ "Steel Pan Island", "STEEL DRUM", { "mallets", "steel drum", "fm", "tropical" },
                   "A steel pan on a warm island evening. Macros: Brightness, Ring, Width, Space.", 0.0f, 0.0f, 0.72f, 0.1f,
                   0.4f, -0.4f, 0.16f }));
    }

    // ---------------------------------------------------------------- phase 4: pads
    void padFolder(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker&& m) { out.push_back({ "Pads", "pad", m.patch }); };
      keep(fmPad({ "Warm Blanket", "WARM PAD", { "pad", "warm", "fm", "soft" },
                   "A soft, warm pad that wraps around a chord. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f, 0.7f,
                   0.4f, 0.7f, 1.0f, 0.26f }));
      {
        Maker m("Glass Horizon", { "pad", "wavetable", "moving", "bright" },
                "A wide wavetable pad whose formants drift like light on the horizon. Macros: Shimmer, Drift, Brightness, "
                "Space.");
        m.keys();
        std::string osc = m.generator("gen.wavetable", { { "unison_voices", 6.0f }, { "unison_detune", 2.5f } });
        m.wavetable(osc, "factory/Harmonic/Formant Sweep");
        std::string drift = m.lfo(0.08f);
        std::string drifting = m.route(drift, param(osc, "wave_frame"), 0.3f, true);
        std::string filter = m.filter("filter.analog", 104.0f, 0.15f);
        m.amp({ { "attack", secs(0.8f) }, { "sustain", 1.0f }, { "release", secs(1.8f) } });
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.3f }, { "mod_depth", 0.5f } });
        std::string space = m.reverb(0.85f, 1.8f, 0.32f);
        m.macro(1, "Shimmer", 0.4f, { { param(chorus, "dry_wet"), 0.4f } });
        m.macro(2, "Drift", 0.5f, { { drifting + ".amount", 0.3f } });
        m.macro(3, "Brightness", 0.5f, { { param(filter, "cutoff"), 0.15f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      {
        Maker m("Analog Dawn", { "pad", "analog", "warm", "sweep" },
                "Saws through a low pass that opens slowly with each chord, like a sunrise. Macros: Cutoff, Sunrise, Width, "
                "Space.");
        m.keys();
        std::string osc = m.generator("gen.analog", { { "shape", 2.0f }, { "unison_voices", 4.0f }, { "unison_detune", 0.2f } });
        std::string filter = m.filter("filter.analog", 60.0f, 0.2f, { { "style", 1.0f }, { "keytrack", 0.3f } });
        std::string sunrise = m.envelope(param(filter, "cutoff"), 0.3f, { { "attack", secs(2.5f) }, { "decay", secs(3.0f) }, { "sustain", 0.7f },
                                                                         { "release", secs(2.0f) } });
        std::string sunrise_routing = m.patch.routings.back().id;
        (void)sunrise;
        m.amp({ { "attack", secs(0.6f) }, { "sustain", 1.0f }, { "release", secs(1.6f) } });
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.35f }, { "mod_depth", 0.5f } });
        std::string space = m.reverb(0.75f, 1.2f, 0.28f);
        m.macro(1, "Cutoff", 0.3f, { { param(filter, "cutoff"), 0.2f } });
        m.macro(2, "Sunrise", 0.5f, { { sunrise_routing + ".amount", 0.2f } });
        m.macro(3, "Width", 0.5f, { { param(chorus, "dry_wet"), 0.4f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      keep(fmPad({ "Shimmer Veil", "SHIMMER", { "pad", "shimmer", "fm", "ethereal" },
                   "High partials shimmering over a veil of reverb. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f, 0.75f,
                   0.4f, 0.95f, 2.4f, 0.38f, 0.1f }));
      keep(fmPad({ "Breathing Space", "BREATH PAD", { "pad", "breath", "fm", "airy" },
                   "A pad with air moving through it, slow to breathe in. Macros: Brightness, Swell, Width, Space.", 0.0f, 0.0f,
                   0.72f, 0.3f, 0.85f, 1.6f, 0.32f }));
      {
        Maker m("Spectral Drift", { "pad", "wavetable", "evolving", "dark" },
                "A pad that grows from dark to bright and back on its own, its partials smeared and wandering. Macros: "
                "Light, Drift, Smear, Space.");
        m.keys();
        std::string osc = m.generator("gen.wavetable", { { "unison_voices", 4.0f }, { "unison_detune", 2.0f },
                                                        { "spectral_morph_type", 5.0f }, { "spectral_morph_amount", 0.3f } });
        m.wavetable(osc, "factory/Harmonic/Dark to Bright");
        std::string drift = m.lfo(0.05f);
        std::string drifting = m.route(drift, param(osc, "wave_frame"), 0.35f, true);
        m.amp({ { "attack", secs(1.2f) }, { "sustain", 1.0f }, { "release", secs(2.0f) } });
        std::string space = m.reverb(0.9f, 2.0f, 0.34f);
        m.macro(1, "Light", 0.3f, { { param(osc, "wave_frame"), 0.5f } });
        m.macro(2, "Drift", 0.5f, { { drifting + ".amount", 0.3f } });
        m.macro(3, "Smear", 0.3f, { { param(osc, "spectral_morph_amount"), 0.5f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      keep(fmPad({ "Crystal Field", "BELL PAD", { "pad", "bell", "fm", "sparkle" },
                   "A bell at the start of each chord, then a warm pad under it. Macros: Brightness, Swell, Width, Space.", 0.0f,
                   0.0f, 0.72f, 0.3f, 0.8f, 1.4f, 0.3f, 0.1f }));
      keep(fmPad({ "Velvet Sweep", "SWEEP PAD", { "pad", "fm", "sweep", "lush" },
                   "A pad whose tone sweeps open as you hold it, deep and lush. Macros: Brightness, Swell, Width, Space.", 0.0f,
                   0.0f, 0.68f, 0.4f, 0.8f, 1.4f, 0.3f }));
    }

    // ---------------------------------------------------------------- phase 4: nature and atmosphere
    // A granular texture over a sound made in code; a key plays it (higher keys a little higher).
    Maker texture(const char* name, std::vector<std::string> tags, const char* comments, const json& sound,
                  std::map<std::string, float> grains) {
      Maker m(name, std::move(tags), comments);
      m.keys(4);
      std::string grain = m.generator("gen.grain", grains);
      m.sample(grain, sound);
      m.amp({ { "attack", secs(0.6f) }, { "sustain", 1.0f }, { "release", secs(2.0f) } });
      return m;
    }

    void nature(std::vector<SynthPreset>& out) {
      auto keep = [&out](Maker&& m) { out.push_back({ "Nature & Atmosphere", "pad", m.patch }); };
      auto grainOf = [](Maker& m) { return m.chain().sources[0].id; };
      {
        Maker m = texture("Gentle Rain", { "nature", "rain", "granular", "ambient" },
                          "Rain on leaves, made in code and scattered by the granular generator. Hold a key; higher keys are "
                          "lighter rain. Macros: Downpour, Distance, Drops, Space.",
                          rainSound(), { { "grains", 32.0f }, { "size", 0.5f }, { "density", 0.8f }, { "spray", 0.9f }, { "freeze", 0.0f },
                                         { "scan", 1.0f }, { "loop", 1.0f }, { "pan_random", 0.8f }, { "position", 0.0f } });
        std::string grain = grainOf(m);
        std::string distance = m.insert("insert.eq", { { "high_gain", 0.0f }, { "high_cutoff", 100.0f } });
        std::string space = m.reverb(0.6f, 0.6f, 0.25f);
        m.macro(1, "Downpour", 0.5f, { { param(grain, "density"), 0.2f }, { param(grain, "grains"), 0.3f } });
        m.macro(2, "Distance", 0.2f, { { param(distance, "high_gain"), -0.4f } });
        m.macro(3, "Drops", 0.5f, { { param(grain, "size"), -0.3f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      {
        Maker m = texture("Mountain Stream", { "nature", "water", "granular", "ambient" },
                          "Water running over stones, bubbling and gurgling, made in code. Macros: Flow, Bubbles, Distance, "
                          "Space.",
                          streamSound(), { { "grains", 24.0f }, { "size", 0.6f }, { "density", 0.75f }, { "spray", 1.0f }, { "freeze", 0.0f },
                                           { "scan", 1.0f }, { "loop", 1.0f }, { "pan_random", 0.7f }, { "pitch_random", 0.05f } });
        std::string grain = grainOf(m);
        std::string distance = m.insert("insert.eq", { { "high_gain", 0.0f }, { "high_cutoff", 98.0f } });
        std::string space = m.reverb(0.5f, 0.3f, 0.2f);
        m.macro(1, "Flow", 0.5f, { { param(grain, "scan"), 0.15f } });
        m.macro(2, "Bubbles", 0.3f, { { param(grain, "pitch_random"), 0.2f } });
        m.macro(3, "Distance", 0.2f, { { param(distance, "high_gain"), -0.4f } });
        m.macro(4, "Space", 0.4f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      {
        Maker m("Ocean Shore", { "nature", "ocean", "noise", "ambient" },
                "Waves rolling in and drawing back: noise rising and falling, brighter as each wave breaks. Hold a chord. "
                "Macros: Swell, Wave Speed, Spray, Space.");
        m.keys(4);
        std::string surf = m.generator("gen.noise", { { "colour", -0.4f }, { "stereo", 1.0f } });
        std::string filter = m.filter("filter.analog", 84.0f, 0.1f);
        std::string wave = m.lfo(0.11f, { { "smooth_time", -1.0f } });
        std::string swell = m.route(wave, m.chain().id + ".gain", 0.25f, true);
        m.route(wave, param(filter, "cutoff"), 0.12f, true);
        m.amp({ { "attack", secs(1.5f) }, { "sustain", 1.0f }, { "release", secs(3.0f) } });
        std::string space = m.reverb(0.8f, 1.0f, 0.28f);
        m.macro(1, "Swell", 0.6f, { { swell + ".amount", 0.15f } });
        m.macro(2, "Wave Speed", 0.3f, { { param(wave, "frequency"), 0.1f } });
        m.macro(3, "Spray", 0.4f, { { param(surf, "colour"), 0.3f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      {
        Maker m("Night Wind", { "nature", "wind", "noise", "dark" },
                "Wind around the house at night: noise through a narrow band that gusts and wanders, pitched by the key. "
                "Macros: Gusts, Howl, Darkness, Space.");
        m.keys(4);
        std::string air = m.generator("gen.noise", { { "colour", -0.2f } });
        std::string band = m.filter("filter.analog", 70.0f, 0.75f, { { "style", 4.0f }, { "keytrack", 0.8f }, { "blend", 1.0f } });
        Module gust_module = makeModule(m.patch, "mod.random", "Gusts");
        gust_module.params["frequency"] = std::log2(0.25f);
        gust_module.params["style"] = 0.0f;
        m.patch.modulators.push_back(gust_module);
        std::string gusts = m.route(gust_module.id, param(band, "cutoff"), 0.15f, true);
        m.route(gust_module.id, m.chain().id + ".gain", 0.2f, true);
        m.amp({ { "attack", secs(1.2f) }, { "sustain", 1.0f }, { "release", secs(2.5f) } });
        std::string space = m.reverb(0.7f, 0.8f, 0.25f);
        m.macro(1, "Gusts", 0.5f, { { gusts + ".amount", 0.15f } });
        m.macro(2, "Howl", 0.4f, { { param(band, "resonance"), 0.25f } });
        m.macro(3, "Darkness", 0.3f, { { param(band, "cutoff"), -0.15f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      {
        Maker m = texture("Campfire", { "nature", "fire", "granular", "cosy" },
                          "A crackling campfire, made in code: a low roar, sparks and the odd pop. Macros: Crackle, Roar, "
                          "Size, Space.",
                          fireSound(), { { "grains", 20.0f }, { "size", 0.55f }, { "density", 0.7f }, { "spray", 1.0f }, { "freeze", 0.0f },
                                         { "scan", 1.0f }, { "loop", 1.0f }, { "pan_random", 0.5f } });
        std::string grain = grainOf(m);
        std::string roar = m.insert("insert.eq", { { "low_gain", 0.0f }, { "low_cutoff", 50.0f } });
        std::string space = m.reverb(0.3f, -1.0f, 0.12f);
        m.macro(1, "Crackle", 0.5f, { { param(grain, "density"), 0.25f } });
        m.macro(2, "Roar", 0.4f, { { param(roar, "low_gain"), 0.3f } });
        m.macro(3, "Size", 0.5f, { { param(grain, "size"), 0.3f } });
        m.macro(4, "Space", 0.3f, { { param(space, "dry_wet"), 0.3f } });
        m.lowCut();
        keep(std::move(m));
      }
      {
        Maker m = texture("Forest Birds", { "nature", "birds", "granular", "morning" },
                          "Birds calling across a forest at dawn, made in code. Higher keys, smaller birds. Macros: Chatter, "
                          "Flock, Distance, Space.",
                          birdsSound(), { { "grains", 6.0f }, { "size", 0.75f }, { "density", 0.35f }, { "spray", 1.0f }, { "freeze", 0.0f },
                                          { "scan", 1.0f }, { "loop", 1.0f }, { "pan_random", 1.0f }, { "pitch_random", 0.08f } });
        std::string grain = grainOf(m);
        std::string distance = m.insert("insert.eq", { { "high_gain", 0.0f } });
        std::string space = m.reverb(0.75f, 0.8f, 0.3f);
        m.macro(1, "Chatter", 0.4f, { { param(grain, "density"), 0.3f } });
        m.macro(2, "Flock", 0.3f, { { param(grain, "grains"), 0.15f } });
        m.macro(3, "Distance", 0.2f, { { param(distance, "high_gain"), -0.4f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      {
        Maker m = texture("Wind Chimes", { "nature", "chimes", "granular", "peaceful" },
                          "Wind chimes on a porch, stirred now and then, made in code. Macros: Breeze, Shimmer, Pitch Drift, "
                          "Space.",
                          chimesSound(), { { "grains", 8.0f }, { "size", 0.85f }, { "density", 0.4f }, { "spray", 1.0f }, { "freeze", 0.0f },
                                           { "scan", 1.0f }, { "loop", 1.0f }, { "pan_random", 0.9f } });
        std::string grain = grainOf(m);
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.2f }, { "mod_depth", 0.3f } });
        std::string space = m.reverb(0.8f, 1.4f, 0.32f);
        m.macro(1, "Breeze", 0.4f, { { param(grain, "density"), 0.3f } });
        m.macro(2, "Shimmer", 0.3f, { { param(chorus, "dry_wet"), 0.4f } });
        m.macro(3, "Pitch Drift", 0.2f, { { param(grain, "pitch_random"), 0.15f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.35f } });
        keep(std::move(m));
      }
      {
        Maker m("Deep Space Drone", { "atmosphere", "drone", "harmonic", "dark" },
                "A slow, dark drone from the edge of the solar system: drawn partials morphing, a low hum and a little "
                "radio noise. Macros: Morph, Stretch, Noise, Space.");
        m.keys(4);
        std::string drone = m.generator("gen.harmonic", { { "tilt", -0.4f }, { "stretch", 0.1f } });
        std::string hiss = m.layer("gen.noise", { { "level", 0.08f }, { "colour", 0.2f } });
        std::string morph = m.lfo(0.04f);
        std::string morphing = m.route(morph, param(drone, "morph"), 0.5f, true);
        m.amp({ { "attack", secs(3.0f) }, { "sustain", 1.0f }, { "release", secs(4.0f) } });
        std::string chorus = m.effect("fx.chorus", { { "dry_wet", 0.3f }, { "mod_depth", 0.6f }, { "frequency", -4.0f } });
        (void)chorus;
        std::string space = m.reverb(0.95f, 2.6f, 0.4f);
        m.macro(1, "Morph", 0.5f, { { morphing + ".amount", 0.3f } });
        m.macro(2, "Stretch", 0.3f, { { param(drone, "stretch"), 0.3f } });
        m.macro(3, "Noise", 0.3f, { { param(hiss, "level"), 0.2f } });
        m.macro(4, "Space", 0.5f, { { param(space, "dry_wet"), 0.3f } });
        keep(std::move(m));
      }
    }

    // ---------------------------------------------------------------- the set
    std::vector<SynthPreset> makePresets() {
      std::vector<SynthPreset> presets;
      electricPianos(presets);
      pianos(presets);
      sampledPianos(presets);
      organs(presets);
      basses(presets);
      leads(presets);
      stringsChoir(presets);
      brassWinds(presets);
      plucked(presets);
      mallets(presets);
      padFolder(presets);
      nature(presets);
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
      // Phases 2 to 4: each preset's level (dB) and, where its attack is sharp, a limiter's
      // threshold, from the audition (peaks near -1.5 dB, the phrase near -16 LUFS).
      static const std::map<std::string, std::pair<float, float>> kLevels = {
        { "Living Room Upright", { -3.0f, -4.0f } },
        { "Late Night Upright", { -1.5f, -4.0f } },
        { "Deep Ocean Sub", { -0.2f, 0.0f } },
        { "Acid Rain", { -5.1f, 0.0f } },
        { "Fat Ladder", { 4.5f, 0.0f } },
        { "Slap Machine", { 4.0f, 0.0f } },
        { "Jazz Upright", { -9.5f, -4.0f } },
        { "Reese Tunnel", { -6.2f, 0.0f } },
        { "Pluck Punch", { 2.8f, 0.0f } },
        { "Wobble Lab", { -6.1f, 0.0f } },
        { "Solar Saw", { -5.4f, 0.0f } },
        { "Hollow Pulse", { -8.5f, 0.0f } },
        { "Whistle in the Wind", { 3.4f, 0.0f } },
        { "Sync Scream", { -10.7f, 0.0f } },
        { "Glass Lead", { 6.3f, 0.0f } },
        { "Mono Bite", { -5.2f, 0.0f } },
        { "Talking Lead", { -5.0f, 0.0f } },
        { "Chip Hero", { -9.9f, 0.0f } },
        { "Silk Ensemble", { -0.9f, -6.0f } },
        { "Cathedral Strings", { -1.4f, -6.0f } },
        { "String Machine 77", { -7.7f, 0.0f } },
        { "Cello Section", { -0.3f, -6.0f } },
        { "Solo Violin", { 7.0f, 0.0f } },
        { "Choir of Glass", { 2.2f, 0.0f } },
        { "Ooh Voices", { -1.4f, 0.0f } },
        { "Vowel Choir", { -8.5f, 0.0f } },
        { "Brass Section", { -0.0f, 0.0f } },
        { "Muted Trumpet", { 5.7f, 0.0f } },
        { "French Horns", { 6.4f, 0.0f } },
        { "Trombone Slide", { 6.4f, 0.0f } },
        { "Brass Stabs", { 0.3f, 0.0f } },
        { "Night Flute", { 5.4f, 0.0f } },
        { "Clarinet Smoke", { 2.2f, 0.0f } },
        { "Tenor Sax", { 5.3f, 0.0f } },
        { "Nylon Evening", { 0.5f, 0.0f } },
        { "Steel Morning", { -7.9f, -6.0f } },
        { "Harp of Light", { -0.7f, 0.0f } },
        { "Zither Garden", { -0.3f, 0.0f } },
        { "Sitar Haze", { -0.3f, 0.0f } },
        { "Pizzicato Hall", { 1.5f, 0.0f } },
        { "Porch Twang", { 3.6f, -6.0f } },
        { "Kalimba Sun", { 2.7f, 0.0f } },
        { "Rosewood Marimba", { 2.2f, -6.0f } },
        { "Midnight Vibes", { 7.4f, 0.0f } },
        { "Xylo Pop", { 3.8f, -6.0f } },
        { "Tubular Hall", { 0.9f, 0.0f } },
        { "Celesta Dust", { 2.5f, 0.0f } },
        { "Music Box Lullaby", { 1.1f, 0.0f } },
        { "Steel Pan Island", { -0.6f, 0.0f } },
        { "Warm Blanket", { -2.2f, 0.0f } },
        { "Glass Horizon", { -11.6f, 0.0f } },
        { "Analog Dawn", { -7.1f, 0.0f } },
        { "Shimmer Veil", { 5.7f, 0.0f } },
        { "Breathing Space", { 3.3f, 0.0f } },
        { "Spectral Drift", { -7.8f, 0.0f } },
        { "Crystal Field", { -0.9f, -6.0f } },
        { "Velvet Sweep", { 1.1f, 0.0f } },
        { "Gentle Rain", { 0.4f, 0.0f } },
        { "Mountain Stream", { 0.3f, 0.0f } },
        { "Ocean Shore", { 0.8f, 0.0f } },
        { "Night Wind", { -5.1f, 0.0f } },
        { "Campfire", { 3.1f, 0.0f } },
        { "Forest Birds", { -1.4f, 0.0f } },
        { "Wind Chimes", { -2.7f, 0.0f } },
        { "Deep Space Drone", { -8.5f, 0.0f } },
      };
      for (SynthPreset& preset : presets) {
        auto found = kLevels.find(preset.patch.name);
        if (found == kLevels.end())
          continue;
        adjustLevel(preset.patch, found->second.first);
        if (found->second.second < 0.0f)
          addLimiter(preset.patch, found->second.second);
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
