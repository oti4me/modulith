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

#include <algorithm>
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
  // An effect patch's (Modulith FX) input and dry/wet mix.
  inline constexpr const char* kInputId = "input";
  inline constexpr const char* kMixId = "mix";
  // Lanes an effect patch can have.
  constexpr int kMaxEffectLanes = 3;
  // Routing source names for voice values (no module behind them).
  // "voice.velocity", "voice.note", "voice.lift", "voice.aftertouch", "voice.slide",
  // "voice.mod_wheel", "voice.pitch_wheel", "voice.random", "voice.note_in_octave",
  // "voice.expression" (MIDI CC 11, 1 until sent), "voice.breath" (CC 2).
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
      // Effect patches: how much of the plugin's input comes into this lane (type "fx.gain",
      // id sendId(lane id)).
      Module send;
  };
  std::string sendId(const std::string& lane_id);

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
  // A chord of the Chords mode: it starts at the step it is stored at and lasts `length` steps
  // (0: no chord starts here). It is a place in the scale, so it follows the root and scale.
  struct SequenceChord {
      int length = 0;
      // The note of the scale it is built on: 0 .. 6, or in a chromatic scale 0 .. 11
      // (semitones above the root). Kept within the scale it is played in.
      int degree = 0;
      int colour = -1; // -1 the sequencer's; else 0 triad, 1 seventh, 2 ninth, 3 sus2, 4 sus4, 5 add9, 6 sixth
      int inversion = -1; // -1 the one nearest the chord before; else 0 root position, 1, 2, 3
      // In a chromatic scale only (elsewhere the scale decides): -1 as that note's chord would
      // be in a major key; else 0 major, 1 minor, 2 diminished, 3 augmented.
      int quality = -1;
      // Notes placed by hand (semitones from the root), used as they are in place of the
      // voicing worked out from the rest; none (note_count 0) leaves it to work them out.
      std::array<int, 8> notes = {};
      int note_count = 0;
      // How loud each of its notes is (lowest first, as voiced), 0 .. 1: the step's velocity
      // is scaled by it, so a voicing can lean on its top or its bottom note.
      std::array<float, 8> levels = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
      // A note's level (1 past the eight).
      float level(int note) const { return note >= 0 && note < 8 ? std::clamp(levels[static_cast<size_t>(note)], 0.0f, 1.0f) : 1.0f; }
      // Each note's own timing within the chord, in steps (lowest first, as voiced, like the
      // levels): where it starts after the chord does, and how long it lasts (0: to the
      // chord's end). A strum, an arpeggio or a passing note is written in these.
      std::array<float, 8> starts = {};
      std::array<float, 8> lengths = {};
      // How likely each note is to play when the chord is struck, 0 .. 1.
      std::array<float, 8> chances = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
      // How the chord is struck over its length: 0 once, held; else one of sequenceRhythms().
      int rhythm = 0;
      float noteStart(int note) const { return note >= 0 && note < 8 ? std::max(0.0f, starts[static_cast<size_t>(note)]) : 0.0f; }
      float noteLength(int note) const { return note >= 0 && note < 8 ? std::max(0.0f, lengths[static_cast<size_t>(note)]) : 0.0f; }
      float noteChance(int note) const { return note >= 0 && note < 8 ? std::clamp(chances[static_cast<size_t>(note)], 0.0f, 1.0f) : 1.0f; }
      // Whether anything of the notes' timing, chance or the rhythm is set (written to the file then).
      bool shaped() const {
        for (size_t i = 0; i < 8; ++i)
          if (starts[i] > 0.0f || lengths[i] > 0.0f || chances[i] < 0.9999f)
            return true;
        return rhythm != 0;
      }
      bool operator==(const SequenceChord&) const = default;
  };
  // A way of striking a chord over its length: hits (start and length, in steps from the
  // chord's start) going round every `cycle` steps; those past the chord's end are dropped.
  struct SequenceRhythm {
      const char* name;
      float cycle;
      std::vector<std::pair<float, float>> hits;
  };
  // Index 0 is "Held" (struck once, held for the length).
  const std::vector<SequenceRhythm>& sequenceRhythms();
  // The hits a chord of `steps` steps is struck with by `rhythm`, in steps from its start.
  std::vector<std::pair<double, double>> sequenceRhythmHits(int rhythm, int steps);
  constexpr int kNumChordColours = 7;
  constexpr int kNumChordQualities = 4;
  // A new pattern's chords: i, VI, III, VII of the scale, four steps each.
  constexpr std::array<SequenceChord, kSequenceSteps> defaultSequenceChords() {
    std::array<SequenceChord, kSequenceSteps> chords = {};
    chords[0] = { 4, 0, -1, -1 };
    chords[4] = { 4, 5, -1, -1 };
    chords[8] = { 4, 2, -1, -1 };
    chords[12] = { 4, 6, -1, -1 };
    return chords;
  }

  // The rows under the notes, which may each have a length of their own.
  enum SequenceRow { kSequenceOctave, kSequenceVelocity, kSequenceGate, kSequenceRepeat, kSequenceChance, kNumSequenceRows };
  constexpr int kSequencePatterns = 4;
  struct SequencePattern {
      int length = 16; // steps played, 1 .. kSequenceSteps
      // A row's own length (it goes round on its own against the notes); 0 follows `length`.
      std::array<int, kNumSequenceRows> row_length = {};
      std::array<SequenceStep, kSequenceSteps> steps;
      std::array<SequenceChord, kSequenceSteps> chords = defaultSequenceChords(); // the Chords mode's
      bool operator==(const SequencePattern&) const = default;
  };
  struct Sequencer {
      bool enabled = false;
      int mode = 0; // 0 the step pattern, 1 an arpeggiator on the keys held, 2 a progression of chords
      int rate = 6; // as a lane's rate (graph::sequenceRateBeats): 6 is 1/4, 2 is 1/16
      // 0 forward, 1 backward, 2 pendulum, 3 free random (any step), 4 random walk (a step either
      // way), 5 scatter random (every step once a pass, in a new order each pass).
      int direction = 0;
      int keys = 0; // 0 transpose (the key held is the root), 1 fixed, 2 latch
      // What runs it: false a key held (or latched); true the host's transport too, from the
      // root with no key held (a key held then transposes it, as Keys says).
      bool transport = true;
      int root = 60; // the root when keys is fixed, and the name the rows are shown by
      int scale = 1; // an index into sequenceScales()
      float swing = 0.0f; // 0 .. 1: how late the off-beat steps are
      float gate = 1.0f; // scales every step's gate, 0.1 .. 2
      int arp_style = 0; // 0 up, 1 down, 2 up and down, 3 random, 4 as played, 5 chord
      int arp_octaves = 1; // 1 .. 4
      int chord_play = 0; // 0 block, 1 strum (low to high), 2 arpeggio (arp_style, arp_octaves)
      float strum = 0.018f; // seconds between a strummed chord's notes, 0 .. 0.08
      float humanise = 0.0f; // 0 .. 1: how loose the timing and velocity are
      int voicing = 1; // 0 close, 1 with the root an octave below, 2 wide
      int colour = 0; // the chords' colour unless they say otherwise: 0 triads, 1 sevenths, 2 ninths
      // Chords left to choose their inversion move as little as they can from the one before
      // (smooth voice leading); off, each is played in root position.
      bool smooth = true;
      // The arpeggiator: each pass plays the rows randomised afresh (those written are kept).
      bool fresh = false;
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
  // The notes a chord is played with, in semitones from the root, lowest first.
  struct ChordVoicing {
      std::array<int, 8> notes = {};
      int count = 0;
      int start = -1; // the step its chord starts at
  };
  // For each step of the pattern shown, the chord over it as it is voiced (count 0: none).
  // Inversions left to choose themselves take the one nearest the chord before.
  void sequenceChordVoicings(const Sequencer& sequencer, std::array<ChordVoicing, kSequenceSteps>& by_step);
  // "VI" and "Ab" for a chord of the pattern shown (its place and its name from the root).
  std::string sequenceChordNumeral(const Sequencer& sequencer, const SequenceChord& chord);
  std::string sequenceChordName(const Sequencer& sequencer, const SequenceChord& chord);
  // The places in the scale (0 .. 6) of chords that often follow one on `degree`, the
  // likeliest first: common progressions of major keys, or of minor ones when the scale's
  // third is minor.
  std::vector<int> sequenceChordSuggestions(const Sequencer& sequencer, int degree);
  // Whether the sequencer's scale is chromatic (chords then pick any of twelve notes, and a quality).
  bool sequenceChromatic(const Sequencer& sequencer);
  // A chord's quality as it is played (0 major, 1 minor, 2 diminished, 3 augmented).
  int sequenceChordQuality(const Sequencer& sequencer, const SequenceChord& chord);
  // A note's name with flats ("Eb"), as chords are named.
  std::string sequenceNoteName(int note);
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
      // An effect patch (Modulith FX): no generators; the plugin's input comes in through
      // `input` and each lane's send, and `mix` blends the dry input back in at the end.
      bool effect = false;
      Module input; // "fx.input", id kInputId
      Module mix; // "fx.mix", id kMixId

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
  // The effect plugin's new patch: Lane A taking the whole input, the master, Mix at 100%.
  Patch initEffectPatch();
  // A patch made to fit the synth (effect false: a generator into its first lane) or the effect
  // plugin (effect true: its lanes, master and the modulators that need no notes).
  Patch convertPatch(const Patch& patch, bool effect);
  // The longest delay, in milliseconds, that the patch's effects put on the way to the
  // output (limiters' look-ahead, Table Filters' blocks), through a generator's inserts, a lane
  // and whatever it feeds, to the master. `rate`: the sample rate it runs at.
  double outputLatencyMs(const Patch& patch, double rate = 48000.0);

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
