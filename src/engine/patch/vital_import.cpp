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

#include "vital_import.h"

#include "file_source.h"
#include "line_generator.h"
#include "node_library.h"
#include "wavetable.h"
#include "wavetable_creator.h"

#include <algorithm>
#include <cstring>
#include <cmath>
#include <map>
#include <set>

namespace modulith::patch {
  namespace {
    // Upstream constants (synth_constants.h): source destinations and effect kinds.
    enum Destination {
      kToFilter1,
      kToFilter2,
      kToBothFilters,
      kToEffects,
      kToDirectOut
    };
    constexpr int kNumEffects = 9;
    const char* const kEffectPrefixes[kNumEffects] = { "chorus", "compressor", "delay",   "distortion", "eq",
                                                       "filter_fx", "flanger", "phaser", "reverb" };
    const char* const kEffectTypes[kNumEffects] = { "fx.chorus",  "fx.compressor", "fx.delay",
                                                    "fx.distortion", "fx.eq",      "",
                                                    "fx.flanger", "fx.phaser",     "fx.reverb" };
    const char* const kEffectNames[kNumEffects] = { "Chorus", "Compressor", "Delay",   "Distortion", "EQ",
                                                    "Filter", "Flanger",    "Phaser", "Reverb" };
    const char* const kFilterTypes[2][8] = {
      { "filter.analog", "filter.dirty", "filter.ladder", "filter.digital", "filter.diode", "filter.formant",
        "filter.comb", "filter.phaser" },
      { "fx.filter.analog", "fx.filter.dirty", "fx.filter.ladder", "fx.filter.digital", "fx.filter.diode",
        "fx.filter.formant", "fx.filter.comb", "fx.filter.phaser" },
    };
    const char* const kVoiceSources[] = { "velocity", "note",      "lift",   "aftertouch",     "slide",
                                          "mod_wheel", "pitch_wheel", "random", "note_in_octave" };
    constexpr int kNumOscillators = 3;
    constexpr int kNumEnvelopes = 6;
    constexpr int kNumLfos = 8;
    constexpr int kNumRandoms = 4;
    constexpr int kNumVitalMacros = 4;
    // Upstream oscillator distortion types that read another oscillator or the sample.
    constexpr int kFmOscillatorA = 7, kFmOscillatorB = 8, kFmSample = 9, kRmOscillatorA = 10, kRmOscillatorB = 11,
                  kRmSample = 12;

    // Upstream utils::decodeFloatToOrder: a permutation index into a processing order.
    void decodeOrder(int* order, float float_code, int size) {
      int code = static_cast<int>(float_code);
      for (int i = 0; i < size; ++i)
        order[i] = i;
      for (int i = 0; i < size; ++i) {
        int remaining = size - i;
        int index = remaining - 1;
        int inversions = code % remaining;
        code /= remaining;
        int placement = order[index - inversions];
        for (int j = index - inversions; j < index; ++j)
          order[j] = order[j + 1];
        order[index] = placement;
      }
    }

    class Converter {
      public:
        Converter(const json& vital, std::vector<std::string>* notes) :
            vital_(vital), settings_(vital.at("settings")), notes_(notes) { }

        bool convert(Patch& out, std::string* error) {
          patch_ = initPatch();
          patch_.chains.clear();
          patch_.lanes.clear();
          patch_.modulators.clear();
          patch_.routings.clear();
          patch_.name = vital_.value("preset_name", std::string("Imported"));
          patch_.author = vital_.value("author", std::string());
          patch_.comments = vital_.value("comments", std::string());
          std::string style = vital_.value("preset_style", std::string());
          if (!style.empty())
            patch_.tags.push_back(style);

          convertVoice();
          convertMacros();
          collectModulationSources();
          convertModulators();
          convertGenerators();
          convertEffects();
          convertModulations();

          std::string problem;
          if (!validate(patch_, &problem)) {
            if (error)
              *error = "converted patch is invalid: " + problem;
            return false;
          }
          out = std::move(patch_);
          return true;
        }

      private:
        float value(const std::string& key, float fallback) const {
          auto found = settings_.find(key);
          if (found == settings_.end() || !found->is_number())
            return fallback;
          return found->get<float>();
        }
        bool on(const std::string& key, bool fallback = false) const { return value(key, fallback ? 1.0f : 0.0f) > 0.5f; }
        void note(const std::string& text) {
          if (notes_ && std::find(notes_->begin(), notes_->end(), text) == notes_->end())
            notes_->push_back(text);
        }

        // Copies the upstream values a module's schema knows, and records each as a
        // modulation destination.
        void applyParams(Module& module, const std::string& prefix) {
          const graph::NodeType* type = graph::findNodeType(module.type);
          if (!type)
            return;
          for (const graph::ParamSpec& spec : type->params) {
            std::string key = prefix.empty() ? spec.name : prefix + "_" + spec.name;
            targets_[key].push_back(module.id + "." + spec.name);
            auto found = settings_.find(key);
            if (found == settings_.end() || !found->is_number())
              continue;
            float v = std::clamp(found->get<float>(), spec.min, spec.max);
            if (v != spec.default_value)
              module.params[spec.name] = v;
            else
              module.params.erase(spec.name);
          }
        }

        void convertVoice() {
          VoiceSettings& voice = patch_.voice;
          applyParams(voice.pitch, "");
          voice.polyphony = std::clamp(static_cast<int>(std::lround(value("polyphony", 8.0f))), 1, kMaxActivePolyphony);
          voice.legato = on("legato");
          voice.priority = static_cast<int>(value("voice_priority", static_cast<float>(voice.priority)));
          voice.override_mode = static_cast<int>(value("voice_override", static_cast<float>(voice.override_mode)));
          int oversampling = std::clamp(static_cast<int>(std::lround(value("oversampling", 1.0f))), 0, 3);
          voice.oversampling = 1 << oversampling;
          voice.mpe = on("mpe_enabled");
          voice.velocity_track = value("velocity_track", 0.0f);
          // Master volume: upstream shows sqrt(value) - 80 dB; its default is about -6 dB.
          float db = std::sqrt(std::max(0.0f, value("volume", 5473.0404f))) - 80.0f;
          float gain = std::clamp(std::pow(10.0f, (db + 6.02f) / 20.0f), 0.0f, 2.0f);
          if (std::abs(gain - 1.0f) > 1e-3f)
            patch_.master.fader.params["gain"] = gain;
        }

        void convertMacros() {
          for (int i = 0; i < kNumVitalMacros; ++i) {
            Module& macro = patch_.macros[i];
            std::string name = vital_.value("macro" + std::to_string(i + 1), std::string());
            if (!name.empty())
              macro.name = name;
            float v = value("macro_control_" + std::to_string(i + 1), 0.0f);
            if (v != 0.0f)
              macro.params["value"] = v;
            targets_["macro_control_" + std::to_string(i + 1)].push_back(macro.id + ".value");
            sources_["macro_control_" + std::to_string(i + 1)] = macro.id;
          }
        }

        const json& modulations() const {
          static const json kNone = json::array();
          auto found = settings_.find("modulations");
          return found != settings_.end() && found->is_array() ? *found : kNone;
        }

        void collectModulationSources() {
          for (const json& modulation : modulations()) {
            std::string source = modulation.value("source", std::string());
            if (!source.empty() && !modulation.value("destination", std::string()).empty())
              used_sources_.insert(source);
          }
        }

        void convertModulators() {
          for (int i = 1; i <= kNumEnvelopes; ++i) {
            std::string prefix = "env_" + std::to_string(i);
            if (i > 1 && !used_sources_.count(prefix))
              continue;
            Module module = makeModule(patch_, "mod.envelope", "Envelope " + std::to_string(i));
            applyParams(module, prefix);
            sources_[prefix] = module.id;
            if (i == 1)
              amp_envelope_ = module.id;
            patch_.modulators.push_back(std::move(module));
          }
          const json* lfo_shapes = settings_.count("lfos") ? &settings_.at("lfos") : nullptr;
          for (int i = 1; i <= kNumLfos; ++i) {
            std::string prefix = "lfo_" + std::to_string(i);
            if (!used_sources_.count(prefix))
              continue;
            Module module = makeModule(patch_, "mod.lfo", "LFO " + std::to_string(i));
            applyParams(module, prefix);
            if (lfo_shapes && lfo_shapes->is_array() && i - 1 < static_cast<int>(lfo_shapes->size()) &&
                (*lfo_shapes)[i - 1].is_object())
              module.state = (*lfo_shapes)[i - 1];
            sources_[prefix] = module.id;
            patch_.modulators.push_back(std::move(module));
          }
          for (int i = 1; i <= kNumRandoms; ++i) {
            std::string prefix = "random_" + std::to_string(i);
            if (!used_sources_.count(prefix))
              continue;
            Module module = makeModule(patch_, "mod.random", "Random " + std::to_string(i));
            applyParams(module, prefix);
            sources_[prefix] = module.id;
            patch_.modulators.push_back(std::move(module));
          }
        }

        Module makeChainOutput(const std::string& id, const std::string& name) {
          Module output;
          output.id = id;
          output.type = "mix.gain";
          output.name = name;
          // The level comes from the amplitude envelope: gain 0 + envelope x 0.5 x range 2.
          output.params["gain"] = 0.0f;
          return output;
        }

        Module filterModule(int number, std::string& prefix) {
          prefix = "filter_" + std::to_string(number);
          int model = std::clamp(static_cast<int>(value(prefix + "_model", 0.0f)), 0, 7);
          Module module = makeModule(patch_, kFilterTypes[0][model], "Filter " + std::to_string(number));
          applyParams(module, prefix);
          return module;
        }

        // Returns the new chain's id ("" when it would be empty). A chain with no lanes only
        // feeds other chains through their inputs.
        std::string addChain(const std::string& name, std::vector<Module> sources, std::vector<Module> inserts,
                             bool direct, std::vector<std::string> inputs = {}, bool output = true) {
          if (sources.empty() && inputs.empty())
            return {};
          Chain chain;
          chain.id = patch_.newId("chain");
          chain.name = name;
          chain.sources = std::move(sources);
          chain.inserts = std::move(inserts);
          chain.inputs = std::move(inputs);
          chain.output = makeChainOutput(chain.id, name);
          chain.envelope = makeAmp(chain.id, name);
          std::string id = chain.id;
          if (output)
            chain.lanes = { direct ? std::string(kMasterId) : effects_lane_ };
          if (output && !amp_envelope_.empty()) {
            Routing routing;
            routing.id = patch_.newId("r");
            routing.source = amp_envelope_;
            routing.target = chain.id + ".gain";
            routing.amount = 0.5f;
            patch_.routings.push_back(routing);
          }
          patch_.chains.push_back(std::move(chain));
          return id;
        }

        // A copy of a source for a second chain (sources set to both filters).
        Module duplicate(const Module& source) {
          Module copy = source;
          copy.id = patch_.newId(idPrefixFor(source.type));
          for (auto& [key, ids] : targets_) {
            std::vector<std::string> extra;
            for (const std::string& target : ids) {
              if (target.compare(0, source.id.size() + 1, source.id + ".") == 0)
                extra.push_back(copy.id + target.substr(source.id.size()));
            }
            ids.insert(ids.end(), extra.begin(), extra.end());
          }
          return copy;
        }

        void convertGenerators() {
          // The effects lane exists first so chains can send to it.
          Lane lane;
          lane.id = patch_.newId("lane");
          lane.name = "Effects";
          lane.fader.id = lane.id;
          lane.fader.type = "fx.gain";
          lane.fader.name = "Effects";
          lane.output = kMasterId;
          effects_lane_ = lane.id;
          patch_.lanes.push_back(std::move(lane));

          struct Source {
              Module module;
              int destination;
          };
          std::vector<Source> sources;
          std::string oscillator_ids[kNumOscillators];
          const json* wavetables = settings_.count("wavetables") ? &settings_.at("wavetables") : nullptr;
          for (int i = 0; i < kNumOscillators; ++i) {
            std::string prefix = "osc_" + std::to_string(i + 1);
            if (!on(prefix + "_on", i == 0))
              continue;
            Module module = makeModule(patch_, "gen.wavetable", "Oscillator " + std::to_string(i + 1));
            applyParams(module, prefix);
            if (wavetables && wavetables->is_array() && i < static_cast<int>(wavetables->size()) &&
                (*wavetables)[i].is_object())
              module.state = (*wavetables)[i];
            oscillator_ids[i] = module.id;
            sources.push_back({ std::move(module), static_cast<int>(value(prefix + "_destination", 0.0f)) });
          }
          std::string sampler_id;
          if (on("sample_on")) {
            Module module = makeModule(patch_, "gen.sampler", "Sampler");
            applyParams(module, "sample");
            // Upstream's loop and bounce switches are the play mode here.
            module.params["loop"] = value("sample_loop", 1.0f);
            module.params["bounce"] = value("sample_bounce", 0.0f);
            upgradeSampler(module);
            if (settings_.count("sample") && settings_.at("sample").is_object())
              module.state = settings_.at("sample");
            sampler_id = module.id;
            sources.push_back({ std::move(module), static_cast<int>(value("sample_destination", 3.0f)) });
          }

          // FM and ring modulation read the other two oscillators (upstream order) or the sample.
          for (int i = 0; i < kNumOscillators; ++i) {
            if (oscillator_ids[i].empty())
              continue;
            int first = i == 0 ? 1 : 0;
            int second = i == 1 ? 2 : first + 1;
            int distortion = static_cast<int>(value("osc_" + std::to_string(i + 1) + "_distortion_type", 0.0f));
            for (Source& source : sources) {
              if (source.module.id != oscillator_ids[i])
                continue;
              if (distortion == kFmOscillatorA || distortion == kRmOscillatorA)
                source.module.fm_a = oscillator_ids[first];
              if (distortion == kFmOscillatorB || distortion == kRmOscillatorB)
                source.module.fm_b = oscillator_ids[second];
              if (distortion == kFmSample || distortion == kRmSample)
                source.module.fm_sample = sampler_id;
            }
          }

          bool filter1 = on("filter_1_on");
          bool filter2 = on("filter_2_on");
          bool backward = filter1 && on("filter_1_filter_input"); // Filter 2 feeds Filter 1
          bool forward = !backward && filter2 && on("filter_2_filter_input"); // Filter 1 feeds Filter 2
          std::vector<Module> to_filter1, to_filter2, to_both, to_effects, to_direct;
          for (Source& source : sources) {
            int destination = source.destination;
            bool f1 = destination == kToFilter1 || destination == kToBothFilters;
            bool f2 = destination == kToFilter2 || destination == kToBothFilters;
            if (destination == kToDirectOut)
              to_direct.push_back(std::move(source.module));
            else if (destination == kToEffects || ((f1 && !filter1) && (!f2 || !filter2)) || (f2 && !filter2 && !f1))
              to_effects.push_back(std::move(source.module));
            else if (f1 && f2 && filter1 && filter2 && !forward && !backward)
              to_both.push_back(std::move(source.module));
            else if (f1 && filter1)
              to_filter1.push_back(std::move(source.module));
            else
              to_filter2.push_back(std::move(source.module));
          }
          if ((forward || backward) && filter1 && filter2) {
            std::string p1, p2;
            Module first = filterModule(1, p1);
            Module second = filterModule(2, p2);
            if (forward) {
              // Filter 1 -> Filter 2; sources set to Filter 2 alone get their own Filter 2.
              Module second_copy = duplicate(second);
              addChain("Filter 1 > 2", std::move(to_filter1), { first, second }, false);
              addChain("Filter 2", std::move(to_filter2), { second_copy }, false);
            } else {
              Module first_copy = duplicate(first);
              addChain("Filter 2 > 1", std::move(to_filter2), { second, first }, false);
              addChain("Filter 1", std::move(to_filter1), { first_copy }, false);
            }
            note("serial filters: sources sent to the second filter alone use a copy of it");
          } else {
            // Sources set to both filters run once, in a chain that feeds both filter chains.
            std::string p1, p2;
            std::vector<std::string> both;
            std::string shared = addChain("Both Filters", std::move(to_both), {}, false, {}, false);
            if (!shared.empty())
              both.push_back(shared);
            if (!both.empty() || !to_filter1.empty()) {
              std::vector<Module> inserts = { filterModule(1, p1) };
              addChain("Filter 1", std::move(to_filter1), std::move(inserts), false, both);
            }
            if (!both.empty() || !to_filter2.empty()) {
              std::vector<Module> inserts = { filterModule(2, p2) };
              addChain("Filter 2", std::move(to_filter2), std::move(inserts), false, both);
            }
          }
          addChain("Effects In", std::move(to_effects), {}, false);
          addChain("Direct Out", std::move(to_direct), {}, true);
          if (patch_.chains.empty()) {
            // Nothing on: keep one (silent) oscillator so the patch is playable.
            std::vector<Module> fallback;
            fallback.push_back(makeModule(patch_, "gen.wavetable", "Oscillator 1"));
            addChain("Generator 1", std::move(fallback), {}, false);
          }
          note("the upstream amplitude stage (squared envelope, velocity tracking) is approximated by "
               "Envelope 1 on each chain's output");
        }

        void convertEffects() {
          int order[kNumEffects];
          decodeOrder(order, std::round(value("effect_chain_order", 0.0f)), kNumEffects);
          Lane* lane = patch_.findLane(effects_lane_);
          for (int position = 0; position < kNumEffects; ++position) {
            int kind = order[position];
            std::string prefix = kEffectPrefixes[kind];
            if (!on(prefix + "_on"))
              continue;
            std::string type = kEffectTypes[kind];
            if (prefix == "filter_fx") {
              int model = std::clamp(static_cast<int>(value("filter_fx_model", 0.0f)), 0, 7);
              type = kFilterTypes[1][model];
            }
            Module module = makeModule(patch_, type, kEffectNames[kind]);
            applyParams(module, prefix);
            lane->effects.push_back(std::move(module));
          }
        }

        std::string sourceFor(const std::string& name) {
          auto found = sources_.find(name);
          if (found != sources_.end())
            return found->second;
          for (const char* voice : kVoiceSources) {
            if (name == voice)
              return std::string(kVoiceSourcePrefix) + voice;
          }
          return {};
        }

        void convertModulations() {
          const json& list = modulations();
          // Pass 1: routings into module parameters; pass 2: routings into routing amounts.
          std::map<int, std::vector<std::string>> routing_ids; // upstream index -> routing ids
          for (int pass = 0; pass < 2; ++pass) {
            for (int index = 0; index < static_cast<int>(list.size()); ++index) {
              const json& modulation = list[index];
              std::string source_name = modulation.value("source", std::string());
              std::string destination = modulation.value("destination", std::string());
              if (source_name.empty() || destination.empty())
                continue;
              bool to_routing = destination.rfind("modulation_", 0) == 0 &&
                                destination.size() > 7 && destination.compare(destination.size() - 7, 7, "_amount") == 0;
              if (to_routing != (pass == 1))
                continue;
              std::string source = sourceFor(source_name);
              if (source.empty()) {
                note("modulation source not carried over: " + source_name);
                continue;
              }
              std::vector<std::string> targets;
              if (to_routing) {
                int target_index = std::atoi(destination.substr(11).c_str()) - 1;
                for (const std::string& id : routing_ids[target_index])
                  targets.push_back(id + ".amount");
              } else {
                // Only modules that made it into the patch (a filter copy for a path with no
                // sources is never added).
                auto found = targets_.find(destination);
                if (found != targets_.end()) {
                  for (const std::string& target : found->second) {
                    if (patch_.findModule(target.substr(0, target.rfind('.'))))
                      targets.push_back(target);
                  }
                }
              }
              if (targets.empty()) {
                note("modulation destination not carried over: " + destination);
                continue;
              }
              std::string prefix = "modulation_" + std::to_string(index + 1);
              for (const std::string& target : targets) {
                Routing routing;
                routing.id = patch_.newId("r");
                routing.source = source;
                routing.target = target;
                routing.amount = value(prefix + "_amount", 0.0f);
                routing.power = value(prefix + "_power", 0.0f);
                routing.bipolar = on(prefix + "_bipolar");
                routing.stereo = on(prefix + "_stereo");
                routing.bypass = on(prefix + "_bypass");
                if (modulation.count("line_mapping") && modulation.at("line_mapping").is_object())
                  routing.map = modulation.at("line_mapping");
                routing_ids[index].push_back(routing.id);
                patch_.routings.push_back(std::move(routing));
              }
            }
          }
        }

        const json& vital_;
        const json& settings_;
        std::vector<std::string>* notes_;
        Patch patch_;
        std::map<std::string, std::vector<std::string>> targets_; // upstream key -> "<id>.<param>"
        std::map<std::string, std::string> sources_; // upstream source name -> module id
        std::set<std::string> used_sources_;
        std::string amp_envelope_;
        std::string effects_lane_;
    };
  } // namespace

  bool importVitalPreset(const json& vital, Patch& patch, std::vector<std::string>* notes, std::string* error) {
    try {
      if (!vital.is_object() || !vital.count("settings") || !vital.at("settings").is_object()) {
        if (error)
          *error = "not a .vital preset (no settings)";
        return false;
      }
      std::string version = vital.value("synth_version", std::string());
      if (!version.empty() && version[0] == '0' && notes)
        notes->push_back("saved by an early version (" + version + "); some settings may not carry over");
      Converter converter(vital, notes);
      return converter.convert(patch, error);
    } catch (const std::exception& e) {
      if (error)
        *error = e.what();
      return false;
    }
  }

  namespace {
    // Written into converted files; bumped when conversion improves, so a new import
    // refreshes files nobody has edited since (saving a patch drops the marker).
    constexpr int kImporterVersion = 2;

    // Whether `target` should be (re)written from `source`.
    bool needsConversion(const File& source, const File& target) {
      if (!target.existsAsFile())
        return true;
      try {
        json existing = json::parse(target.loadFileAsString().toStdString());
        auto marker = existing.find("imported");
        if (marker == existing.end() || !marker->is_object())
          return false; // saved by the user since: keep their edits
        if (marker->value("version", 0) < kImporterVersion)
          return true;
      } catch (const std::exception&) {
        return false;
      }
      return target.getLastModificationTime() < source.getLastModificationTime();
    }
  } // namespace

  File defaultVitalFolder() {
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("Vital");
  }

  VitalImportSummary importVitalFolder(const File& source, const File& destination,
                                       const std::function<bool(int, int)>& progress, bool replace_all) {
    VitalImportSummary summary;
    Array<File> files = source.findChildFiles(File::findFiles, true, "*.vital");
    int done = 0;
    for (const File& file : files) {
      if (progress && !progress(done, files.size()))
        break;
      ++done;
      String relative = file.getRelativePathFrom(source);
      File target = destination.getChildFile(relative).withFileExtension(".modulith");
      if (!replace_all && !needsConversion(file, target)) {
        summary.skipped++;
        continue;
      }
      std::string error;
      Patch patch;
      try {
        json data = json::parse(file.loadFileAsString().toStdString());
        if (importVitalPreset(data, patch, nullptr, &error)) {
          patch.name = file.getFileNameWithoutExtension().toStdString();
          target.getParentDirectory().createDirectory();
          json data_out = toJson(patch);
          data_out["imported"] = { { "from", "vital" }, { "version", kImporterVersion } };
          if (target.replaceWithText(data_out.dump(2) + "\n")) {
            summary.converted++;
            continue;
          }
          error = "could not write " + target.getFullPathName().toStdString();
        }
      } catch (const std::exception& e) {
        error = e.what();
      }
      summary.failures.push_back(relative.toStdString() + ": " + error);
    }
    if (progress)
      progress(done, files.size());
    return summary;
  }
  namespace {
    // -1, 0 or 1 as version string `a` is before, the same as or after `b`.
    int compareVersions(String a, String b) {
      a = a.trim();
      b = b.trim();
      if (a.isEmpty() && b.isEmpty())
        return 0;
      String major_a = a.upToFirstOccurrenceOf(".", false, true);
      String major_b = b.upToFirstOccurrenceOf(".", false, true);
      int value_a = major_a.containsOnly("0123456789") ? major_a.getIntValue() : 0;
      int value_b = major_b.containsOnly("0123456789") ? major_b.getIntValue() : 0;
      if (value_a != value_b)
        return value_a > value_b ? 1 : -1;
      return compareVersions(a.fromFirstOccurrenceOf(".", false, true), b.fromFirstOccurrenceOf(".", false, true));
    }

    // A base64 buffer of floats rewritten as 16-bit PCM, and back.
    void floatsToPcm(json& data, const std::string& field) {
      if (data.count(field) == 0)
        return;
      MemoryOutputStream decoded;
      Base64::convertFromBase64(decoded, data[field].get<std::string>());
      int size = static_cast<int>(decoded.getDataSize() / sizeof(float));
      std::vector<float> floats(static_cast<size_t>(size));
      std::memcpy(floats.data(), decoded.getData(), static_cast<size_t>(size) * sizeof(float));
      std::vector<int16_t> pcm(static_cast<size_t>(size));
      utils::floatToPcmData(pcm.data(), floats.data(), size);
      data[field] = Base64::toBase64(pcm.data(), sizeof(int16_t) * static_cast<size_t>(size)).toStdString();
    }
    void pcmToFloats(json& data, const std::string& field) {
      if (data.count(field) == 0)
        return;
      MemoryOutputStream decoded;
      Base64::convertFromBase64(decoded, data[field].get<std::string>());
      int size = static_cast<int>(decoded.getDataSize() / sizeof(int16_t));
      std::vector<int16_t> pcm(static_cast<size_t>(size));
      std::memcpy(pcm.data(), decoded.getData(), static_cast<size_t>(size) * sizeof(int16_t));
      std::vector<float> floats(static_cast<size_t>(size));
      utils::pcmToFloatData(floats.data(), pcm.data(), size);
      data[field] = Base64::toBase64(floats.data(), sizeof(float) * static_cast<size_t>(size)).toStdString();
    }

    // Rewrites every component of every group through `edit`.
    void eachComponent(json& data, const std::function<void(json&)>& edit) {
      json groups = json::array();
      for (json group : data["groups"]) {
        json components = json::array();
        for (json component : group["components"]) {
          edit(component);
          components.push_back(component);
        }
        group["components"] = components;
        groups.push_back(group);
      }
      data["groups"] = groups;
    }

    // Wavetable files written by old versions of the upstream synth, brought up to the layout
    // the wavetable creator reads (the upstream format upgrades, kept here for the importer
    // only: the engine itself reads the current layout).
    json upgradeWavetable(json data) {
      String version = data.count("version") && data["version"].is_string() ? String(data["version"].get<std::string>())
                                                                            : String("0.0.0");
      if (compareVersions(version, "0.3.3") < 0) {
        static const char* kOldOrder[] = { "Wave Source",  "Line Source",      "Audio File Source",
                                           "Phase Shift",  "Wave Window",      "Frequency Filter",
                                           "Slew Limiter", "Wave Folder",      "Wave Warp" };
        eachComponent(data, [](json& component) {
          if (component["type"].is_number()) {
            int type = component["type"];
            if (type < 0 || type >= 9)
              throw std::runtime_error("unknown component type");
            component["type"] = kOldOrder[type];
          }
        });
      }
      if (compareVersions(version, "0.3.7") < 0) {
        eachComponent(data, [](json& component) {
          if (component["type"] == "Audio File Source")
            floatsToPcm(component, "audio_file");
        });
      }
      if (compareVersions(version, "0.3.8") < 0)
        data["remove_all_dc"] = false;
      if (compareVersions(version, "0.3.9") < 0 && compareVersions(version, "0.3.7") >= 0) {
        eachComponent(data, [](json& component) {
          if (component["type"] != "Wave Source" && component["type"] != "Shepard Tone Source")
            return;
          json keyframes = json::array();
          for (json keyframe : component["keyframes"]) {
            pcmToFloats(keyframe, "wave_data");
            keyframes.push_back(keyframe);
          }
          component["keyframes"] = keyframes;
        });
      }
      if (compareVersions(version, "0.4.7") < 0)
        data["full_normalize"] = false;
      if (compareVersions(version, "0.7.7") < 0) {
        eachComponent(data, [](json& component) {
          if (component["type"] != "Line Source")
            return;
          // Lines gain an end point at each side, and their values move from -1..1 to 0..1.
          LineGenerator line;
          int num_points = component["num_points"];
          component["num_points"] = num_points + 2;
          line.setNumPoints(num_points + 2);
          json keyframes = json::array();
          for (json keyframe : component["keyframes"]) {
            json points = keyframe["points"];
            json powers = keyframe["powers"];
            for (int i = 0; i < num_points; ++i) {
              float x = points[static_cast<size_t>(2 * i)];
              float y = points[static_cast<size_t>(2 * i + 1)];
              line.setPoint(i + 1, { x, y * 0.5f + 0.5f });
              line.setPower(i + 1, powers[static_cast<size_t>(i)]);
            }
            float start_x = points[0];
            float start_y = points[1];
            float end_x = points[static_cast<size_t>(2 * (num_points - 1))];
            float end_y = points[static_cast<size_t>(2 * (num_points - 1) + 1)];
            float range_x = start_x - end_x + 1.0f;
            float y = range_x < 0.001f ? 0.5f * (start_y + end_y)
                                       : end_y + (start_y - end_y) * ((1.0f - end_x) / range_x);
            line.setPoint(0, { 0.0f, y * 0.5f + 0.5f });
            line.setPoint(num_points + 1, { 1.0f, y * 0.5f + 0.5f });
            line.setPower(0, 0.0f);
            line.setPower(num_points + 1, 0.0f);
            keyframe["line"] = line.stateToJson();
            keyframes.push_back(keyframe);
          }
          component["keyframes"] = keyframes;
        });
      }
      return data;
    }
  } // namespace

  bool readWavetableFile(const File& file, json& state, std::string* error) {
    try {
      json read = json::parse(file.loadFileAsString().toStdString());
      if (!read.is_object() || !read.count("groups") || !read["groups"].is_array())
        throw std::runtime_error("not a wavetable");
      // Old files are upgraded, then the table goes through the creator, so the result is
      // always the current layout (and anything it cannot load fails here).
      Wavetable wavetable(kNumOscillatorWaveFrames);
      WavetableCreator creator(&wavetable);
      creator.jsonToState(upgradeWavetable(read));
      state = creator.stateToJson();
      state["name"] = file.getFileNameWithoutExtension().toStdString();
      return true;
    } catch (const std::exception& e) {
      if (error)
        *error = e.what();
      return false;
    }
  }

  VitalImportSummary importWavetableFolder(const File& source, const File& destination, bool replace_all) {
    VitalImportSummary summary;
    Array<File> files = source.findChildFiles(File::findFiles, true, "*.vitaltable;*.modtable;*.wav");
    files.sort();
    AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const File& file : files) {
      String relative = file.getRelativePathFrom(source).replaceCharacter('\\', '/');
      bool audio = file.hasFileExtension("wav");
      // A .wav counts only where the path says it is a wavetable.
      if (audio && !(source.getFullPathName() + "/" + relative).containsIgnoreCase("wavetable"))
        continue;
      // Keep the pack and subfolder names, without the "Wavetables" level.
      StringArray parts = StringArray::fromTokens(relative, "/", "");
      for (int i = parts.size() - 2; i >= 0; --i)
        if (parts[i].equalsIgnoreCase("Wavetables"))
          parts.remove(i);
      File target = destination.getChildFile(parts.joinIntoString("/")).withFileExtension(".modtable");
      if (target.existsAsFile() && !replace_all) {
        summary.skipped++;
        continue;
      }
      std::string error;
      try {
        json state;
        if (audio) {
          std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(file));
          if (!reader || reader->lengthInSamples <= 0)
            throw std::runtime_error("could not read the audio");
          int samples = static_cast<int>(std::min<int64>(reader->lengthInSamples, 1 << 22));
          AudioBuffer<float> buffer(1, samples);
          reader->read(&buffer, 0, samples, 0, true, false);
          Wavetable wavetable(kNumOscillatorWaveFrames);
          WavetableCreator creator(&wavetable);
          creator.initFromAudioFile(buffer.getReadPointer(0), samples, static_cast<int>(reader->sampleRate),
                                    WavetableCreator::kWavetableSplice, FileSource::kWaveBlend);
          state = creator.stateToJson();
        } else {
          std::string reason;
          if (!readWavetableFile(file, state, &reason))
            throw std::runtime_error(reason);
        }
        state["name"] = file.getFileNameWithoutExtension().toStdString();
        target.getParentDirectory().createDirectory();
        if (!target.replaceWithText(state.dump()))
          throw std::runtime_error("could not write " + target.getFullPathName().toStdString());
        summary.converted++;
      } catch (const std::exception& e) {
        summary.failures.push_back(relative.toStdString() + ": " + e.what());
      }
    }
    return summary;
  }
} // namespace modulith::patch
