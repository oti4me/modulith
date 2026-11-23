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

// Engine v2 patch model (docs/07-engine-v2.md, E4): the message-thread source of truth for a
// patch's structure and values, and its JSON format (format 3).
//
// A patch is a column of generator chains (sources → inserts → output fader → lanes), effect
// lanes (effects → fader → another lane or the master), the master chain, modulators,
// 16 macros, modulation routings and automation slots. Every module, including the ones a
// new patch starts with, is an ordinary instance with a stable id.

#pragma once

#include "json/json.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace modulith::patch {
  using json = nlohmann::json;

  constexpr int kFormatVersion = 3;
  // Effect lanes a patch can have (the editor shows them as tabs).
  constexpr int kMaxLanes = 5;
  constexpr int kNumMacros = 16;
  constexpr int kNumAutomationSlots = 128;
  constexpr int kMaxChainSources = 8;

  // Fixed module ids.
  inline constexpr const char* kVoiceId = "voice";
  inline constexpr const char* kMasterId = "master";
  // Routing source names for voice values (no module behind them).
  // "voice.velocity", "voice.note", "voice.lift", "voice.aftertouch", "voice.slide",
  // "voice.mod_wheel", "voice.pitch_wheel", "voice.random", "voice.note_in_octave".
  inline constexpr const char* kVoiceSourcePrefix = "voice.";

  // Another generator driving this one: its phase (classic FM), its pitch (exponential FM)
  // or its level (ring modulation).
  struct Drive {
      std::string source; // a generator's module id
      int target = 0; // graph::DriveTarget
      float amount = 0.5f; // 0..1
      bool operator==(const Drive& other) const {
        return source == other.source && target == other.target && amount == other.amount;
      }
  };
  constexpr int kMaxModuleDrives = 4;

  struct Module {
      std::string id;
      std::string type; // a NodeType id, e.g. "gen.wavetable"
      std::string name; // display name
      bool enabled = true;
      // Values that differ from the type's defaults (missing = default), in parameter units.
      std::map<std::string, float> params;
      // Type-specific state: wavetable, sample or LFO shape. Null when the type has none or it
      // is at its default.
      json state;
      // Generators: FM/RM sources by module id ("" = none).
      std::string fm_a;
      std::string fm_b;
      std::string fm_sample;
      // Generators: the other generators driving this one (at most kMaxModuleDrives).
      std::vector<Drive> drives;
  };

  struct Chain {
      std::string id; // also the id of its output fader module
      std::string name;
      std::vector<Module> sources;
      std::vector<Module> inserts;
      Module output; // type "mix.gain"
      // Its own amp envelope, after the inserts and before the output: type "mix.amp", id
      // ampId(chain id). Disabled (the default) it is not in the signal path.
      Module envelope;
      std::vector<std::string> lanes; // lane ids (or "master") the chain sends to
      // Chains whose sources (summed, before their inserts) also feed this chain: one
      // source through two parallel filter paths without running it twice.
      std::vector<std::string> inputs;
  };

  struct Lane {
      std::string id; // also the id of its fader module
      std::string name;
      std::vector<Module> effects;
      Module fader; // type "fx.gain"
      std::string output = kMasterId; // a lane id or "master"
  };

  struct Master {
      std::vector<Module> effects;
      Module fader; // type "fx.gain", id "master"
  };

  // ---- The note sequencer (the Sequencer page's note lane) ----
  constexpr int kSequenceSteps = 16;
  constexpr int kSequenceRows = 13; // notes of the scale a step can hold, from the root up
  struct SequenceStep {
      unsigned notes = 1; // a bit per row: bit 0 is the root, bit 1 the next note of the scale...
      int octave = 0; // -2 .. 2
      float velocity = 0.8f; // 0 .. 1
      float gate = 0.5f; // its length in steps; over 1 ties into the next
      int repeat = 1; // 1 .. 4 hits in the step
      float chance = 1.0f; // 0 .. 1
      bool operator==(const SequenceStep&) const = default;
  };
  // The rows under the notes, which may each have a length of their own.
  enum SequenceRow { kSequenceOctave, kSequenceVelocity, kSequenceGate, kSequenceRepeat, kSequenceChance, kNumSequenceRows };
  constexpr int kSequencePatterns = 4;
  struct SequencePattern {
      int length = 16; // steps played, 1 .. kSequenceSteps
      // A row's own length (it goes round on its own against the notes); 0 follows `length`.
      std::array<int, kNumSequenceRows> row_length = {};
      std::array<SequenceStep, kSequenceSteps> steps;
      bool operator==(const SequencePattern&) const = default;
  };
  struct Sequencer {
      bool enabled = false;
      int mode = 0; // 0 the step pattern, 1 an arpeggiator on the keys held
      int rate = 2; // as a lane's rate (graph::sequenceRateBeats): 2 is 1/16
      int direction = 0; // 0 forward, 1 backward, 2 pendulum, 3 random
      int keys = 0; // 0 transpose (the key held is the root), 1 fixed, 2 latch
      int root = 60; // the root when keys is fixed, and the name the rows are shown by
      int scale = 1; // an index into sequenceScales()
      float swing = 0.0f; // 0 .. 1: how late the off-beat steps are
      float gate = 1.0f; // scales every step's gate, 0.1 .. 2
      int arp_style = 0; // 0 up, 1 down, 2 up and down, 3 random, 4 as played, 5 chord
      int arp_octaves = 1; // 1 .. 4
      int pattern = 0; // which of the patterns plays (and is edited)
      std::array<SequencePattern, kSequencePatterns> patterns;

      SequencePattern& current() { return patterns[static_cast<size_t>(pattern < 0 || pattern >= kSequencePatterns ? 0 : pattern)]; }
      const SequencePattern& current() const {
        return patterns[static_cast<size_t>(pattern < 0 || pattern >= kSequencePatterns ? 0 : pattern)];
      }
      // How many steps a row goes round in.
      int rowLength(int row) const {
        int own = current().row_length[static_cast<size_t>(row)];
        return own > 0 ? own : current().length;
      }
      bool operator==(const Sequencer&) const = default;
  };
  struct SequenceScale {
      const char* name;
      std::vector<int> semitones; // within an octave, from the root
  };
  const std::vector<SequenceScale>& sequenceScales();
  // The semitones above the root of a row (a note of the scale, running on up the octaves).
  int sequenceRowSemitones(int scale, int row);

  struct VoiceSettings {
      Module pitch; // type "voice.pitch", id "voice": glide, bend range, tune
      int polyphony = 8;
      bool legato = false;
      int priority = 4; // VoiceAllocator::kRoundRobin
      int override_mode = 0; // VoiceAllocator::kKill
      int oversampling = 2; // 1, 2, 4 or 8
      // How much a note's velocity sets its loudness: 0 ignores it, 1 follows it fully, below
      // 0 turns it around (softer notes louder). The voice's gain is the square of the blend.
      float velocity_track = 0.0f;
      bool mpe = false; // MIDI channel 1 is the MPE lower zone's master, 2-16 its members
      json tuning; // Tuning state (scale, keyboard map, reference); null = 12-TET
  };

  struct Routing {
      std::string id;
      // A module id (its mod output 0), or "voice.<value>".
      std::string source;
      // "<module id>.<param>", or "<routing id>.amount" to modulate another routing's depth.
      std::string target;
      float amount = 0.0f;
      float power = 0.0f;
      bool bipolar = false;
      bool stereo = false;
      bool bypass = false;
      json map; // remap curve (LineGenerator state), null = linear
  };

  // MIDI learn: a controller (CC 0-127) drives a module parameter over its full range.
  struct MidiMapping {
      int cc = 0;
      std::string target; // "<module id>.<param>"
      bool operator==(const MidiMapping& other) const { return cc == other.cc && target == other.target; }
  };

  struct Patch {
      std::string name = "Init";
      std::string author;
      std::string comments;
      std::vector<std::string> tags; // for the preset browser ("bass", "pad", "lead"...)
      VoiceSettings voice;
      std::vector<Chain> chains;
      std::vector<Lane> lanes;
      Master master;
      std::vector<Module> modulators;
      std::array<Module, kNumMacros> macros;
      std::vector<Routing> routings;
      std::array<std::string, kNumAutomationSlots> automation_slots; // slot → "<id>.<param>"
      std::vector<MidiMapping> midi_map;
      Sequencer sequencer; // off, and not saved, until it is touched
      int next_id = 1;

      // ---- Lookup ----
      Module* findModule(const std::string& id);
      const Module* findModule(const std::string& id) const;
      Chain* findChain(const std::string& id);
      const Chain* findChain(const std::string& id) const;
      Lane* findLane(const std::string& id);
      const Lane* findLane(const std::string& id) const;
      Routing* findRouting(const std::string& id);
      const Routing* findRouting(const std::string& id) const;
      // Every module, in graph order.
      std::vector<const Module*> allModules() const;

      // A new unique id ("osc7", "lane3", "r12"...). Ids are never reused within a patch.
      std::string newId(const std::string& prefix);
  };

  // The id prefix for modules of a type ("osc", "flt", "fx"...).
  std::string idPrefixFor(const std::string& type);
  // A module of `type` with default values.
  Module makeModule(Patch& patch, const std::string& type, const std::string& name = "");

  // The patch a new instance starts with: one wavetable oscillator through a chain fader
  // shaped by an envelope, one empty lane, the master.
  Patch initPatch();
  // The longest delay, in milliseconds, that the patch's effects put on the way to the
  // output (limiters' look-ahead), through a lane and whatever it feeds, to the master.
  double outputLatencyMs(const Patch& patch);

  // One module, for the clipboard and module presets.
  json moduleToJson(const Module& module);
  bool moduleFromJson(const json& data, Module& module, std::string* error = nullptr);

  json toJson(const Patch& patch);
  // Returns false (and an explanation) for files that are not format 3 patches.
  bool fromJson(const json& data, Patch& patch, std::string* error = nullptr);

  // Structural checks: unique ids, known types, valid references, no lane cycles.
  bool validate(const Patch& patch, std::string* error = nullptr);
  // A sampler saved with the old loop and bounce switches gets the play mode they meant.
  void upgradeSampler(Module& module);
  // Chooses an Airwindows effect for an "fx.airwindows" module and sets its controls to
  // that effect's own starting values.
  void setAirwindows(Module& module, int algorithm);
  // A generator's amp envelope: its id, and the module as a new generator has it (off).
  std::string ampId(const std::string& chain_id);
  Module makeAmp(const std::string& chain_id, const std::string& chain_name);
} // namespace modulith::patch
