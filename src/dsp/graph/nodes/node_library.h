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

// Engine v2 node library: every module type, built on upstream DSP kernels.
// docs/07-engine-v2.md (E2).

#pragma once

#include "kernel_node.h"

#include <memory>
#include <span>
#include <string_view>
#include <vector>

class LineGenerator;

namespace modulith {
  class Sample;
  struct PartialSets;
  struct Fm6Patch;
  struct MultisampleData;
  class Wavetable;
} // namespace modulith

namespace modulith::graph {
  // ---- Registry ----
  const NodeType* findNodeType(std::string_view id);
  std::span<const NodeType* const> allNodeTypes();
  std::shared_ptr<Node> createNode(const NodeType& type, std::string id);

  // ---- Generators ----
  // Audio inputs: 0 pitch (MIDI note, control rate; the voice note when unconnected),
  // 1 FM/RM source A, 2 FM/RM source B, 3 FM/RM sample. Outputs: 0 levelled, 1 raw.
  const NodeType& wavetableOscillatorType();
  // Audio inputs: 0 pitch. Outputs: 0 levelled, 1 raw.
  const NodeType& samplerType();
  const NodeType& analogOscillatorType(); // gen.analog: the classic oscillator
  const NodeType& noiseType(); // gen.noise
  const NodeType& stringType(); // gen.string: Karplus-Strong
  const NodeType& fmType(); // gen.fm
  // gen.fm6: six operators, 32 algorithms, envelopes per operator (the ported engine, fm6/).
  const NodeType& fm6Type();
  const NodeType& sineType(); // gen.sine
  const NodeType& aliasType(); // gen.alias
  const NodeType& modalType(); // gen.modal
  const NodeType& grainType(); // gen.grain: granular, from a sample
  const NodeType& multiType(); // gen.multi: a sampled instrument, from an SFZ file
  const NodeType& spectralType(); // gen.spectral: a sample resynthesised from its spectrum
  const NodeType& inputType(); // gen.input: the audio coming into the plugin
  const NodeType& twistType(); // gen.twist: sixteen sound models (vendored library)
  const NodeType& harmonicType(); // gen.harmonic: additive, two drawn sets of partials

  enum GeneratorInput {
    kGeneratorPitch,
    kGeneratorFmA,
    kGeneratorFmB,
    kGeneratorFmSample,
    kGeneratorPhaseMod, // another generator driving the phase, in cycles
    kGeneratorPitchMod, // ... or the pitch, in semitones
    kNumGeneratorInputs
  };
  enum GeneratorOutput {
    kGeneratorLevelled,
    kGeneratorRaw
  };

  // ---- One generator driving another ----
  // Internal: mixes up to kMaxDrives generators' raw outputs into what the driven generator
  // reads. Outputs: phase (cycles), pitch (semitones), level (a gain, less one).
  constexpr int kMaxDrives = 4;
  enum DriveTarget { kDrivePhase, kDrivePitch, kDriveLevel, kNumDriveTargets };
  constexpr mono_float kDrivePhaseCycles = 2.0f; // at full amount, for a full-scale source
  constexpr mono_float kDrivePitchSemitones = 48.0f;
  struct DriveRow {
      int target = kDrivePhase;
      mono_float amount = 0.0f; // 0..1
  };
  const NodeType& driveType();
  // Sets what each of a drive node's inputs does (safe while it runs).
  void setDriveRows(Node& node, const DriveRow* rows, int count);
  // Internal: input 0 times (1 + input 1), a generator's output under a level drive.
  const NodeType& ringType();
  // Which targets a generator type answers to (a bit per DriveTarget).
  unsigned driveTargets(std::string_view type);

  // ---- Voice ----
  // Portamento, pitch bend and voice tuning. Output 0: the voice pitch (MIDI note, control
  // rate) every pitched module reads. Mod output 0: pitch / 127.
  const NodeType& voicePitchType();

  // ---- Filters ----
  // One type per model, poly (generator insert) and mono (lane effect).
  // Audio inputs: 0 audio, 1 pitch (keytracking; the voice note when unconnected).
  enum class FilterModel {
    kAnalog,
    kDirty,
    kLadder,
    kDigital,
    kDiode,
    kFormant,
    kComb,
    kPhaser,
    kNumModels
  };
  const NodeType& filterType(FilterModel model, Polyphony polyphony);
  // The model of a filter type id ("filter.comb", "fx.filter.comb"); false when it is not one.
  bool filterModelOf(std::string_view type, FilterModel* model);
  // The styles a model has, in the order of its style parameter.
  const std::vector<std::string>& filterStyles(FilterModel model);
  // A filter's settings, in its parameters' own units.
  struct FilterSettings {
      float cutoff = 60.0f; // MIDI note
      float resonance = 0.5f;
      float drive = 0.0f;
      float blend = 0.0f;
      float style = 0.0f;
      float blend_transpose = 0.0f;
      float formant_x = 0.5f;
      float formant_y = 0.5f;
      float formant_transpose = 0.0f;
      float formant_resonance = 0.85f;
      float formant_spread = 0.0f;
  };
  // The gain at `count` frequencies spaced evenly in pitch from 20 Hz to 20 kHz, measured
  // from the model's own filter code with a quiet impulse (so every model and style draws
  // as it sounds). For the editor: it allocates, and is not for the audio thread.
  void filterResponse(FilterModel model, const FilterSettings& settings, float* gains, int count);
  enum FilterInput {
    kFilterAudio,
    kFilterPitch
  };

  // ---- Modulators ----
  const NodeType& envelopeType(); // poly, kVoiceLifetime; mod outputs: 0 value
  // mix.amp: a generator's own envelope applied to its signal (poly, kVoiceLifetime).
  const NodeType& ampType();
  const NodeType& lfoType(Polyphony scope); // mod outputs: 0 value
  const NodeType& randomType(Polyphony scope);
  const NodeType& macroType(); // mono; mod output 0: the macro value

  // ---- Effects (mono, lane) ----
  // Audio input 0, audio output 0.
  const NodeType& chorusType();
  const NodeType& compressorType();
  const NodeType& delayType();
  // Distortion and EQ also run per voice, as generator inserts.
  const NodeType& distortionType(Polyphony polyphony = Polyphony::kMono);
  const NodeType& equalizerType(Polyphony polyphony = Polyphony::kMono);
  const NodeType& flangerType();
  const NodeType& phaserType();
  const NodeType& reverbType();

  // insert.filters: the Filter Block, Surge XT's filter section on its own filter code (a
  // per-voice insert; audio inputs: the signal, then the voice's pitch for key tracking).
  // Cutoffs are in semitones from 440 Hz, as Surge XT stores them.
  const NodeType& filterBlockType();
  // How many variants a Filter Block filter type has (0: none to choose).
  int filterBlockVariants(int type);

  // Further lane effects (extra_effect_nodes.cpp): fx.parametric, fx.graphic,
  // fx.conditioner, fx.shifter, fx.rotary, fx.ringmod, fx.midside, fx.combs, fx.resonator.
  // Each with the name it goes by in menus.
  struct ExtraEffect {
      const NodeType* type;
      const char* name;
  };
  const std::vector<ExtraEffect>& extraEffects();

  // mod.steps: a step modulator, one lane of the sequencer (mono; mod output 0: the value).
  // Parameters: "rate" (a note length, see sequenceRateBeats), "steps" (how many of its
  // values it plays), "bipolar", "smooth" and "step_1".."step_16". Live outputs: 0 the
  // value, 1 the step it is on.
  constexpr int kMaxSequenceSteps = 16;
  const NodeType& stepsType();
  // The length of one step, in quarter notes, for a value of "rate"; the bar-long rates (1, 2
  // and 4 bars) are as long as a bar of `beats_per_bar` quarter notes.
  double sequenceRateBeats(float choice, double beats_per_bar = 4.0);

  // fx.limiter: a look-ahead limiter (threshold, ceiling, release, look-ahead). Live outputs:
  // 0 the input peak (after the threshold's push), 1 the output peak, 2 the lowest gain, of
  // the last block. Its look-ahead delays the signal: limiterLookaheadMs gives the time for
  // a value of its "lookahead" parameter.
  const NodeType& limiterType();
  // insert.tableshaper / fx.tableshaper: a distortion whose curve is a frame of its table
  // (drive, frame, bias, smooth, phase, overflow, dc, quality, mix). Live outputs: the lowest
  // and highest input on the curve (after drive and bias), and the frame.
  const NodeType& tableShaperType(Polyphony polyphony);
  // insert.tablefilter / fx.tablefilter: a filter whose response is a frame's harmonics, the
  // 24th at the cutoff (cutoff, frame, reso, keytrack, drive, phase, mix). The per-voice one
  // takes the note as audio input 1. Live outputs: the frame, the cutoff in Hz. It delays the
  // signal by tableFilterLatencySamples.
  const NodeType& tableFilterType(Polyphony polyphony);
  int tableFilterLatencySamples(float phase_choice, double rate);
  float limiterLookaheadMs(float choice);

  // fx.airwindows: one of the Airwindows effects (third_party/airwindows), chosen by
  // "algorithm" (the effect's number, the same as in Surge XT), with "mix" and ten generic
  // controls "control_1".."control_10", each 0 to 1, that mean what the chosen effect says.
  constexpr int kAirwindowsControls = 10;
  constexpr int kAirwindowsDefault = 49;
  const NodeType& airwindowsType();
  struct AirwindowsInfo {
      std::string name;
      std::string group; // "Dynamics", "Ambience", "Tape"...
      int order = 0; // place in menus; below zero: retired, not offered
      std::vector<std::string> params; // the names of the controls it uses, in order
      std::vector<float> defaults; // and where each starts
  };
  // Every effect, by number.
  const std::vector<AirwindowsInfo>& airwindowsAlgorithms();
  // How the effect shows a control's value ("-6.02 dB"). Message thread only.
  std::string airwindowsDisplay(int algorithm, int control, float value);
  // The newest `count` samples (up to 4096, oldest first) that went into an Airwindows node and
  // what its effect made of them (before Mix): into[0..3] = in left, in right, out left, out
  // right. Any thread; false if `node` is not one.
  bool airwindowsTap(Node& node, int count, float* const* into);

  // ---- Mixing ----
  // Gain, pan and mute, per voice (the end of a generator chain) or mono (a lane fader).
  // Audio input 0, audio output 0.
  const NodeType& gainType(Polyphony polyphony);
  // Sums up to 8 per-voice inputs (a chain's sources). No parameters.
  const NodeType& sumType();
  // The effect plugin's (Modulith FX) ends. fx.input: the plugin's input through a gain (no
  // audio inputs; live output 0: its peaks). fx.mix: the lanes' output (input 0) and the dry
  // input (input 1) blended by "mix", the dry signal delayed by setDryDelay (message thread).
  const NodeType& pluginInputType();
  const NodeType& dryWetType();
  void setDryDelay(Node& node, int samples);

  // ---- Per-instance state ----
  Wavetable* nodeWavetable(Node& node); // wavetable oscillators
  Sample* nodeSample(Node& node); // samplers and the granular generator
  // The granular generator's sample slots (0 is nodeSample's): one that holds a sample, any
  // slot's storage to load into, and which hold one. The last two only on a node that is not
  // yet running.
  Sample* nodeSampleSlot(Node& node, int slot);
  Sample* nodeSampleSlotForLoading(Node& node, int slot);
  void setNodeSampleSlots(Node& node, unsigned filled);
  // The multisample generator's instrument: set only on a node that is not yet running.
  void setNodeMultisample(Node& node, std::shared_ptr<const MultisampleData> data);
  std::shared_ptr<const MultisampleData> nodeMultisample(Node& node);
  // The spectral generator: analyses its sample (again, on a node that is not yet running).
  void analyseSpectral(Node& node);
  PartialSets* nodePartials(Node& node); // the harmonic generator's two drawn sets
  // The six-operator generator's voice patch (null for any other node).
  std::shared_ptr<Fm6Patch> nodeFm6Patch(Node& node);
  ::LineGenerator* nodeLfoShape(Node& node); // LFOs
  // The table effects' table (filled on the message thread, as an oscillator's is), and the
  // call that tells them it was filled again.
  Wavetable* nodeEffectTable(Node& node);
  void effectTableChanged(Node& node);
} // namespace modulith::graph
