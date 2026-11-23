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


#include "surge_import.h"

#include "file_source.h"
#include "line_generator.h"
#include "node_library.h"
#include "wavetable.h"
#include "wavetable_creator.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace modulith::patch {
  namespace {
    // ---- Surge XT's numbering (src/common/SurgeStorage.h, ModulationSource.h) ----
    enum SurgeOsc { kClassic, kSine, kWavetable, kShNoise, kAudioIn, kFm3, kFm2, kWindow, kModern, kString, kTwist, kAlias };
    enum SurgeLfo { kLfoSine, kLfoTri, kLfoSquare, kLfoRamp, kLfoNoise, kLfoSnh, kLfoEnvelope, kLfoStepSeq, kLfoMseg, kLfoFormula };
    enum SurgeFx {
      kFxOff,
      kFxDelay,
      kFxReverb1,
      kFxPhaser,
      kFxRotary,
      kFxDistortion,
      kFxEq,
      kFxFreqShift,
      kFxConditioner,
      kFxChorus,
      kFxVocoder,
      kFxReverb2,
      kFxFlanger,
      kFxRingMod,
      kFxAirwindows
    };
    const char* const kFxNames[] = { "Off",         "Delay",     "Reverb 1",        "Phaser",    "Rotary Speaker",
                                     "Distortion",  "EQ",        "Frequency Shifter", "Conditioner", "Chorus",
                                     "Vocoder",     "Reverb 2",  "Flanger",         "Ring Modulator", "Airwindows",
                                     "Neuron",      "Graphic EQ", "Resonator",      "CHOW",      "Exciter",
                                     "Ensemble",    "Combulator", "Nimbus",         "Tape",      "Treemonster",
                                     "Waveshaper",  "Mid-Side Tool", "Spring Reverb", "Bonsai",  "Audio Input",
                                     "Floaty Delay", "Convolution" };
    // Modulation sources.
    constexpr int kSrcVelocity = 1, kSrcKeytrack = 2, kSrcPolyAt = 3, kSrcChannelAt = 4, kSrcPitchBend = 5,
                  kSrcModWheel = 6, kSrcMacro1 = 7, kSrcAmpEg = 15, kSrcFilterEg = 16, kSrcVoiceLfo1 = 17,
                  kSrcSceneLfo1 = 23, kSrcTimbre = 29, kSrcReleaseVelocity = 30, kSrcRandomBi = 31,
                  kSrcRandomUni = 32;

    // Text from a patch as valid UTF-8. Old patches hold names in other encodings (a "µ" as
    // one Latin-1 byte), which a JSON writer refuses: such bytes are read as Latin-1.
    std::string cleanText(const std::string& text) {
      if (juce::CharPointer_UTF8::isValidString(text.data(), static_cast<int>(text.size())))
        return text;
      std::string result;
      for (unsigned char c : text) {
        if (c < 0x80)
          result += static_cast<char>(c);
        else {
          result += static_cast<char>(0xc0 | (c >> 6));
          result += static_cast<char>(0x80 | (c & 0x3f));
        }
      }
      return result;
    }

    float clampf(float value, float low, float high) {
      return std::min(high, std::max(low, value));
    }
    float dbToGain(float db) {
      return std::pow(10.0f, db / 20.0f);
    }
    // Surge's amplitude controls are cubic.
    float cubic(float amplitude) {
      float a = std::max(0.0f, amplitude);
      return a * a * a;
    }
    // Seconds as an envelope time here (the value's fourth power is the time).
    float envelopeTime(float seconds) {
      return std::pow(std::max(0.0f, seconds), 0.25f);
    }
    // A Surge time control (2^x seconds; its lowest setting means none).
    float surgeSeconds(float x) {
      return x <= -7.99f ? 0.0f : std::pow(2.0f, x);
    }

    struct Route {
        int source = 0;
        float depth = 0.0f;
        bool muted = false;
        int index = 0;
        int scene = 0;
    };

    // The patch's XML, with the old revisions' differences smoothed over.
    class Reader {
      public:
        bool open(const void* data, size_t size, std::string* error) {
          const char* bytes = static_cast<const char*>(data);
          size_t xml_at = 0, xml_size = size;
          // fxp header (60 bytes), then "sub3", the XML's size and six wavetable sizes.
          if (size > 92 && std::memcmp(bytes + 60, "sub3", 4) == 0) {
            auto read32 = [bytes](size_t at) {
              uint32_t value = 0;
              std::memcpy(&value, bytes + at, 4);
              return juce::ByteOrder::swapIfBigEndian(value);
            };
            xml_at = 92;
            xml_size = std::min<size_t>(read32(64), size - 92);
            size_t at = xml_at + xml_size;
            for (int i = 0; i < 6; ++i) {
              size_t length = read32(68 + 4 * static_cast<size_t>(i));
              if (length > 0 && at + length <= size)
                tables_[i] = { bytes + at, length };
              at += length;
            }
          } else {
            const char* start = std::search(bytes, bytes + size, "<patch", "<patch" + 6);
            if (start == bytes + size) {
              if (error)
                *error = "not a Surge XT patch";
              return false;
            }
            xml_at = static_cast<size_t>(start - bytes);
            xml_size = size - xml_at;
          }
          root_ = juce::parseXML(String::fromUTF8(cleanText(std::string(bytes + xml_at, xml_size)).c_str()));
          if (!root_ || !root_->hasTagName("patch") || !(params_ = root_->getChildByName("parameters"))) {
            if (error)
              *error = "the patch's contents could not be read";
            return false;
          }
          revision_ = root_->getIntAttribute("revision", 0);
          for (auto* element : params_->getChildIterator())
            by_name_[element->getTagName().toStdString()] = element;
          return true;
        }

        int revision() const { return revision_; }
        const XmlElement* root() const { return root_.get(); }
        const XmlElement* element(const std::string& name) const {
          auto found = by_name_.find(name);
          return found == by_name_.end() ? nullptr : found->second;
        }
        bool has(const std::string& name) const { return element(name) != nullptr; }
        float f(const std::string& name, float fallback = 0.0f) const {
          const XmlElement* e = element(name);
          return e ? static_cast<float>(e->getDoubleAttribute("value", fallback)) : fallback;
        }
        int i(const std::string& name, int fallback = 0) const {
          const XmlElement* e = element(name);
          return e ? static_cast<int>(std::lround(e->getDoubleAttribute("value", fallback))) : fallback;
        }
        bool flag(const std::string& name, const char* attribute) const {
          const XmlElement* e = element(name);
          return e && e->getIntAttribute(attribute, 0) == 1;
        }
        std::vector<Route> routes(const std::string& name) const {
          std::vector<Route> result;
          const XmlElement* e = element(name);
          if (!e)
            return result;
          for (auto* child : e->getChildWithTagNameIterator("modrouting")) {
            Route route;
            route.source = child->getIntAttribute("source", 0);
            // Before revision 9 there were seven macros: later sources moved up one.
            if (revision_ < 9 && route.source > kSrcMacro1 + 6)
              route.source++;
            route.depth = static_cast<float>(child->getDoubleAttribute("depth", 0.0));
            route.muted = child->getIntAttribute("muted", 0) == 1;
            route.index = child->getIntAttribute("source_index", 0);
            route.scene = child->getIntAttribute("source_scene", 0);
            result.push_back(route);
          }
          return result;
        }
        std::pair<const char*, size_t> table(int scene, int osc) const { return tables_[scene * 3 + osc]; }

      private:
        std::unique_ptr<XmlElement> root_;
        XmlElement* params_ = nullptr;
        std::map<std::string, const XmlElement*> by_name_;
        std::pair<const char*, size_t> tables_[6] = {};
        int revision_ = 0;
    };

    // Filter types as revision 15 and later number them (sst-filters FilterType).
    enum SurgeFilter {
      kFNone, kFLp12, kFLp24, kFLpMoog, kFHp12, kFHp24, kFBp12, kFNotch12, kFCombPos, kFSnh, kFVintageLadder,
      kFObxd2Lp, kFObxd4, kFK35Lp, kFK35Hp, kFDiode, kFWarpLp, kFWarpHp, kFWarpN, kFWarpBp, kFObxd2Hp, kFObxd2N,
      kFObxd2Bp, kFBp24, kFNotch24, kFCombNeg, kFApf, kFWarpAp, kFResLp, kFResHp, kFResN, kFResBp, kFResAp, kFTripole
    };

    // "The Great Filter Remap": before revision 15 some types held several in their subtypes.
    int currentFilterType(int revision, int type, int subtype) {
      if (revision >= 15)
        return type;
      switch (type) {
        case 6: return subtype >= 3 ? kFBp24 : kFBp12;
        case 7: return subtype >= 2 ? kFNotch24 : kFNotch12;
        case 8: return subtype >= 2 ? kFCombNeg : kFCombPos;
        case 11: {
          static const int kKinds[] = { kFObxd2Lp, kFObxd2Bp, kFObxd2Hp, kFObxd2N };
          return kKinds[subtype % 4];
        }
        default: return type; // the rest kept their numbers
      }
    }

    class Converter {
      public:
        Converter(const Reader& reader, std::vector<std::string>* notes) : in_(reader), notes_out_(notes) { }

        bool convert(Patch& out, std::string* error) {
          patch_ = initPatch();
          patch_.chains.clear();
          patch_.lanes.clear();
          patch_.modulators.clear();
          patch_.routings.clear();

          meta();
          int mode = in_.i("scenemode", 0);
          std::vector<int> scenes;
          if (mode == 0)
            scenes.push_back(in_.i("scene_active", 0) == 1 ? 1 : 0);
          else
            scenes = { 0, 1 };
          if (mode == 3)
            note("the channel split between the two scenes (both play on every channel)");

          effectsPlan(scenes);
          for (int scene : scenes)
            buildScene(scene);
          if (patch_.chains.empty()) {
            if (error)
              *error = "nothing in the patch makes a sound here";
            return false;
          }
          if (mode == 1)
            keySplit();
          macros();
          voice(scenes[0]);
          routings();
          finish();
          std::string reason;
          if (!validate(patch_, &reason)) {
            if (error)
              *error = reason;
            return false;
          }
          out = std::move(patch_);
          return true;
        }

      private:
        // ---------------------------------------------------------------- bookkeeping
        void note(const std::string& text) { notes_.insert(text); }
        static std::string prefix(int scene) { return scene == 0 ? "a_" : "b_"; }

        const graph::ParamSpec* spec(const std::string& type, const std::string& param) const {
          const graph::NodeType* node = graph::findNodeType(type);
          if (!node)
            return nullptr;
          for (const graph::ParamSpec& each : node->params)
            if (each.name == param)
              return &each;
          return nullptr;
        }
        // Sets a value, kept inside the parameter's range.
        void set(Module& module, const std::string& param, float value) {
          const graph::ParamSpec* s = spec(module.type, param);
          if (!s || !std::isfinite(value))
            return;
          module.params[param] = clampf(value, s->min, s->max);
        }
        // Sets a value from a Surge parameter, and remembers the pair so the Surge
        // parameter's modulations can become routings to ours.
        using Convert = std::function<float(float)>;
        void bind(Module& module, const std::string& param, const std::string& surge, Convert convert = nullptr) {
          if (!in_.has(surge))
            return;
          float value = in_.f(surge);
          set(module, param, convert ? convert(value) : value);
          bound_.push_back({ surge, module.id, module.type, param, std::move(convert) });
        }

        // ---------------------------------------------------------------- about the patch
        void meta() {
          if (const XmlElement* meta = in_.root()->getChildByName("meta")) {
            patch_.name = meta->getStringAttribute("name", "Imported").toStdString();
            patch_.author = meta->getStringAttribute("author").toStdString();
            comment_ = meta->getStringAttribute("comment").trim().toStdString();
            licence_ = meta->getStringAttribute("license").trim().toStdString();
          }
        }

        // ---------------------------------------------------------------- effects
        // XML numbering: 1-2 A inserts, 3-4 B inserts, 5-6 sends, 7-8 global, then the same
        // again for each chain's third and fourth slots.
        static std::vector<int> insertSlots(int scene) {
          return scene == 0 ? std::vector<int>{ 1, 2, 9, 10 } : std::vector<int>{ 3, 4, 11, 12 };
        }
        bool slotOn(int slot) const {
          int type = in_.i("fx" + std::to_string(slot) + "_type", 0);
          if (type == kFxOff)
            return false;
          int bypass = in_.i("fx_bypass", 0);
          bool send = slot == 5 || slot == 6 || slot == 13 || slot == 14;
          bool global = slot == 7 || slot == 8 || slot == 15 || slot == 16;
          if (bypass == 3 || (bypass >= 1 && send) || (bypass == 2 && global))
            return false;
          return true;
        }
        bool slotEnabled(int slot) const { return ((in_.i("fx_disable", 0) >> (slot - 1)) & 1) == 0; }

        Lane& addLane(const std::string& name) {
          Lane lane;
          lane.id = patch_.newId("lane");
          lane.name = name;
          lane.fader.id = lane.id;
          lane.fader.type = "fx.gain";
          lane.fader.name = name;
          lane.output = kMasterId;
          patch_.lanes.push_back(std::move(lane));
          return patch_.lanes.back();
        }

        void effectsPlan(const std::vector<int>& scenes) {
          // A lane for each scene that has insert effects.
          for (int scene : scenes) {
            std::vector<Module> effects;
            for (int slot : insertSlots(scene))
              addEffect(effects, slot);
            if (effects.empty())
              continue;
            Lane& lane = addLane(scenes.size() > 1 ? (scene == 0 ? "Scene A" : "Scene B") : "Effects");
            lane.effects = std::move(effects);
            scene_lane_[scene] = lane.id;
          }
          // A lane for each send effect that a scene feeds.
          static const int kSends[] = { 5, 6, 13, 14 };
          for (int n = 0; n < 4; ++n) {
            std::vector<Module> effects;
            addEffect(effects, kSends[n]);
            if (effects.empty())
              continue;
            float sent = 0.0f;
            for (int scene : scenes)
              sent = std::max(sent, cubic(in_.f(prefix(scene) + "send_fx_" + std::to_string(n + 1), 0.0f)));
            if (sent < 0.001f)
              continue;
            if (static_cast<int>(patch_.lanes.size()) >= kMaxLanes) {
              note("a send effect (there is no lane left for it)");
              continue;
            }
            Lane& lane = addLane("Send " + std::to_string(n + 1));
            lane.effects = std::move(effects);
            // One level for the send: how much is sent times how much comes back.
            float back = cubic(in_.f("volume_FX" + std::to_string(n + 1), 1.0f));
            lane.fader.params["gain"] = clampf(sent * back, 0.0f, 2.0f);
            send_lane_[n] = lane.id;
          }
          for (int slot : { 7, 8, 15, 16 })
            addEffect(patch_.master.effects, slot);
        }

        // Frequencies: a Surge frequency control is semitones from 440 Hz; ours are MIDI notes.
        static float note69(float semitones) { return 69.0f + semitones; }

        void addEffect(std::vector<Module>& list, int slot) {
          if (!slotOn(slot))
            return;
          std::string p = "fx" + std::to_string(slot) + "_p";
          int type = in_.i("fx" + std::to_string(slot) + "_type", 0);
          auto value = [&](int index, float fallback = 0.0f) { return in_.f(p + std::to_string(index), fallback); };
          auto off = [&](int index) { return in_.flag(p + std::to_string(index), "deactivated"); };
          auto synced = [&](int index) { return in_.flag(p + std::to_string(index), "temposync"); };
          auto make = [&](const char* module_type, const char* name) -> Module& {
            list.push_back(makeModule(patch_, module_type, name));
            list.back().enabled = slotEnabled(slot);
            return list.back();
          };
          // A rate (2^x Hz) onto a frequency control, or a note value when tempo-synced
          // (Surge's 2^0 is a half note at any tempo).
          auto rate = [&](Module& m, int index, int tempo_max) {
            float x = value(index);
            if (synced(index)) {
              set(m, "sync", 1.0f);
              set(m, "tempo", clampf(7.0f + std::round(x), 1.0f, static_cast<float>(tempo_max)));
            } else {
              set(m, "sync", 0.0f);
              set(m, "frequency", x);
            }
          };
          switch (type) {
            case kFxDelay: {
              Module& m = make("fx.delay", "Delay");
              // A time (2^x seconds) is a frequency of 2^-x; synced, 2^0 is a half note.
              auto time = [&](int index, const char* frequency, const char* tempo, const char* sync) {
                float x = value(index, -2.0f);
                if (synced(index)) {
                  set(m, sync, 1.0f);
                  set(m, tempo, clampf(7.0f - std::round(x), 4.0f, 12.0f));
                } else {
                  set(m, sync, 0.0f);
                  set(m, frequency, -x);
                }
              };
              time(0, "frequency", "tempo", "sync");
              time(off(1) ? 0 : 1, "aux_frequency", "aux_tempo", "aux_sync");
              set(m, "style", 1.0f); // stereo: a time for each side
              bind(m, "feedback", p + "2");
              bind(m, "dry_wet", p + "10");
              break;
            }
            case kFxReverb1:
            case kFxReverb2: {
              Module& m = make("fx.reverb", "Reverb");
              bool first = type == kFxReverb1;
              set(m, "delay", surgeSeconds(value(0, -4.0f)));
              // Both store the decay as 2^x seconds, as ours does.
              bind(m, "decay_time", p + (first ? "3" : "2"));
              if (first)
                bind(m, "size", p + "2");
              else
                bind(m, "size", p + "1", [](float v) { return (v + 1.0f) * 0.5f; });
              float damping = first ? value(4, 0.2f) : value(7, 0.5f);
              set(m, "high_shelf_gain", -6.0f * clampf(damping, 0.0f, 1.0f));
              bind(m, "dry_wet", p + "9");
              break;
            }
            case kFxPhaser: {
              Module& m = make("fx.phaser", "Phaser");
              rate(m, 3, 10);
              bind(m, "feedback", p + "1", [](float v) { return std::abs(v); });
              bind(m, "dry_wet", p + "6");
              bind(m, "mod_depth", p + "4", [](float v) { return 48.0f * v; });
              bind(m, "center", p + "0", [](float v) { return 80.0f + 30.0f * v; });
              break;
            }
            case kFxDistortion: {
              Module& m = make("fx.distortion", "Distortion");
              bind(m, "drive", p + "4");
              set(m, "type", static_cast<float>(distortionType(in_.i(p + "11", 0) + 1)));
              break;
            }
            case kFxEq: {
              // Three bells, as in Surge XT.
              Module& m = make("fx.parametric", "EQ");
              for (int band = 0; band < 3; ++band) {
                std::string n = std::to_string(band + 1);
                if (off(band * 3))
                  set(m, "gain_" + n, 0.0f);
                else
                  bind(m, "gain_" + n, p + std::to_string(band * 3));
                bind(m, "freq_" + n, p + std::to_string(band * 3 + 1), note69);
                bind(m, "width_" + n, p + std::to_string(band * 3 + 2));
              }
              bind(m, "gain", p + "9");
              break;
            }
            case kFxConditioner: {
              Module& m = make("fx.conditioner", "Conditioner");
              if (!off(0))
                bind(m, "bass", p + "0");
              if (!off(1))
                bind(m, "treble", p + "1");
              bind(m, "width", p + "2");
              bind(m, "balance", p + "3");
              bind(m, "threshold", p + "4");
              bind(m, "attack", p + "5");
              bind(m, "release", p + "6");
              bind(m, "gain", p + "7");
              break;
            }
            case kFxFreqShift: {
              Module& m = make("fx.shifter", "Frequency Shifter");
              float range = in_.flag(p + "0", "extend_range") ? 100.0f : 10.0f;
              bind(m, "shift", p + "0", [range](float v) { return v * range; });
              bind(m, "right", p + "1");
              set(m, "delay", surgeSeconds(value(2, -8.0f)));
              bind(m, "feedback", p + "3");
              bind(m, "mix", p + "4");
              break;
            }
            case kFxRotary: {
              Module& m = make("fx.rotary", "Rotary Speaker");
              bind(m, "rate", p + "0");
              bind(m, "doppler", p + "1");
              bind(m, "tremolo", p + "2");
              bind(m, "rotor", p + "3");
              bind(m, "drive", p + "4");
              bind(m, "width", p + "6", [](float v) { return dbToGain(v); });
              bind(m, "mix", p + "7");
              break;
            }
            case kFxRingMod: {
              Module& m = make("fx.ringmod", "Ring Modulator");
              bind(m, "frequency", p + "1");
              bind(m, "mix", p + "8");
              if (in_.i(p + "0", 0) != 0 || in_.i(p + "3", 1) > 1)
                note("a Ring Modulator's carrier shape and unison (a single sine is used)");
              break;
            }
            case 16: { // Graphic EQ
              Module& m = make("fx.graphic", "Graphic EQ");
              for (int band = 0; band < 11; ++band) {
                if (off(band))
                  set(m, "band_" + std::to_string(band + 1), 0.0f);
                else
                  bind(m, "band_" + std::to_string(band + 1), p + std::to_string(band));
              }
              bind(m, "gain", p + "11");
              break;
            }
            case 17: { // Resonator
              Module& m = make("fx.resonator", "Resonator");
              for (int band = 0; band < 3; ++band) {
                std::string n = std::to_string(band + 1);
                bind(m, "freq_" + n, p + std::to_string(band * 3), note69);
                bind(m, "res_" + n, p + std::to_string(band * 3 + 1));
                bind(m, "gain_" + n, p + std::to_string(band * 3 + 2));
              }
              set(m, "mode", static_cast<float>(in_.i(p + "9", 1)));
              bind(m, "gain", p + "10");
              bind(m, "mix", p + "11");
              break;
            }
            case 21: { // Combulator
              Module& m = make("fx.combs", "Comb Bank");
              bind(m, "noise", p + "0");
              bind(m, "frequency", p + "1", note69);
              bind(m, "offset_2", p + "2");
              bind(m, "offset_3", p + "3");
              bind(m, "feedback", p + "4");
              if (!off(5))
                bind(m, "tone", p + "5");
              bind(m, "gain_1", p + "6");
              bind(m, "gain_2", p + "7");
              bind(m, "gain_3", p + "8");
              bind(m, "pan_2", p + "9");
              bind(m, "pan_3", p + "10");
              bind(m, "mix", p + "11");
              break;
            }
            case 26: { // Mid-Side Tool
              Module& m = make("fx.midside", "Mid/Side");
              bind(m, "mid", p + "9");
              bind(m, "side", p + "10");
              bind(m, "balance", p + "11");
              note("the Mid-Side Tool's filters (its mid and side levels carry over)");
              break;
            }
            case 25: { // Waveshaper
              Module& m = make("fx.distortion", "Waveshaper");
              set(m, "type", static_cast<float>(distortionType(in_.i(p + "2", 1))));
              bind(m, "drive", p + "4");
              bind(m, "mix", p + "8");
              break;
            }
            case 23: { // Tape: the nearest thing here is the Airwindows tape effect
              Module& m = make("fx.airwindows", "To Tape");
              setAirwindows(m, 42);
              bind(m, "mix", p + "11");
              note("the Tape effect's own controls (an Airwindows tape effect stands in)");
              break;
            }
            case 20: { // Ensemble: a slow, wide chorus stands in
              Module& m = make("fx.chorus", "Ensemble");
              set(m, "sync", 0.0f);
              set(m, "frequency", -1.0f);
              set(m, "voices", 4.0f);
              bind(m, "dry_wet", p + "10");
              note("the Ensemble effect's own controls (a chorus stands in)");
              break;
            }
            case 27: { // Spring Reverb
              Module& m = make("fx.reverb", "Spring Reverb");
              bind(m, "size", p + "0");
              bind(m, "decay_time", p + "1", [](float v) { return -2.0f + 4.0f * v; });
              bind(m, "dry_wet", p + "7");
              note("the Spring Reverb's character (a plain reverb stands in)");
              break;
            }
            case kFxChorus: {
              Module& m = make("fx.chorus", "Chorus");
              rate(m, 1, 10);
              bind(m, "mod_depth", p + "2");
              bind(m, "feedback", p + "3");
              bind(m, "dry_wet", p + "6");
              break;
            }
            case kFxFlanger: {
              Module& m = make("fx.flanger", "Flanger");
              rate(m, 2, 10);
              bind(m, "mod_depth", p + "3");
              bind(m, "feedback", p + "7");
              bind(m, "dry_wet", p + "10", [](float v) { return std::abs(v) * 0.5f; });
              break;
            }
            case kFxAirwindows: {
              int algorithm = in_.i(p + "0", 0);
              const std::vector<graph::AirwindowsInfo>& all = graph::airwindowsAlgorithms();
              if (algorithm < 0 || algorithm >= static_cast<int>(all.size()) || all[static_cast<size_t>(algorithm)].order < 0) {
                note("an Airwindows effect this version does not have");
                break;
              }
              Module& m = make("fx.airwindows", all[static_cast<size_t>(algorithm)].name.c_str());
              setAirwindows(m, algorithm);
              int controls = std::min(static_cast<int>(all[static_cast<size_t>(algorithm)].params.size()), 10);
              for (int c = 0; c < controls; ++c)
                bind(m, "control_" + std::to_string(c + 1), p + std::to_string(c + 1));
              break;
            }
            default: {
              const char* name = type > 0 && type < static_cast<int>(std::size(kFxNames)) ? kFxNames[type] : "an unknown";
              note(std::string("the ") + name + " effect");
              break;
            }
          }
        }

        // Surge's waveshaper and distortion models onto our six.
        static int distortionType(int surge) {
          switch (surge) {
            case 1: return 0; // Soft
            case 2: return 1; // Hard
            case 3: return 0; // Asymmetric
            case 4: return 3; // Sine
            case 5: return 4; // Digital
            default: break;
          }
          if (surge >= 14 && surge <= 16)
            return 2; // the folders
          if (surge >= 27 && surge <= 31)
            return 1; // the fuzzes
          return 0;
        }

        // ---------------------------------------------------------------- a scene
        void buildScene(int scene) {
          std::string s = prefix(scene);
          Chain chain;
          chain.id = patch_.newId("chain");
          chain.name = scene == 0 ? "Scene A" : "Scene B";
          chain.output.id = chain.id;
          chain.output.type = "mix.gain";
          chain.output.name = chain.name;
          chain.envelope = makeAmp(chain.id, chain.name);

          // Which mixer channels sound: soloed ones if any are, else those not muted.
          static const char* const kChannels[] = { "o1", "o2", "o3", "ring12", "ring23", "noise" };
          bool solo = false;
          for (const char* channel : kChannels)
            solo = solo || in_.i(s + "solo_" + channel, 0) == 1;
          auto sounds = [&](const char* channel, bool fallback_muted) {
            if (solo)
              return in_.i(s + "solo_" + channel, 0) == 1;
            return in_.i(s + "mute_" + channel, fallback_muted ? 1 : 0) == 0;
          };

          std::string osc_id[3];
          for (int osc = 0; osc < 3; ++osc) {
            std::string channel = "o" + std::to_string(osc + 1);
            if (!sounds(channel.c_str(), false))
              continue;
            if (static_cast<int>(chain.sources.size()) >= kMaxChainSources)
              break;
            Module module = oscillator(scene, osc);
            if (module.id.empty())
              continue;
            // (Our level's square is the gain; Surge's cube is. A blend's share scales it.)
            auto level = [](float share) {
              return [share](float v) { return std::pow(std::max(0.0f, v), 1.5f) * std::sqrt(share); };
            };
            bind(module, "level", s + "level_" + channel, level(level_share_));
            osc_id[osc] = module.id;
            chain.sources.push_back(std::move(module));
            // A blend of shapes is layered: one source for each.
            for (auto& [extra, share] : extras_) {
              if (static_cast<int>(chain.sources.size()) >= kMaxChainSources) {
                note("part of an oscillator's blend of shapes (the generator is full)");
                break;
              }
              bind(extra, "level", s + "level_" + channel, level(share));
              chain.sources.push_back(std::move(extra));
            }
            extras_.clear();
          }
          // Ring modulation: a copy of the first oscillator with its level driven by the second.
          static const int kPairs[2][2] = { { 0, 1 }, { 1, 2 } };
          for (int ring = 0; ring < 2; ++ring) {
            const char* channel = ring == 0 ? "ring12" : "ring23";
            if (!sounds(channel, true))
              continue;
            int first = kPairs[ring][0], second = kPairs[ring][1];
            if (static_cast<int>(chain.sources.size()) >= kMaxChainSources)
              break;
            Module carrier = oscillator(scene, first);
            extras_.clear();
            // The modulator must exist as a source: an oscillator that is muted in the mixer
            // still feeds the ring modulator, silently.
            if (osc_id[second].empty() && static_cast<int>(chain.sources.size()) + 1 < kMaxChainSources) {
              Module hidden = oscillator(scene, second);
              extras_.clear();
              if (!hidden.id.empty()) {
                set(hidden, "level", 0.0f);
                osc_id[second] = hidden.id;
                chain.sources.push_back(std::move(hidden));
              }
            }
            if (carrier.id.empty() || osc_id[second].empty()) {
              note("ring modulation between two oscillators");
              continue;
            }
            carrier.name = ring == 0 ? "Ring 1x2" : "Ring 2x3";
            bind(carrier, "level", s + "level_" + channel, [](float v) { return std::pow(std::max(0.0f, v), 1.5f); });
            carrier.drives.push_back({ osc_id[second], graph::kDriveLevel, 1.0f });
            chain.sources.push_back(std::move(carrier));
          }
          if (sounds("noise", true) && static_cast<int>(chain.sources.size()) < kMaxChainSources) {
            Module noise = makeModule(patch_, "gen.noise", "Noise");
            bind(noise, "colour", s + "noisecol");
            bind(noise, "level", s + "level_noise", [](float v) { return std::pow(std::max(0.0f, v), 1.5f); });
            chain.sources.push_back(std::move(noise));
          }
          if (chain.sources.empty())
            return;

          // FM between the oscillators: 2 > 1, 3 > 2 > 1, or 2 > 1 < 3.
          int fm = in_.i(s + "fm_switch", 0);
          if (fm > 0) {
            float amount = clampf(dbToGain(in_.f(s + "fm_depth", -24.0f)) * 0.5f, 0.0f, 1.0f);
            auto drive = [&](int target, int source) {
              if (osc_id[target].empty() || osc_id[source].empty())
                return;
              for (Module& module : chain.sources) {
                if (module.id != osc_id[target])
                  continue;
                unsigned targets = graph::driveTargets(module.type);
                int target = (targets & (1u << graph::kDrivePhase)) ? graph::kDrivePhase
                    : (targets & (1u << graph::kDrivePitch)) ? graph::kDrivePitch : -1;
                if (target < 0) {
                  note("FM into an oscillator that cannot take it here");
                  return;
                }
                // Where the phase cannot be driven the pitch is: frequency modulation proper.
                if (static_cast<int>(module.drives.size()) < kMaxModuleDrives)
                  module.drives.push_back({ osc_id[source], target, amount });
              }
            };
            drive(0, 1);
            if (fm == 2)
              drive(1, 2);
            if (fm == 3)
              drive(0, 2);
          }

          filters(scene, chain);

          // The amp envelope is the generator's own.
          chain.envelope.enabled = true;
          envelope(chain.envelope, s + "env1_");
          amp_envelope_[scene] = chain.envelope;

          // Level: scene volume (cubic), the amp's gain and the patch volume, in decibels.
          // Surge XT runs hotter than this engine for the same settings: half is taken off.
          float scene_volume = in_.f(s + "volume", 0.890899f), amp_db = in_.f(s + "vca_level", 0.0f);
          float rest = dbToGain(in_.f("volume", 0.0f)) * 0.5f;
          // (Bound twice, so modulation of either the scene volume or the amp gain carries.)
          bind(chain.output, "gain", s + "vca_level", [=](float v) { return cubic(scene_volume) * dbToGain(v) * rest; });
          bind(chain.output, "gain", s + "volume", [=](float v) { return cubic(v) * dbToGain(amp_db) * rest; });
          bind(chain.output, "pan", s + "pan");
          chain_of_[scene] = chain.id;

          // Where it goes: its own effects lane or the master, and any send lanes it feeds.
          auto lane = scene_lane_.find(scene);
          chain.lanes.push_back(lane == scene_lane_.end() ? std::string(kMasterId) : lane->second);
          for (const auto& [n, id] : send_lane_) {
            if (cubic(in_.f(s + "send_fx_" + std::to_string(n + 1), 0.0f)) >= 0.001f)
              chain.lanes.push_back(id);
          }
          patch_.chains.push_back(std::move(chain));
        }

        // ---------------------------------------------------------------- oscillators
        // Pitch: scene and oscillator octaves and semitones, as whole semitones and a rest.
        void pitch(Module& module, int scene, int osc) {
          std::string s = prefix(scene), o = s + "osc" + std::to_string(osc + 1) + "_";
          float semis = in_.f(o + "pitch", 0.0f) * (in_.flag(o + "pitch", "extend_range") ? 12.0f : 1.0f);
          if (in_.flag(o + "pitch", "absolute"))
            note("an oscillator detuned in Hertz"), semis = 0.0f;
          float total = 12.0f * (in_.i(o + "octave", 0) + in_.i(s + "octave", 0)) + semis + in_.f(s + "pitch", 0.0f);
          float whole = std::round(total);
          set(module, "transpose", whole);
          set(module, "tune", total - whole);
          // Modulating the oscillator's pitch moves its tuning, a semitone each way at most.
          bound_.push_back({ o + "pitch", module.id, module.type, "tune", nullptr });
          bound_.push_back({ s + "pitch", module.id, module.type, "tune", nullptr });
          pitch_ext_[o + "pitch"] = in_.flag(o + "pitch", "extend_range") ? 12.0f : 1.0f;
          pitch_ext_[s + "pitch"] = in_.flag(s + "pitch", "extend_range") ? 12.0f : 1.0f;
          if (in_.i(o + "keytrack", 1) == 0) {
            if (module.type == "gen.wavetable")
              set(module, "midi_track", 0.0f);
            else
              note("an oscillator that ignores the keyboard");
          }
        }

        void unison(Module& module, const std::string& p, int detune_index) {
          set(module, "unison_voices", static_cast<float>(std::max(1, in_.i(p + std::to_string(detune_index + 1), 1))));
          // Surge: up to 100 cents (1200 extended) across the voices.
          std::string detune = p + std::to_string(detune_index);
          float cents = in_.f(detune, 0.1f) * (in_.flag(detune, "extend_range") ? 1200.0f : 100.0f);
          if (module.type == "gen.wavetable") {
            // The wavetable oscillator's detune is quadratic, out of a range in semitones.
            set(module, "detune_range", cents > 200.0f ? std::min(48.0f, cents / 100.0f) : 2.0f);
            float range = cents > 200.0f ? std::min(4800.0f, cents) : 200.0f;
            set(module, "unison_detune", 10.0f * std::sqrt(clampf(cents / range, 0.0f, 1.0f)));
          } else {
            set(module, "unison_detune", cents / 100.0f);
          }
        }

        // A cutoff built into an oscillator (0 to 1 here: 20 Hz to 20 kHz).
        float cut(const std::string& name, float when_off) const {
          if (in_.flag(name, "deactivated") || !in_.has(name))
            return when_off;
          float hertz = 440.0f * std::pow(2.0f, in_.f(name) / 12.0f);
          return clampf(std::log(hertz / 20.0f) / std::log(1000.0f), 0.0f, 1.0f);
        }

        Module oscillator(int scene, int osc) {
          std::string o = prefix(scene) + "osc" + std::to_string(osc + 1) + "_";
          std::string p = o + "param";
          int type = in_.i(o + "type", 0);
          std::string label = "Osc " + std::to_string(osc + 1);
          Module m;
          level_share_ = 1.0f;
          switch (type) {
            case kClassic: {
              m = makeModule(patch_, "gen.analog", label);
              // Shape runs pulse, saw, dual saw from -100% to 100%.
              // In between, the wave is a saw with a second, shifted saw taken off (towards a
              // pulse) or added (towards a dual saw): a saw layered with the pulse or dual saw.
              float shape = in_.f(p + "0", 0.0f), amount = std::min(1.0f, std::abs(shape));
              bool blend = amount > 0.05f && amount < 0.95f;
              auto fill = [&](Module& module, float kind) {
                set(module, "shape", kind);
                bind(module, "width", shape > 0.0f ? p + "2" : p + "1");
                bind(module, "sync", p + "4", [](float v) { return v / 48.0f; });
                unison(module, p, 5);
              };
              float other = shape < 0.0f ? 1.0f : 2.0f;
              fill(m, blend || amount <= 0.05f ? 0.0f : other);
              bind(m, "sub_level", p + "3");
              if (blend) {
                level_share_ = 1.0f - amount;
                Module layer = makeModule(patch_, "gen.analog", label + (shape < 0.0f ? " Pulse" : " Dual"));
                fill(layer, other);
                pitch(layer, scene, osc);
                extras_.push_back({ std::move(layer), amount });
              }
              break;
            }
            case kModern: {
              m = makeModule(patch_, "gen.analog", label);
              // Saw, pulse and a third shape, each at its own level: one source for each in use,
              // the loudest first.
              float mixes[3] = { in_.flag(p + "0", "deactivated") ? 0.0f : std::abs(in_.f(p + "0", 0.5f)),
                                 in_.flag(p + "1", "deactivated") ? 0.0f : std::abs(in_.f(p + "1", 0.0f)),
                                 std::abs(in_.f(p + "2", 0.0f)) };
              static const float kShapes[3] = { 0.0f, 1.0f, 3.0f };
              static const char* const kNames[3] = { " Saw", " Pulse", " Tri" };
              int first = mixes[1] > mixes[0] ? 1 : 0;
              if (mixes[2] > mixes[first])
                first = 2;
              auto fill = [&](Module& module, int which) {
                set(module, "shape", kShapes[which]);
                bind(module, "width", p + "3");
                bind(module, "sync", p + "4", [](float v) { return v / 48.0f; });
                unison(module, p, 5);
              };
              fill(m, first);
              level_share_ = std::max(0.05f, mixes[first]);
              for (int which = 0; which < 3; ++which) {
                if (which == first || mixes[which] < 0.05f)
                  continue;
                Module layer = makeModule(patch_, "gen.analog", label + kNames[which]);
                fill(layer, which);
                pitch(layer, scene, osc);
                extras_.push_back({ std::move(layer), mixes[which] });
              }
              break;
            }
            case kSine: {
              m = makeModule(patch_, "gen.sine", label);
              // Surge's shape 0 is a sine; its shapes 1 to 28 follow our own six.
              int shape = in_.i(p + "0", 0);
              set(m, "shape", static_cast<float>(shape >= 1 && shape <= 28 ? 5 + shape : 0));
              if (shape > 28)
                note("a Sine oscillator shape this version does not have (a plain sine is used)");
              bind(m, "feedback", p + "1", [](float v) { return std::abs(v); });
              set(m, "low_cut", cut(p + "3", 0.0f));
              set(m, "high_cut", cut(p + "4", 1.0f));
              unison(m, p, 5);
              break;
            }
            case kWavetable:
            case kWindow: {
              m = makeModule(patch_, "gen.wavetable", label);
              int frames = wavetable(m, scene, osc);
              if (frames <= 0)
                note("a wavetable that is not stored in the patch (the default wave is used)");
              // Morph sweeps the table: all of our frames.
              bind(m, "wave_frame", p + "0", [](float v) { return 256.0f * clampf(v, 0.0f, 1.0f); });
              if (type == kWavetable) {
                float formant = in_.f(p + "3", 0.0f);
                if (formant > 0.5f) {
                  set(m, "distortion_type", 2.0f); // Formant
                  bind(m, "distortion_amount", p + "3", [](float v) { return 0.5f + clampf(v / 120.0f, 0.0f, 0.5f); });
                }
                else if (std::abs(in_.f(p + "4")) > 0.05f) {
                  // Horizontal skew leans the wave to one side, as our Bend does.
                  set(m, "distortion_type", 4.0f);
                  bind(m, "distortion_amount", p + "4", [](float v) { return 0.5f + 0.5f * clampf(v, -1.0f, 1.0f); });
                }
                if (std::abs(in_.f(p + "1")) > 0.05f || in_.f(p + "2") > 0.05f)
                  note("a Wavetable oscillator's vertical skew and saturation");
              } else {
                note("a Window oscillator's window (its table plays as a plain wavetable)");
              }
              unison(m, p, 5);
              break;
            }
            case kShNoise: {
              // Noise sampled and held at the note's pitch.
              m = makeModule(patch_, "gen.noise", label);
              set(m, "type", 1.0f);
              bind(m, "colour", p + "0");
              break;
            }
            case kAudioIn: {
              m = makeModule(patch_, "gen.input", label);
              bind(m, "gain", p + "1", [](float v) { return dbToGain(v); });
              break;
            }
            case kFm2:
            case kFm3: {
              m = makeModule(patch_, "gen.fm", label);
              bind(m, "m1_amount", p + "0");
              bind(m, "m1_ratio", p + "1");
              bind(m, "m2_amount", p + "2");
              bind(m, "m2_ratio", p + "3");
              if (type == kFm3) {
                bind(m, "m3_amount", p + "4");
                bind(m, "m3_frequency", p + "5", [](float v) { return (v + 60.0f) / 130.0f; });
              }
              bind(m, "feedback", p + "6", [](float v) { return std::abs(v); });
              break;
            }
            case kString: {
              m = makeModule(patch_, "gen.string", label);
              // Exciters: seven bursts, then seven held ones, then the audio input.
              int exciter = in_.i(p + "0", 0);
              set(m, "exciter_type", exciter >= 7 ? 2.0f : 0.0f);
              bind(m, "exciter", p + "1");
              bind(m, "decay", p + "2", [](float v) { return std::abs(v); });
              bind(m, "detune", p + "4", [](float v) { return v * 2.0f; });
              bind(m, "balance", p + "5", [](float v) { return (v + 1.0f) * 0.5f; });
              float stiffness = in_.f(p + "6", 0.0f);
              set(m, "stiffness", std::max(0.0f, stiffness));
              set(m, "damping", clampf(0.35f + std::max(0.0f, -stiffness) * 0.5f, 0.0f, 1.0f));
              break;
            }
            case kTwist: {
              m = makeModule(patch_, "gen.twist", label);
              set(m, "model", static_cast<float>(clampf(static_cast<float>(in_.i(p + "0", 0)), 0.0f, 15.0f)));
              auto half = [](float v) { return (v + 1.0f) * 0.5f; };
              bind(m, "harmonics", p + "1", half);
              bind(m, "timbre", p + "2", half);
              bind(m, "morph", p + "3", half);
              bind(m, "aux_mix", p + "4", half);
              break;
            }
            case kAlias: {
              m = makeModule(patch_, "gen.alias", label);
              // Sine, ramp, pulse, noise, then shapes read from memory.
              static const float kShapes[] = { 3.0f, 0.0f, 1.0f, 4.0f };
              int shape = in_.i(p + "0", 0);
              set(m, "shape", shape >= 0 && shape < 4 ? kShapes[shape] : 0.0f);
              if (shape >= 4)
                note("an Alias oscillator's memory shapes (a saw is used)");
              bind(m, "wrap", p + "1");
              bind(m, "mask", p + "2", [](float v) { return v / 255.0f; });
              bind(m, "threshold", p + "3");
              bind(m, "bitcrush", p + "4", [](float v) { return (8.0f - clampf(v, 1.0f, 8.0f)) / 7.0f; });
              unison(m, p, 5);
              break;
            }
            default: note("an oscillator type this version does not know"); return {};
          }
          pitch(m, scene, osc);
          return m;
        }

        // The table stored in the patch for this oscillator, as our wavetable. Returns how
        // many frames it had (0: none stored).
        int wavetable(Module& module, int scene, int osc) {
          auto [bytes, size] = in_.table(scene, osc);
          if (!bytes || size < 12)
            return 0;
          uint32_t frame_size = 0;
          uint16_t frames = 0, flags = 0;
          std::memcpy(&frame_size, bytes + 4, 4);
          std::memcpy(&frames, bytes + 8, 2);
          std::memcpy(&flags, bytes + 10, 2);
          frame_size = juce::ByteOrder::swapIfBigEndian(frame_size);
          frames = juce::ByteOrder::swapIfBigEndian(frames);
          flags = juce::ByteOrder::swapIfBigEndian(flags);
          bool as_int16 = (flags & 4) != 0;
          size_t sample_bytes = as_int16 ? 2 : 4;
          if (frame_size < 2 || frame_size > 4096 || frames == 0 || 12 + static_cast<size_t>(frame_size) * frames * sample_bytes > size)
            return 0;
          // At most 64 frames, taken evenly, each stretched to our 2048 samples.
          constexpr int kFrame = 2048, kMaxFrames = 64;
          int kept = std::min<int>(frames, kMaxFrames);
          std::vector<float> audio(static_cast<size_t>(kept) * kFrame);
          float scale = as_int16 ? ((flags & 8) ? 1.0f / 16384.0f : 1.0f / 32768.0f) : 1.0f;
          for (int k = 0; k < kept; ++k) {
            int frame = kept > 1 ? static_cast<int>(std::lround(static_cast<double>(k) * (frames - 1) / (kept - 1))) : 0;
            const char* at = bytes + 12 + static_cast<size_t>(frame) * frame_size * sample_bytes;
            auto sample = [&](uint32_t index) {
              index %= frame_size;
              if (as_int16) {
                int16_t value = 0;
                std::memcpy(&value, at + index * 2, 2);
                return static_cast<float>(static_cast<int16_t>(juce::ByteOrder::swapIfBigEndian(static_cast<uint16_t>(value)))) * scale;
              }
              float value = 0.0f;
              std::memcpy(&value, at + index * 4, 4);
              return std::isfinite(value) ? value : 0.0f;
            };
            for (int i = 0; i < kFrame; ++i) {
              double position = static_cast<double>(i) * frame_size / kFrame;
              uint32_t index = static_cast<uint32_t>(position);
              float t = static_cast<float>(position - index);
              audio[static_cast<size_t>(k) * kFrame + static_cast<size_t>(i)] = sample(index) + (sample(index + 1) - sample(index)) * t;
            }
          }
          try {
            Wavetable table(kNumOscillatorWaveFrames);
            WavetableCreator creator(&table);
            creator.initFromAudioFile(audio.data(), static_cast<int>(audio.size()), 88200, WavetableCreator::kWavetableSplice,
                                      FileSource::kWaveBlend);
            module.state = creator.stateToJson();
            module.state["name"] = patch_.name + " " + std::to_string(osc + 1);
          } catch (const std::exception&) {
            return 0;
          }
          return frames;
        }

        // ---------------------------------------------------------------- filters
        void filters(int scene, Chain& chain) {
          std::string s = prefix(scene);
          int config = in_.i(s + "fb_config", 0);
          int shaper = in_.i(s + "ws_type", 0);
          bool second_sounds = false;
          for (int unit = 0; unit < 2; ++unit) {
            std::string f = s + "filter" + std::to_string(unit + 1) + "_";
            int type = currentFilterType(in_.revision(), in_.i(f + "type", 0), in_.i(f + "subtype", 0));
            // The waveshaper sits after the first filter.
            if (unit == 1 && shaper > 0) {
              Module ws = makeModule(patch_, "insert.distortion", "Waveshaper");
              set(ws, "type", static_cast<float>(distortionType(shaper)));
              std::string drive = s + "ws_drive";
              bool extended = in_.flag(drive, "extend_range");
              bind(ws, "drive", drive, [extended](float v) { return v * (extended ? 2.0f : 1.0f); });
              if (shaper > 5)
                note("a waveshaper shape (the nearest of ours is used)");
              chain.inserts.push_back(std::move(ws));
            }
            if (type == kFNone || in_.flag(f + "type", "deactivated"))
              continue;
            const char* model = "filter.analog";
            float style = 0.0f, blend = 0.0f;
            switch (type) {
              case kFLp12: case kFObxd2Lp: break;
              case kFLp24: case kFObxd4: case kFTripole: style = 1.0f; break;
              case kFLpMoog: case kFVintageLadder: model = "filter.ladder"; style = 1.0f; break;
              case kFHp12: case kFObxd2Hp: blend = 2.0f; break;
              case kFHp24: style = 1.0f; blend = 2.0f; break;
              case kFBp12: case kFObxd2Bp: blend = 1.0f; break;
              case kFBp24: style = 1.0f; blend = 1.0f; break;
              case kFNotch12: case kFNotch24: case kFObxd2N: style = 2.0f; blend = 1.0f; break;
              case kFCombPos: case kFCombNeg: model = "filter.comb"; break;
              case kFK35Lp: style = 1.0f; break;
              case kFK35Hp: style = 1.0f; blend = 2.0f; break;
              case kFDiode: model = "filter.diode"; style = 1.0f; break;
              case kFWarpLp: case kFResLp: model = "filter.digital"; style = 1.0f; break;
              case kFWarpHp: case kFResHp: model = "filter.digital"; style = 1.0f; blend = 2.0f; break;
              case kFWarpBp: case kFResBp: model = "filter.digital"; style = 1.0f; blend = 1.0f; break;
              case kFWarpN: case kFResN: model = "filter.digital"; style = 2.0f; blend = 1.0f; break;
              default: note("a filter type with no equivalent (sample & hold, allpass)"); continue;
            }
            if (type >= kFObxd2Lp && type != kFDiode && type != kFBp24 && type != kFNotch24 && type != kFCombNeg)
              note("the character of some filter types (the nearest of ours is used)");
            Module filter = makeModule(patch_, model, "Filter " + std::to_string(unit + 1));
            set(filter, "style", style);
            set(filter, "blend", blend);
            // The second filter's cutoff can be an offset from the first's.
            float offset = unit == 1 && in_.i(s + "f2_cf_is_offset", 0) == 1 ? in_.f(s + "filter1_cutoff", 0.0f) : 0.0f;
            bind(filter, "cutoff", f + "cutoff", [offset](float v) { return 69.0f + v + offset; });
            std::string resonance = unit == 1 && in_.i(s + "f2_link_resonance", 0) == 1 ? s + "filter1_resonance" : f + "resonance";
            bind(filter, "resonance", resonance);
            bind(filter, "keytrack", f + "keytrack");
            // How far the filter envelope moves the cutoff, in semitones.
            if (std::abs(in_.f(f + "envmod", 0.0f)) > 0.01f)
              env_mod_.push_back({ scene, filter.id, in_.f(f + "envmod") });
            bound_.push_back({ f + "envmod", filter.id, filter.type, "cutoff", nullptr, true });
            second_sounds = second_sounds || unit == 1;
            chain.inserts.push_back(std::move(filter));
          }
          // Serial 1-3 and Wide run the filters one after the other, as here.
          if (second_sounds && (config == 3 || config == 4 || config == 5 || config == 6))
            note("the two filters side by side or ring-modulated (they run one after the other)");
          if (std::abs(in_.f(s + "feedback", 0.0f)) > 0.05f && config != 0 && config != 7 && config != 3 && config != 5)
            note("the feedback loop around the filters");
        }

        // ---------------------------------------------------------------- envelopes
        // An ADSR stored as 2^x seconds onto an envelope of ours.
        void envelope(Module& module, const std::string& e) {
          auto time = [](float v) { return envelopeTime(surgeSeconds(v)); };
          bind(module, "attack", e + "attack", time);
          bind(module, "decay", e + "decay", time);
          bind(module, "sustain", e + "sustain");
          bind(module, "release", e + "release", time);
        }

        // ---------------------------------------------------------------- modulators
        // The id of the modulator for a Surge source in a scene, made the first time it is
        // asked for; "" when there is none. `bipolar` says how the source swings.
        std::string source(int id, int scene, bool& bipolar, float& scale) {
          bipolar = false;
          scale = 1.0f;
          switch (id) {
            case kSrcVelocity: return "voice.velocity";
            case kSrcKeytrack: bipolar = true; return "voice.note";
            case kSrcPolyAt:
            case kSrcChannelAt: return "voice.aftertouch";
            case kSrcPitchBend: bipolar = true; return "voice.pitch_wheel";
            case kSrcModWheel: return "voice.mod_wheel";
            case kSrcTimbre: return "voice.slide";
            case kSrcReleaseVelocity: return "voice.lift";
            case kSrcRandomBi: bipolar = true; return "voice.random";
            case kSrcRandomUni: return "voice.random";
            default: break;
          }
          if (id >= kSrcMacro1 && id < kSrcMacro1 + 8) {
            bipolar = macro_bipolar_[id - kSrcMacro1];
            return "macro" + std::to_string(id - kSrcMacro1 + 1);
          }
          std::pair<int, int> key = { scene, id };
          auto made = sources_.find(key);
          if (made != sources_.end()) {
            bipolar = made->second.bipolar;
            scale = made->second.scale;
            return made->second.id;
          }
          Made result;
          std::string s = prefix(scene), which = scene == 0 ? "A" : "B";
          bool both = chain_of_.size() > 1;
          if (id == kSrcAmpEg || id == kSrcFilterEg) {
            Module module = makeModule(patch_, "mod.envelope",
                                       std::string(id == kSrcAmpEg ? "Amp Env" : "Filter Env") + (both ? " " + which : ""));
            envelope(module, s + (id == kSrcAmpEg ? "env1_" : "env2_"));
            result.id = module.id;
            patch_.modulators.push_back(std::move(module));
          } else if (id >= kSrcVoiceLfo1 && id < kSrcVoiceLfo1 + 12) {
            int index = id - kSrcVoiceLfo1;
            result = lfo(scene, index);
          }
          sources_[key] = result;
          bipolar = result.bipolar;
          scale = result.scale;
          return result.id;
        }

        struct Made {
            std::string id;
            bool bipolar = false;
            float scale = 1.0f;
        };

        Made lfo(int scene, int index) {
          Made result;
          std::string l = prefix(scene) + "lfo" + std::to_string(index) + "_";
          int shape = in_.i(l + "shape", 0);
          bool voice = index < 6;
          std::string name = std::string(voice ? "LFO " : "S-LFO ") + std::to_string(index % 6 + 1) +
              (chain_of_.size() > 1 ? (scene == 0 ? " A" : " B") : "");
          result.bipolar = in_.i(l + "unipolar", 0) == 0;
          result.scale = in_.f(l + "magnitude", 1.0f);
          float rate = in_.f(l + "rate", 0.0f);
          bool synced = in_.flag(l + "rate", "temposync");
          bool frozen = in_.flag(l + "rate", "deactivated");

          if (shape == kLfoFormula) {
            note("a formula modulator");
            return {};
          }
          if (shape == kLfoEnvelope) {
            // Delay, attack, hold, decay, sustain, release.
            Module module = makeModule(patch_, "mod.envelope", name);
            auto time = [](float v) { return envelopeTime(surgeSeconds(v)); };
            bind(module, "delay", l + "delay", time);
            bind(module, "attack", l + "attack", time);
            bind(module, "hold", l + "hold", time);
            bind(module, "decay", l + "decay", time);
            bind(module, "sustain", l + "sustain");
            bind(module, "release", l + "release", time);
            result.id = module.id;
            result.bipolar = false;
            patch_.modulators.push_back(std::move(module));
            return result;
          }
          if (shape == kLfoNoise || shape == kLfoSnh) {
            Module module = makeModule(patch_, voice ? "mod.random" : "mod.random.global", name);
            set(module, "style", shape == kLfoSnh ? 1.0f : 0.0f);
            timing(module, rate, synced, frozen, 0.0f);
            result.id = module.id;
            patch_.modulators.push_back(std::move(module));
            return result;
          }

          Module module = makeModule(patch_, voice ? "mod.lfo" : "mod.lfo.global", name);
          LineGenerator line;
          float cycles = 0.0f; // how many of Surge's cycles one pass of our shape covers (log2)
          bool one_shot = false;
          switch (shape) {
            case kLfoSine: line.initSin(); break;
            case kLfoTri: line.initTriangle(); break;
            case kLfoSquare: line.initSquare(); break;
            case kLfoRamp: line.initSawDown(); break;
            case kLfoStepSeq: cycles = steps(line, scene, index); break;
            case kLfoMseg: cycles = mseg(line, scene, index, one_shot); break;
            default: line.initTriangle(); break;
          }
          module.state = line.stateToJson();
          timing(module, rate, synced, frozen, cycles);
          if (!synced && !frozen)
            bound_.push_back({ l + "rate", module.id, module.type, "frequency", nullptr });
          bind(module, "phase", l + "phase", [](float v) { return clampf(v, 0.0f, 1.0f); });
          // Keytrigger restarts with the note; freerun follows the song.
          int trigger = in_.i(l + "trigmode", 1);
          set(module, "sync_type", one_shot ? 2.0f : trigger == 0 ? 1.0f : 0.0f);
          set(module, "delay_time", surgeSeconds(in_.f(l + "delay", -8.0f)));
          set(module, "fade_time", surgeSeconds(in_.f(l + "attack", -8.0f)));
          result.id = module.id;
          patch_.modulators.push_back(std::move(module));
          return result;
        }

        // Rate: 2^x Hz, or a note value when tempo-synced (2^0 is a half note). `cycles` is
        // log2 of how many Surge cycles our shape spans.
        void timing(Module& module, float rate, bool synced, bool frozen, float cycles) {
          if (frozen) {
            set(module, "sync", 1.0f);
            set(module, "tempo", 0.0f);
          } else if (synced) {
            set(module, "sync", 1.0f);
            set(module, "tempo", clampf(7.0f + std::round(rate - cycles), 1.0f, 12.0f));
          } else {
            set(module, "sync", 0.0f);
            set(module, "frequency", rate - cycles);
          }
        }

        const XmlElement* stored(const char* group, const char* item, int scene, int index) const {
          const XmlElement* parent = in_.root()->getChildByName(group);
          if (!parent)
            return nullptr;
          for (auto* child : parent->getChildWithTagNameIterator(item))
            if (child->getIntAttribute("scene", 0) == scene && child->getIntAttribute("i", -1) == index)
              return child;
          return nullptr;
        }

        // A step sequencer as a stepped shape: one pass plays its looped steps.
        float steps(LineGenerator& line, int scene, int index) {
          const XmlElement* sequence = stored("stepsequences", "sequence", scene, index);
          int first = 0, last = 15;
          float values[16] = {};
          if (sequence) {
            first = juce::jlimit(0, 15, sequence->getIntAttribute("loop_start", 0));
            last = juce::jlimit(first, 15, sequence->getIntAttribute("loop_end", 15));
            for (int i = 0; i < 16; ++i)
              values[i] = static_cast<float>(sequence->getDoubleAttribute("s" + String(i), 0.0));
          }
          int count = last - first + 1;
          line.setNumPoints(count * 2);
          for (int i = 0; i < count; ++i) {
            float y = 1.0f - (clampf(values[first + i], -1.0f, 1.0f) + 1.0f) * 0.5f;
            line.setPoint(i * 2, { static_cast<float>(i) / count, y });
            line.setPoint(i * 2 + 1, { static_cast<float>(i + 1) / count, y });
            line.setPower(i * 2, 0.0f);
            line.setPower(i * 2 + 1, 0.0f);
          }
          line.setName("Steps");
          line.setSmooth(false);
          line.render();
          return std::log2(static_cast<float>(count));
        }

        // One MSEG segment at `frac` of its way, after Surge XT's MSEGModulationHelper.cpp
        // (GPL-3.0-or-later): straight or bent lines, S-curves, Beziers through a point,
        // holds and bumps. Its wave, stair and random segments are read as straight lines.
        static float segmentValue(int type, float frac, float v0, float v1, float cpv, float cpduration, bool& plain) {
          auto bent = [cpv](float f) {
            if (std::abs(cpv) < 1e-3f)
              return f;
            float k = -cpv * 15.0f;
            return (std::exp(k * f) - 1.0f) / (std::exp(k) - 1.0f);
          };
          plain = false;
          switch (type) {
            case 9: return v0; // hold
            case 1: // linear, bent by its control value
              plain = std::abs(cpv) < 1e-3f;
              return v0 + (v1 - v0) * bent(frac);
            case 3: { // S-curve: the bend, then its mirror
              float half = frac > 0.5f ? 1.0f - (frac - 0.5f) * 2.0f : frac * 2.0f;
              float curved = bent(half) * 0.5f;
              return v0 + (v1 - v0) * (frac > 0.5f ? 1.0f - curved : curved);
            }
            case 2: { // a quadratic Bezier through (cpduration, cpv)
              float cpt = cpduration;
              if (std::abs(cpt - 0.5f) < 1e-5f)
                cpt += 1e-4f;
              float px1 = 0.5f + 2.0f * (cpt - 0.5f), py1 = (v0 + v1) * 0.5f + 2.0f * (cpv - (v0 + v1) * 0.5f);
              float a = 1.0f - 2.0f * px1, b = 2.0f * px1, disc = b * b + 4.0f * a * frac;
              if (a == 0.0f || disc < 0.0f)
                return v0 + (v1 - v0) * frac;
              float t = clampf((-b + std::sqrt(disc)) / (2.0f * a), 0.0f, 1.0f);
              return (1.0f - t) * (1.0f - t) * v0 + 2.0f * (1.0f - t) * t * py1 + t * t * v1;
            }
            case 12: { // a bump on a straight line
              float g = std::exp(-82.5f * (frac - 0.5f) * (frac - 0.5f));
              return v0 + (v1 - v0) * frac + (cpv - (v0 + v1) * 0.5f) * g;
            }
            default:
              plain = true;
              return v0 + (v1 - v0) * frac;
          }
        }

        // An MSEG as a drawn shape: each segment's own curve, sampled into short lines.
        float mseg(LineGenerator& line, int scene, int index, bool& one_shot) {
          const XmlElement* stored_mseg = stored("msegs", "mseg", scene, index);
          const XmlElement* segments = stored_mseg ? stored_mseg->getChildByName("segments") : nullptr;
          struct Segment {
              float duration, v0, v1, cpv, cpduration;
              int type;
          };
          std::vector<Segment> all;
          float total = 0.0f;
          bool unusual = false;
          if (segments) {
            for (auto* segment : segments->getChildWithTagNameIterator("segment")) {
              Segment each;
              each.duration = std::max(0.0f, static_cast<float>(segment->getDoubleAttribute("duration", 0.0)));
              each.v0 = static_cast<float>(segment->getDoubleAttribute("v0", 0.0));
              each.v1 = static_cast<float>(segment->getDoubleAttribute("nv1", each.v0));
              each.cpv = static_cast<float>(segment->getDoubleAttribute("cpv", 0.0));
              each.cpduration = static_cast<float>(segment->getDoubleAttribute("cpduration", 0.5));
              each.type = segment->getIntAttribute("type", 1);
              unusual = unusual || (each.type >= 4 && each.type <= 8) || each.type == 10 || each.type == 13;
              total += each.duration;
              all.push_back(each);
            }
          }
          // (Old patches store only where each segment starts: the next one's start ends it.)
          for (size_t i = 0; i + 1 < all.size(); ++i)
            if (!segments->getChildElement(static_cast<int>(i))->hasAttribute("nv1"))
              all[i].v1 = all[i + 1].v0;
          if (all.empty() || total <= 0.0f) {
            line.initTriangle();
            note("an MSEG modulator with no shape stored");
            return 0.0f;
          }
          // Loop mode 1 is a one-shot.
          one_shot = stored_mseg->getIntAttribute("loopMode", 2) == 1;
          // Curved segments get up to eight short lines each, within the shape's 100 points.
          int budget = LineGenerator::kMaxPoints - 2 - static_cast<int>(all.size()) * 2;
          int pieces = juce::jlimit(1, 8, budget / std::max(1, static_cast<int>(all.size())) + 1);
          std::vector<std::pair<float, float>> points; // time (0 to 1), value
          float at = 0.0f;
          for (const Segment& each : all) {
            if (static_cast<int>(points.size()) >= LineGenerator::kMaxPoints - pieces - 2)
              break;
            bool plain = false;
            float cpduration = each.duration > 0.0f ? clampf(each.cpduration, 0.0f, 1.0f) : 0.5f;
            segmentValue(each.type, 0.0f, each.v0, each.v1, each.cpv, cpduration, plain);
            int steps = plain || each.type == 9 ? 1 : pieces;
            for (int step = 0; step < steps; ++step) {
              float frac = static_cast<float>(step) / steps;
              points.push_back({ (at + each.duration * frac) / total,
                                 segmentValue(each.type, frac, each.v0, each.v1, each.cpv, cpduration, plain) });
            }
            at += each.duration;
            // The end of a hold, and of every segment, at its own final value.
            points.push_back({ at / total, each.type == 9 ? each.v0 : each.v1 });
          }
          line.setNumPoints(static_cast<int>(points.size()));
          for (size_t i = 0; i < points.size(); ++i) {
            line.setPoint(static_cast<int>(i), { clampf(points[i].first, 0.0f, 1.0f),
                                                 1.0f - (clampf(points[i].second, -1.0f, 1.0f) + 1.0f) * 0.5f });
            line.setPower(static_cast<int>(i), 0.0f);
          }
          line.setName("MSEG");
          line.setSmooth(false);
          line.render();
          if (unusual)
            note("an MSEG's wave, stair and random segments (straight lines are used)");
          return std::log2(total);
        }

        // A key split: scene A below the split key, scene B from it up. Each generator is muted
        // on the other side by the note itself, through a routing with a step for its curve.
        void keySplit() {
          float split = clampf(static_cast<float>(in_.i("splitkey", 60)) / 127.0f, 0.02f, 0.98f);
          for (int scene = 0; scene < 2; ++scene) {
            auto chain = chain_of_.find(scene);
            if (chain == chain_of_.end())
              continue;
            Routing routing;
            routing.id = patch_.newId("r");
            routing.source = "voice.note";
            routing.target = chain->second + ".mute";
            routing.amount = 1.0f;
            // (A curve's y runs down: 0 is full.) Scene A is muted from the split up.
            float below = scene == 0 ? 1.0f : 0.0f, above = 1.0f - below;
            LineGenerator line;
            line.setNumPoints(4);
            line.setPoint(0, { 0.0f, below });
            line.setPoint(1, { split, below });
            line.setPoint(2, { split, above });
            line.setPoint(3, { 1.0f, above });
            for (int i = 0; i < 4; ++i)
              line.setPower(i, 0.0f);
            line.setSmooth(false);
            line.setName("Split");
            line.render();
            routing.map = line.stateToJson();
            patch_.routings.push_back(std::move(routing));
          }
        }

        void macros() {
          const XmlElement* controllers = in_.root()->getChildByName("customcontroller");
          if (!controllers)
            return;
          for (auto* entry : controllers->getChildWithTagNameIterator("entry")) {
            int index = entry->getIntAttribute("i", -1);
            if (index < 0 || index >= 8)
              continue;
            macro_bipolar_[index] = entry->getIntAttribute("bipolar", 0) == 1;
            String label = entry->getStringAttribute("label").trim();
            if (label.isNotEmpty() && label != "-")
              patch_.macros[static_cast<size_t>(index)].name = label.toStdString();
            patch_.macros[static_cast<size_t>(index)].params["value"] =
                clampf(static_cast<float>(entry->getDoubleAttribute("v", 0.0)), 0.0f, 1.0f);
          }
        }

        void voice(int scene) {
          std::string s = prefix(scene);
          int mode = in_.i(s + "polymode", 0);
          patch_.voice.polyphony = mode == 0 || mode == 5 ? juce::jlimit(1, 32, in_.i("polylimit", 16)) : 1;
          patch_.voice.legato = mode == 2 || mode == 3 || mode == 4;
          float glide = in_.f(s + "portamento", -8.0f);
          patch_.voice.pitch.params["portamento_time"] = glide <= -7.99f ? -10.0f : clampf(glide, -10.0f, 4.0f);
          patch_.voice.pitch.params["pitch_bend_range"] = static_cast<float>(juce::jlimit(0, 48, in_.i(s + "pbrange_up", 2)));
          // Velocity sensitivity is how far a soft note is turned down, in decibels.
          patch_.voice.velocity_track = clampf(1.0f - dbToGain(in_.f(s + "vca_velsense", -24.0f)), 0.0f, 1.0f);
          if (mode == 5)
            note("latch mode");
        }

        // ---------------------------------------------------------------- routings
        struct Bound {
            std::string surge; // the Surge parameter
            std::string module; // our module's id
            std::string type; // its type
            std::string param;
            Convert convert;
            bool only_routes = false; // (a parameter with no value of ours, such as env amount)
        };

        // Returns the routing's id ("" when none was made).
        std::string addRouting(const std::string& from, const std::string& target, float amount, bool bipolar, bool bypass,
                               bool keep_zero = false) {
          if (from.empty() || (std::abs(amount) < 1e-5f && !keep_zero))
            return {};
          Routing routing;
          routing.id = patch_.newId("r");
          routing.source = from;
          routing.target = target;
          routing.amount = clampf(amount, -1.0f, 1.0f);
          routing.bipolar = bipolar;
          routing.bypass = bypass;
          std::string id = routing.id;
          patch_.routings.push_back(std::move(routing));
          return id;
        }

        void routings() {
          // The filter envelope into each cutoff: semitones out of the cutoff's range.
          for (const EnvMod& mod : env_mod_) {
            bool bipolar = false;
            float scale = 1.0f;
            std::string from = source(kSrcFilterEg, mod.scene, bipolar, scale);
            addRouting(from, mod.filter + ".cutoff", mod.semitones / 128.0f, false, false);
          }
          std::set<std::string> lost;
          // LFOs whose depth is itself modulated (the mod wheel bringing in vibrato): they are
          // made first, so their routings are kept even at a depth of zero.
          for (int scene = 0; scene < 2; ++scene) {
            if (chain_of_.count(scene) == 0)
              continue;
            for (int index = 0; index < 12; ++index) {
              std::string name = prefix(scene) + "lfo" + std::to_string(index) + "_magnitude";
              if (in_.routes(name).empty())
                continue;
              bool bipolar = false;
              float scale = 1.0f;
              std::string id = source(kSrcVoiceLfo1 + index, scene, bipolar, scale);
              if (!id.empty())
                magnitude_moved_[id] = { scene, name };
            }
          }
          // (Making a modulator adds pairs of its own: the list is walked by position, over a
          // copy of each entry, and those new pairs are picked up too.)
          for (size_t at = 0; at < bound_.size(); ++at) {
            const Bound bound = bound_[at];
            // (An effect or oscillator that was made and then not used leaves its pairs behind.)
            if (bound.only_routes || bound.module.empty() || !patch_.findModule(bound.module))
              continue;
            const graph::ParamSpec* s = spec(bound.type, bound.param);
            if (!s || s->max <= s->min)
              continue;
            int own_scene = bound.surge.rfind("b_", 0) == 0 ? 1 : 0;
            bool scene_param = bound.surge.rfind("a_", 0) == 0 || bound.surge.rfind("b_", 0) == 0;
            float base = in_.f(bound.surge);
            for (const Route& route : in_.routes(bound.surge)) {
              bool bipolar = false;
              float scale = 1.0f;
              int scene = scene_param ? own_scene : route.scene;
              if (chain_of_.count(scene) == 0)
                continue;
              std::string from = source(route.source, scene, bipolar, scale);
              if (from.empty()) {
                lost.insert(bound.surge);
                continue;
              }
              float depth = route.depth * scale;
              // The change our value sees for that swing in Surge's.
              float moved;
              std::string param = bound.param;
              float range = s->max - s->min;
              if (bound.param == "tune" && pitch_ext_.count(bound.surge)) {
                moved = depth * pitch_ext_.at(bound.surge);
                // Past a semitone the tuning cannot follow: the transpose is moved instead.
                if (std::abs(moved) * (bipolar ? 1.0f : 0.5f) > 1.0f) {
                  param = "transpose";
                  range = 96.0f;
                }
              }
              else if (bound.convert)
                moved = bound.convert(base + depth) - bound.convert(base);
              else
                moved = depth;
              float amount = moved / range;
              // A bipolar source swings half the amount each way; the keyboard is in octaves.
              if (route.source == kSrcKeytrack)
                amount *= 127.0f / 12.0f;
              else if (bipolar)
                amount *= 2.0f;
              std::string made = addRouting(from, bound.module + "." + param, amount, bipolar, route.muted,
                                            magnitude_moved_.count(from) > 0);
              // What this routing would be at an LFO depth of 1, for depth modulation below.
              if (!made.empty() && std::abs(scale) > 1e-6f)
                lfo_routings_[from].push_back({ made, amount / scale });
              else if (!made.empty() && magnitude_moved_.count(from) > 0) {
                float unit_moved = bound.convert ? bound.convert(base + route.depth) - bound.convert(base) : route.depth;
                lfo_routings_[from].push_back({ made, unit_moved / range * (bipolar ? 2.0f : 1.0f) });
              }
            }
          }
          // Depth modulation: each routing from that LFO has its amount moved in proportion.
          for (const auto& [lfo_id, where] : magnitude_moved_) {
            for (const Route& route : in_.routes(where.second)) {
              bool bipolar = false;
              float scale = 1.0f;
              std::string from = source(route.source, where.first, bipolar, scale);
              if (from.empty() || from == lfo_id) {
                lost.insert(where.second);
                continue;
              }
              // (A routing's amount runs -1 to 1: a range of 2.)
              for (const auto& [routing_id, unit] : lfo_routings_[lfo_id])
                addRouting(from, routing_id + ".amount", unit * route.depth * scale * (bipolar ? 1.0f : 0.5f), bipolar, route.muted);
            }
          }
          if (!lost.empty())
            note("modulation from sources with no equivalent here");
          // Modulation of Surge parameters nothing of ours stands for.
          int unbound = 0;
          std::set<std::string> known;
          for (const Bound& bound : bound_)
            known.insert(bound.surge);
          for (const auto& [lfo_id, where] : magnitude_moved_)
            known.insert(where.second);
          if (const XmlElement* parameters = in_.root()->getChildByName("parameters")) {
            for (auto* element : parameters->getChildIterator()) {
              if (element->getChildByName("modrouting") && known.count(element->getTagName().toStdString()) == 0)
                ++unbound;
            }
          }
          if (unbound > 0)
            note("modulation of " + std::to_string(unbound) + " control" + (unbound == 1 ? "" : "s") + " with no equivalent here");
        }

        void finish() {
          std::string text = comment_;
          auto add = [&text](const std::string& line) { text += (text.empty() ? "" : "\n") + line; };
          add("Converted from a Surge XT patch.");
          if (!licence_.empty())
            add("Licence: " + licence_);
          if (!notes_.empty()) {
            std::string list;
            for (const std::string& each : notes_)
              list += (list.empty() ? "" : "; ") + each;
            add("Not carried over: " + list + ".");
          }
          patch_.comments = cleanText(text);
          patch_.name = cleanText(patch_.name);
          patch_.author = cleanText(patch_.author);
          for (Module& macro : patch_.macros)
            macro.name = cleanText(macro.name);
          // Tables are named after the patch.
          for (Chain& chain : patch_.chains)
            for (Module& module : chain.sources)
              if (module.state.is_object() && module.state.count("name") > 0 && module.state["name"].is_string())
                module.state["name"] = cleanText(module.state["name"].get<std::string>());
          if (notes_out_)
            notes_out_->assign(notes_.begin(), notes_.end());
        }

        struct EnvMod {
            int scene;
            std::string filter;
            float semitones;
        };

        const Reader& in_;
        std::vector<std::string>* notes_out_;
        Patch patch_;
        std::set<std::string> notes_;
        std::string comment_, licence_;
        std::vector<Bound> bound_;
        std::vector<EnvMod> env_mod_;
        std::map<int, std::string> scene_lane_, send_lane_, chain_of_;
        std::map<int, Module> amp_envelope_;
        std::map<std::pair<int, int>, Made> sources_;
        float level_share_ = 1.0f; // the last oscillator's share of its mixer level (a blend's first layer)
        std::vector<std::pair<Module, float>> extras_; // and its further layers, with theirs
        std::map<std::string, float> pitch_ext_; // pitch parameters and their range multiplier
        std::map<std::string, std::pair<int, std::string>> magnitude_moved_; // LFO id: scene, its depth parameter
        std::map<std::string, std::vector<std::pair<std::string, float>>> lfo_routings_; // LFO id: routing, amount per unit depth
        bool macro_bipolar_[8] = {};
    };

    constexpr int kSurgeImporterVersion = 1;

    bool needsSurgeConversion(const File& source, const File& target) {
      if (!target.existsAsFile())
        return true;
      try {
        json existing = json::parse(target.loadFileAsString().toStdString());
        auto marker = existing.find("imported");
        if (marker == existing.end() || !marker->is_object())
          return false; // saved by the person since: their edits are kept
        if (marker->value("version", 0) < kSurgeImporterVersion)
          return true;
      } catch (const std::exception&) {
        return false;
      }
      return target.getLastModificationTime() < source.getLastModificationTime();
    }
  } // namespace

  bool importSurgePatch(const void* data, size_t size, Patch& patch, std::vector<std::string>* notes, std::string* error) {
    Reader reader;
    if (!data || !reader.open(data, size, error))
      return false;
    try {
      Converter converter(reader, notes);
      return converter.convert(patch, error);
    } catch (const std::exception& e) {
      if (error)
        *error = e.what();
      return false;
    }
  }

  File defaultSurgeFolder() {
#if JUCE_MAC
    return File("/Library/Application Support/Surge XT");
#elif JUCE_WINDOWS
    return File::getSpecialLocation(File::commonApplicationDataDirectory).getChildFile("Surge XT");
#else
    return File("/usr/share/surge-xt");
#endif
  }

  VitalImportSummary importSurgeFolder(const File& source, const File& destination,
                                       const std::function<bool(int, int)>& progress, bool replace_all) {
    VitalImportSummary summary;
    Array<File> files = source.findChildFiles(File::findFiles, true, "*.fxp");
    files.sort();
    int done = 0;
    for (const File& file : files) {
      if (progress && !progress(done, files.size()))
        break;
      ++done;
      String relative = file.getRelativePathFrom(source);
      File target = destination.getChildFile(relative).withFileExtension(".modulith");
      if (!replace_all && !needsSurgeConversion(file, target)) {
        summary.skipped++;
        continue;
      }
      std::string error;
      Patch patch;
      juce::MemoryBlock bytes;
      if (!file.loadFileAsData(bytes))
        error = "could not read the file";
      else if (importSurgePatch(bytes.getData(), bytes.getSize(), patch, nullptr, &error)) {
        // Nothing a single patch holds may stop the rest (or the host): anything thrown
        // while writing it out is that patch's failure.
        try {
          patch.name = cleanText(file.getFileNameWithoutExtension().toStdString());
          target.getParentDirectory().createDirectory();
          json data_out = toJson(patch);
          data_out["imported"] = { { "from", "surge-xt" }, { "version", kSurgeImporterVersion } };
          if (target.replaceWithText(data_out.dump(2) + "\n")) {
            summary.converted++;
            continue;
          }
          error = "could not write " + target.getFullPathName().toStdString();
        } catch (const std::exception& e) {
          error = e.what();
        }
      }
      summary.failures.push_back(relative.toStdString() + ": " + error);
    }
    if (progress)
      progress(done, files.size());
    return summary;
  }
} // namespace modulith::patch
