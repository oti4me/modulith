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

#include "fx_presets.h"

#include "shape_library.h"

#include <functional>
#include <map>

namespace modulith::patch {
  namespace {
    // A preset being made: an effect patch with helpers to fill its lanes.
    struct Maker {
        Patch patch = initEffectPatch();

        Maker(const std::string& name, std::vector<std::string> tags, const std::string& comments) {
          patch.name = name;
          patch.author = "Modulith";
          patch.tags = std::move(tags);
          patch.comments = comments;
        }
        Lane& lane(int index) {
          while (static_cast<int>(patch.lanes.size()) <= index) {
            Lane lane;
            lane.id = patch.newId("lane");
            lane.name = "Lane " + std::string(1, static_cast<char>('A' + patch.lanes.size()));
            lane.fader.id = lane.id;
            lane.fader.type = "fx.gain";
            lane.fader.name = lane.name;
            lane.send.id = sendId(lane.id);
            lane.send.type = "fx.gain";
            lane.send.name = lane.name + " Send";
            lane.send.params["gain"] = 0.0f;
            patch.lanes.push_back(lane);
          }
          return patch.lanes[static_cast<size_t>(index)];
        }
        // An effect at the end of a lane (or the master, index -1), with its settings.
        Module& add(int index, const std::string& type, const std::map<std::string, float>& params = {}) {
          Module module = makeModule(patch, type);
          for (const auto& [name, value] : params)
            module.params[name] = value;
          std::vector<Module>& effects = index < 0 ? patch.master.effects : lane(index).effects;
          effects.push_back(module);
          return effects.back();
        }
        void send(int index, float level) { lane(index).send.params["gain"] = level; }
        // A table effect's table from our factory set.
        void table(Module& module, LibraryKind kind, const std::string& id) {
          if (auto state = factoryTableState(kind, id); state && state->is_object()) {
            module.state = *state;
            module.state["library"] = id;
          }
        }
        // A global LFO in time with the song, drawing one of our shapes, at a tempo choice.
        Module& lfo(const std::string& shape_id, float tempo) {
          Module module = makeModule(patch, "mod.lfo.global", "LFO " + std::to_string(patch.modulators.size() + 1));
          module.params["sync_type"] = 1.0f; // Sync: follows the song position
          module.params["sync"] = 1.0f; // Tempo
          module.params["tempo"] = tempo;
          for (const ShapeEntry& entry : factoryShapes())
            if (entry.id == shape_id) {
              module.state = entry.line;
              module.state["name"] = entry.name;
              module.state["library"] = entry.id;
            }
          patch.modulators.push_back(module);
          return patch.modulators.back();
        }
        void route(const std::string& source, const std::string& target, float amount) {
          Routing routing;
          routing.id = patch.newId("r");
          routing.source = source;
          routing.target = target;
          routing.amount = amount;
          patch.routings.push_back(routing);
        }
    };

    // Tempo choices (the LFO's and the delay's lists): 1/1 a bar, 1/2, 1/4, 1/8.
    constexpr float kTwoBars = 5.0f, kBar = 6.0f, kHalf = 7.0f, kQuarter = 8.0f, kEighth = 9.0f;
  } // namespace

  const std::vector<FxPreset>& factoryFxPresets() {
    static const std::vector<FxPreset> presets = [] {
      std::vector<FxPreset> out;
      auto keep = [&out](const std::string& folder, Maker& maker) { out.push_back({ folder, maker.patch }); };

      // ---- Space
      {
        Maker m("Big Hall", { "reverb", "space" }, "A large, slow hall. Mix sets how much.");
        m.add(0, "fx.reverb", { { "size", 0.85f }, { "decay_time", 2.2f }, { "delay", 0.03f }, { "dry_wet", 0.35f } });
        keep("Space", m);
      }
      {
        Maker m("Small Room", { "reverb", "space" }, "A short room around the sound.");
        m.add(0, "fx.reverb", { { "size", 0.25f }, { "decay_time", -1.5f }, { "dry_wet", 0.25f } });
        keep("Space", m);
      }
      {
        Maker m("Shimmer Wash", { "reverb", "chorus", "ambient" }, "Chorus into a long, moving reverb.");
        m.add(0, "fx.chorus", { { "dry_wet", 0.45f }, { "mod_depth", 0.6f } });
        m.add(0, "fx.reverb", { { "size", 0.9f }, { "decay_time", 3.5f }, { "chorus_amount", 0.6f }, { "dry_wet", 0.5f } });
        keep("Space", m);
      }
      {
        Maker m("Dotted Echo", { "delay", "rhythm" }, "A dotted eighth echo in time with the song.");
        m.add(0, "fx.delay", { { "tempo", kEighth }, { "sync", 2.0f }, { "aux_tempo", kEighth }, { "aux_sync", 2.0f }, { "feedback", 0.45f },
                               { "dry_wet", 0.3f }, { "filter_cutoff", 80.0f }, { "style", 1.0f } });
        keep("Space", m);
      }
      {
        Maker m("Ping Pong Dub", { "delay", "dub" }, "Quarter notes bouncing left and right, darker each time, in a small room.");
        m.add(0, "fx.delay", { { "tempo", kQuarter }, { "aux_tempo", kQuarter }, { "feedback", 0.65f }, { "dry_wet", 0.35f },
                               { "filter_cutoff", 70.0f }, { "filter_spread", 0.4f }, { "style", 2.0f } });
        m.add(0, "fx.reverb", { { "size", 0.3f }, { "decay_time", -1.0f }, { "dry_wet", 0.15f } });
        keep("Space", m);
      }

      // ---- Character
      {
        Maker m("Warm Drive", { "saturation", "warm" }, "Soft clipping through the Table Shaper, the top end eased off.");
        Module& shaper = m.add(0, "fx.tableshaper", { { "drive", 9.0f }, { "frame", 0.3f } });
        m.table(shaper, LibraryKind::kCurves, "factory/Saturate/Soft Clip");
        m.add(0, "fx.eq", { { "high_gain", -3.0f } });
        keep("Character", m);
      }
      {
        Maker m("Fold Grit", { "wavefold", "distortion" }, "Wavefolding, then a low pass to tame it. Frame folds harder.");
        Module& shaper = m.add(0, "fx.tableshaper", { { "drive", 6.0f }, { "frame", 0.45f }, { "smooth", 0.2f } });
        m.table(shaper, LibraryKind::kCurves, "factory/Fold/Foldback");
        Module& filter = m.add(0, "fx.tablefilter", { { "cutoff", 100.0f } });
        m.table(filter, LibraryKind::kFilters, "factory/Classic/Lowpass");
        keep("Character", m);
      }
      {
        Maker m("Crushed", { "lofi", "bitcrush" }, "Fewer and fewer levels as Frame goes up.");
        Module& shaper = m.add(0, "fx.tableshaper", { { "frame", 0.6f }, { "mix", 0.7f } });
        m.table(shaper, LibraryKind::kCurves, "factory/Crush/Bit Steps");
        keep("Character", m);
      }
      {
        Maker m("Tube Glue", { "compression", "saturation" }, "Gentle single-band compression with a little drive.");
        m.add(0, "fx.compressor", { { "enabled_bands", 3.0f }, { "mix", 0.8f } });
        m.add(0, "fx.distortion", { { "drive", 4.0f }, { "mix", 0.6f } });
        keep("Character", m);
      }
      {
        Maker m("Telephone", { "lofi", "filter" }, "A narrow band around 1.5 kHz, a little broken up.");
        Module& filter = m.add(0, "fx.tablefilter", { { "cutoff", 90.5f }, { "frame", 0.6f } });
        m.table(filter, LibraryKind::kFilters, "factory/Classic/Bandpass");
        m.add(0, "fx.distortion", { { "drive", 6.0f }, { "mix", 0.4f } });
        keep("Character", m);
      }

      // ---- Motion
      {
        Maker m("Trance Gate", { "gate", "rhythm" }, "Eighth-note gating on Lane A, in time with the song.");
        m.lane(0).fader.params["gain"] = 0.0f;
        Module& gate = m.lfo("factory/Gates/Eighths", kHalf);
        m.route(gate.id, m.lane(0).id + ".gain", 0.5f);
        m.add(0, "fx.reverb", { { "size", 0.3f }, { "decay_time", -1.0f }, { "dry_wet", 0.15f } });
        keep("Motion", m);
      }
      {
        Maker m("Sidechain Pump", { "pump", "sidechain" }, "The level ducks on every beat and swells back, no sidechain needed.");
        m.lane(0).fader.params["gain"] = 0.0f;
        Module& pump = m.lfo("factory/Ducking/Pump", kQuarter);
        m.route(pump.id, m.lane(0).id + ".gain", 0.5f);
        keep("Motion", m);
      }
      {
        Maker m("Auto Wah", { "wah", "filter" }, "A wah peak swept by an LFO over a bar.");
        Module& filter = m.add(0, "fx.tablefilter", { { "cutoff", 77.0f }, { "frame", 0.1f }, { "reso", 0.2f } });
        m.table(filter, LibraryKind::kFilters, "factory/Formants/Wah Sweep");
        Module& sweep = m.lfo("factory/Classic/Triangle", kBar);
        m.route(sweep.id, filter.id + ".frame", 0.8f);
        keep("Motion", m);
      }
      {
        Maker m("Talking Vowels", { "formant", "vowel" }, "A, E, I, O, U across two bars.");
        Module& filter = m.add(0, "fx.tablefilter", { { "frame", 0.0f } });
        m.table(filter, LibraryKind::kFilters, "factory/Formants/Vowels");
        Module& talk = m.lfo("factory/Classic/Triangle", kTwoBars);
        m.route(talk.id, filter.id + ".frame", 1.0f);
        keep("Motion", m);
      }
      {
        Maker m("Slow Phaser", { "phaser", "movement" }, "A deep phaser over four bars.");
        m.add(0, "fx.phaser", { { "tempo", 4.0f }, { "feedback", 0.6f }, { "dry_wet", 0.7f } });
        keep("Motion", m);
      }
      {
        Maker m("Jet Flanger", { "flanger", "movement" }, "A strong flanger sweeping over two bars.");
        m.add(0, "fx.flanger", { { "tempo", 5.0f }, { "feedback", 0.7f }, { "dry_wet", 0.5f } });
        keep("Motion", m);
      }

      // ---- Parallel
      {
        Maker m("Parallel Crush", { "parallel", "lofi" }, "Lane A clean, Lane B crushed and darkened under it.");
        m.send(1, 0.5f);
        Module& shaper = m.add(1, "fx.tableshaper", { { "frame", 0.7f } });
        m.table(shaper, LibraryKind::kCurves, "factory/Crush/Steps");
        m.add(1, "fx.filter.analog", { { "cutoff", 90.0f }, { "resonance", 0.2f } });
        keep("Parallel", m);
      }
      {
        Maker m("New York Compression", { "parallel", "compression" }, "Lane A clean, Lane B squashed hard and blended in.");
        m.send(1, 0.7f);
        m.add(1, "fx.compressor", { { "enabled_bands", 3.0f }, { "band_upper_threshold", -50.0f }, { "band_gain", 18.0f } });
        keep("Parallel", m);
      }
      {
        Maker m("Verb Send", { "parallel", "reverb" }, "Lane A clean, Lane B all reverb: its send is how much.");
        m.send(1, 0.35f);
        m.add(1, "fx.reverb", { { "size", 0.8f }, { "decay_time", 2.0f }, { "dry_wet", 1.0f } });
        keep("Parallel", m);
      }

      // ---- Master
      {
        Maker m("Loud and Safe", { "master", "limiter" }, "A little low and top, then a limiter holding it under the ceiling.");
        m.add(-1, "fx.eq", { { "low_gain", 2.0f }, { "high_gain", 2.0f } });
        m.add(-1, "fx.limiter", { { "threshold", -6.0f }, { "ceiling", -0.3f } });
        keep("Master", m);
      }
      return out;
    }();
    return presets;
  }

  int installFactoryFxPresets(const juce::File& root) {
    juce::File factory = root.getChildFile("Factory");
    if (factory.exists())
      return 0;
    int written = 0;
    for (const FxPreset& preset : factoryFxPresets()) {
      juce::File folder = factory.getChildFile(preset.folder);
      if (!folder.createDirectory())
        continue;
      juce::File file = folder.getChildFile(juce::File::createLegalFileName(preset.patch.name) + ".modulith");
      if (file.replaceWithText(toJson(preset.patch).dump(2)))
        written++;
    }
    return written;
  }
} // namespace modulith::patch
