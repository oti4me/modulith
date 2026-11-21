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

#pragma once

// Deterministic offline rendering for the golden-audio suite and the benchmark harness.
//
// A render spec is a JSON file:
//
//   {
//     "description": "what this case covers",
//     "preset": "optional/path/relative/to/spec.modulith",   // default: init preset
//     "seed": 0,                                              // RandomGenerator seed
//     "effects": [ "fx.distortion", "fx.reverb", "fx.reverb" ],  // optional rack layout
//     "settings": { "osc_1_unison_voices": 4, ... },          // control overrides
//     "modulations": [ { "source": "lfo_1", "destination": "filter_1_cutoff",
//                        "amount": 0.5, "bipolar": 0, "stereo": 0, "power": 0 } ],
//     "render": {
//       "sample_rate": 44100, "block_size": 128, "bpm": 120, "length": 2.0,
//       "events": [ { "time": 0.0, "type": "note_on", "note": "C3", "velocity": 0.7 },
//                   { "time": 1.0, "type": "note_off", "note": "C3" } ]
//     }
//   }
//
// Event types: note_on, note_off (note as MIDI number or name, velocity/lift, channel),
// mod_wheel (value 0..1), pitch_bend (value -1..1), aftertouch (note, value),
// channel_pressure (value), slide (value 0..1, MPE CC74), sustain (value 0/1),
// param (name, value). With "mpe_enabled": 1, put each note on its own channel (1..15)
// and send pitch_bend / channel_pressure / slide on that channel for per-note expression.
//
// Settings and modulations are applied to the preset's saved JSON and loaded through the
// normal preset path (PresetSerializer::jsonToState), so specs exercise the same code as presets.
// "effects" (S8) replaces the effect rack with the listed types in that order: the first of
// a type is the classic instance ("reverb_*" settings), later ones are numbered
// ("reverb_2_*"). Without it the rack is whatever the preset has (classic nine for Init).

#include "juce_engine.h"
#include "preset_serializer.h"
#include "synth_base.h"

#include <cstdint>
#include <string>
#include <vector>

namespace modulith::headless {

  struct RenderEvent {
      enum class Type {
        NoteOn,
        NoteOff,
        ModWheel,
        PitchBend,
        Aftertouch,
        ChannelPressure,
        Slide,
        Sustain,
        Param
      };

      double time = 0.0;
      Type type = Type::NoteOn;
      int note = 0;
      int channel = 0;
      float value = 0.0f; // velocity, lift, wheel position, pressure, or parameter value
      std::string name; // parameter name for Type::Param
  };

  struct RenderSpec {
      std::string name;
      std::string description;
      File preset; // empty: init preset
      int seed = 0;
      json settings = json::object();
      json modulations = json::array();
      std::vector<std::string> effects; // effect types in rack order; empty: keep the preset's rack
      // Engine v2: a format 3 patch ("patch": inline object or a path). When set, the spec
      // renders through the v2 engine host and settings/modulations/effects are not used.
      json patch;
      bool mpe_enabled = false; // v2 specs: "mpe_enabled": 1

      int sample_rate = 44100;
      int block_size = 128;
      float bpm = 120.0f;
      double length = 2.0;
      std::vector<RenderEvent> events; // sorted by time
  };

  // Parses a spec file. Throws std::runtime_error with a readable message on bad input.
  RenderSpec loadSpec(const File& file);


  // SynthBase with the protected state accessors the renderer needs.
  class OfflineSynth : public HeadlessSynth {
    public:
      json saveState() { return saveToJson(); }
      bool loadState(const json& state) { return loadFromJson(state); }
      void applyModulationChanges() { processModulationChanges(); }
      void hostBlock(AudioSampleBuffer& buffer, MidiBuffer& midi, int num_samples, double sample_rate,
                     double& seconds_time) {
        processHostBlock(&buffer, buffer.getNumChannels(), midi, num_samples, sample_rate, seconds_time);
      }
  };

  // Builds the full preset JSON for a spec (preset or init state, plus overrides) and
  // loads it into `synth`. Throws std::runtime_error on unknown controls or modulation
  // endpoints, so typos in specs fail loudly.
  json applySpec(OfflineSynth& synth, const RenderSpec& spec);

  struct BlockTiming {
      std::vector<double> block_seconds; // wall time of each host block, in seconds
  };

  // Renders the spec into a stereo buffer. The engine is pre-rolled for one second with
  // no notes (so parameter smoothing settles) before events start at time 0.
  // `timing`, when given, receives per-block processing time.
  AudioBuffer<float> render(OfflineSynth& synth, const RenderSpec& spec, BlockTiming* timing = nullptr);

  // Drives the spec through SynthBase::processHostBlock (the plugin/standalone audio path)
  // with the events as host MIDI, one host block at a time. In RealtimeSanitizer builds any
  // allocation, lock or blocking call on that path aborts with a report. Returns the number
  // of host blocks processed.
  int renderThroughHost(OfflineSynth& synth, const RenderSpec& spec);

  // Engine v2 renders of a spec with a "patch" (same events and pre-roll as render()).
  AudioBuffer<float> renderPatch(const RenderSpec& spec, BlockTiming* timing = nullptr);
  // The same through the host audio path, for --rt-check. Returns the number of host blocks.
  int renderPatchThroughHost(const RenderSpec& spec);

  // Resets the global RandomGenerator seed counter. Call before constructing a synth so
  // every synth built for a spec gets the same random streams.
  void resetRandomSeed(int seed);

  // FNV-1a 64-bit hash over the interleaved float32 samples: identifies bit-exact output.
  uint64_t hashAudio(const AudioBuffer<float>& audio);
  String hashToString(uint64_t hash);

  struct CompareResult {
      bool length_matches = false;
      bool bit_exact = false;
      double reference_rms_db = -200.0;
      double residual_rms_db = -200.0; // RMS of (render - reference), dBFS
      double residual_peak = 0.0; // max |render - reference|
      double max_band_delta_db = 0.0; // largest third-octave band level change
      double max_band_frequency = 0.0;
  };

  CompareResult compare(const AudioBuffer<float>& render, const AudioBuffer<float>& reference, uint64_t reference_hash,
                        int sample_rate);

  // Identifies the toolchain and options this binary was built with (compiler, version,
  // configuration, LTO, fast-math, flags). Output is only expected to be bit-exact between
  // binaries with the same fingerprint.
  String buildFingerprint();

  struct Baseline {
      AudioBuffer<float> audio;
      uint64_t hash = 0;
      String build; // buildFingerprint() of the binary that wrote it
  };

  // Baselines are 24-bit FLAC (audio for the tolerance comparison) plus a JSON sidecar
  // with the float32 hash (for bit-exact detection), the build fingerprint and metadata.
  bool writeBaseline(const File& flac_file, const AudioBuffer<float>& audio, const RenderSpec& spec);
  bool readBaseline(const File& flac_file, Baseline& baseline, String& error);

  bool writeAudioFile(const File& file, const AudioBuffer<float>& audio, int sample_rate);

} // namespace modulith::headless
