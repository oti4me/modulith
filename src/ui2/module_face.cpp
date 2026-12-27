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

#include "module_face.h"

#include "line_generator.h"
#include "analog_oscillator.h"
#include "fourier_transform.h"
#include "noise_generator.h"
#include "sample_source.h"
#include "multisample.h"
#include "simple_generators.h"
#include "fm6_voice.h"
#include "fm6/fm6_banks.h"
#include "fm6_drawer.h"
#include "twist_voice.h"
#include "synth_oscillator.h"
#include "synth_parameters.h"
#include "wavetable.h"

#include <array>
#include <cmath>
#include <random>

namespace modulith::ui2 {
  using Style = ParamControl::Style;
  using Icon = ParamControl::Icon;

  enum class Format {
    kDefault, // the parameter's own display rules
    kWhole, // the displayed number rounded, with its units
    kVoices, // "16v"
    kNote, // a key's name: "C3"
    kRatio, // a modulator's ratio to the note: "x2", "x0.5"
    kFixedHertz, // the FM generator's fixed modulator: "110 Hz"
    kMidiHertz // a MIDI note as its frequency: "1.2 kHz"
  };

  enum class Part {
    kWave,
    kSample,
    kFilter,
    kEnvelope,
    kLfoShape,
    kShapeName,
    kRandom,
    kCompressor,
    kDelayTaps,
    kDelayFilter,
    kChorus,
    kSweep,
    kDistortion,
    kReverb,
    kEq,
    kFilterModel,
    kFilterStyle,
    kTempo,
    kKeyDots, // the octave of pitch-snap keys under PITCH
    kUnison, // a line per unison voice, spread by the detune (over the detune power bar)
    kLimiter, // level in and out against the ceiling, and the gain reduction, scrolling
    kTableShaper, // the Table Shaper's curves, the one playing in front, where the signal is on it
    kTableFilter, // the Table Filter's response from the frame playing, others behind
    kAirwindows, // the chosen Airwindows effect: its name, its kind, arrows and a menu
    kAirwindowsScope, // what the Airwindows effect is doing, live, drawn the way its kind is best seen
    kAnalogWave, // the classic oscillator's wave, as it sounds
    kNoise, // the noise generator's spectrum or trace
    kString, // the string generator's ring, dying away
    kFmWave, // the FM generator's wave
    kSineWave, // the sine generator's shape
    kAliasWave, // the alias generator's steps
    kPartials, // the harmonic generator's two drawn sets of partials
    kTwistWave, // the twist generator's sound, rendered by its own models
    kFm6, // the six-operator voice: name, algorithm and feedback, wiring, a row per operator
    kKeyMap, // the multisample generator's instrument: its name and its regions over the keys
    kModes // the modal generator's modes: where they sit and how long they ring
  };

  struct FaceItem {
      const char* param;
      Style style;
      float x, y, w, h;
      const char* label = nullptr;
      Format format = Format::kDefault;
      Icon icon = Icon::kNone;
  };

  struct FacePart {
      Part kind;
      float x, y, w, h;
      // kTempo: frequency, tempo and sync parameter names.
      const char* a = nullptr;
      const char* b = nullptr;
      const char* c = nullptr;
  };

  struct FaceText {
      const char* text;
      float x, y, w, h;
  };

  struct FaceSpec {
      std::vector<std::string> types;
      Face::Chrome chrome;
      float width, height;
      float strip; // width of the side strip (or height of the filter header)
      std::vector<FaceItem> items;
      std::vector<FacePart> parts;
      std::vector<FaceText> texts;
      std::vector<juce::Rectangle<float>> insets; // darker blocks behind groups
      std::vector<juce::Rectangle<float>> headers; // the faint boxes behind a heading and what hangs under it
  };

  namespace {
    // ---------------------------------------------------------------- face tables
    // Design units follow the reference layout (its pixels); everything scales.

    std::vector<FaceItem> envelopeKnobs() {
      std::vector<FaceItem> items;
      const char* names[] = { "delay", "attack", "hold", "decay", "sustain", "release" };
      for (int i = 0; i < 6; ++i)
        items.push_back({ names[i], Style::kKnob, 167.0f + 177.0f * i, 418, 135, 140 });
      return items;
    }

    const std::vector<FaceSpec>& faceSpecs() {
      static const std::vector<FaceSpec> specs = [] {
        std::vector<FaceSpec> list;

        // Oscillator row: pitch and level, the wavetable, unison and the two warps.
        list.push_back({ { "gen.wavetable" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         {
                           // Positions measured from the reference panel (1410 x 280 px, scaled to these units).
                           { "transpose", Style::kValue, 68, 19, 70, 50, nullptr, Format::kWhole },
                           { "tune", Style::kValue, 259, 19, 70, 50, nullptr, Format::kWhole },
                           // Knob sizes from the reference: the small pair's arcs are 87 units
                           // across, the large pair's 127.
                           { "level", Style::kKnob, 65, 90, 131, 137, "Level" },
                           { "pan", Style::kKnob, 201, 90, 131, 137, "Pan" },
                           { "stack_style", Style::kSelector, 76, 236, 246, 44 },
                           { "wave_frame", Style::kVSlider, 879, 0, 11, 290 },
                           { "unison_voices", Style::kValue, 891, 19, 78, 50, nullptr, Format::kVoices },
                           { "unison_detune", Style::kValue, 1083, 19, 78, 50, nullptr, Format::kWhole },
                           // Under UNISON: how the unison voices spread across the detune (the
                           // reference's detune power). Unison blend is on the Advanced page.
                           { "detune_power", Style::kHSlider, 968, 66, 115, 15 },
                           // Along the wave's foot: the phase of the phase-based warps (sync,
                           // formant, quantize...).
                           { "distortion_phase", Style::kHSlider, 344, 281, 523, 7 },
                           { "phase", Style::kValue, 1161, 19, 78, 50, nullptr, Format::kWhole },
                           { "random_phase", Style::kValue, 1353, 19, 78, 50, nullptr, Format::kWhole },
                           { "spectral_morph_amount", Style::kBigKnob, 948, 86, 154, 166 },
                           { "spectral_morph_type", Style::kSelector, 901, 240, 248, 44 },
                           { "distortion_amount", Style::kBigKnob, 1219, 86, 154, 166 },
                           { "distortion_type", Style::kSelector, 1172, 240, 248, 44 },
                         },
                         { { Part::kWave, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 },
                           { Part::kUnison, 968, 66, 115, 15 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "UNISON", 968, 16, 115, 34 }, { "PHASE", 1239, 16, 114, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         // One band per block, running the whole row.
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // Classic (analogue) oscillator: the wavetable oscillator's frame with a shape selector,
        // the wave as it sounds, and width, sync and sub in place of the two warps.
        list.push_back({ { "gen.analog" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         {
                           { "transpose", Style::kValue, 68, 19, 70, 50, nullptr, Format::kWhole },
                           { "tune", Style::kValue, 259, 19, 70, 50, nullptr, Format::kWhole },
                           { "level", Style::kKnob, 65, 90, 131, 137, "Level" },
                           { "pan", Style::kKnob, 201, 90, 131, 137, "Pan" },
                           { "shape", Style::kSelector, 76, 236, 246, 44 },
                           { "unison_voices", Style::kValue, 891, 19, 78, 50, nullptr, Format::kVoices },
                           { "unison_detune", Style::kValue, 1083, 19, 78, 50, nullptr, Format::kWhole },
                           { "detune_power", Style::kHSlider, 968, 66, 115, 15 },
                           { "phase", Style::kValue, 1161, 19, 78, 50, nullptr, Format::kWhole },
                           { "random_phase", Style::kValue, 1353, 19, 78, 50, nullptr, Format::kWhole },
                           { "width", Style::kKnob, 896, 90, 150, 150, "Width" },
                           { "sync", Style::kKnob, 1061, 90, 150, 150, "Sync" },
                           { "sub_level", Style::kKnob, 1226, 90, 150, 150, "Sub" },
                           // Two small switches under Sub: how far down, and its shape.
                           { "sub_octave", Style::kChoiceText, 1178, 246, 116, 34 },
                           { "sub_shape", Style::kChoiceText, 1302, 246, 122, 34 },
                         },
                         { { Part::kAnalogWave, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 },
                           { Part::kUnison, 968, 66, 115, 15 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "UNISON", 968, 16, 115, 34 }, { "PHASE", 1239, 16, 114, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // Noise generator: the sampler's row with the noise's kind, spectrum and colour.
        list.push_back({ { "gen.noise" }, Face::Chrome::kSourceStrip, 1434, 196, 65,
                         {
                           { "transpose", Style::kValue, 68, 19, 70, 50, nullptr, Format::kWhole },
                           { "tune", Style::kValue, 259, 19, 70, 50, nullptr, Format::kWhole },
                           { "type", Style::kSelector, 76, 128, 246, 44 },
                           { "colour", Style::kKnob, 900, 22, 124, 132, "Colour" },
                           { "stereo", Style::kKnob, 1031, 22, 124, 132, "Stereo" },
                           { "level", Style::kKnob, 1162, 22, 124, 132, "Level" },
                           { "pan", Style::kKnob, 1293, 22, 124, 132, "Pan" },
                           { "same_seed", Style::kTextToggle, 900, 156, 200, 30 },
                         },
                         { { Part::kNoise, 340, 8, 540, 180 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 } },
                         { { 63, 0, 271, 196 } },
                         { { 69, 8, 259, 54 } } });

        // The pitch frame every remaining generator shares: transpose, key dots, tune, then
        // level and pan over a selector.
        auto framed = [](const char* selector) {
          return std::vector<FaceItem>{
            { "transpose", Style::kValue, 68, 19, 70, 50, nullptr, Format::kWhole },
            { "tune", Style::kValue, 259, 19, 70, 50, nullptr, Format::kWhole },
            { "level", Style::kKnob, 65, 90, 131, 137, "Level" },
            { "pan", Style::kKnob, 201, 90, 131, 137, "Pan" },
            { selector, Style::kSelector, 76, 236, 246, 44 },
          };
        };
        auto with = [](std::vector<FaceItem> items, std::vector<FaceItem> more) {
          items.insert(items.end(), more.begin(), more.end());
          return items;
        };

        // Sampler: the play mode on the left; unison and root over the four points, then
        // three switches.
        list.push_back({ { "gen.sampler" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(framed("mode"),
                              {
                                { "unison_voices", Style::kValue, 896, 19, 70, 50, nullptr, Format::kVoices },
                                { "unison_detune", Style::kValue, 1078, 19, 78, 50, nullptr, Format::kWhole },
                                { "root", Style::kValue, 1330, 19, 92, 50, nullptr, Format::kNote },
                                { "start", Style::kKnob, 896, 70, 131, 150, "Start" },
                                { "loop_start", Style::kKnob, 1030, 70, 131, 150, "Loop Start" },
                                { "loop_end", Style::kKnob, 1164, 70, 131, 150, "Loop End" },
                                { "crossfade", Style::kKnob, 1298, 70, 131, 150, "X-Fade" },
                                { "keytrack", Style::kTextToggle, 900, 240, 150, 36, "Keytrack" },
                                { "random_phase", Style::kTextToggle, 1058, 240, 186, 36, "Random Start" },
                                { "snap", Style::kTextToggle, 1250, 240, 176, 36, "Snap To Zero" },
                              }),
                         { { Part::kSample, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 },
                           { Part::kUnison, 966, 48, 112, 11 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "UNISON", 966, 12, 112, 34 }, { "ROOT", 1236, 16, 94, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // The pitch frame without a selector, for generators whose display does the choosing.
        auto plain = [] {
          return std::vector<FaceItem>{
            { "transpose", Style::kValue, 68, 19, 70, 50, nullptr, Format::kWhole },
            { "tune", Style::kValue, 259, 19, 70, 50, nullptr, Format::kWhole },
            { "level", Style::kKnob, 65, 106, 131, 150, "Level" },
            { "pan", Style::kKnob, 201, 106, 131, 150, "Pan" },
          };
        };

        // Multisample: the instrument and its key map; four knobs and two switches.
        list.push_back({ { "gen.multi" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(plain(),
                              {
                                { "start", Style::kKnob, 896, 58, 131, 160, "Start" },
                                { "release", Style::kKnob, 1030, 58, 131, 160, "Release" },
                                { "velocity_level", Style::kKnob, 1164, 58, 131, 160, "Vel Level" },
                                { "velocity_layer", Style::kKnob, 1298, 58, 131, 160, "Vel Layer" },
                                { "round_robin", Style::kTextToggle, 960, 236, 200, 36, "Round Robin" },
                                { "loop", Style::kTextToggle, 1200, 236, 140, 36, "Loop" },
                              }),
                         { { Part::kKeyMap, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 } } });

        // Spectral: the sample; three switches over six knobs.
        list.push_back({ { "gen.spectral" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(plain(),
                              {
                                { "freeze", Style::kTextToggle, 906, 18, 140, 34, "Freeze" },
                                { "transients", Style::kTextToggle, 1066, 18, 190, 34, "Transients" },
                                { "loop", Style::kTextToggle, 1280, 18, 130, 34, "Loop" },
                                { "position", Style::kKnob, 902, 66, 170, 110, "Position" },
                                { "speed", Style::kKnob, 1078, 66, 170, 110, "Speed" },
                                { "harmonics", Style::kKnob, 1254, 66, 170, 110, "Harmonics" },
                                { "formant", Style::kKnob, 902, 178, 170, 110, "Formant" },
                                { "smear", Style::kKnob, 1078, 178, 170, 110, "Smear" },
                                { "noise", Style::kKnob, 1254, 178, 170, 110, "Noise" },
                              }),
                         { { Part::kSample, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // Audio input: which channels, then gain, the two cuts, level and pan. No pitch: it
        // plays what comes in.
        list.push_back({ { "gen.input" }, Face::Chrome::kSourceStrip, 1434, 196, 65,
                         {
                           { "channel", Style::kSelector, 76, 76, 246, 44 },
                           { "gain", Style::kKnob, 370, 34, 190, 132, "Gain" },
                           { "low_cut", Style::kKnob, 580, 34, 190, 132, "Low Cut" },
                           { "high_cut", Style::kKnob, 790, 34, 190, 132, "High Cut" },
                           { "level", Style::kKnob, 1000, 34, 190, 132, "Level" },
                           { "pan", Style::kKnob, 1210, 34, 190, 132, "Pan" },
                         },
                         {},
                         { { "SIDECHAIN", 76, 30, 246, 34 } },
                         { { 63, 0, 271, 196 } },
                         {} });

        // Twist: the model on the left, its sound, and the three controls with the mix of
        // its second output.
        list.push_back({ { "gen.twist" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(framed("model"),
                              {
                                { "harmonics", Style::kKnob, 896, 66, 131, 160, "Harmonics" },
                                { "timbre", Style::kKnob, 1030, 66, 131, 160, "Timbre" },
                                { "morph", Style::kKnob, 1164, 66, 131, 160, "Morph" },
                                { "aux_mix", Style::kKnob, 1298, 66, 131, 160, "Aux Mix" },
                                { "velocity", Style::kValue, 1330, 19, 92, 50, nullptr, Format::kWhole },
                              }),
                         { { Part::kTwistWave, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "VELOCITY (STRUCK)", 1060, 16, 270, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // Granular: a narrow sample display; grains, unison and four switches over the seven
        // main knobs, and under RANDOM how far each grain strays.
        list.push_back({ { "gen.grain" }, Face::Chrome::kSourceStrip, 1434, 352, 65,
                         with(plain(),
                              {
                                { "grains", Style::kValue, 794, 19, 50, 50, nullptr, Format::kWhole },
                                { "unison_voices", Style::kValue, 850, 19, 56, 50, nullptr, Format::kVoices },
                                { "unison_detune", Style::kValue, 996, 19, 64, 50, nullptr, Format::kWhole },
                                { "tempo_sync", Style::kTextToggle, 1064, 18, 66, 34, "Sync" },
                                { "size_sync", Style::kTextToggle, 1130, 18, 110, 34, "Size Sync" },
                                { "reverse", Style::kTextToggle, 1240, 18, 92, 34, "Reverse" },
                                { "freeze", Style::kTextToggle, 1334, 18, 84, 34, "Freeze" },
                                { "position", Style::kKnob, 706, 60, 104, 92, "Position" },
                                { "scan", Style::kKnob, 810, 60, 104, 92, "Scan" },
                                { "size", Style::kKnob, 914, 60, 104, 92, "Size" },
                                { "density", Style::kKnob, 1018, 60, 104, 92, "Density" },
                                { "shape", Style::kKnob, 1122, 60, 104, 92, "Shape" },
                                { "filter", Style::kKnob, 1226, 60, 104, 92, "Filter" },
                                { "resonance", Style::kKnob, 1330, 60, 104, 92, "Reso" },
                                { "spray", Style::kKnob, 706, 184, 104, 96, "Position" },
                                { "size_random", Style::kKnob, 810, 184, 104, 96, "Size" },
                                { "level_random", Style::kKnob, 914, 184, 104, 96, "Level" },
                                { "pitch_random", Style::kKnob, 1018, 184, 104, 96, "Pitch" },
                                { "pan_random", Style::kKnob, 1122, 184, 104, 96, "Pan" },
                                { "direction_random", Style::kKnob, 1226, 184, 104, 96, "Dir" },
                                { "filter_random", Style::kKnob, 1330, 184, 104, 96, "Filter" },
                                // The loop grains stay inside, and which of the four samples they use.
                                { "loop", Style::kTextToggle, 716, 300, 80, 34, "Loop" },
                                { "loop_start", Style::kValue, 880, 301, 70, 50, nullptr, Format::kWhole },
                                { "loop_end", Style::kValue, 1010, 301, 70, 50, nullptr, Format::kWhole },
                                { "sample_mode", Style::kSelector, 1160, 296, 262, 44 },
                              }),
                         { { Part::kSample, 334, 0, 360, 352 }, { Part::kKeyDots, 150, 62, 96, 24 },
                           { Part::kUnison, 906, 48, 90, 11 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "GRAINS", 710, 16, 84, 34 }, { "UNISON", 906, 12, 90, 34 },
                           { "RANDOM", 1010, 153, 120, 30 }, { "FROM", 808, 298, 70, 34 }, { "TO", 956, 298, 50, 34 } },
                         { { 63, 0, 271, 352 }, { 704, 0, 730, 352 } },
                         { { 69, 8, 259, 54 }, { 708, 8, 720, 54 }, { 708, 156, 720, 24 }, { 708, 290, 720, 54 } } });

        // Harmonic: how many partials on the left, the bars to draw them, four knobs.
        list.push_back({ { "gen.harmonic" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(framed("partials"),
                              {
                                { "tilt", Style::kKnob, 896, 66, 131, 160, "Tilt" },
                                { "odd_even", Style::kKnob, 1030, 66, 131, 160, "Odd / Even" },
                                { "stretch", Style::kKnob, 1164, 66, 131, 160, "Stretch" },
                                { "morph", Style::kKnob, 1298, 66, 131, 160, "Morph" },
                              }),
                         { { Part::kPartials, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 } } });

        // String: the exciter's kind on the left, six knobs in two rows on the right.
        list.push_back({ { "gen.string" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(framed("exciter_type"),
                              {
                                { "exciter", Style::kKnob, 896, 6, 131, 137, "Exciter" },
                                { "decay", Style::kKnob, 1030, 6, 131, 137, "Decay" },
                                { "damping", Style::kKnob, 1164, 6, 131, 137, "Damping" },
                                { "pick_position", Style::kKnob, 1298, 6, 131, 137, "Pick Pos" },
                                { "detune", Style::kKnob, 896, 148, 131, 137, "Detune" },
                                { "balance", Style::kKnob, 1030, 148, 131, 137, "Balance" },
                                { "stiffness", Style::kKnob, 1164, 148, 131, 137, "Stiffness" },
                                { "body", Style::kKnob, 1298, 148, 131, 137, "Body" },
                              }),
                         { { Part::kString, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 } } });

        // Six-operator FM: the voice in the middle (right-click for SysEx banks); brightness,
        // time and what the wheel and pressure do on the right.
        list.push_back({ { "gen.fm6" }, Face::Chrome::kSourceStrip, 1434, 400, 65,
                         with(plain(),
                              {
                                { "brightness", Style::kKnob, 950, 22, 118, 170, "Brightness" },
                                { "time", Style::kKnob, 1069, 22, 118, 170, "Time" },
                                { "wheel_pitch", Style::kKnob, 1188, 22, 118, 170, "Wheel Pitch" },
                                { "wheel_amp", Style::kKnob, 1307, 22, 118, 170, "Wheel Amp" },
                                { "wheel_eg", Style::kKnob, 950, 212, 118, 170, "Wheel EG" },
                                { "pressure_pitch", Style::kKnob, 1069, 212, 118, 170, "Press Pitch" },
                                { "pressure_amp", Style::kKnob, 1188, 212, 118, 170, "Press Amp" },
                                { "pressure_eg", Style::kKnob, 1307, 212, 118, 170, "Press EG" },
                              }),
                         { { Part::kFm6, 334, 0, 608, 400 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 } },
                         { { 63, 0, 271, 400 }, { 946, 0, 488, 400 } },
                         { { 69, 8, 259, 54 } } });

        // FM: the wiring on the left; the modulators' ratios over their amounts on the right.
        list.push_back({ { "gen.fm" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(framed("algorithm"),
                              {
                                { "m1_ratio", Style::kValue, 960, 19, 100, 50, nullptr, Format::kRatio },
                                { "m2_ratio", Style::kValue, 1136, 19, 100, 50, nullptr, Format::kRatio },
                                { "m3_frequency", Style::kValue, 1306, 19, 118, 50, nullptr, Format::kFixedHertz },
                                { "m1_amount", Style::kKnob, 896, 90, 131, 150, "M1" },
                                { "m2_amount", Style::kKnob, 1030, 90, 131, 150, "M2" },
                                { "m3_amount", Style::kKnob, 1164, 90, 131, 150, "M3" },
                                { "feedback", Style::kKnob, 1298, 90, 131, 150, "Feedback" },
                              }),
                         { { Part::kFmWave, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "M1", 902, 16, 58, 34 }, { "M2", 1078, 16, 58, 34 },
                           { "M3", 1250, 16, 56, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // Alias: unison over the four ways of spoiling the wave.
        list.push_back({ { "gen.alias" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(framed("shape"),
                              {
                                { "unison_voices", Style::kValue, 1016, 19, 78, 50, nullptr, Format::kVoices },
                                { "unison_detune", Style::kValue, 1232, 19, 78, 50, nullptr, Format::kWhole },
                                { "wrap", Style::kKnob, 896, 90, 131, 150, "Wrap" },
                                { "mask", Style::kKnob, 1030, 90, 131, 150, "Mask" },
                                { "threshold", Style::kKnob, 1164, 90, 131, 150, "Threshold" },
                                { "bitcrush", Style::kKnob, 1298, 90, 131, 150, "Bitcrush" },
                              }),
                         { { Part::kAliasWave, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 },
                           { Part::kUnison, 1105, 66, 115, 15 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "UNISON", 1105, 16, 115, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // Modal: the body on the left; exciter, mode count and sustain over six knobs.
        list.push_back({ { "gen.modal" }, Face::Chrome::kSourceStrip, 1434, 290, 65,
                         with(framed("body"),
                              {
                                { "exciter_type", Style::kChoiceText, 1000, 18, 110, 34 },
                                { "modes", Style::kValue, 1198, 19, 60, 50, nullptr, Format::kWhole },
                                { "sustain", Style::kTextToggle, 1288, 18, 132, 34, "Sustain" },
                                { "hardness", Style::kKnob, 902, 66, 170, 110, "Hardness" },
                                { "position", Style::kKnob, 1078, 66, 170, 110, "Position" },
                                { "decay", Style::kKnob, 1254, 66, 170, 110, "Decay" },
                                { "damping", Style::kKnob, 902, 178, 170, 110, "Damping" },
                                { "inharmonic", Style::kKnob, 1078, 178, 170, 110, "Inharm" },
                                { "noise", Style::kKnob, 1254, 178, 170, 110, "Noise" },
                              }),
                         { { Part::kModes, 334, 0, 543, 290 }, { Part::kKeyDots, 150, 62, 96, 24 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "EXCITER", 902, 16, 96, 34 }, { "MODES", 1118, 16, 80, 34 } },
                         { { 63, 0, 271, 290 }, { 892, 0, 542, 290 } },
                         { { 69, 8, 259, 54 }, { 898, 8, 530, 54 } } });

        // Sine: the noise generator's small row, with a narrower display.
        list.push_back({ { "gen.sine" }, Face::Chrome::kSourceStrip, 1434, 196, 65,
                         {
                           { "transpose", Style::kValue, 68, 19, 70, 50, nullptr, Format::kWhole },
                           { "tune", Style::kValue, 259, 19, 70, 50, nullptr, Format::kWhole },
                           { "shape", Style::kSelector, 76, 128, 246, 44 },
                           { "unison_voices", Style::kValue, 940, 19, 78, 50, nullptr, Format::kVoices },
                           { "unison_detune", Style::kValue, 1150, 19, 78, 50, nullptr, Format::kWhole },
                           { "feedback", Style::kKnob, 756, 68, 130, 122, "Feedback" },
                           { "low_cut", Style::kKnob, 890, 68, 130, 122, "Low Cut" },
                           { "high_cut", Style::kKnob, 1024, 68, 130, 122, "High Cut" },
                           { "level", Style::kKnob, 1158, 68, 130, 122, "Level" },
                           { "pan", Style::kKnob, 1292, 68, 130, 122, "Pan" },
                         },
                         { { Part::kSineWave, 340, 8, 400, 180 }, { Part::kKeyDots, 150, 62, 96, 24 },
                           { Part::kUnison, 1026, 48, 115, 11 } },
                         { { "PITCH", 142, 16, 112, 34 }, { "UNISON", 1026, 12, 115, 34 } },
                         { { 63, 0, 271, 196 }, { 750, 0, 684, 196 } },
                         { { 69, 8, 259, 54 }, { 756, 8, 672, 54 } } });

        // Filter, as an insert or on a lane: the same panel as the other inserts. Model and
        // style at the left, the response in the middle (drag it: across for cutoff, up for
        // resonance), six knobs at the right. The model is chosen here: one filter, any kind.
        // The knobs are the model's own: the formant filter has no cutoff, the comb no drive.
        {
          struct FilterKnob {
              const char* param;
              const char* label;
          };
          auto filterFace = [&](std::initializer_list<const char*> models, std::initializer_list<FilterKnob> knobs) {
            FaceSpec filter = { {}, Face::Chrome::kEffectStrip, 1071, 270, 58, {},
                                { { Part::kFilterModel, 70, 22, 290, 56 }, { Part::kFilterStyle, 70, 152, 290, 56 },
                                  { Part::kFilter, 372, 10, 388, 250 } },
                                { { "MODEL", 155, 92, 120, 30 }, { "STYLE", 155, 222, 120, 30 } },
                                {} };
            int index = 0;
            for (const FilterKnob& knob : knobs) {
              bool top = index < 3;
              filter.items.push_back({ knob.param, Style::kKnob, 770.0f + 98.0f * (index % 3), top ? 2.0f : 135.0f, 98,
                                       top ? 130.0f : 132.0f, knob.label });
              index++;
            }
            for (const char* prefix : { "filter.", "fx.filter." })
              for (const char* model : models)
                filter.types.push_back(std::string(prefix) + model);
            list.push_back(filter);
          };
          filterFace({ "analog", "dirty", "ladder", "digital", "diode", "phaser" },
                     { { "cutoff", "Cutoff" }, { "resonance", "Reso" }, { "blend", "Blend" },
                       { "drive", "Drive" }, { "mix", "Mix" }, { "keytrack", "Key Trk" } });
          // The vowel position (also by dragging the display), then the formants' pitch,
          // sharpness and spread.
          filterFace({ "formant" },
                     { { "formant_x", "X" }, { "formant_y", "Y" }, { "formant_transpose", "Transpose" },
                       { "formant_resonance", "Peak" }, { "formant_spread", "Spread" }, { "mix", "Mix" } });
          // Band: how far apart the comb's two cuts (or its band's edges) sit.
          filterFace({ "comb" },
                     { { "cutoff", "Cutoff" }, { "resonance", "Reso" }, { "blend", "Blend" },
                       { "blend_transpose", "Band" }, { "mix", "Mix" }, { "keytrack", "Key Trk" } });
        }

        // Effects: a 1071 x 270 panel, the first 58 units being the strip.
        list.push_back({ { "fx.compressor" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "enabled_bands", Style::kChoiceText, 70, 22, 190, 60 },
                           { "mix", Style::kKnob, 268, 2, 120, 128, "Mix" },
                           { "low_gain", Style::kKnob, 70, 133, 105, 132, "Low" },
                           { "band_gain", Style::kKnob, 170, 133, 105, 132, "Band" },
                           { "high_gain", Style::kKnob, 270, 133, 105, 132, "High" },
                           { "attack", Style::kKnob, 925, 2, 120, 128, "Attack" },
                           { "release", Style::kKnob, 925, 133, 120, 132, "Release" },
                         },
                         { { Part::kCompressor, 405, 10, 495, 250 } },
                         { { "MODE", 95, 92, 140, 30 } },
                         {} });

        list.push_back({ { "fx.delay" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "style", Style::kChoiceText, 70, 152, 310, 60 },
                           { "feedback", Style::kKnob, 760, 2, 120, 128, "Feedback" },
                           { "dry_wet", Style::kKnob, 925, 2, 120, 128, "Mix" },
                           { "filter_cutoff", Style::kKnob, 760, 133, 120, 132, "Cutoff" },
                           { "filter_spread", Style::kKnob, 925, 133, 120, 132, "Spread" },
                         },
                         { { Part::kTempo, 70, 22, 150, 58, "frequency", "tempo", "sync" },
                           { Part::kTempo, 230, 22, 150, 58, "aux_frequency", "aux_tempo", "aux_sync" },
                           { Part::kDelayTaps, 405, 10, 330, 120 },
                           { Part::kDelayFilter, 405, 140, 330, 120 } },
                         { { "FREQUENCY", 135, 92, 180, 30 }, { "MODE", 175, 222, 100, 30 } },
                         {} });

        list.push_back({ { "fx.chorus" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "voices", Style::kValue, 160, 152, 110, 60, nullptr, Format::kWhole },
                           { "feedback", Style::kKnob, 715, 2, 115, 128, "Feedback" },
                           { "dry_wet", Style::kKnob, 830, 2, 115, 128, "Mix" },
                           { "mod_depth", Style::kKnob, 945, 2, 115, 128, "Depth" },
                           { "delay_1", Style::kKnob, 715, 133, 115, 132, "Delay 1" },
                           { "delay_2", Style::kKnob, 830, 133, 115, 132, "Delay 2" },
                           { "cutoff", Style::kKnob, 945, 133, 115, 132, "Cutoff" },
                         },
                         { { Part::kTempo, 100, 22, 230, 58, "frequency", "tempo", "sync" },
                           { Part::kChorus, 405, 10, 295, 250 } },
                         { { "FREQUENCY", 125, 92, 180, 30 }, { "VOICES", 155, 222, 120, 30 } },
                         {} });

        // Limiter: threshold, ceiling, release and look-ahead at the left; the level going in
        // and coming out against the ceiling, scrolling, with the reduction from the top.
        list.push_back({ { "fx.limiter" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "threshold", Style::kKnob, 70, 2, 118, 130, "Threshold" },
                           { "ceiling", Style::kKnob, 188, 2, 118, 130, "Ceiling" },
                           { "release", Style::kKnob, 70, 135, 118, 132, "Release" },
                           { "lookahead", Style::kChoiceText, 192, 160, 110, 44 },
                         },
                         { { Part::kLimiter, 322, 10, 738, 250 } },
                         { { "LOOK-AHEAD", 182, 214, 130, 28 } },
                         {} });

        // Table Shaper: the table's name over its curves at the left (a click opens the curve
        // browser), Drive, Frame, Bias and Mix, then Smooth, Phase, Overflow, DC and HQ.
        list.push_back({ { "fx.tableshaper", "insert.tableshaper" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "drive", Style::kKnob, 430, 2, 120, 128, "Drive" },
                           { "frame", Style::kKnob, 580, 2, 120, 128, "Frame" },
                           { "bias", Style::kKnob, 730, 2, 120, 128, "Bias" },
                           { "mix", Style::kKnob, 880, 2, 120, 128, "Mix" },
                           { "smooth", Style::kKnob, 430, 133, 120, 132, "Smooth" },
                           { "phase", Style::kKnob, 580, 133, 120, 132, "Phase" },
                           { "overflow", Style::kSelector, 725, 150, 200, 44 },
                           { "dc", Style::kTextToggle, 725, 224, 150, 34, "DC Filter" },
                           { "quality", Style::kTextToggle, 885, 224, 90, 34, "HQ" },
                         },
                         { { Part::kShapeName, 70, 10, 330, 44 }, { Part::kTableShaper, 70, 60, 330, 202 } },
                         { { "OVERFLOW", 765, 196, 120, 26 } },
                         {} });

        // Table Filter: the table's name over its response at the left (a click opens the
        // filter browser), Cutoff, Frame, Reso and Mix, then Key Trk, Drive and Phase.
        list.push_back({ { "fx.tablefilter", "insert.tablefilter" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "cutoff", Style::kKnob, 430, 2, 120, 128, "Cutoff", Format::kMidiHertz },
                           { "frame", Style::kKnob, 580, 2, 120, 128, "Frame" },
                           { "reso", Style::kKnob, 730, 2, 120, 128, "Reso" },
                           { "mix", Style::kKnob, 880, 2, 120, 128, "Mix" },
                           { "keytrack", Style::kKnob, 430, 133, 120, 132, "Key Trk" },
                           { "drive", Style::kKnob, 580, 133, 120, 132, "Drive" },
                           { "phase", Style::kSelector, 725, 150, 230, 44 },
                         },
                         { { Part::kShapeName, 70, 10, 330, 44 }, { Part::kTableFilter, 70, 60, 330, 202 } },
                         { { "PHASE", 780, 196, 120, 26 } },
                         {} });

        // Airwindows: the effect's name and Mix on the left; its controls (as many as it
        // has, named by it) in two rows of five.
        {
          // The effect's name and kind over a live picture of what it does; Mix beside it.
          // As the table effects: the name over a live picture of what the effect does at the
          // left, its controls in a grid at the right (placed for its count in nameAirwindows),
          // Blend the last of them.
          FaceSpec airwindows = { { "fx.airwindows" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                                  { { "mix", Style::kKnob, 880, 133, 120, 132, "Blend" } },
                                  { { Part::kAirwindows, 70, 10, 330, 44 }, { Part::kAirwindowsScope, 70, 60, 330, 202 } }, {}, {} };
          static const char* const kNames[] = { "control_1", "control_2", "control_3", "control_4", "control_5",
                                                "control_6", "control_7", "control_8", "control_9", "control_10" };
          for (int i = 0; i < 10; ++i)
            airwindows.items.push_back({ kNames[i], Style::kKnob, 430.0f + 150.0f * (i % 4), i < 4 ? 2.0f : 133.0f, 120, i < 4 ? 128.0f : 132.0f });
          list.push_back(airwindows);
        }

        list.push_back({ { "fx.flanger" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "phase_offset", Style::kKnob, 155, 133, 120, 132, "Offset" },
                           { "feedback", Style::kKnob, 760, 2, 120, 128, "Feedback" },
                           { "dry_wet", Style::kKnob, 925, 2, 120, 128, "Mix" },
                           { "center", Style::kKnob, 760, 133, 120, 132, "Center" },
                           { "mod_depth", Style::kKnob, 925, 133, 120, 132, "Depth" },
                         },
                         { { Part::kTempo, 100, 22, 230, 58, "frequency", "tempo", "sync" },
                           { Part::kSweep, 405, 10, 330, 250 } },
                         { { "FREQUENCY", 125, 92, 180, 30 } },
                         {} });

        list.push_back({ { "fx.phaser" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "phase_offset", Style::kKnob, 95, 133, 120, 132, "Offset" },
                           { "blend", Style::kKnob, 225, 133, 120, 132, "Blend" },
                           { "feedback", Style::kKnob, 760, 2, 120, 128, "Feedback" },
                           { "dry_wet", Style::kKnob, 925, 2, 120, 128, "Mix" },
                           { "center", Style::kKnob, 760, 133, 120, 132, "Center" },
                           { "mod_depth", Style::kKnob, 925, 133, 120, 132, "Depth" },
                         },
                         { { Part::kTempo, 100, 22, 230, 58, "frequency", "tempo", "sync" },
                           { Part::kSweep, 405, 10, 330, 250 } },
                         { { "FREQUENCY", 125, 92, 180, 30 } },
                         {} });

        list.push_back({ { "fx.distortion", "insert.distortion" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "type", Style::kChoiceText, 70, 22, 300, 60 },
                           { "drive", Style::kKnob, 95, 133, 120, 132, "Drive" },
                           { "mix", Style::kKnob, 225, 133, 120, 132, "Mix" },
                           { "filter_cutoff", Style::kKnob, 760, 2, 120, 128, "Cutoff" },
                           { "filter_resonance", Style::kKnob, 925, 2, 120, 128, "Resonance" },
                           { "filter_blend", Style::kKnob, 760, 133, 120, 132, "Blend" },
                           { "filter_order", Style::kChoiceText, 900, 160, 165, 56 },
                         },
                         { { Part::kDistortion, 405, 10, 330, 250 } },
                         { { "TYPE", 160, 92, 120, 30 }, { "FILTER", 925, 222, 120, 30 } },
                         {} });

        list.push_back({ { "fx.eq", "insert.eq" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "low_gain", Style::kKnob, 690, 2, 120, 128, "Low" },
                           { "band_gain", Style::kKnob, 810, 2, 120, 128, "Band" },
                           { "high_gain", Style::kKnob, 930, 2, 120, 128, "High" },
                           { "low_cutoff", Style::kKnob, 690, 133, 120, 132, "Low Freq" },
                           { "band_cutoff", Style::kKnob, 810, 133, 120, 132, "Band Freq" },
                           { "high_cutoff", Style::kKnob, 930, 133, 120, 132, "High Freq" },
                         },
                         { { Part::kEq, 70, 10, 600, 250 } },
                         {},
                         {} });

        list.push_back({ { "fx.reverb" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "size", Style::kKnob, 70, 2, 110, 128, "Size" },
                           { "decay_time", Style::kKnob, 180, 2, 110, 128, "Decay" },
                           { "delay", Style::kKnob, 290, 2, 110, 128, "Pre Delay" },
                           { "pre_low_cutoff", Style::kKnob, 70, 133, 110, 132, "Low Cut" },
                           { "pre_high_cutoff", Style::kKnob, 180, 133, 110, 132, "High Cut" },
                           { "chorus_amount", Style::kKnob, 290, 133, 110, 132, "Chorus" },
                           { "high_shelf_gain", Style::kKnob, 760, 2, 120, 128, "High Gain" },
                           { "dry_wet", Style::kKnob, 925, 2, 120, 128, "Mix" },
                           { "low_shelf_gain", Style::kKnob, 760, 133, 120, 132, "Low Gain" },
                           { "chorus_frequency", Style::kKnob, 925, 133, 120, 132, "Chorus Rate" },
                         },
                         { { Part::kReverb, 410, 10, 330, 250 } },
                         {},
                         {} });

        // Modulators: one height (570 units), the first 140 the strip.
        FaceSpec envelope = { { "mod.envelope" }, Face::Chrome::kModulatorStrip, 1210, 570, 140,
                              envelopeKnobs(),
                              { { Part::kEnvelope, 148, 8, 1056, 385 } },
                              {},
                              {} };
        list.push_back(envelope);

        // A generator's amp envelope: a drawer as wide as a source, under the caption.
        {
          FaceSpec amp = { { "mix.amp" }, Face::Chrome::kSourceStrip, 1434, 222, 65, {},
                           { { Part::kEnvelope, 72, 10, 590, 202 } }, {}, {} };
          const char* names[] = { "delay", "attack", "hold", "decay", "sustain", "release" };
          for (int i = 0; i < 6; ++i)
            amp.items.push_back({ names[i], Style::kKnob, 678.0f + 125.0f * i, 36, 118, 150 });
          list.push_back(amp);
        }

        list.push_back({ { "mod.lfo", "mod.lfo.global" }, Face::Chrome::kModulatorStrip, 1210, 570, 140,
                         {
                           { "phase", Style::kHSlider, 150, 420, 1054, 14 },
                           { "sync_type", Style::kChoiceText, 160, 446, 250, 64 },
                           { "smooth_time", Style::kKnob, 718, 440, 135, 122, "Smooth" },
                           { "delay_time", Style::kKnob, 888, 440, 135, 122, "Delay" },
                           { "stereo", Style::kKnob, 1058, 440, 135, 122, "Stereo" },
                         },
                         { { Part::kShapeName, 700, 8, 505, 58 },
                           { Part::kLfoShape, 150, 70, 1054, 342 },
                           { Part::kTempo, 425, 446, 265, 64, "frequency", "tempo", "sync" } },
                         { { "MODE", 210, 514, 150, 36 }, { "FREQUENCY", 450, 514, 215, 36 } },
                         {} });

        list.push_back({ { "mod.random", "mod.random.global" }, Face::Chrome::kModulatorStrip, 790, 570, 140,
                         {
                           { "sync_type", Style::kTextToggle, 175, 14, 260, 60, "Sync" },
                           { "stereo", Style::kTextToggle, 470, 14, 260, 60, "Stereo" },
                           { "style", Style::kChoiceText, 160, 368, 310, 82 },
                         },
                         { { Part::kRandom, 150, 84, 630, 262 },
                           { Part::kTempo, 480, 368, 290, 82, "frequency", "tempo", "sync" } },
                         { { "STYLE", 220, 458, 190, 36 }, { "FREQUENCY", 510, 458, 230, 36 } },
                         {} });

        list.push_back({ { "mod.macro" }, Face::Chrome::kNone, 200, 210, 0,
                         { { "value", Style::kKnob, 15, 10, 170, 195 } },
                         {},
                         {},
                         {} });

        list.push_back({ { "mix.gain", "fx.gain" }, Face::Chrome::kNone, 640, 130, 0,
                         {
                           { "gain", Style::kKnob, 10, 4, 120, 124, "Level" },
                           { "pan", Style::kKnob, 140, 4, 120, 124, "Pan" },
                           { "mute", Style::kTextToggle, 280, 40, 120, 50, "Mute" },
                         },
                         {},
                         {},
                         {} });
        // Filter Block: a row for each filter (type, variant, cutoff, resonance, key
        // tracking); at the right the shaper and its drive, then the layout, feedback and
        // balance.
        list.push_back({ { "insert.filters" }, Face::Chrome::kEffectStrip, 1071, 270, 58,
                         {
                           { "type_1", Style::kChoiceText, 66, 34, 236, 56 },
                           { "subtype_1", Style::kValue, 302, 36, 56, 50, nullptr, Format::kWhole },
                           { "cutoff_1", Style::kKnob, 362, 2, 110, 130, "Cutoff" },
                           { "resonance_1", Style::kKnob, 472, 2, 110, 130, "Reso" },
                           { "keytrack_1", Style::kKnob, 582, 2, 110, 130, "Key Trk" },
                           { "shaper", Style::kChoiceText, 700, 34, 220, 56 },
                           { "drive", Style::kKnob, 940, 2, 110, 130, "Drive" },
                           { "type_2", Style::kChoiceText, 66, 168, 236, 56 },
                           { "subtype_2", Style::kValue, 302, 170, 56, 50, nullptr, Format::kWhole },
                           { "cutoff_2", Style::kKnob, 362, 135, 110, 132, "Cutoff" },
                           { "resonance_2", Style::kKnob, 472, 135, 110, 132, "Reso" },
                           { "keytrack_2", Style::kKnob, 582, 135, 110, 132, "Key Trk" },
                           { "config", Style::kChoiceText, 700, 168, 130, 56 },
                           { "feedback", Style::kKnob, 832, 135, 110, 132, "Feedback" },
                           { "balance", Style::kKnob, 942, 135, 110, 132, "Balance" },
                         },
                         {},
                         { { "FILTER 1", 66, 4, 236, 28 }, { "SHAPER", 700, 4, 220, 28 }, { "FILTER 2", 66, 138, 236, 28 },
                           { "LAYOUT", 700, 138, 130, 28 } },
                         {} });

        // The further effects have no drawing of their own: their controls are laid out in
        // rows from their parameters, choices as selectors and the rest as knobs.
        for (const graph::ExtraEffect& extra : graph::extraEffects()) {
          FaceSpec face = { { std::string(extra.type->id) }, Face::Chrome::kEffectStrip, 1071, 270, 58, {}, {}, {}, {} };
          std::span<const graph::ParamSpec> params = extra.type->params;
          int count = static_cast<int>(params.size());
          int rows = count > 7 ? 2 : 1;
          int columns = (count + rows - 1) / rows;
          float cell = std::min(150.0f, 990.0f / columns);
          float left = 70.0f + (990.0f - cell * columns) * 0.5f;
          for (int i = 0; i < count; ++i) {
            const graph::ParamSpec& param = params[static_cast<size_t>(i)];
            int row = i / columns, column = i % columns;
            float x = left + cell * column;
            float y = rows == 1 ? 60.0f : row == 0 ? 2.0f : 135.0f;
            float height = rows == 1 ? 150.0f : row == 0 ? 130.0f : 132.0f;
            bool choice = param.details && param.details->string_lookup;
            const char* label = param.details ? param.details->display_name.c_str() : param.name.c_str();
            if (choice)
              face.items.push_back({ param.name.c_str(), Style::kChoiceText, x, y + height * 0.3f, cell, height * 0.4f });
            else
              face.items.push_back({ param.name.c_str(), Style::kKnob, x + 2.0f, y, cell - 4.0f, height, label });
          }
          list.push_back(face);
        }

        // Modulators' side strips are narrower than the positions above were drawn for:
        // everything beside the strip moves left with its edge.
        constexpr float kModulatorStrip = ModulatorStrip::kWidth;
        for (FaceSpec& spec : list) {
          if (spec.chrome != Face::Chrome::kModulatorStrip || spec.strip <= kModulatorStrip)
            continue;
          float shift = spec.strip - kModulatorStrip;
          spec.strip = kModulatorStrip;
          spec.width -= shift;
          for (FaceItem& item : spec.items)
            item.x -= shift;
          for (FacePart& part : spec.parts)
            part.x -= shift;
          for (FaceText& text : spec.texts)
            text.x -= shift;
          for (auto& area : spec.insets)
            area.setX(area.getX() - shift);
          for (auto& area : spec.headers)
            area.setX(area.getX() - shift);
        }
        return list;
      }();
      return specs;
    }

    const FaceSpec* findSpec(const std::string& type) {
      for (const FaceSpec& spec : faceSpecs()) {
        if (std::find(spec.types.begin(), spec.types.end(), type) != spec.types.end())
          return &spec;
      }
      return nullptr;
    }

    // The value as the parameter displays it (scaling and units), as a number.
    double displayNumber(const graph::ParamSpec& spec, float value) {
      const ValueDetails* details = spec.details;
      if (!details)
        return value;
      double adjusted = value;
      switch (details->value_scale) {
        case ValueDetails::kQuadratic: adjusted *= adjusted; break;
        case ValueDetails::kCubic: adjusted *= adjusted * adjusted; break;
        case ValueDetails::kQuartic: adjusted = adjusted * adjusted * adjusted * adjusted; break;
        case ValueDetails::kExponential: adjusted = std::pow(2.0, adjusted); break;
        case ValueDetails::kSquareRoot: adjusted = std::sqrt(std::max(adjusted, 0.0)); break;
        default: break;
      }
      adjusted += details->post_offset;
      if (details->display_invert && adjusted != 0.0)
        adjusted = 1.0 / adjusted;
      return adjusted * details->display_multiply;
    }

    float paramOf(UiContext& context, const std::string& module_id, const std::string& name, float fallback = 0.0f) {
      const patch::Module* module = context.patch().findModule(module_id);
      const graph::NodeType* type = module ? graph::findNodeType(module->type) : nullptr;
      if (!type)
        return fallback;
      for (const graph::ParamSpec& spec : type->params) {
        if (spec.name == name)
          return paramValue(*module, spec);
      }
      return fallback;
    }

    const graph::ParamSpec* specOf(UiContext& context, const std::string& module_id, const std::string& name) {
      const patch::Module* module = context.patch().findModule(module_id);
      const graph::NodeType* type = module ? graph::findNodeType(module->type) : nullptr;
      if (!type)
        return nullptr;
      for (const graph::ParamSpec& spec : type->params) {
        if (spec.name == name)
          return &spec;
      }
      return nullptr;
    }

    // The fill colour and boost of the part being painted (message thread only).
    juce::Colour g_fill_colour;
    float g_fill_boost = 1.6f;

    // A glow hugging the line on the side towards `baseline` (wavetables in the reference).
    void glowCurve(juce::Graphics& g, const juce::Path& curve, juce::Rectangle<float> area, juce::Colour colour,
                   float baseline) {
      juce::Path region(curve);
      region.lineTo(curve.getCurrentPosition().x, baseline);
      region.lineTo(area.getX(), baseline);
      region.closeSubPath();
      {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(region);
        // The fill is strongest far from the baseline and fades to nothing at it, on both sides.
        juce::Colour strong = g_fill_colour.withMultipliedAlpha(std::min(1.0f, g_fill_boost * 0.8f));
        juce::Colour none = strong.withAlpha(0.0f);
        auto above = area.withBottom(baseline);
        auto below = area.withTop(baseline);
        if (above.getHeight() > 0.5f) {
          g.setGradientFill(juce::ColourGradient(strong, 0.0f, above.getY(), none, 0.0f, baseline, false));
          g.fillRect(above);
        }
        if (below.getHeight() > 0.5f) {
          g.setGradientFill(juce::ColourGradient(none, 0.0f, baseline, strong, 0.0f, below.getBottom(), false));
          g.fillRect(below);
        }
      }
      g.setColour(colour);
      g.strokePath(curve, juce::PathStrokeType(1.2f));
    }

    // Set while a display part paints over a well already drawn for it (no second shadow).
    bool g_well_drawn = false;

    // A display sunk into the panel (a two-tone theme's): a shadow under its top edge.
    void insetDisplay(juce::Graphics& g, juce::Rectangle<float> area, float corner) {
      if (!activeTheme().inset_displays || g_well_drawn)
        return;
      juce::Graphics::ScopedSaveState state(g);
      juce::Path shape;
      shape.addRoundedRectangle(area, corner);
      g.reduceClipRegion(shape);
      float depth = std::min(8.0f, area.getHeight() * 0.25f);
      g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.55f), 0.0f, area.getY(), juce::Colours::transparentBlack,
                                             0.0f, area.getY() + depth, false));
      g.fillRect(area.withHeight(depth));
      g.setColour(juce::Colours::black.withAlpha(0.6f));
      g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
    }

    void fillDisplay(juce::Graphics& g, juce::Rectangle<float> area, int vertical_lines = 8) {
      g.setColour(colours::kDisplay);
      g.fillRoundedRectangle(area, 7.0f);
      insetDisplay(g, area, 7.0f);
      g.setColour(themed(0x20bbbbbb)); // Widget Accent 1
      for (int i = 1; i < vertical_lines; ++i) {
        float x = area.getX() + area.getWidth() * i / vertical_lines;
        g.drawVerticalLine(juce::roundToInt(x), area.getY() + 2.0f, area.getBottom() - 2.0f);
      }
    }

    // Fills under a curve with the section colour fading downwards, then strokes it.
    // The skin's widget fill: the fill colour boosted at the line, fading out towards the far
    // edge (fill fade 1), under a 1 px line.
    void fillCurve(juce::Graphics& g, const juce::Path& curve, juce::Rectangle<float> area, juce::Colour colour,
                   float baseline) {
      juce::Path fill(curve);
      fill.lineTo(curve.getCurrentPosition().x, baseline);
      fill.lineTo(area.getX(), baseline);
      fill.closeSubPath();
      juce::Colour top = g_fill_colour.withMultipliedAlpha(g_fill_boost);
      g.setGradientFill(juce::ColourGradient(top, 0.0f, area.getY(), top.withAlpha(0.0f), 0.0f, area.getBottom(), false));
      g.fillPath(fill);
      g.setColour(colour);
      g.strokePath(curve, juce::PathStrokeType(1.3f));
    }

    // The reference's line "boost": a position moving along a curve leaves the stretch it
    // crossed thicker and its fill brighter, fading tick by tick. The reference runs at
    // 60 frames a second and this at 30, so its per-frame decays are squared here.
    class Trail {
      public:
        static constexpr int kCells = 128;
        // Fades everything by `decay`, then lights what the position swept since the last
        // tick as a ramp from `floor` up to 1 at the newest point.
        void advance(bool live, float position, float decay, float floor = 0.0f, bool wraps = false) {
          for (float& cell : cells_)
            cell *= decay;
          if (!live) {
            was_live_ = false;
            return;
          }
          position = juce::jlimit(0.0f, 1.0f, position);
          float from = was_live_ ? last_ : position;
          last_ = position;
          was_live_ = true;
          int first = juce::jlimit(0, kCells - 1, static_cast<int>(from * kCells));
          int final = juce::jlimit(0, kCells - 1, static_cast<int>(position * kCells));
          int count = final - first;
          if (count < 0) {
            if (!wraps)
              return; // a retrigger: nothing was crossed
            count += kCells;
          }
          if (count > kCells / 2)
            return; // too far to have been one sweep
          for (int k = 0; k <= count; ++k) {
            float level = count == 0 ? 1.0f : floor + (1.0f - floor) * k / count;
            float& cell = cells_[static_cast<size_t>((first + k) % kCells)];
            cell = std::max(cell, level);
          }
        }
        float last() const { return last_; }
        // Forgets where the position was, so the next advance lights only its landing point.
        void jump() { was_live_ = false; }
        bool glowing() const {
          for (float cell : cells_)
            if (cell > 0.02f)
              return true;
          return false;
        }
        // Thickens the lit stretches of a curve (y for x in [0, 1]) and brightens the fill
        // under them: line width x (1 + line_boost x level), fill alpha x fill_boost x level.
        template <typename Point>
        void draw(juce::Graphics& g, juce::Colour line, juce::Colour fill, float width, float line_boost, float fill_boost,
                  float baseline, Point&& point) const {
          for (int i = 0; i < kCells; ++i) {
            float level = cells_[static_cast<size_t>(i)];
            if (level <= 0.02f)
              continue;
            juce::Point<float> a = point(static_cast<float>(i) / kCells);
            juce::Point<float> b = point(static_cast<float>(i + 1) / kCells);
            // Columns meet on whole pixels, so neighbours leave neither a gap nor a seam.
            float left = std::floor(a.x), right = std::floor(b.x);
            if (right <= left)
              right = left + 1.0f;
            juce::Path column;
            column.startNewSubPath(left, a.y);
            column.lineTo(right, b.y);
            column.lineTo(right, baseline);
            column.lineTo(left, baseline);
            column.closeSubPath();
            g.setColour(fill.withMultipliedAlpha(juce::jlimit(0.0f, 1.0f, fill_boost * level)));
            g.fillPath(column);
            g.setColour(line);
            g.drawLine(juce::Line<float>(a, b), width * (1.0f + line_boost * level));
          }
        }

      private:
        std::array<float, kCells> cells_{};
        float last_ = 0.0f;
        bool was_live_ = false;
    };

    // The ring that rides a curve at the live position: 9 px across, about 2 px thick, its
    // inside the line colour pulled a fifth of the way from the background.
    void drawMarker(juce::Graphics& g, juce::Point<float> at, juce::Colour colour, float scale, float alpha = 1.0f) {
      float diameter = 9.0f * scale;
      float thickness = diameter * 0.225f;
      auto ring = juce::Rectangle<float>(diameter, diameter).withCentre(at);
      g.setColour(colours::kDisplay.interpolatedWith(colour.withAlpha(1.0f), 0.2f).withAlpha(alpha));
      g.fillEllipse(ring);
      g.setColour(colour.withMultipliedAlpha(alpha));
      g.drawEllipse(ring.reduced(thickness * 0.5f), thickness);
    }

    // ---------------------------------------------------------------- parts

    class PartBase : public juce::Component {
      public:
        PartBase(UiContext& context, std::string module_id, juce::Colour colour) :
            context_(context), module_id_(std::move(module_id)), colour_(colour) {
          if (const patch::Module* module = context_.patch().findModule(module_id_)) {
            type_ = module->type;
            theme_ = skin::theme(module->type);
          }
          colour_ = theme_.line;
        }
        // A display is drawn on the display surface (a two-tone theme's dark well); a selector
        // or a readout on the panel says it is not one.
        virtual bool isDisplay() const { return true; }
        void paint(juce::Graphics& g) final {
          ScopedSurface surface(isDisplay() ? Surface::kDisplay : currentSurface());
          // The section's colours as they are on this surface.
          if (!type_.empty() && themeHasSurfaces()) {
            theme_ = skin::theme(type_);
            colour_ = theme_.line;
          }
          // A two-tone theme's displays are wells sunk into the deck, whether or not the part
          // fills a background of its own.
          if (isDisplay() && themeHasSurfaces()) {
            auto area = getLocalBounds().toFloat();
            g.setColour(colours::kDisplay);
            g.fillRoundedRectangle(area, 7.0f);
            insetDisplay(g, area, 7.0f);
            g_well_drawn = true;
          }
          paintPart(g);
          g_well_drawn = false;
        }
        virtual void paintPart(juce::Graphics& g) = 0;
        // Painting uses this part's theme for curve fills.
        void useTheme() const {
          g_fill_colour = theme_.fill;
          g_fill_boost = theme_.fill_boost;
        }
        // The value to draw: what the engine is using right now when something modulates the
        // parameter (so displays move with it), else the patch's value.
        float param(const char* name, float fallback = 0.0f) const {
          float value = current(name, fallback);
          watch(name, value);
          return value;
        }
        float current(const std::string& name, float fallback = 0.0f) const {
          float live = 0.0f;
          if (context_.liveParam(module_id_, name, live))
            return live;
          return paramOf(context_, module_id_, name, fallback);
        }
        float setting(const char* name, float fallback = 0.0f) const { return paramOf(context_, module_id_, name, fallback); }

        // Called on the animation tick: repaints when anything this part drew from has moved.
        virtual void animate() {
          bool moved = false;
          for (auto& [name, shown] : watched_)
            moved = moved || std::abs(current(name, shown) - shown) > 1e-4f;
          if (moved || always_animates_)
            repaint();
        }
        // A patch change may add or remove modulation: watch again from the next paint.
        void forget() { watched_.clear(); }

      protected:
        void watch(const char* name, float value) const {
          for (auto& entry : watched_) {
            if (entry.first == name) {
              entry.second = value;
              return;
            }
          }
          watched_.push_back({ name, value });
        }
        // Parts that draw from live outputs (phases, meters) repaint every tick while sounding.
        bool always_animates_ = false;
        mutable std::vector<std::pair<std::string, float>> watched_;

        UiContext& context_;
        std::string module_id_;
        juce::Colour colour_;
        SectionTheme theme_;
        std::string type_; // the module's type, for its section colours
    };

    // "<  name  >" over a display: arrows step, the name opens a menu.
    void paintNameHeader(juce::Graphics& g, juce::Rectangle<float> header, const juce::String& name) {
      skin::drawChevron(g, header.removeFromLeft(header.getHeight()), false, colours::kText);
      skin::drawChevron(g, header.removeFromRight(header.getHeight()), true, colours::kText);
      g.setColour(colours::kText);
      g.setFont(fonts::light(juce::jlimit(12.0f, 22.0f, header.getHeight() * 0.66f)));
      g.drawFittedText(name, header.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }

    int headerZone(juce::Rectangle<float> header, float x) {
      if (x < header.getX() + header.getHeight())
        return -1;
      if (x > header.getRight() - header.getHeight())
        return 1;
      return 0;
    }

    class WavePart : public PartBase {
      public:
        WavePart(UiContext& context, std::string id, juce::Colour colour, FaceHost host) :
            PartBase(context, std::move(id), colour), host_(std::move(host)) { }

        juce::Rectangle<float> header() const {
          return getLocalBounds().toFloat().removeFromTop(getHeight() * 0.2f).reduced(getWidth() * 0.02f, 0.0f);
        }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRect(bounds);
          const patch::Module* module = context_.patch().findModule(module_id_);
          juce::String name = "Init";
          if (module && module->state.is_object() && module->state.count("name") && module->state["name"].is_string() &&
              !module->state["name"].get<std::string>().empty())
            name = module->state["name"].get<std::string>();

          graph::Node* node = context_.host().builder().node(module_id_);
          Wavetable* wavetable = node ? graph::nodeWavetable(*node) : nullptr;
          auto plot = bounds.withTrimmedTop(bounds.getHeight() * 0.2f).withTrimmedBottom(bounds.getHeight() * 0.2f);
          if (wavetable) {
            int num_frames = std::max(1, wavetable->getAllData()->num_frames);
            float position = param("wave_frame") / std::max(1.0f, specMax("wave_frame"));
            int current = juce::jlimit(0, num_frames - 1, juce::roundToInt(position * (num_frames - 1)));
            int size = Wavetable::kWaveformSize;
            // The frame being played is drawn as the oscillator will sound it: through the
            // spectral morph and the phase distortion at their live amounts.
            const mono_float* sounding = warped(wavetable, current);
            auto trace = [&](int frame_index, juce::Rectangle<float> area) {
              juce::Path path;
              const mono_float* frame = frame_index == current && sounding ? sounding : wavetable->getBuffer(frame_index);
              float amplitude = area.getHeight() * 0.45f;
              int step = std::max(1, size / std::max(64, juce::roundToInt(area.getWidth())));
              for (int i = 0; i <= size; i += step) {
                float x = area.getX() + area.getWidth() * i / size;
                float y = area.getCentreY() - frame[i % size] * amplitude;
                if (i == 0)
                  path.startNewSubPath(x, y);
                else
                  path.lineTo(x, y);
              }
              return path;
            };
            if (view_ == 2) {
              // Spectrum: the sounding frame's harmonics on a log axis, tilted 3 dB an octave
              // and mirrored about the centre line (the reference's third view).
              const mono_float* samples = sounding ? sounding : wavetable->getBuffer(current);
              for (int i = 0; i < size; ++i)
                spectrum_frame_.time_domain[i] = samples[i];
              spectrum_frame_.toFrequencyDomain();
              const float octaves = 10.0f;
              juce::Path upper, lower;
              int points = std::max(64, juce::roundToInt(plot.getWidth()));
              for (int i = 0; i <= points; ++i) {
                float t = static_cast<float>(i) / points;
                float position = std::pow(2.0f, t * octaves);
                int bin = juce::jlimit(1, size / 2 - 2, static_cast<int>(position));
                float fraction = juce::jlimit(0.0f, 1.0f, position - bin);
                float magnitude = std::abs(spectrum_frame_.frequency_domain[bin]) * (1.0f - fraction) +
                    std::abs(spectrum_frame_.frequency_domain[bin + 1]) * fraction;
                float db = 20.0f * std::log10(std::max(1e-7f, magnitude / size)) + t * 11.0f * 3.0f;
                float level = juce::jlimit(0.0f, 1.0f, (db + 30.0f) / 80.0f + 0.4f);
                float x = plot.getX() + plot.getWidth() * t;
                float reach = level * plot.getHeight() * 0.48f;
                if (i == 0) {
                  upper.startNewSubPath(x, plot.getCentreY() - reach);
                  lower.startNewSubPath(x, plot.getCentreY() + reach);
                } else {
                  upper.lineTo(x, plot.getCentreY() - reach);
                  lower.lineTo(x, plot.getCentreY() + reach);
                }
              }
              glowCurve(g, upper, plot, colour_, plot.getCentreY());
              glowCurve(g, lower, plot, colour_, plot.getCentreY());
            } else if (view_ == 1 && num_frames > 1) {
              int shown = std::min(16, num_frames);
              float depth = plot.getHeight() * 0.3f;
              auto back = plot.withTrimmedTop(depth).withTrimmedRight(depth);
              for (int k = shown - 1; k >= 0; --k) {
                int frame_index = k * (num_frames - 1) / (shown - 1);
                float offset = depth * k / (shown - 1);
                g.setColour(colour_.withAlpha(0.18f));
                g.strokePath(trace(frame_index, back.translated(offset, -offset)), juce::PathStrokeType(1.0f));
              }
              float offset = depth * current / (num_frames - 1);
              g.setColour(colour_);
              g.strokePath(trace(current, back.translated(offset, -offset)), juce::PathStrokeType(1.8f));
            } else {
              glowCurve(g, trace(current, plot), plot, colour_, plot.getCentreY());
            }
          }
          paintNameHeader(g, header(), name);

          // "2D" / "3D" and the edit pencil.
          auto footer = bounds.removeFromBottom(bounds.getHeight() * 0.2f).reduced(bounds.getWidth() * 0.02f, 0.0f);
          g.setColour(colours::kBrightText);
          g.setFont(fonts::label(juce::jlimit(11.0f, 20.0f, footer.getHeight() * 0.6f)));
          g.drawText(view_ == 0 ? "2D" : view_ == 1 ? "3D" : "SP", footer, juce::Justification::centredLeft);
          drawPencil(g, pencilArea());
        }

        void mouseDown(const juce::MouseEvent& event) override {
          if (event.mods.isPopupMenu()) {
            if (host_.showWaveMenu)
              host_.showWaveMenu();
            return;
          }
          auto position = event.position;
          if (header().contains(position)) {
            int zone = headerZone(header(), position.x);
            if (zone != 0 && host_.stepBasicShape)
              host_.stepBasicShape(zone);
            else if (host_.showShapeBrowser)
              host_.showShapeBrowser(*this);
            else if (host_.showWaveMenu)
              host_.showWaveMenu();
            return;
          }
          if (pencilArea().contains(position)) {
            if (host_.editWavetable)
              host_.editWavetable();
            return;
          }
          auto footer = getLocalBounds().toFloat().removeFromBottom(getHeight() * 0.2f);
          if (footer.contains(position) && position.x < getWidth() * 0.15f) {
            view_ = (view_ + 1) % 3; // 2D, 3D, spectrum
            repaint();
          }
        }

        void mouseDoubleClick(const juce::MouseEvent&) override {
          if (host_.editWavetable)
            host_.editWavetable();
        }

      private:
        float specMax(const char* name) const {
          const graph::ParamSpec* spec = specOf(context_, module_id_, name);
          return spec ? spec->max : 1.0f;
        }

        juce::Rectangle<float> pencilArea() const {
          float size = getHeight() * 0.16f;
          return { getWidth() - size * 1.4f, getHeight() - size * 1.25f, size, size };
        }

        static void drawPencil(juce::Graphics& g, juce::Rectangle<float> area) {
          juce::Path pencil;
          float w = area.getWidth();
          pencil.addRectangle(-w * 0.12f, -w * 0.5f, w * 0.24f, w * 0.75f);
          pencil.addTriangle(-w * 0.12f, w * 0.27f, w * 0.12f, w * 0.27f, 0.0f, w * 0.5f);
          pencil.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi * 0.25f)
                                    .translated(area.getCentreX(), area.getCentreY()));
          g.setColour(colours::kBrightText.withAlpha(0.85f));
          g.fillPath(pencil);
        }

        FaceHost host_;
        // The oscillator's own morph and distortion, run on one frame for display (as the
        // reference's wavetable view does).
        const mono_float* warped(Wavetable* wavetable, int frame) {
          int morph_type = juce::roundToInt(setting("spectral_morph_type"));
          int distortion_type = juce::roundToInt(setting("distortion_type"));
          if (morph_type == SynthOscillator::kNoSpectralMorph && distortion_type == SynthOscillator::kNone)
            return nullptr;
          if (!transform_) {
            transform_ = std::make_unique<FourierTransform>(WaveFrame::kWaveformBits);
            spectrum_ = std::make_unique<poly_float[]>(SynthOscillator::kSpectralBufferSize);
          }
          poly_float morph = juce::jlimit(0.0f, 1.0f, param("spectral_morph_amount"));
          SynthOscillator::setSpectralMorphValues(static_cast<SynthOscillator::SpectralMorph>(morph_type), &morph, 1, false);
          poly_float distortion = juce::jlimit(0.0f, 1.0f, param("distortion_amount"));
          auto distortion_kind = static_cast<SynthOscillator::DistortionType>(distortion_type);
          SynthOscillator::setDistortionValues(distortion_kind, &distortion, 1, false);
          poly_int distortion_phase = 0;
          if (SynthOscillator::usesDistortionPhase(distortion_kind))
            distortion_phase = utils::toInt(poly_float(param("distortion_phase")) * UINT_MAX - INT_MAX);

          const Wavetable::WavetableData* data = wavetable->getAllData();
          frame = juce::jlimit(0, std::max(0, data->num_frames - 1), frame);
          std::fill_n(spectrum_.get(), SynthOscillator::kSpectralBufferSize, poly_float(0.0f));
          SynthOscillator::runSpectralMorph(static_cast<SynthOscillator::SpectralMorph>(morph_type), morph[0], data, frame,
                                            spectrum_.get(), transform_.get());
          const mono_float* buffer = reinterpret_cast<const mono_float*>(spectrum_.get() + 1);
          const int size = Wavetable::kWaveformSize;
          poly_float spread(1.0f, 2.0f, 3.0f, 4.0f);
          float delta = 1.0f / size;
          for (int i = 0; i < size - poly_float::kSize + 1; i += poly_float::kSize) {
            poly_float t = (spread + i) * delta;
            poly_int original = utils::toInt(t * UINT_MAX - INT_MAX) + INT_MAX;
            poly_int adjusted = SynthOscillator::adjustPhase(distortion_kind, original, distortion, distortion_phase);
            poly_float window = SynthOscillator::getPhaseWindow(distortion_kind, original, adjusted);
            adjusted += distortion_phase;
            poly_float value = window * SynthOscillator::interpolate(buffer, adjusted);
            for (int v = 0; v < poly_float::kSize; ++v)
              warped_[static_cast<size_t>(i + v)] = value[v];
          }
          return warped_.data();
        }

        std::unique_ptr<FourierTransform> transform_;
        std::unique_ptr<poly_float[]> spectrum_;
        std::array<mono_float, Wavetable::kWaveformSize + 8> warped_{};
        int view_ = 0; // 0: 2D, 1: 3D, 2: spectrum
        WaveFrame spectrum_frame_;
    };

    class SamplePart : public PartBase {
      public:
        SamplePart(UiContext& context, std::string id, juce::Colour colour, FaceHost host) :
            PartBase(context, std::move(id), colour), host_(std::move(host)) { }

        juce::Rectangle<float> header() const {
          return getLocalBounds().toFloat().removeFromTop(getHeight() * 0.24f).reduced(getWidth() * 0.02f, 0.0f);
        }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(bounds, 3.0f);
          graph::Node* node = context_.host().builder().node(module_id_);
          // The granular generator shows one of its four slots; an empty one says so.
          int slot = slots() ? juce::jlimit(0, GrainGenerator::kNumSlots - 1, host_.sampleSlot ? host_.sampleSlot() : 0) : 0;
          Sample* sample = !node ? nullptr : slots() ? graph::nodeSampleSlot(*node, slot) : graph::nodeSample(*node);
          juce::String name = slots() ? "Slot " + juce::String(slot + 1) + ": Empty" : juce::String("Sample");
          if (sample) {
            name = sample->getName();
            int length = sample->originalLength();
            const mono_float* data = length > 0 ? sample->buffer() : nullptr;
            auto plot = bounds.withTrimmedTop(bounds.getHeight() * 0.25f).reduced(2.0f);
            if (data) {
              int width = juce::roundToInt(plot.getWidth());
              juce::Path path;
              float mid = plot.getCentreY();
              float half = plot.getHeight() * 0.5f;
              for (int x = 0; x < width; ++x) {
                int from = static_cast<int>(static_cast<int64_t>(x) * length / width);
                int to = std::max(from + 1, static_cast<int>(static_cast<int64_t>(x + 1) * length / width));
                float peak = 0.0f;
                for (int i = from; i < to && i < length; i += std::max(1, (to - from) / 32))
                  // buffer() is the recording at its own rate, `length` samples long after
                  // its padding (reading at twice the index ran off the end of long samples).
                  peak = std::max(peak, std::abs(data[i + Sample::kBufferSamples - 1]));
                path.addRectangle(plot.getX() + x, mid - peak * half, 1.0f, std::max(1.0f, peak * half * 2.0f));
              }
              g.setGradientFill(juce::ColourGradient(colour_, 0.0f, plot.getY(), colour_.withAlpha(0.5f), 0.0f,
                                                     plot.getBottom(), false));
              g.fillPath(path);
            }
          }
          // Where playing starts, and the loop (unless it plays once through): the part
          // outside it dimmed, its crossfade as a wedge at the end.
          {
            auto plot = bounds.withTrimmedTop(bounds.getHeight() * 0.25f).reduced(2.0f);
            auto at = [&](float t) { return plot.getX() + juce::jlimit(0.0f, 1.0f, t) * plot.getWidth(); };
            const patch::Module* module = context_.patch().findModule(module_id_);
            bool spectral = module && module->type == "gen.spectral";
            bool grains = (module && module->type == "gen.grain") || spectral;
            if (spectral) {
              // Where playing starts in the recording.
              g.setColour(colours::kBrightText.withAlpha(0.6f));
              g.fillRect(at(param("position")) - 0.5f, plot.getY(), 1.0f, plot.getHeight());
            }
            else if (grains) {
              // Where grains come from: the position, and how far spray scatters them.
              float position = param("position", 0.25f);
              float spray = param("spray", 0.1f) * 0.5f;
              g.setColour(colours::kBrightText.withAlpha(0.1f));
              g.fillRect(at(position - spray), plot.getY(), at(position + spray) - at(position - spray), plot.getHeight());
              g.setColour(colours::kBrightText.withAlpha(0.6f));
              g.fillRect(at(position) - 0.5f, plot.getY(), 1.0f, plot.getHeight());
            }
            if (grains && !spectral && param("loop") > 0.5f) {
              // The loop grains stay inside: the rest dimmed.
              float from = param("loop_start"), to = std::max(from + 0.01f, param("loop_end", 1.0f));
              g.setColour(themed(0xff000000).withAlpha(0.35f));
              g.fillRect(plot.getX(), plot.getY(), at(from) - plot.getX(), plot.getHeight());
              g.fillRect(at(to), plot.getY(), plot.getRight() - at(to), plot.getHeight());
              g.setColour(colours::kBrightText.withAlpha(0.5f));
              g.fillRect(at(from) - 0.5f, plot.getY(), 1.0f, plot.getHeight());
              g.fillRect(at(to) - 0.5f, plot.getY(), 1.0f, plot.getHeight());
            }
            int mode = grains ? static_cast<int>(SamplerKernel::kOneShot) : juce::roundToInt(param("mode", 1.0f));
            float start = param("start");
            float loop_start = param("loop_start");
            float loop_end = std::max(loop_start, param("loop_end", 1.0f));
            if (mode != SamplerKernel::kOneShot) {
              g.setColour(themed(0xff000000).withAlpha(0.3f));
              if (mode != SamplerKernel::kReverse)
                g.fillRect(plot.getX(), plot.getY(), at(loop_start) - plot.getX(), plot.getHeight());
              g.fillRect(at(loop_end), plot.getY(), plot.getRight() - at(loop_end), plot.getHeight());
              g.setColour(colours::kBrightText.withAlpha(0.55f));
              if (mode != SamplerKernel::kReverse)
                g.fillRect(at(loop_start) - 0.5f, plot.getY(), 1.0f, plot.getHeight());
              g.fillRect(at(loop_end) - 0.5f, plot.getY(), 1.0f, plot.getHeight());
              float fade = mode == SamplerKernel::kLoop
                               ? std::min(loop_start, param("crossfade") * SamplerKernel::kMaxCrossfade * (loop_end - loop_start))
                               : 0.0f;
              if (fade > 0.002f) {
                juce::Path wedge;
                wedge.addTriangle(at(loop_end - fade), plot.getBottom(), at(loop_end), plot.getBottom(), at(loop_end),
                                  plot.getY());
                g.setColour(colours::kBrightText.withAlpha(0.12f));
                g.fillPath(wedge);
              }
            }
            if (!grains && (start > 0.002f || mode == SamplerKernel::kOneShot)) {
              // The start: a line with a flag at the top.
              float x = at(start);
              g.setColour(colour_);
              g.fillRect(x - 0.5f, plot.getY(), 1.0f, plot.getHeight());
              juce::Path flag;
              flag.addTriangle(x, plot.getY(), x + 6.0f, plot.getY() + 3.5f, x, plot.getY() + 7.0f);
              g.fillPath(flag);
            }
          }
          // Live: the playback position, with the stretch just played lit.
          {
            auto plot = bounds.withTrimmedTop(bounds.getHeight() * 0.25f).reduced(2.0f);
            auto top = [&](float t) { return juce::Point<float>(plot.getX() + t * plot.getWidth(), plot.getY()); };
            trail_.draw(g, colours::kBrightText.withAlpha(0.0f), colours::kBrightText.withAlpha(0.22f), 0.0f, 0.0f, 1.0f,
                        plot.getBottom(), top);
            if (live_) {
              g.setColour(colours::kBrightText.withAlpha(0.85f));
              g.fillRect(plot.getX() + phase_ * plot.getWidth() - 0.5f, plot.getY(), 1.0f, plot.getHeight());
            }
          }
          paintNameHeader(g, header(), name);
          if (slots()) {
            // The four slots: the one shown filled in, those holding a sample bright.
            g.setFont(fonts::label(10.0f));
            for (int s = 0; s < GrainGenerator::kNumSlots; ++s) {
              auto tab = slotTab(s).toFloat();
              bool holds = node && graph::nodeSampleSlot(*node, s) != nullptr;
              g.setColour(s == slot ? colour_ : colours::kPanel.withAlpha(0.85f));
              g.fillRoundedRectangle(tab, 2.5f);
              g.setColour(s == slot ? colours::kOutline : holds ? colours::kBrightText : colours::kDisabled);
              g.drawText(juce::String(s + 1), tab, juce::Justification::centred);
            }
          }
        }

        void animate() override {
          float encoded = 0.0f;
          bool live = context_.liveOutput(module_id_, 0, encoded) && encoded > 0.0f;
          float previous = phase_;
          float voice = std::floor(encoded);
          if (live)
            phase_ = juce::jlimit(0.0f, 1.0f, (encoded - voice) / utils::kPhaseEncodingMultiplier);
          if (live && (!live_ || voice != voice_))
            trail_.jump();
          voice_ = voice;
          // The same tail as the LFO's: shorter the faster the position moves.
          float step = std::abs(phase_ - previous) * 0.5f;
          float decay = live ? juce::jlimit(0.9f, 1.0f, 1.0f - step * 5.0f) : 0.9f;
          trail_.advance(live, phase_, decay * decay, decay, true);
          bool changed = live != live_ || live || trail_.glowing() || was_glowing_;
          was_glowing_ = trail_.glowing();
          live_ = live;
          PartBase::animate();
          if (changed)
            repaint();
        }

        void mouseDown(const juce::MouseEvent& event) override {
          // The arrows step through the sample library; anywhere else opens the sample menu.
          if (slots()) {
            for (int s = 0; s < GrainGenerator::kNumSlots; ++s) {
              if (slotTab(s).expanded(1).contains(event.getPosition())) {
                if (host_.setSampleSlot)
                  host_.setSampleSlot(s);
                repaint();
                return;
              }
            }
          }
          int zone = header().contains(event.position) ? headerZone(header(), event.position.x) : 0;
          if (zone != 0) {
            if (host_.stepSample)
              host_.stepSample(zone);
            return;
          }
          if (host_.showSampleMenu)
            host_.showSampleMenu();
          else if (host_.loadSample)
            host_.loadSample();
        }

      private:
        // Whether this is the granular generator, with its four sample slots.
        bool slots() const {
          const patch::Module* module = context_.patch().findModule(module_id_);
          return module && module->type == "gen.grain";
        }
        juce::Rectangle<int> slotTab(int slot) const {
          return { 6 + slot * 21, getHeight() - 20, 18, 15 };
        }

        FaceHost host_;
        Trail trail_;
        bool live_ = false;
        bool was_glowing_ = false;
        float voice_ = 0.0f;
        float phase_ = 0.0f;
    };

    // Approximate response of the filter (12 dB state variable; blend morphs low, band, high).
    // A filter's model and its style within the model.
    struct FilterChoice {
        graph::FilterModel model = graph::FilterModel::kAnalog;
        int style = 0;
        int styles = 1;
    };
    FilterChoice filterChoice(UiContext& context, const std::string& module_id) {
      FilterChoice choice;
      const patch::Module* module = context.patch().findModule(module_id);
      if (module)
        graph::filterModelOf(module->type, &choice.model);
      choice.styles = static_cast<int>(graph::filterStyles(choice.model).size());
      choice.style = juce::jlimit(0, choice.styles - 1, juce::roundToInt(paramOf(context, module_id, "style", 0.0f)));
      return choice;
    }

    // The response of the filter as it is set: measured from the model's own filter, so each
    // model and style draws its own shape and moves with every control.
    class FilterPart : public PartBase {
      public:
        using PartBase::PartBase;

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          fillDisplay(g, bounds, 0);
          auto plot = bounds;
          FilterChoice choice = filterChoice(context_, module_id_);
          graph::FilterSettings settings;
          settings.cutoff = param("cutoff", 60.0f);
          settings.resonance = param("resonance", 0.5f);
          settings.drive = param("drive", 0.0f);
          settings.blend = param("blend", 0.0f);
          settings.style = static_cast<float>(choice.style);
          settings.blend_transpose = param("blend_transpose", 42.0f);
          settings.formant_x = param("formant_x", 0.5f);
          settings.formant_y = param("formant_y", 0.5f);
          settings.formant_transpose = param("formant_transpose", 0.0f);
          settings.formant_resonance = param("formant_resonance", 0.85f);
          settings.formant_spread = param("formant_spread", 0.0f);
          int points = juce::jlimit(48, 220, juce::roundToInt(plot.getWidth() / 2.0f));
          std::array<float, 12> key = { static_cast<float>(choice.model), settings.cutoff, settings.resonance, settings.drive,
                                        settings.blend, settings.style, settings.blend_transpose, settings.formant_x,
                                        settings.formant_y, settings.formant_transpose, settings.formant_resonance,
                                        settings.formant_spread };
          if (key != key_ || static_cast<int>(gains_.size()) != points + 1) {
            key_ = key;
            gains_.assign(static_cast<size_t>(points + 1), 1.0f);
            graph::filterResponse(choice.model, settings, gains_.data(), points + 1);
          }
          juce::Path curve;
          for (int i = 0; i <= points; ++i) {
            float t = static_cast<float>(i) / points;
            // Unity sits 60% of the way down; the slope runs off the bottom edge.
            float db = juce::jlimit(-44.0f, 50.0f, 20.0f * std::log10(std::max(gains_[static_cast<size_t>(i)], 1e-4f)));
            float y = plot.getY() + plot.getHeight() * (1.0f - (db + 36.0f) / 90.0f);
            float x = plot.getX() + plot.getWidth() * t;
            if (i == 0)
              curve.startNewSubPath(x, y);
            else
              curve.lineTo(x, y);
          }
          juce::Graphics::ScopedSaveState state(g);
          juce::Path clip;
          clip.addRoundedRectangle(bounds, 7.0f);
          g.reduceClipRegion(clip);
          fillCurve(g, curve, plot, colour_, bounds.getBottom() + 40.0f);
          if (choice.model == graph::FilterModel::kFormant) {
            // The formant filter is a pad: a dot where the vowel sits.
            float size = juce::jlimit(6.0f, 10.0f, bounds.getHeight() * 0.05f);
            juce::Point<float> at(bounds.getX() + settings.formant_x * bounds.getWidth(),
                                  bounds.getBottom() - settings.formant_y * bounds.getHeight());
            g.setColour(colour_.withAlpha(1.0f));
            g.drawEllipse(juce::Rectangle<float>(size, size).withCentre(at), 1.4f);
          }
        }

        // Drag: x sets the cutoff, y the resonance. On the formant filter, x and y move the vowel.
        void mouseDown(const juce::MouseEvent& event) override {
          if (event.mods.isPopupMenu())
            return;
          context_.editor().beginGesture();
          mouseDrag(event);
        }
        void mouseDrag(const juce::MouseEvent& event) override {
          if (event.mods.isPopupMenu())
            return;
          float x = juce::jlimit(0.0f, 1.0f, event.position.x / std::max(1, getWidth()));
          float y = juce::jlimit(0.0f, 1.0f, 1.0f - event.position.y / std::max(1, getHeight()));
          if (filterChoice(context_, module_id_).model == graph::FilterModel::kFormant) {
            context_.editor().setParam(module_id_, "formant_x", x);
            context_.editor().setParam(module_id_, "formant_y", y);
            repaint();
            return;
          }
          const graph::ParamSpec* cutoff = specOf(context_, module_id_, "cutoff");
          const graph::ParamSpec* resonance = specOf(context_, module_id_, "resonance");
          if (!cutoff || !resonance)
            return;
          float note = utils::frequencyToMidiNote(20.0f * std::pow(1000.0f, x));
          context_.editor().setParam(module_id_, "cutoff", juce::jlimit(cutoff->min, cutoff->max, note));
          context_.editor().setParam(module_id_, "resonance", resonance->min + y * (resonance->max - resonance->min));
          repaint();
        }
        void mouseUp(const juce::MouseEvent& event) override {
          if (!event.mods.isPopupMenu())
            context_.editor().endGesture();
        }

      private:
        std::array<float, 12> key_ = {};
        std::vector<float> gains_;
    };

    // The envelope's shape, with draggable points (attack, decay/sustain and release) and a
    // handle in the middle of each of those stages that bends it (double-click: back to the
    // default bend).
    class EnvelopePart : public PartBase {
      public:
        using PartBase::PartBase;

        struct Shape {
            float delay, attack, hold, decay, sustain, release, window;
            // The stages' bends, as the engine takes them (attack_power, decay_power,
            // release_power): positive bows a stage upward, negative sags it.
            float attack_power, decay_power, release_power;
        };

        // The curve parameters, their defaults and the dragged handle that sets each.
        static constexpr const char* kPowerNames[3] = { "attack_power", "decay_power", "release_power" };
        static constexpr float kPowerDefaults[3] = { 0.0f, -2.0f, -2.0f };
        static constexpr float kMaxPower = 20.0f;

        // How far through a stage the level is at `x` (0 to 1) of its time: the engine's
        // futils::powerScale.
        static float bend(float x, float power) {
          if (std::abs(power) < 0.01f)
            return x;
          return (std::exp(power * x) - 1.0f) / (std::exp(power) - 1.0f);
        }

        Shape shape() const {
          auto time = [&](const char* name) {
            float v = param(name);
            return v * v * v * v; // upstream quartic time curve
          };
          Shape s{ time("delay"),
                   time("attack"),
                   time("hold"),
                   time("decay"),
                   juce::jlimit(0.0f, 1.0f, param("sustain")),
                   time("release"),
                   0.0f,
                   param(kPowerNames[0], kPowerDefaults[0]),
                   param(kPowerNames[1], kPowerDefaults[1]),
                   param(kPowerNames[2], kPowerDefaults[2]) };
          float total = s.delay + s.attack + s.hold + s.decay + s.release;
          s.window = std::max(1.0f, total * 1.25f + 0.3f);
          return s;
        }

        juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(8.0f, 10.0f); }

        // x positions of: attack end, hold end, decay end, release start, release end.
        std::array<float, 5> points(const Shape& s) const {
          auto area = plot();
          float scale = area.getWidth() / s.window;
          float sustain_time = s.window * 0.12f;
          float a = area.getX() + (s.delay + s.attack) * scale;
          float h = a + s.hold * scale;
          float d = h + s.decay * scale;
          float r = d + sustain_time * scale;
          return { a, h, d, r, r + s.release * scale };
        }

        // The level `x` (0 to 1) of the way through stage `stage` (0 attack, 1 decay, 2 release),
        // as the engine moves it: the attack's bend is negated, so that for every stage a
        // positive bend bows the line upward.
        static float stageLevel(const Shape& s, int stage, float x) {
          switch (stage) {
            case 0: return bend(x, -s.attack_power);
            case 1: return 1.0f - (1.0f - s.sustain) * bend(x, s.decay_power);
            default: return s.sustain * (1.0f - bend(x, s.release_power));
          }
        }

        // Where each stage's bend handle sits: the middle of the stage, on the curve.
        std::array<juce::Point<float>, 3> bendHandles(const Shape& s) const {
          auto area = plot();
          auto p = points(s);
          float start = area.getX() + s.delay * (area.getWidth() / s.window);
          auto y = [&](float level) { return area.getBottom() - level * area.getHeight(); };
          return { juce::Point<float>((start + p[0]) * 0.5f, y(stageLevel(s, 0, 0.5f))),
                   juce::Point<float>((p[1] + p[2]) * 0.5f, y(stageLevel(s, 1, 0.5f))),
                   juce::Point<float>((p[3] + p[4]) * 0.5f, y(stageLevel(s, 2, 0.5f))) };
        }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          fillDisplay(g, bounds, 8);
          Shape s = shape();
          auto area = plot();
          auto p = points(s);
          auto y = [&](float level) { return area.getBottom() - level * area.getHeight(); };
          // Time ticks along the bottom.
          g.setColour(colours::kDimText.withAlpha(0.7f));
          g.setFont(fonts::label(juce::jlimit(9.0f, 12.0f, bounds.getHeight() * 0.04f)));
          for (int i = 1; i < 8; ++i) {
            float seconds = s.window * i / 8.0f;
            juce::String text = seconds < 1.0f ? juce::String(juce::roundToInt(seconds * 1000.0f)) + "ms"
                                               : juce::String(seconds, 1) + "s";
            g.drawText(text, juce::Rectangle<float>(bounds.getX() + bounds.getWidth() * i / 8.0f + 3.0f,
                                                    bounds.getBottom() - 16.0f, 60.0f, 14.0f),
                       juce::Justification::centredLeft);
          }
          float start = area.getX() + s.delay * (area.getWidth() / s.window);
          juce::Path curve;
          curve.startNewSubPath(area.getX(), y(0.0f));
          curve.lineTo(start, y(0.0f));
          // Each stage as the engine bends it.
          auto stage = [&](int index, float from, float to) {
            constexpr int kSteps = 48;
            for (int i = 1; i <= kSteps; ++i) {
              float x = i / static_cast<float>(kSteps);
              curve.lineTo(from + (to - from) * x, y(stageLevel(s, index, x)));
            }
          };
          stage(0, start, p[0]);
          curve.lineTo(p[1], y(1.0f));
          stage(1, p[1], p[2]);
          curve.lineTo(p[3], y(s.sustain));
          stage(2, p[3], p[4]);
          fillCurve(g, curve, area, colour_, area.getBottom());
          g.setColour(colour_);
          float r = std::max(4.0f, bounds.getHeight() * 0.022f);
          // The bend handles: small and solid, so they read as different from the points.
          for (auto point : bendHandles(s)) {
            float small = r * 0.7f;
            g.setColour(colour_.withAlpha(dragging_ >= 3 || isMouseOverOrDragging() ? 0.95f : 0.6f));
            g.fillEllipse(point.x - small, point.y - small, small * 2.0f, small * 2.0f);
          }
          for (auto point : { juce::Point<float>(p[0], y(1.0f)), juce::Point<float>(p[2], y(s.sustain)),
                              juce::Point<float>(p[4], y(0.0f)) }) {
            g.setColour(colours::kDisplay);
            g.fillEllipse(point.x - r, point.y - r, r * 2.0f, r * 2.0f);
            g.setColour(colour_);
            g.drawEllipse(point.x - r, point.y - r, r * 2.0f, r * 2.0f, 2.0f);
          }

          // Live: the newest voice's place on the curve, with the stretch it just crossed lit.
          // The drawn curve as level for a position across the plot.
          float xs[] = { area.getX(), start, p[0], p[1], p[2], p[3], p[4], area.getRight() };
          float levels[] = { 0.0f, 0.0f, 1.0f, 1.0f, s.sustain, s.sustain, 0.0f, 0.0f };
          // The attack, decay and release spans (1, 3 and 5) follow their bends.
          auto onCurve = [&](float t) {
            float x = area.getX() + t * area.getWidth();
            for (int i = 0; i < 7; ++i) {
              if (x <= xs[i + 1] || i == 6) {
                float span = xs[i + 1] - xs[i];
                float f = span > 0.001f ? juce::jlimit(0.0f, 1.0f, (x - xs[i]) / span) : 1.0f;
                if (i == 1 || i == 3 || i == 5)
                  return juce::Point<float>(x, y(stageLevel(s, i / 2, f)));
                return juce::Point<float>(x, y(levels[i] + (levels[i + 1] - levels[i]) * f));
              }
            }
            return juce::Point<float>(x, y(0.0f));
          };
          // Skin: envelope line boost 2, fill boost 1.6.
          trail_.draw(g, colour_, theme_.fill, 1.3f, 2.0f, 1.6f, area.getBottom(), onCurve);
          if (marker_alpha_ > 0.02f && marker_valid_)
            drawMarker(g, onCurve(position_), colour_, juce::jlimit(1.0f, 1.6f, bounds.getHeight() / 220.0f),
                       marker_alpha_ * marker_alpha_);
        }

        // The envelope's phase (its stage in the whole part, progress in the fraction) as a
        // position across the plot.
        void animate() override {
          float phase = 0.0f;
          bool live = context_.liveOutput(module_id_, 1, phase) && phase >= kVoiceIdle && phase < kVoiceKill;
          // No marker during the delay; it fades in place once the voice is gone.
          bool marked = live && phase >= kVoiceOn;
          if (marked) {
            marker_alpha_ = 1.0f;
            marker_valid_ = true;
          } else {
            marker_alpha_ *= 0.81f;
          }
          // Holding at the sustain point lights nothing new, and the hop from there to the
          // release is not a sweep.
          bool sustaining = live && phase >= kVoiceDecay + 0.999f && phase < kVoiceOff + 0.0005f;
          if (live && !sustaining && was_sustaining_)
            trail_.jump();
          was_sustaining_ = sustaining;
          if (live) {
            Shape s = shape();
            auto area = plot();
            auto p = points(s);
            float start = area.getX() + s.delay * (area.getWidth() / s.window);
            int stage = static_cast<int>(phase);
            float progress = phase - stage;
            float from = area.getX(), to = start;
            switch (stage) {
              case kVoiceOn: from = start; to = p[0]; break;
              case kVoiceHold: from = p[0]; to = p[1]; break;
              case kVoiceDecay: from = p[1]; to = p[2]; break;
              case kVoiceOff: from = p[3]; to = p[4]; break;
              default: break;
            }
            position_ = juce::jlimit(0.0f, 1.0f, (from + (to - from) * progress - area.getX()) / std::max(1.0f, area.getWidth()));
          }
          // Tail decay 0.965 a frame at 60 Hz.
          trail_.advance(live, position_, 0.965f * 0.965f);
          bool changed = live != live_ || live || trail_.glowing() || was_glowing_ || marker_alpha_ > 0.02f;
          was_glowing_ = trail_.glowing();
          live_ = live;
          PartBase::animate();
          if (changed)
            repaint();
        }

        void mouseDown(const juce::MouseEvent& event) override {
          Shape s = shape();
          auto p = points(s);
          auto area = plot();
          auto y = [&](float level) { return area.getBottom() - level * area.getHeight(); };
          dragging_ = -1;
          float best = 14.0f;
          auto handles = bendHandles(s);
          // 0 to 2: the attack, decay/sustain and release points; 3 to 5: the bend handles.
          juce::Point<float> candidates[] = { { p[0], y(1.0f) }, { p[2], y(s.sustain) }, { p[4], y(0.0f) },
                                              handles[0],        handles[1],              handles[2] };
          for (int i = 0; i < 6; ++i) {
            float distance = candidates[i].getDistanceFrom(event.position);
            if (distance < best) {
              best = distance;
              dragging_ = i;
            }
          }
          window_ = s.window;
          if (dragging_ >= 3) {
            float powers[] = { s.attack_power, s.decay_power, s.release_power };
            drag_power_ = powers[dragging_ - 3];
            drag_y_ = event.position.y;
          }
          if (dragging_ >= 0)
            context_.editor().beginGesture();
        }

        void mouseDrag(const juce::MouseEvent& event) override {
          if (dragging_ < 0)
            return;
          Shape s = shape();
          auto p = points(s);
          auto area = plot();
          if (dragging_ >= 3) {
            // Up bows the stage upward. Shift: finer.
            float per_pixel = event.mods.isShiftDown() ? 0.02f : 0.12f;
            float power = juce::jlimit(-kMaxPower, kMaxPower, drag_power_ + (drag_y_ - event.position.y) * per_pixel);
            context_.editor().setParam(module_id_, kPowerNames[dragging_ - 3], power);
            repaint();
            return;
          }
          float seconds_per_pixel = window_ / area.getWidth();
          auto setTime = [&](const char* name, float seconds) {
            context_.editor().setParam(module_id_, name, std::pow(std::max(0.0f, seconds), 0.25f));
          };
          if (dragging_ == 0)
            setTime("attack", (event.position.x - (area.getX() + s.delay * area.getWidth() / s.window)) * seconds_per_pixel);
          else if (dragging_ == 1) {
            setTime("decay", (event.position.x - p[1]) * seconds_per_pixel);
            context_.editor().setParam(module_id_, "sustain",
                                       juce::jlimit(0.0f, 1.0f, (area.getBottom() - event.position.y) / area.getHeight()));
          } else
            setTime("release", (event.position.x - p[3]) * seconds_per_pixel);
          repaint();
        }

        void mouseUp(const juce::MouseEvent&) override {
          if (dragging_ >= 0)
            context_.editor().endGesture();
          dragging_ = -1;
          repaint();
        }

        // On a bend handle: back to the default bend (inside the gesture mouseDown began).
        void mouseDoubleClick(const juce::MouseEvent&) override {
          if (dragging_ < 3)
            return;
          context_.editor().setParam(module_id_, kPowerNames[dragging_ - 3], kPowerDefaults[dragging_ - 3]);
          drag_power_ = kPowerDefaults[dragging_ - 3];
          repaint();
        }

      private:
        int dragging_ = -1;
        float drag_power_ = 0.0f; // a bend handle's value when the drag began
        float drag_y_ = 0.0f;
        float window_ = 1.0f;
        Trail trail_;
        bool live_ = false;
        bool was_glowing_ = false;
        bool was_sustaining_ = false;
        bool marker_valid_ = false;
        float marker_alpha_ = 0.0f;
        float position_ = 0.0f;
    };

    // The LFO shape, editable in place: drag points, double-click to add, right-click to remove.
    class LfoShapePart : public PartBase {
      public:
        using PartBase::PartBase;

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          fillDisplay(g, bounds, 8);
          load();
          auto area = plot();
          juce::Path curve;
          for (int i = 0; i <= 256; ++i) {
            float phase = i / 256.0f;
            float x = area.getX() + phase * area.getWidth();
            float y = area.getBottom() - line_.valueAtPhase(phase) * area.getHeight();
            if (i == 0)
              curve.startNewSubPath(x, y);
            else
              curve.lineTo(x, y);
          }
          fillCurve(g, curve, area, colour_, area.getBottom());
          float r = std::max(3.5f, bounds.getHeight() * 0.018f);
          for (int i = 0; i < line_.getNumPoints(); ++i) {
            auto point = toScreen(line_.getPoint(i));
            g.setColour(i == dragging_ ? colours::kBrightText : colour_);
            g.fillEllipse(point.x - r, point.y - r, r * 2.0f, r * 2.0f);
          }

          // Live: where the LFO is in its shape, with the stretch it just swept lit.
          auto onCurve = [&](float phase) {
            return juce::Point<float>(area.getX() + phase * area.getWidth(),
                                      area.getBottom() - line_.valueAtPhase(juce::jlimit(0.0f, 1.0f, phase)) * area.getHeight());
          };
          // Skin: line boost 1, fill boost 1.6.
          trail_.draw(g, colour_, theme_.fill, 1.3f, 1.0f, 1.6f, area.getBottom(), onCurve);
          if (live_ && phase_ > 0.0f && !switched_)
            drawMarker(g, onCurve(phase_), colour_, juce::jlimit(1.0f, 1.6f, bounds.getHeight() / 220.0f));
        }

        void animate() override {
          // The phase comes with the voice count in its whole part.
          float encoded = 0.0f;
          bool live = context_.liveOutput(module_id_, 1, encoded) && encoded > 0.0f;
          float previous = phase_;
          float voice = std::floor(encoded);
          if (live)
            phase_ = juce::jlimit(0.0f, 1.0f, (encoded - voice) / utils::kPhaseEncodingMultiplier);
          // A new note restarts the trail a fiftieth of a second behind the phase.
          switched_ = live && (!live_ || voice != voice_);
          voice_ = voice;
          if (switched_) {
            trail_.jump();
            float frequency = 0.0f;
            context_.liveOutput(module_id_, 2, frequency);
            previous = std::max(0.0f, phase_ - frequency / 50.0f);
            trail_.advance(true, previous, 1.0f);
          }
          // The faster the phase moves, the shorter the tail: 1 - 5 x |step| a frame at
          // 60 Hz, never below 0.9; a resting phase keeps its glow.
          float step = std::abs(phase_ - previous) * 0.5f;
          float decay = live ? juce::jlimit(0.9f, 1.0f, 1.0f - step * 5.0f) : 0.9f;
          trail_.advance(live, phase_, decay * decay, decay, true);
          bool changed = live != live_ || live || trail_.glowing() || was_glowing_;
          was_glowing_ = trail_.glowing();
          live_ = live;
          PartBase::animate();
          if (changed)
            repaint();
        }

        void mouseDown(const juce::MouseEvent& event) override {
          load();
          dragging_ = nearest(event.position);
          if (event.mods.isPopupMenu() && dragging_ > 0 && dragging_ < line_.getNumPoints() - 1) {
            line_.removePoint(dragging_);
            dragging_ = -1;
            commit();
          }
          if (dragging_ >= 0)
            context_.editor().beginGesture();
        }

        void mouseDrag(const juce::MouseEvent& event) override {
          if (dragging_ < 0)
            return;
          auto area = plot();
          float x = juce::jlimit(0.0f, 1.0f, (event.position.x - area.getX()) / area.getWidth());
          float y = juce::jlimit(0.0f, 1.0f, (event.position.y - area.getY()) / area.getHeight());
          int last = line_.getNumPoints() - 1;
          if (dragging_ == 0)
            x = 0.0f;
          else if (dragging_ == last)
            x = 1.0f;
          else
            x = juce::jlimit(line_.getPoint(dragging_ - 1).first, line_.getPoint(dragging_ + 1).first, x);
          line_.setPoint(dragging_, { x, y });
          if (dragging_ == 0)
            line_.setPoint(last, { 1.0f, y });
          else if (dragging_ == last)
            line_.setPoint(0, { 0.0f, y });
          commit();
        }

        void mouseUp(const juce::MouseEvent&) override {
          if (dragging_ >= 0)
            context_.editor().endGesture();
          dragging_ = -1;
          repaint();
        }

        void mouseDoubleClick(const juce::MouseEvent& event) override {
          load();
          auto area = plot();
          float x = juce::jlimit(0.0f, 1.0f, (event.position.x - area.getX()) / area.getWidth());
          float y = juce::jlimit(0.0f, 1.0f, (event.position.y - area.getY()) / area.getHeight());
          if (line_.getNumPoints() >= LineGenerator::kMaxPoints)
            return;
          int index = 1;
          while (index < line_.getNumPoints() && line_.getPoint(index).first < x)
            index++;
          line_.addPoint(index, { x, y });
          commit();
        }

      private:
        Trail trail_;
        bool live_ = false;
        bool was_glowing_ = false;
        bool switched_ = false;
        float voice_ = 0.0f;
        float phase_ = 0.0f;
        juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(6.0f, 8.0f); }
        juce::Point<float> toScreen(std::pair<float, float> point) const {
          auto area = plot();
          return { area.getX() + point.first * area.getWidth(), area.getY() + point.second * area.getHeight() };
        }
        int nearest(juce::Point<float> position) const {
          int best = -1;
          float best_distance = 12.0f;
          for (int i = 0; i < line_.getNumPoints(); ++i) {
            float distance = toScreen(line_.getPoint(i)).getDistanceFrom(position);
            if (distance < best_distance) {
              best_distance = distance;
              best = i;
            }
          }
          return best;
        }
        void load() {
          if (dragging_ >= 0)
            return;
          const patch::Module* module = context_.patch().findModule(module_id_);
          if (module && module->state.is_object())
            line_.jsonToState(module->state);
          else
            line_.initTriangle();
          line_.render();
        }
        void commit() {
          line_.render();
          context_.check(context_.editor().setState(module_id_, line_.stateToJson()));
          repaint();
        }

        LineGenerator line_;
        int dragging_ = -1;
    };

    // A table effect's table, from its node (drawn on the message thread, where it is filled).
    Wavetable* effectTable(UiContext& context, const std::string& id) {
      graph::Node* node = context.host().builder().node(id);
      return node ? graph::nodeEffectTable(*node) : nullptr;
    }

    // The Table Shaper's display: some frames of the table behind, faint, and the curve playing
    // in front (input along the bottom, output up the side), the span the signal swings over lit
    // and a dot where it reached; a dashed line where nothing would change.
    class TableShaperPart : public PartBase {
      public:
        TableShaperPart(UiContext& context, std::string id, juce::Colour colour) : PartBase(context, std::move(id), colour) { }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRoundedRectangle(bounds, 7.0f);
          Wavetable* table = effectTable(context_, module_id_);
          if (!table)
            return;
          int frames = std::max(1, table->numFrames());
          float frame = param("frame", 0.0f), phase = param("phase", 0.0f);
          int shift = ((juce::roundToInt(phase * Wavetable::kWaveformSize) % Wavetable::kWaveformSize) + Wavetable::kWaveformSize) %
              Wavetable::kWaveformSize;
          auto area = bounds.reduced(10.0f, 10.0f);
          int back = std::min(frames, 6);
          float depth_x = frames > 1 ? area.getWidth() * 0.2f : 0.0f, depth_y = frames > 1 ? area.getHeight() * 0.3f : 0.0f;
          auto front = juce::Rectangle<float>(area.getX(), area.getY() + depth_y, area.getWidth() - depth_x, area.getHeight() - depth_y);
          auto curveIn = [&](juce::Rectangle<float> box, auto&& valueAt) {
            juce::Path path;
            int points = std::max(48, juce::roundToInt(box.getWidth()));
            for (int i = 0; i <= points; ++i) {
              float u = static_cast<float>(i) / points;
              float y = box.getCentreY() - juce::jlimit(-1.2f, 1.2f, valueAt(u)) * box.getHeight() * 0.45f;
              float x = box.getX() + box.getWidth() * u;
              if (i == 0)
                path.startNewSubPath(x, y);
              else
                path.lineTo(x, y);
            }
            return path;
          };
          auto sampleOf = [&](int index, float u) {
            const float* wave = table->getBuffer(index);
            int at = juce::jlimit(0, Wavetable::kWaveformSize - 1, juce::roundToInt(u * (Wavetable::kWaveformSize - 1)));
            return wave[(at + shift) % Wavetable::kWaveformSize];
          };
          // The table behind, back to front.
          for (int k = back - 1; k >= 1; --k) {
            float t = static_cast<float>(k) / static_cast<float>(back - 1);
            int index = juce::roundToInt(t * (frames - 1));
            auto box = front.translated(depth_x * t, -depth_y * t);
            g.setColour(colours::kBrightText.withAlpha(0.06f + 0.12f * (1.0f - t)));
            g.strokePath(curveIn(box, [&](float u) { return sampleOf(index, u); }), juce::PathStrokeType(1.0f));
          }
          // Axes and the line of no change.
          g.setColour(colours::kBrightText.withAlpha(0.1f));
          g.drawHorizontalLine(juce::roundToInt(front.getCentreY()), front.getX(), front.getRight());
          g.drawVerticalLine(juce::roundToInt(front.getCentreX()), front.getY(), front.getBottom());
          g.setColour(colours::kBrightText.withAlpha(0.16f));
          const float dashes[] = { 3.0f, 3.0f };
          g.drawDashedLine({ front.getX(), front.getCentreY() + front.getHeight() * 0.45f, front.getRight(), front.getCentreY() - front.getHeight() * 0.45f },
                           dashes, 2, 1.0f);
          // The curve playing: between the frames either side of Frame.
          float position = juce::jlimit(0.0f, 1.0f, frame) * (frames - 1);
          int first = std::min(frames - 1, static_cast<int>(position));
          int second = std::min(frames - 1, first + 1);
          float blend = position - first;
          auto playing = [&](float u) { return sampleOf(first, u) + (sampleOf(second, u) - sampleOf(first, u)) * blend; };
          juce::Path curve = curveIn(front, playing);
          g.setColour(colour_);
          g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
          // Where the signal is on it: the span it swung over this moment, and the top of it.
          float low = 0.0f, high = 0.0f;
          if (context_.liveOutput(module_id_, 0, low) && context_.liveOutput(module_id_, 1, high) && high - low > 1e-3f) {
            float from = juce::jlimit(0.0f, 1.0f, (low + 1.0f) * 0.5f), to = juce::jlimit(0.0f, 1.0f, (high + 1.0f) * 0.5f);
            juce::Path span;
            int points = std::max(8, juce::roundToInt((to - from) * front.getWidth()));
            for (int i = 0; i <= points; ++i) {
              float u = from + (to - from) * static_cast<float>(i) / points;
              juce::Point<float> at(front.getX() + front.getWidth() * u, front.getCentreY() - juce::jlimit(-1.2f, 1.2f, playing(u)) * front.getHeight() * 0.45f);
              if (i == 0)
                span.startNewSubPath(at);
              else
                span.lineTo(at);
            }
            g.setColour(colour_.brighter(0.8f).withAlpha(0.6f));
            g.strokePath(span, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            juce::Point<float> dot(front.getX() + front.getWidth() * to, front.getCentreY() - juce::jlimit(-1.2f, 1.2f, playing(to)) * front.getHeight() * 0.45f);
            g.setColour(colours::kBrightText);
            g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(dot));
          }
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, bounds.getHeight() * 0.06f)));
          g.drawText("IN", front.withTrimmedTop(front.getHeight() * 0.5f + 2.0f).removeFromTop(14.0f).withTrimmedRight(2.0f), juce::Justification::topRight);
          g.drawText("OUT", front.withTrimmedLeft(front.getWidth() * 0.5f + 4.0f).removeFromTop(14.0f), juce::Justification::topLeft);
        }

        void animate() override {
          float low = 0.0f, high = 0.0f;
          bool live = context_.liveOutput(module_id_, 0, low) && context_.liveOutput(module_id_, 1, high);
          if (live && (std::abs(low - shown_low_) > 1e-3f || std::abs(high - shown_high_) > 1e-3f)) {
            shown_low_ = low;
            shown_high_ = high;
            repaint();
            return;
          }
          PartBase::animate();
        }

      private:
        float shown_low_ = 0.0f, shown_high_ = 0.0f;
    };

    // The Table Filter's display: the response the frame playing gives at the cutoff, over 20 Hz
    // to 20 kHz (0 dB at the top), the rest of the table behind it, the cutoff marked.
    class TableFilterPart : public PartBase {
      public:
        TableFilterPart(UiContext& context, std::string id, juce::Colour colour) : PartBase(context, std::move(id), colour) { }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRoundedRectangle(bounds, 7.0f);
          Wavetable* table = effectTable(context_, module_id_);
          if (!table)
            return;
          int frames = std::max(1, table->numFrames());
          float cutoff_note = param("cutoff", 83.21f);
          float hz = 440.0f * std::pow(2.0f, (cutoff_note - 69.0f) / 12.0f);
          float live_hz = 0.0f;
          if (context_.liveOutput(module_id_, 1, live_hz) && live_hz > 1.0f)
            hz = live_hz;
          float sharpen = 1.0f + 4.0f * juce::jlimit(0.0f, 1.0f, param("reso", 0.0f));
          auto area = bounds.reduced(10.0f, 8.0f).withTrimmedBottom(14.0f);
          int back = std::min(frames, 6);
          float depth_x = frames > 1 ? area.getWidth() * 0.16f : 0.0f, depth_y = frames > 1 ? area.getHeight() * 0.3f : 0.0f;
          auto front = juce::Rectangle<float>(area.getX(), area.getY() + depth_y, area.getWidth() - depth_x, area.getHeight() - depth_y);
          auto xOf = [&](float f, const juce::Rectangle<float>& box) { return box.getX() + box.getWidth() * std::log10(f / 20.0f) / 3.0f; };
          constexpr int kTop = Wavetable::kNumHarmonics - 1;
          auto amplitude = [&](int index, float h) {
            const float* levels = reinterpret_cast<const float*>(table->getFrequencyAmplitudes(index));
            float hh = juce::jlimit(1.0f, static_cast<float>(kTop), h);
            int below = static_cast<int>(hh);
            float f = hh - below;
            return levels[2 * below] + (levels[2 * std::min(kTop, below + 1)] - levels[2 * below]) * f;
          };
          auto response = [&](auto&& level, const juce::Rectangle<float>& box, bool fill) {
            int points = std::max(64, juce::roundToInt(box.getWidth()));
            std::vector<float> values(static_cast<size_t>(points + 1));
            float peak = 1e-9f;
            for (int i = 0; i <= points; ++i) {
              float f = 20.0f * std::pow(1000.0f, static_cast<float>(i) / points);
              values[static_cast<size_t>(i)] = std::max(0.0f, level(24.0f * f / hz));
              peak = std::max(peak, values[static_cast<size_t>(i)]);
            }
            juce::Path path;
            for (int i = 0; i <= points; ++i) {
              float m = std::pow(std::max(values[static_cast<size_t>(i)] / peak, 1e-6f), sharpen);
              float db = 20.0f * std::log10(m);
              float y = box.getY() + juce::jlimit(0.0f, 1.0f, -db / 48.0f) * box.getHeight();
              float x = box.getX() + box.getWidth() * static_cast<float>(i) / points;
              if (i == 0)
                path.startNewSubPath(x, y);
              else
                path.lineTo(x, y);
            }
            if (fill) {
              juce::Path area_path = path;
              area_path.lineTo(box.getRight(), box.getBottom());
              area_path.lineTo(box.getX(), box.getBottom());
              area_path.closeSubPath();
              g.setColour(colour_.withAlpha(0.16f));
              g.fillPath(area_path);
            }
            return path;
          };
          // The frequency grid.
          g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, bounds.getHeight() * 0.06f)));
          for (auto [f, label] : { std::pair<float, const char*>{ 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } }) {
            float x = xOf(f, front);
            g.setColour(colours::kBrightText.withAlpha(0.07f));
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), front.getBottom());
            g.setColour(colours::kDimText);
            g.drawText(label, juce::Rectangle<float>(x - 20.0f, front.getBottom() + 1.0f, 40.0f, 13.0f), juce::Justification::centred);
          }
          for (int k = back - 1; k >= 1; --k) {
            float t = static_cast<float>(k) / static_cast<float>(back - 1);
            int index = juce::roundToInt(t * (frames - 1));
            auto box = front.translated(depth_x * t, -depth_y * t);
            g.setColour(colours::kBrightText.withAlpha(0.06f + 0.12f * (1.0f - t)));
            g.strokePath(response([&](float h) { return amplitude(index, h); }, box, false), juce::PathStrokeType(1.0f));
          }
          float position = juce::jlimit(0.0f, 1.0f, param("frame", 0.0f)) * (frames - 1);
          int first = std::min(frames - 1, static_cast<int>(position));
          int second = std::min(frames - 1, first + 1);
          float blend = position - first;
          juce::Path playing = response([&](float h) { return amplitude(first, h) + (amplitude(second, h) - amplitude(first, h)) * blend; }, front, true);
          g.setColour(colour_);
          g.strokePath(playing, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
          // The cutoff (where the frame's 24th harmonic lands).
          if (hz > 20.0f && hz < 20000.0f) {
            float x = xOf(hz, front);
            g.setColour(colours::kBrightText.withAlpha(0.55f));
            const float dashes[] = { 3.0f, 3.0f };
            g.drawDashedLine({ x, area.getY(), x, front.getBottom() }, dashes, 2, 1.0f);
            g.setColour(colours::kText);
            juce::String text = hz < 1000.0f ? juce::String(juce::roundToInt(hz)) + " Hz" : juce::String(hz / 1000.0f, hz < 10000.0f ? 1 : 0) + " kHz";
            g.drawText(text, juce::Rectangle<float>(x + 4.0f, area.getY(), 70.0f, 13.0f), juce::Justification::centredLeft);
          }
        }

        void animate() override {
          float hz = 0.0f;
          if (context_.liveOutput(module_id_, 1, hz) && std::abs(hz - shown_hz_) > 0.5f) {
            shown_hz_ = hz;
            repaint();
            return;
          }
          PartBase::animate();
        }

      private:
        float shown_hz_ = 0.0f;
    };

    class ShapeNamePart : public PartBase {
      public:
        bool isDisplay() const override { return false; } // on the panel, not a display
        ShapeNamePart(UiContext& context, std::string id, juce::Colour colour, FaceHost host) :
            PartBase(context, std::move(id), colour), host_(std::move(host)) { }
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(colours::kInset.withAlpha(0.6f));
          g.fillRoundedRectangle(bounds, 3.0f);
          const patch::Module* module = context_.patch().findModule(module_id_);
          // What it plays with no state: an LFO's triangle, a Table Shaper's or Filter's default.
          juce::String name = "Triangle";
          if (module && module->type.find("tableshaper") != std::string::npos)
            name = "Soft Clip";
          else if (module && module->type.find("tablefilter") != std::string::npos)
            name = "Lowpass";
          if (module && module->state.is_object()) {
            name = "Custom";
            if (module->state.count("name") && module->state["name"].is_string() &&
                !module->state["name"].get<std::string>().empty())
              name = module->state["name"].get<std::string>();
          }
          paintNameHeader(g, bounds.reduced(4.0f, 0.0f), name);
        }
        // Arrows step through the shape's folder; a click opens the shape browser; a
        // right-click the shape menu.
        void mouseDown(const juce::MouseEvent& event) override {
          if (event.mods.isPopupMenu()) {
            if (host_.showShapeMenu)
              host_.showShapeMenu();
            return;
          }
          int zone = headerZone(getLocalBounds().toFloat().reduced(4.0f, 0.0f), event.position.x);
          if (zone != 0 && host_.stepBasicShape)
            host_.stepBasicShape(zone);
          else if (host_.showShapeBrowser)
            host_.showShapeBrowser(*this);
          else if (host_.showShapeMenu)
            host_.showShapeMenu();
        }

      private:
        FaceHost host_;
    };

    // The filter's model, or (as `style`) its style within the model: arrows step, a click on
    // the name opens the list of both.
    class FilterModelPart : public PartBase {
      public:
        bool isDisplay() const override { return false; } // on the panel, not a display
        FilterModelPart(UiContext& context, std::string id, juce::Colour colour, FaceHost host, bool style) :
            PartBase(context, std::move(id), colour), host_(std::move(host)), style_(style) { }
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          const patch::Module* module = context_.patch().findModule(module_id_);
          FilterChoice choice = filterChoice(context_, module_id_);
          juce::String text = style_ ? juce::String(graph::filterStyles(choice.model)[static_cast<size_t>(choice.style)])
              : module ? typeLabel(module->type).upToFirstOccurrenceOf(" ", false, false) : juce::String();
          skin::drawChevron(g, bounds.removeFromLeft(bounds.getHeight()), false, colours::kText);
          skin::drawChevron(g, bounds.removeFromRight(bounds.getHeight()), true, colours::kText);
          g.setColour(colours::kText);
          g.setFont(fonts::light(juce::jlimit(11.0f, 22.0f, bounds.getHeight() * 0.5f)));
          g.drawFittedText(text, bounds.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        }
        void mouseDown(const juce::MouseEvent& event) override {
          int zone = headerZone(getLocalBounds().toFloat(), event.position.x);
          if (zone == 0) {
            if (host_.showFilterModels)
              host_.showFilterModels(*this, style_);
          }
          else if (style_) {
            FilterChoice choice = filterChoice(context_, module_id_);
            int next = (choice.style + zone + choice.styles) % choice.styles;
            context_.check(context_.editor().setParam(module_id_, "style", static_cast<float>(next)));
            repaint();
          }
          else if (host_.stepFilterModel)
            host_.stepFilterModel(zone);
        }

      private:
        FaceHost host_;
        bool style_;
    };

    // Pitch snapping: which notes of the octave the transpose may land on, as a bit per note
    // (bit 12 snaps the played note too, not only the transpose).
    constexpr int kSnapGlobalBit = 1 << 12;
    constexpr int kWhiteKeys[] = { 0, 2, 4, 5, 7, 9, 11 };
    constexpr int kBlackKeys[] = { 1, 3, -1, 6, 8, 10 }; // between the white keys; -1: no key there

    // The pop-up: an octave of keys large enough to click, with the global switch and clear.
    class KeyPicker : public juce::Component {
      public:
        KeyPicker(UiContext& context, std::string module_id, juce::Colour colour) :
            context_(context), module_id_(std::move(module_id)), colour_(colour) {
          setSize(248, 128);
        }

        int mask() const { return juce::roundToInt(paramOf(context_, module_id_, "transpose_quantize", 0.0f)); }
        void setMask(int mask) {
          context_.check(context_.editor().setParam(module_id_, "transpose_quantize", static_cast<float>(mask)));
          repaint();
        }
        juce::Rectangle<float> key(int note) const {
          float cell = (getWidth() - 20.0f) / 7.0f;
          for (int i = 0; i < 7; ++i)
            if (kWhiteKeys[i] == note)
              return { 10.0f + cell * i + 3.0f, 56.0f, cell - 6.0f, cell - 6.0f };
          for (int i = 0; i < 6; ++i)
            if (kBlackKeys[i] == note)
              return { 10.0f + cell * (i + 0.5f) + 3.0f, 24.0f, cell - 6.0f, cell - 6.0f };
          return {};
        }

        void paint(juce::Graphics& g) override {
          static const char* kNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
          g.fillAll(skin::kBody);
          g.setFont(fonts::label(10.5f));
          g.setColour(colours::kDimText);
          g.drawText("SNAP TRANSPOSE TO THESE NOTES", 10, 4, getWidth() - 20, 16, juce::Justification::centredLeft);
          int bits = mask();
          for (int note = 0; note < 12; ++note) {
            auto area = key(note);
            bool on = (bits >> note) & 1;
            g.setColour(on ? colour_ : themed(0x24bbbbbb));
            g.fillRoundedRectangle(area, 5.0f);
            g.setFont(fonts::label(11.0f));
            g.setColour(on ? skin::kBody : skin::kBodyText);
            g.drawText(kNames[note], area, juce::Justification::centred);
          }
          g.setFont(fonts::label(11.0f));
          g.setColour((bits & kSnapGlobalBit) ? colours::kModulation : colours::kDimText);
          g.drawText("GLOBAL SNAP", globalArea(), juce::Justification::centredLeft);
          g.setColour((bits & ~kSnapGlobalBit) ? skin::kBodyText : colours::kDisabled);
          g.drawText("CLEAR", clearArea(), juce::Justification::centredRight);
        }

        void mouseDown(const juce::MouseEvent& event) override {
          int bits = mask();
          if (globalArea().contains(event.position)) {
            setMask(bits ^ kSnapGlobalBit);
          } else if (clearArea().contains(event.position)) {
            setMask(0);
          } else {
            for (int note = 0; note < 12; ++note)
              if (key(note).contains(event.position))
                setMask(bits ^ (1 << note));
          }
        }

      private:
        juce::Rectangle<float> globalArea() const { return { 10.0f, getHeight() - 26.0f, 120.0f, 20.0f }; }
        juce::Rectangle<float> clearArea() const { return { getWidth() - 80.0f, getHeight() - 26.0f, 70.0f, 20.0f }; }
        UiContext& context_;
        std::string module_id_;
        juce::Colour colour_;
    };

    // The dots under PITCH: lit for the notes the transpose snaps to. A click opens the keys.
    class KeyDotsPart : public PartBase {
      public:
        bool isDisplay() const override { return false; } // on the panel, not a display
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          int bits = juce::roundToInt(param("transpose_quantize"));
          auto area = getLocalBounds().toFloat().reduced(getWidth() * 0.06f, getHeight() * 0.14f);
          float cell = area.getWidth() / 7.0f;
          float dot = std::min(cell * 0.72f, area.getHeight() * 0.44f);
          auto draw = [&](int note, float cx, float y) {
            bool on = (bits >> note) & 1;
            g.setColour(on ? colour_ : themed(hover_ ? 0x60bbbbbb : 0x38bbbbbb));
            g.fillRoundedRectangle(cx - dot * 0.5f, y, dot, dot, dot * 0.25f);
          };
          for (int i = 0; i < 7; ++i)
            draw(kWhiteKeys[i], area.getX() + cell * (i + 0.5f), area.getBottom() - dot);
          for (int i = 0; i < 6; ++i)
            if (kBlackKeys[i] >= 0)
              draw(kBlackKeys[i], area.getX() + cell * (i + 1.0f), area.getY());
        }
        void mouseEnter(const juce::MouseEvent&) override {
          hover_ = true;
          repaint();
        }
        void mouseExit(const juce::MouseEvent&) override {
          hover_ = false;
          repaint();
        }
        void mouseDown(const juce::MouseEvent&) override {
          if (context_.callOut)
            context_.callOut(std::make_unique<KeyPicker>(context_, module_id_, colour_), *this);
        }

      private:
        bool hover_ = false;
    };

    // The limiter at work, scrolling from the right: what goes in (grey), what comes out
    // (the effect's colour) under the ceiling line, and the reduction hanging from the top
    // in red, with its amount as a number and on a bar at the right.
    class LimiterPart : public PartBase {
      public:
        LimiterPart(UiContext& context, std::string id, juce::Colour colour) : PartBase(context, std::move(id), colour) {
          for (auto& row : history_)
            row.fill(0.0f);
          history_[2].fill(1.0f);
        }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(bounds, 7.0f);
          auto meter = bounds.removeFromRight(juce::jlimit(8.0f, 16.0f, bounds.getWidth() * 0.03f)).reduced(3.0f, 8.0f);
          auto area = bounds.reduced(0.0f, 4.0f);
          // Levels from -36 dB at the bottom to +6 dB at the top.
          auto height = [&](float gain) {
            float db = 20.0f * std::log10(std::max(gain, 1e-4f));
            return area.getBottom() - juce::jlimit(0.0f, 1.0f, (db + 36.0f) / 42.0f) * area.getHeight();
          };
          auto x = [&](int i) { return area.getX() + area.getWidth() * (1.0f - static_cast<float>(i) / (kHistory - 1)); };
          auto at = [&](int row, int i) { return history_[static_cast<size_t>(row)][static_cast<size_t>((head_ - 1 - i + kHistory * 2) % kHistory)]; };
          juce::Graphics::ScopedSaveState state(g);
          juce::Path clip;
          clip.addRoundedRectangle(getLocalBounds().toFloat(), 7.0f);
          g.reduceClipRegion(clip);
          juce::Path in, out, reduction;
          in.startNewSubPath(x(0), area.getBottom());
          out.startNewSubPath(x(0), area.getBottom());
          reduction.startNewSubPath(x(0), area.getY());
          float most = 0.0f;
          for (int i = 0; i < kHistory; ++i) {
            in.lineTo(x(i), height(at(0, i)));
            out.lineTo(x(i), height(at(1, i)));
            float db = -20.0f * std::log10(std::max(at(2, i), 1e-4f));
            if (i < 20)
              most = std::max(most, db);
            // 24 dB of reduction would reach half way down.
            reduction.lineTo(x(i), area.getY() + juce::jlimit(0.0f, 1.0f, db / 24.0f) * area.getHeight() * 0.5f);
          }
          in.lineTo(x(kHistory - 1), area.getBottom());
          out.lineTo(x(kHistory - 1), area.getBottom());
          reduction.lineTo(x(kHistory - 1), area.getY());
          in.closeSubPath();
          out.closeSubPath();
          reduction.closeSubPath();
          g.setColour(themed(0x20bbbbbb));
          g.fillPath(in);
          g.setColour(colour_.withAlpha(0.3f));
          g.fillPath(out);
          g.setColour(colour_.withAlpha(0.9f));
          g.strokePath(out, juce::PathStrokeType(1.0f));
          juce::Colour red = themed(0xffe0564a);
          g.setColour(red.withAlpha(0.6f));
          g.fillPath(reduction);
          // The ceiling.
          float ceiling = height(std::pow(10.0f, param("ceiling", -0.3f) / 20.0f));
          g.setColour(colours::kBrightText.withAlpha(0.7f));
          const float dashes[] = { 4.0f, 3.0f };
          g.drawDashedLine({ area.getX(), ceiling, area.getRight(), ceiling }, dashes, 2, 1.0f);
          // How much is being taken off, as a number and a bar.
          g.setFont(fonts::label(juce::jlimit(10.0f, 13.0f, bounds.getHeight() * 0.07f)));
          g.setColour(most > 0.05f ? red : juce::Colour(colours::kDimText));
          g.drawText("-" + juce::String(most, 1) + " dB", area.reduced(8.0f, 6.0f).removeFromBottom(16.0f),
                     juce::Justification::centredLeft);
          g.setColour(themed(0x24bbbbbb));
          g.fillRoundedRectangle(meter, meter.getWidth() * 0.5f);
          g.setColour(red);
          g.fillRoundedRectangle(meter.withHeight(std::max(0.0f, juce::jlimit(0.0f, 1.0f, most / 24.0f) * meter.getHeight())),
                                 meter.getWidth() * 0.5f);
        }

        void animate() override {
          float in = 0.0f, out = 0.0f, gain = 1.0f;
          bool live = context_.liveOutput(module_id_, 0, in) && context_.liveOutput(module_id_, 1, out) &&
              context_.liveOutput(module_id_, 2, gain);
          if (!live) {
            in = out = 0.0f;
            gain = 1.0f;
          }
          bool moving = in > 1e-4f || out > 1e-4f;
          if (moving || quiet_ < kHistory) {
            history_[0][static_cast<size_t>(head_)] = in;
            history_[1][static_cast<size_t>(head_)] = out;
            history_[2][static_cast<size_t>(head_)] = juce::jlimit(0.0f, 1.0f, gain);
            head_ = (head_ + 1) % kHistory;
            quiet_ = moving ? 0 : quiet_ + 1; // scrolls on until the last of it has left
            repaint();
          }
          PartBase::animate();
        }

      private:
        static constexpr int kHistory = 180; // about six seconds across
        std::array<std::array<float, kHistory>, 3> history_; // in, out, gain
        int head_ = 0;
        int quiet_ = kHistory;
    };

    // The chosen Airwindows effect: "<  Galactic  >" over its kind. The arrows step through
    // the effects in menu order; a click on the name opens them grouped by kind.
    // What the Airwindows effect is doing to the sound, live, drawn the way its kind is best
    // seen: a saturator's curve (input across, output up, from the samples themselves), a
    // dynamics effect's levels in and out with what it took or added, a space's tail ringing on
    // after the input, a filter's spectrum against the input's, a stereo effect's vectorscope.
    class AirwindowsScopePart : public PartBase, private juce::Timer {
      public:
        AirwindowsScopePart(UiContext& context, std::string id, juce::Colour colour) : PartBase(context, std::move(id), colour) {
          for (auto& channel : samples_)
            channel.assign(kWindow, 0.0f);
          for (auto& row : history_)
            row.fill(0.0f);
          spectrum_in_.fill(-96.0f);
          spectrum_out_.fill(-96.0f);
          fft_data_.assign(2 * kWindow + 2, 0.0f);
          startTimerHz(30);
        }

        enum class View { kCurve, kLevels, kTail, kSpectrum, kStereo };
        View view() const {
          int count = static_cast<int>(graph::airwindowsAlgorithms().size());
          int index = juce::jlimit(0, count - 1, juce::roundToInt(setting("algorithm")));
          const std::string& group = graph::airwindowsAlgorithms()[static_cast<size_t>(index)].group;
          if (group == "Dynamics")
            return View::kLevels;
          if (group == "Ambience")
            return View::kTail;
          if (group == "Filter" || group == "Pitch" || group == "Noise")
            return View::kSpectrum;
          if (group == "Stereo")
            return View::kStereo;
          return View::kCurve; // Saturation And More, Clipping, Tape, Lo-Fi
        }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRoundedRectangle(bounds, 7.0f);
          juce::Graphics::ScopedSaveState state(g);
          juce::Path clip;
          clip.addRoundedRectangle(bounds, 7.0f);
          g.reduceClipRegion(clip);
          auto area = bounds.reduced(10.0f, 10.0f);
          // Its kind, small in the corner.
          {
            int count = static_cast<int>(graph::airwindowsAlgorithms().size());
            int index = juce::jlimit(0, count - 1, juce::roundToInt(setting("algorithm")));
            juce::String kind = juce::String(graph::airwindowsAlgorithms()[static_cast<size_t>(index)].group).upToFirstOccurrenceOf(" ", false, false);
            g.setColour(colours::kDimText);
            g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, bounds.getHeight() * 0.06f)));
            g.drawText(kind.toUpperCase(), bounds.reduced(9.0f, 6.0f), juce::Justification::topLeft);
          }
          switch (view()) {
            case View::kCurve: paintCurve(g, area); break;
            case View::kLevels: paintLevels(g, area, true); break;
            case View::kTail: paintLevels(g, area, false); break;
            case View::kSpectrum: paintSpectrum(g, area); break;
            case View::kStereo: paintStereo(g, area); break;
          }
        }

      private:
        static constexpr int kWindow = 1024, kHistory = 96;

        void timerCallback() override {
          graph::Node* node = context_.host().builder().node(module_id_);
          if (!node || !isVisible())
            return;
          float* into[4] = { samples_[0].data(), samples_[1].data(), samples_[2].data(), samples_[3].data() };
          if (!graph::airwindowsTap(*node, kWindow, into))
            return;
          // Levels this tick (the newest part of the window), into the scrolling history.
          auto rmsOf = [&](int c) {
            double sum = 0.0;
            for (int i = kWindow / 2; i < kWindow; ++i)
              sum += static_cast<double>(samples_[static_cast<size_t>(c)][static_cast<size_t>(i)]) * samples_[static_cast<size_t>(c)][static_cast<size_t>(i)];
            return static_cast<float>(std::sqrt(sum / (kWindow / 2)));
          };
          head_ = (head_ + 1) % kHistory;
          history_[0][static_cast<size_t>(head_)] = 0.5f * (rmsOf(0) + rmsOf(1));
          history_[1][static_cast<size_t>(head_)] = 0.5f * (rmsOf(2) + rmsOf(3));
          if (view() == View::kSpectrum)
            analyse();
          float loudest = 0.0f;
          for (int c = 0; c < 4; ++c)
            for (float v : samples_[static_cast<size_t>(c)])
              loudest = std::max(loudest, std::abs(v));
          // Still while silent (once it has settled), so a quiet patch costs nothing to draw.
          if (loudest > 1e-5f || quiet_ticks_ < 40) {
            quiet_ticks_ = loudest > 1e-5f ? 0 : quiet_ticks_ + 1;
            repaint();
          }
        }

        float at(int row, int back) const {
          return history_[static_cast<size_t>(row)][static_cast<size_t>((head_ - back + kHistory * 4) % kHistory)];
        }

        void silentNote(juce::Graphics& g, juce::Rectangle<float> area, const char* text) {
          if (quiet_ticks_ < 40)
            return;
          g.setColour(colours::kDimText.withAlpha(0.8f));
          g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, area.getHeight() * 0.09f)));
          g.drawText(text, area, juce::Justification::centredBottom);
        }

        // Input across, output up: the curve the effect bends the sound through, worked out from
        // the samples themselves (the output averaged at each input level), drawn as the Table
        // Shaper draws its curve; the samples behind it, faint (a loop where it also delays).
        void paintCurve(juce::Graphics& g, juce::Rectangle<float> area) {
          auto box = area.withTrimmedTop(8.0f);
          g.setColour(colours::kBrightText.withAlpha(0.1f));
          g.drawHorizontalLine(juce::roundToInt(box.getCentreY()), box.getX(), box.getRight());
          g.drawVerticalLine(juce::roundToInt(box.getCentreX()), box.getY(), box.getBottom());
          const float dashes[] = { 3.0f, 3.0f };
          g.setColour(colours::kBrightText.withAlpha(0.16f));
          g.drawDashedLine({ box.getX(), box.getCentreY() + box.getHeight() * 0.45f, box.getRight(), box.getCentreY() - box.getHeight() * 0.45f },
                           dashes, 2, 1.0f);
          float scale = 0.05f;
          for (int c = 0; c < 4; ++c)
            for (float v : samples_[static_cast<size_t>(c)])
              scale = std::max(scale, std::abs(v));
          auto px = [&](float x) { return box.getCentreX() + x / scale * box.getWidth() * 0.5f; };
          auto py = [&](float y) { return box.getCentreY() - y / scale * box.getHeight() * 0.45f; };
          bool live = quiet_ticks_ < 40;
          if (live) {
            float dot = 1.6f;
            g.setColour(colour_.withAlpha(0.12f));
            for (int i = 0; i < kWindow; i += 3)
              for (int side = 0; side < 2; ++side)
                g.fillRect(px(samples_[static_cast<size_t>(side)][static_cast<size_t>(i)]) - dot * 0.5f,
                           py(samples_[static_cast<size_t>(side + 2)][static_cast<size_t>(i)]) - dot * 0.5f, dot, dot);
          }
          // The curve: the mean output in each of 64 slices of the input range.
          constexpr int kBins = 64;
          std::array<double, kBins> sum = {};
          std::array<int, kBins> count = {};
          if (live)
            for (int i = 0; i < kWindow; ++i)
              for (int side = 0; side < 2; ++side) {
                float x = samples_[static_cast<size_t>(side)][static_cast<size_t>(i)] / scale;
                int bin = juce::jlimit(0, kBins - 1, juce::roundToInt((x + 1.0f) * 0.5f * (kBins - 1)));
                sum[static_cast<size_t>(bin)] += samples_[static_cast<size_t>(side + 2)][static_cast<size_t>(i)];
                count[static_cast<size_t>(bin)]++;
              }
          juce::Path curve, fill;
          bool started = false;
          float first_x = 0.0f, last_x = 0.0f;
          for (int bin = 0; bin < kBins; ++bin) {
            if (count[static_cast<size_t>(bin)] < 2)
              continue;
            float x = (static_cast<float>(bin) / (kBins - 1) * 2.0f - 1.0f) * scale;
            float y = static_cast<float>(sum[static_cast<size_t>(bin)] / count[static_cast<size_t>(bin)]);
            juce::Point<float> p(px(x), py(y));
            if (!started) {
              curve.startNewSubPath(p);
              fill.startNewSubPath(p.x, box.getCentreY());
              fill.lineTo(p);
              first_x = p.x;
              started = true;
            }
            else {
              curve.lineTo(p);
              fill.lineTo(p);
            }
            last_x = p.x;
          }
          if (started) {
            fill.lineTo(last_x, box.getCentreY());
            fill.closeSubPath();
            (void)first_x;
            g.setColour(colour_.withAlpha(0.16f));
            g.fillPath(fill);
            g.setColour(colour_);
            g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
          }
          else {
            // Nothing playing: the straight line it starts from, faint.
            g.setColour(colour_.withAlpha(0.35f));
            g.drawLine(box.getX() + box.getWidth() * 0.2f, box.getCentreY() + box.getHeight() * 0.27f, box.getRight() - box.getWidth() * 0.2f,
                       box.getCentreY() - box.getHeight() * 0.27f, 2.0f);
          }
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, box.getHeight() * 0.07f)));
          g.drawText("IN", box.withTrimmedTop(box.getHeight() * 0.5f + 2.0f).removeFromTop(14.0f), juce::Justification::topRight);
          g.drawText("OUT", box.withTrimmedLeft(box.getWidth() * 0.5f + 4.0f).removeFromTop(14.0f), juce::Justification::topLeft);
          silentNote(g, area, "Play to see its curve");
        }

        // Levels scrolling from the right: the input grey, the effect's output in colour; for
        // dynamics, what it takes off (red, from the top) or adds (green, from the middle).
        void paintLevels(juce::Graphics& g, juce::Rectangle<float> area, bool gain) {
          area.removeFromTop(14.0f);
          g.setFont(fonts::label(juce::jlimit(8.0f, 10.0f, area.getHeight() * 0.07f)));
          for (float db : { -12.0f, -24.0f, -36.0f, -48.0f }) {
            float y = area.getBottom() - (db + 60.0f) / 60.0f * area.getHeight();
            g.setColour(colours::kBrightText.withAlpha(0.06f));
            g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
            g.setColour(colours::kDimText.withAlpha(0.7f));
            g.drawText(juce::String(juce::roundToInt(db)), juce::Rectangle<float>(area.getX(), y - 11.0f, 24.0f, 10.0f), juce::Justification::centredLeft);
          }
          auto height = [&](float level) {
            float db = 20.0f * std::log10(std::max(level, 1e-4f));
            return area.getBottom() - juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f) * area.getHeight();
          };
          auto x = [&](int back) { return area.getRight() - area.getWidth() * static_cast<float>(back) / (kHistory - 1); };
          juce::Path in, out;
          in.startNewSubPath(x(0), area.getBottom());
          out.startNewSubPath(x(0), area.getBottom());
          for (int i = 0; i < kHistory; ++i) {
            in.lineTo(x(i), height(at(0, i)));
            out.lineTo(x(i), height(at(1, i)));
          }
          in.lineTo(x(kHistory - 1), area.getBottom());
          out.lineTo(x(kHistory - 1), area.getBottom());
          in.closeSubPath();
          out.closeSubPath();
          g.setColour(colours::kBrightText.withAlpha(0.12f));
          g.fillPath(in);
          g.setColour(colour_.withAlpha(0.3f));
          g.fillPath(out);
          g.setColour(colour_.withAlpha(0.9f));
          g.strokePath(out, juce::PathStrokeType(1.2f));
          if (gain) {
            // Out against in, in dB, a bar per moment: down from the top when it turns down.
            for (int i = 0; i < kHistory; i += 2) {
              float a = at(0, i), b = at(1, i);
              if (a < 1e-4f)
                continue;
              float db = 20.0f * std::log10(std::max(b, 1e-6f) / a);
              float w = area.getWidth() / (kHistory - 1) * 2.0f;
              if (db < -0.3f) {
                g.setColour(themed(0xffe0564a).withAlpha(0.55f));
                g.fillRect(x(i) - w, area.getY(), w * 0.8f, juce::jlimit(0.0f, 1.0f, -db / 24.0f) * area.getHeight() * 0.5f);
              }
              else if (db > 0.3f) {
                g.setColour(themed(0xff46c06a).withAlpha(0.45f));
                g.fillRect(x(i) - w, area.getY(), w * 0.8f, juce::jlimit(0.0f, 1.0f, db / 24.0f) * area.getHeight() * 0.5f);
              }
            }
            float now = at(0, 0) > 1e-4f ? 20.0f * std::log10(std::max(at(1, 0), 1e-6f) / at(0, 0)) : 0.0f;
            g.setColour(now < -0.3f ? themed(0xffe0564a) : now > 0.3f ? themed(0xff46c06a) : juce::Colour(colours::kDimText));
            g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, area.getHeight() * 0.09f)));
            g.drawText((now >= 0.0f ? "+" : "") + juce::String(now, 1) + " dB", area.withY(area.getY() - 14.0f).reduced(2.0f, 0.0f).withHeight(14.0f), juce::Justification::centredRight);
          }
          silentNote(g, area, gain ? "Play to see it work" : "Play to hear its tail");
        }

        // The spectrum (a Hann window over the newest samples), the input grey, the output in
        // colour, 20 Hz to 20 kHz across and 0 to -72 dB down, eased so it breathes.
        void analyse() {
          auto run = [&](int left, std::array<float, kWindow / 2 + 1>& bins) {
            for (int i = 0; i < kWindow; ++i) {
              float w = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * i / (kWindow - 1));
              fft_data_[static_cast<size_t>(i)] = 0.5f * (samples_[static_cast<size_t>(left)][static_cast<size_t>(i)] + samples_[static_cast<size_t>(left + 1)][static_cast<size_t>(i)]) * w;
            }
            std::fill(fft_data_.begin() + kWindow, fft_data_.end(), 0.0f);
            FFT<10>::transform()->transformRealForward(fft_data_.data());
            for (int k = 1; k < kWindow / 2; ++k) {
              float re = fft_data_[static_cast<size_t>(2 * k)], im = fft_data_[static_cast<size_t>(2 * k + 1)];
              float db = 20.0f * std::log10(std::max(1e-7f, std::sqrt(re * re + im * im) * 4.0f / kWindow));
              float& shown = bins[static_cast<size_t>(k)];
              shown = db > shown ? shown + (db - shown) * 0.6f : shown + (db - shown) * 0.15f;
            }
          };
          run(0, spectrum_in_);
          run(2, spectrum_out_);
        }
        void paintSpectrum(juce::Graphics& g, juce::Rectangle<float> area) {
          double rate = 48000.0;
          if (graph::Node* node = context_.host().builder().node(module_id_))
            rate = node->prepareInfo().sample_rate * std::max(1, node->prepareInfo().oversample);
          area.removeFromTop(12.0f);
          auto labels = area.removeFromBottom(14.0f);
          g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, area.getHeight() * 0.08f)));
          for (auto [f, text] : { std::pair<float, const char*>{ 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } }) {
            float x = area.getX() + area.getWidth() * std::log10(f / 20.0f) / 3.0f;
            g.setColour(colours::kBrightText.withAlpha(0.07f));
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
            g.setColour(colours::kDimText);
            g.drawText(text, juce::Rectangle<float>(x - 20.0f, labels.getY() + 1.0f, 40.0f, 13.0f), juce::Justification::centred);
          }
          auto path = [&](const std::array<float, kWindow / 2 + 1>& bins, bool fill) {
            juce::Path p;
            int points = std::max(48, juce::roundToInt(area.getWidth() / 2.0f));
            for (int i = 0; i <= points; ++i) {
              float f = 20.0f * std::pow(1000.0f, static_cast<float>(i) / points);
              float bin = f * kWindow / static_cast<float>(rate);
              int below = juce::jlimit(1, kWindow / 2 - 2, static_cast<int>(bin));
              float t = juce::jlimit(0.0f, 1.0f, bin - below);
              float db = bins[static_cast<size_t>(below)] + (bins[static_cast<size_t>(below + 1)] - bins[static_cast<size_t>(below)]) * t;
              float y = area.getY() + juce::jlimit(0.0f, 1.0f, -db / 72.0f) * area.getHeight();
              float xx = area.getX() + area.getWidth() * static_cast<float>(i) / points;
              if (i == 0)
                p.startNewSubPath(xx, y);
              else
                p.lineTo(xx, y);
            }
            if (fill) {
              p.lineTo(area.getRight(), area.getBottom());
              p.lineTo(area.getX(), area.getBottom());
              p.closeSubPath();
            }
            return p;
          };
          g.setColour(colours::kBrightText.withAlpha(0.35f));
          g.strokePath(path(spectrum_in_, false), juce::PathStrokeType(1.0f));
          g.setColour(colour_.withAlpha(0.25f));
          g.fillPath(path(spectrum_out_, true));
          g.setColour(colour_.withAlpha(0.95f));
          g.strokePath(path(spectrum_out_, false), juce::PathStrokeType(1.3f));
          silentNote(g, area, "Play to see what it shapes");
        }

        // Left and right as a vectorscope (mono straight up, wide spreads across), and how
        // alike the two sides are along the foot (-1 to 1).
        void paintStereo(juce::Graphics& g, juce::Rectangle<float> area) {
          area.removeFromTop(10.0f);
          auto meter = area.removeFromBottom(7.0f);
          area.removeFromBottom(6.0f);
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(juce::jlimit(9.0f, 11.0f, area.getHeight() * 0.08f)));
          g.drawText("L", area.withWidth(area.getWidth() * 0.5f - area.getHeight() * 0.5f), juce::Justification::topRight);
          g.drawText("R", area.withTrimmedLeft(area.getWidth() * 0.5f + area.getHeight() * 0.5f), juce::Justification::topLeft);
          float size = std::min(area.getWidth(), area.getHeight());
          auto box = area.withSizeKeepingCentre(size * 1.4f, size);
          g.setColour(colours::kBrightText.withAlpha(0.08f));
          g.drawLine(box.getCentreX(), box.getY(), box.getCentreX(), box.getBottom(), 1.0f);
          g.drawLine(box.getCentreX() - size * 0.5f, box.getY(), box.getCentreX() + size * 0.5f, box.getBottom(), 1.0f);
          g.drawLine(box.getCentreX() + size * 0.5f, box.getY(), box.getCentreX() - size * 0.5f, box.getBottom(), 1.0f);
          float scale = 0.05f;
          for (int c = 2; c < 4; ++c)
            for (float v : samples_[static_cast<size_t>(c)])
              scale = std::max(scale, std::abs(v));
          double lr = 0.0, ll = 0.0, rr = 0.0;
          float dot = juce::jlimit(1.5f, 2.6f, box.getHeight() * 0.018f);
          for (int i = 0; i < kWindow; ++i) {
            float l = samples_[2][static_cast<size_t>(i)], r = samples_[3][static_cast<size_t>(i)];
            lr += l * r;
            ll += l * l;
            rr += r * r;
            if (i % 2)
              continue;
            float side = (r - l) * 0.7071f / scale, mid = (l + r) * 0.7071f / scale;
            float x = box.getCentreX() + side * size * 0.5f;
            float y = box.getBottom() - std::abs(mid) * size * 0.95f;
            g.setColour(colour_.withAlpha(0.15f + 0.6f * static_cast<float>(i) / kWindow));
            g.fillRect(x - dot * 0.5f, y - dot * 0.5f, dot, dot);
          }
          float correlation = ll > 1e-9 && rr > 1e-9 ? static_cast<float>(lr / std::sqrt(ll * rr)) : 1.0f;
          g.setColour(themed(0xff22252a));
          g.fillRoundedRectangle(meter, 3.0f);
          float mid = meter.getCentreX();
          float to = mid + correlation * meter.getWidth() * 0.5f;
          g.setColour(correlation < 0.0f ? themed(0xffe0564a) : colour_);
          g.fillRoundedRectangle(juce::Rectangle<float>(std::min(mid, to), meter.getY(), std::abs(to - mid), meter.getHeight()), 3.0f);
          g.setColour(colours::kBrightText.withAlpha(0.4f));
          g.fillRect(mid - 0.5f, meter.getY(), 1.0f, meter.getHeight());
          silentNote(g, area, "Play to see its width");
        }

        std::array<std::vector<float>, 4> samples_;
        std::array<std::array<float, kHistory>, 2> history_ = {};
        int head_ = 0;
        int quiet_ticks_ = 100;
        std::array<float, kWindow / 2 + 1> spectrum_in_ = {}, spectrum_out_ = {};
        std::vector<float> fft_data_;
    };

    class AirwindowsPart : public PartBase {
      public:
        using PartBase::PartBase;

        // The effects on offer, in menu order (retired ones left out).
        static std::vector<int> ordered() {
          const std::vector<graph::AirwindowsInfo>& all = graph::airwindowsAlgorithms();
          std::vector<int> ids;
          for (int i = 0; i < static_cast<int>(all.size()); ++i)
            if (all[static_cast<size_t>(i)].order >= 0)
              ids.push_back(i);
          std::stable_sort(ids.begin(), ids.end(), [&all](int a, int b) {
            return all[static_cast<size_t>(a)].order < all[static_cast<size_t>(b)].order;
          });
          return ids;
        }
        int current() const {
          int count = static_cast<int>(graph::airwindowsAlgorithms().size());
          return juce::jlimit(0, count - 1, juce::roundToInt(setting("algorithm")));
        }
        juce::Rectangle<float> header() const { return getLocalBounds().toFloat(); }

        // The name between its arrows, as a table effect's (its kind is shown in the display).
        void paintPart(juce::Graphics& g) override {
          useTheme();
          const graph::AirwindowsInfo& info = graph::airwindowsAlgorithms()[static_cast<size_t>(current())];
          auto top = header();
          g.setColour(colours::kInset.withAlpha(0.6f));
          g.fillRoundedRectangle(top, 3.0f);
          paintNameHeader(g, top.reduced(4.0f, 0.0f), info.name);
        }

        void mouseDown(const juce::MouseEvent& event) override {
          std::vector<int> ids = ordered();
          if (ids.empty())
            return;
          int zone = headerZone(header().reduced(4.0f, 0.0f), event.position.x);
          if (zone != 0 && !event.mods.isPopupMenu()) {
            auto found = std::find(ids.begin(), ids.end(), current());
            int at = found == ids.end() ? 0 : static_cast<int>(found - ids.begin());
            int count = static_cast<int>(ids.size());
            choose(ids[static_cast<size_t>((at + zone + count) % count)]);
            return;
          }
          // Grouped by kind, in the order the kinds first appear.
          const std::vector<graph::AirwindowsInfo>& all = graph::airwindowsAlgorithms();
          std::vector<std::string> groups;
          for (int id : ids)
            if (std::find(groups.begin(), groups.end(), all[static_cast<size_t>(id)].group) == groups.end())
              groups.push_back(all[static_cast<size_t>(id)].group);
          juce::PopupMenu menu;
          int now = current();
          for (const std::string& group : groups) {
            juce::PopupMenu sub;
            bool holds = false;
            for (int id : ids) {
              if (all[static_cast<size_t>(id)].group != group)
                continue;
              sub.addItem(id + 1, all[static_cast<size_t>(id)].name, true, id == now);
              holds = holds || id == now;
            }
            menu.addSubMenu(group, sub, true, nullptr, holds);
          }
          juce::Component::SafePointer<AirwindowsPart> safe(this);
          menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int result) {
            if (safe != nullptr && result > 0)
              safe->choose(result - 1);
          });
        }

      private:
        void choose(int algorithm) { context_.check(context_.editor().setAirwindows(module_id_, algorithm)); }
    };

    // The unison voices: one line each, centred for a single voice, pushed apart by the
    // detune amount and bunched by the detune power (the bar under it, which takes the drag).
    class UnisonPart : public PartBase {
      public:
        bool isDisplay() const override { return false; } // on the panel, not a display
        UnisonPart(UiContext& context, std::string id, juce::Colour colour) : PartBase(context, std::move(id), colour) {
          setInterceptsMouseClicks(false, false);
        }
        void paintPart(juce::Graphics& g) override {
          auto bounds = getLocalBounds().toFloat();
          int voices = juce::jlimit(1, 16, juce::roundToInt(param("unison_voices", 1.0f)));
          const graph::ParamSpec* spec = specOf(context_, module_id_, "unison_detune");
          float detune = spec && spec->max > 0.0f ? param("unison_detune") / spec->max : 0.0f;
          // Generators without a detune power space their voices evenly.
          bool shaped = specOf(context_, module_id_, "detune_power") != nullptr;
          float power = shaped ? param("detune_power", 1.5f) : 0.0f;
          if (!shaped) {
            g.setColour(themed(0x0cbbbbbb)); // the track the oscillators' bar has
            g.fillRect(bounds);
          }
          // Lines stay inside the bar: half its width, less a margin.
          float reach = bounds.getWidth() * 0.5f - 2.0f;
          float top = bounds.getY() + bounds.getHeight() * 0.15f;
          float height = bounds.getHeight() * 0.7f;
          g.setColour(colour_.withMultipliedAlpha(0.8f));
          for (int i = 0; i < voices; ++i) {
            float t = voices > 1 ? 2.0f * i / (voices - 1.0f) - 1.0f : 0.0f;
            float offset = futils::powerScale(std::abs(t), power) * (t < 0.0f ? -1.0f : 1.0f);
            float x = bounds.getCentreX() + offset * detune * reach;
            g.fillRect(juce::Rectangle<float>(x - 0.6f, top, 1.2f, height));
          }
        }
    };

    // The classic oscillator's wave over two cycles, as it sounds: shape, width and sync
    // applied, the sub-oscillator faint behind it.
    class AnalogWavePart : public PartBase {
      public:
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRect(bounds);
          auto plot = bounds.reduced(0.0f, bounds.getHeight() * 0.2f);
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);
          int shape = juce::jlimit(0, AnalogOscillator::kNumShapes - 1, juce::roundToInt(param("shape")));
          float width = juce::jlimit(0.02f, 0.98f, param("width", 0.5f));
          float sync = juce::jlimit(0.0f, 1.0f, param("sync"));
          float ratio = std::pow(2.0f, sync * AnalogOscillator::kMaxSyncSemitones / 12.0f);
          float sub_level = juce::jlimit(0.0f, 1.0f, param("sub_level"));
          int points = std::max(64, juce::roundToInt(plot.getWidth() * 2.0f));
          float half = plot.getHeight() * 0.42f;
          if (sub_level > 0.005f) {
            int sub_shape = juce::roundToInt(param("sub_shape"));
            int octaves = juce::jlimit(0, 2, juce::roundToInt(param("sub_octave"))) + 1;
            juce::Path sub;
            for (int i = 0; i <= points; ++i) {
              float cycle = 2.0f * i / points / static_cast<float>(1 << octaves);
              float t = cycle - std::floor(cycle);
              float value = sub_shape == AnalogOscillator::kSubSquare ? (t < 0.5f ? 1.0f : -1.0f)
                            : sub_shape == AnalogOscillator::kSubSine ? std::sin(juce::MathConstants<float>::twoPi * t)
                                                                      : 4.0f * std::abs(t - 0.5f) - 1.0f;
              float x = plot.getX() + plot.getWidth() * i / points;
              float y = plot.getCentreY() - value * half * sub_level;
              if (i == 0)
                sub.startNewSubPath(x, y);
              else
                sub.lineTo(x, y);
            }
            g.setColour(themed(0x38bbbbbb));
            g.strokePath(sub, juce::PathStrokeType(1.0f));
          }
          // Two cycles across, drawn to fill the height whatever the shape's own peak is (a
          // dual saw only reaches half scale).
          auto sample = [&](int i) {
            float master = 2.0f * i / points;
            float cycle = master - std::floor(master);
            float slave = cycle * ratio;
            return AnalogOscillator::naive(shape, slave - std::floor(slave), width);
          };
          float peak = 0.05f;
          for (int i = 0; i <= points; ++i)
            peak = std::max(peak, std::abs(sample(i)));
          juce::Path wave;
          for (int i = 0; i <= points; ++i) {
            float value = sample(i) / peak;
            float x = plot.getX() + plot.getWidth() * i / points;
            float y = plot.getCentreY() - value * half;
            if (i == 0)
              wave.startNewSubPath(x, y);
            else
              wave.lineTo(x, y);
          }
          glowCurve(g, wave, plot, colour_, plot.getCentreY());
        }
    };

    // The noise generator's display. Coloured noise: its spectrum from low to high, tilted by
    // the colour, with the slope written in the corner. Keytracked kinds: a stretch of the
    // levels they step or glide between.
    class NoisePart : public PartBase {
      public:
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRoundedRectangle(bounds, 3.0f);
          auto plot = bounds.reduced(2.0f, bounds.getHeight() * 0.12f);
          int type = juce::jlimit(0, NoiseGenerator::kNumTypes - 1, juce::roundToInt(param("type")));
          float slope = juce::jlimit(-1.0f, 1.0f, param("colour")) * NoiseGenerator::kMaxSlope;
          std::mt19937 random(static_cast<unsigned>(std::hash<std::string>{}(module_id_)));
          std::uniform_real_distribution<float> next(-1.0f, 1.0f);
          juce::Path path;
          if (type == NoiseGenerator::kColoured) {
            // Ten octaves across; the tilt is the slope over them, on a 72 dB scale.
            int points = std::max(32, juce::roundToInt(plot.getWidth() / 2.0f));
            for (int i = 0; i <= points; ++i) {
              float t = static_cast<float>(i) / points;
              float db = slope * 10.0f * (t - 0.5f) + next(random) * 3.5f;
              float x = plot.getX() + plot.getWidth() * t;
              float y = plot.getCentreY() - juce::jlimit(-36.0f, 36.0f, db) / 72.0f * plot.getHeight();
              if (i == 0)
                path.startNewSubPath(x, y);
              else
                path.lineTo(x, y);
            }
            fillCurve(g, path, plot, colour_, bounds.getBottom());
            // The slope itself, dashed, and its figure.
            g.setColour(themed(0x59bbbbbb));
            float rise = slope * 10.0f / 72.0f * plot.getHeight();
            float dashes[] = { 3.0f, 3.0f };
            g.drawDashedLine(juce::Line<float>(plot.getX(), plot.getCentreY() + rise * 0.5f, plot.getRight(),
                                               plot.getCentreY() - rise * 0.5f),
                             dashes, 2, 1.0f);
            g.setFont(fonts::label(10.0f));
            g.setColour(themed(0xff9a9ca0));
            juce::String figure = (slope < -0.05f ? juce::String::fromUTF8("\xe2\x88\x92") : slope > 0.05f ? juce::String("+") : juce::String()) +
                juce::String(std::abs(slope), 1) + " DB / OCT";
            g.drawText(figure, bounds.reduced(8.0f, 4.0f), juce::Justification::topRight);
            return;
          }
          // Stepped or smooth: sixteen random levels.
          const int steps = 16;
          std::vector<float> levels(steps + 1);
          for (float& level : levels)
            level = next(random);
          for (int i = 0; i <= 256; ++i) {
            float position = static_cast<float>(i) / 256.0f * steps;
            int index = std::min(steps - 1, static_cast<int>(position));
            float fraction = position - index;
            float value = levels[static_cast<size_t>(index)];
            if (type == NoiseGenerator::kSmooth) {
              float blend = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * fraction);
              value += (levels[static_cast<size_t>(index + 1)] - value) * blend;
            }
            float x = plot.getX() + plot.getWidth() * i / 256.0f;
            float y = plot.getCentreY() - value * plot.getHeight() * 0.42f;
            if (i == 0)
              path.startNewSubPath(x, y);
            else
              path.lineTo(x, y);
          }
          g.setColour(colour_);
          g.strokePath(path, juce::PathStrokeType(1.3f));
        }
    };

    // Shared by the generators that show a wave: two cycles of `value(t)` filling the height.
    class CyclePart : public PartBase {
      public:
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          if (rounded_)
            g.fillRoundedRectangle(bounds, 3.0f);
          else
            g.fillRect(bounds);
          auto plot = bounds.reduced(rounded_ ? 2.0f : 0.0f, bounds.getHeight() * 0.2f);
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);
          prepare();
          int points = std::max(64, juce::roundToInt(plot.getWidth() * 2.0f));
          std::vector<float> values(static_cast<size_t>(points) + 1);
          float peak = 0.05f;
          for (int i = 0; i <= points; ++i) {
            float cycle = 2.0f * i / points;
            values[static_cast<size_t>(i)] = value(std::min(0.9999f, cycle - std::floor(cycle)), cycle);
            peak = std::max(peak, std::abs(values[static_cast<size_t>(i)]));
          }
          juce::Path wave;
          for (int i = 0; i <= points; ++i) {
            float x = plot.getX() + plot.getWidth() * i / points;
            float y = plot.getCentreY() - values[static_cast<size_t>(i)] / peak * plot.getHeight() * 0.42f;
            if (i == 0)
              wave.startNewSubPath(x, y);
            else
              wave.lineTo(x, y);
          }
          glowCurve(g, wave, plot, colour_, plot.getCentreY());
        }

      protected:
        // Read the parameters once a paint.
        virtual void prepare() = 0;
        // The wave at phase `t` in [0, 1); `cycles` counts on across the display.
        virtual float value(float t, float cycles) = 0;
        bool rounded_ = false;
    };

    class FmWavePart : public CyclePart {
      public:
        using CyclePart::CyclePart;

      protected:
        void prepare() override {
          algorithm_ = juce::jlimit(0, FmGenerator::kNumAlgorithms - 1, juce::roundToInt(param("algorithm")));
          auto index = [this](const char* name) {
            float amount = juce::jlimit(0.0f, 1.0f, param(name));
            return amount * amount * FmGenerator::kMaxIndex;
          };
          m1_ = index("m1_amount");
          m2_ = index("m2_amount");
          m3_ = index("m3_amount");
          r1_ = param("m1_ratio", 2.0f);
          r2_ = param("m2_ratio", 3.0f);
          // The fixed modulator against a 220 Hz note.
          r3_ = FmGenerator::fixedFrequency(param("m3_frequency", 0.5f)) / 220.0f;
        }
        float value(float, float cycles) override {
          return FmGenerator::preview(algorithm_, cycles, m1_, r1_, m2_, r2_, m3_, r3_);
        }

      private:
        int algorithm_ = 0;
        float m1_ = 0.0f, m2_ = 0.0f, m3_ = 0.0f, r1_ = 2.0f, r2_ = 3.0f, r3_ = 0.5f;
    };

    class SineWavePart : public CyclePart {
      public:
        SineWavePart(UiContext& context, std::string module_id, juce::Colour colour) :
            CyclePart(context, std::move(module_id), colour) {
          rounded_ = true;
        }

      protected:
        void prepare() override {
          shape_ = juce::jlimit(0, SineGenerator::kNumShapes - 1, juce::roundToInt(param("shape")));
          feedback_ = juce::jlimit(0.0f, 1.0f, param("feedback")) * 1.4f;
          last_ = 0.0f;
        }
        float value(float t, float) override {
          // Feedback bends the phase by the last value, as the generator does.
          float bent = t + feedback_ * last_ / juce::MathConstants<float>::twoPi;
          last_ = SineGenerator::shape(shape_, bent - std::floor(bent));
          return last_;
        }

      private:
        int shape_ = 0;
        float feedback_ = 0.0f, last_ = 0.0f;
    };

    class AliasWavePart : public CyclePart {
      public:
        using CyclePart::CyclePart;

      protected:
        void prepare() override {
          shape_ = juce::jlimit(0, AliasGenerator::kNumShapes - 1, juce::roundToInt(param("shape")));
          wrap_ = param("wrap");
          mask_ = param("mask");
          threshold_ = param("threshold", 0.5f);
          bitcrush_ = param("bitcrush");
        }
        float value(float t, float cycles) override {
          // The noise shape holds one level a cycle: two fixed ones here.
          float held = cycles < 1.0f ? 0.6f : -0.35f;
          return AliasGenerator::sample(shape_, t, wrap_, mask_, threshold_, bitcrush_, held);
        }

      private:
        int shape_ = 0;
        float wrap_ = 0.0f, mask_ = 0.0f, threshold_ = 0.5f, bitcrush_ = 0.0f;
    };

    // The string's ring: its harmonics dying away, the high ones first.
    class StringPart : public PartBase {
      public:
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRect(bounds);
          auto plot = bounds.reduced(0.0f, bounds.getHeight() * 0.2f);
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);
          int exciter = juce::roundToInt(param("exciter_type"));
          float decay = juce::jlimit(0.0f, 1.0f, param("decay", 0.6f));
          float damping = juce::jlimit(0.0f, 1.0f, param("damping", 0.35f));
          float level = juce::jlimit(0.0f, 1.0f, param("exciter", 0.7f));
          float stiffness = juce::jlimit(0.0f, 1.0f, param("stiffness"));
          bool bowed = exciter == StringGenerator::kBow;
          // How fast the display's width dies away: short decays are gone by the middle.
          float fade = bowed ? 0.0f : 0.4f + (1.0f - decay) * 9.0f;
          const float cycles = 10.0f;
          int points = std::max(128, juce::roundToInt(plot.getWidth() * 2.0f));
          juce::Path wave;
          for (int i = 0; i <= points; ++i) {
            float across = static_cast<float>(i) / points;
            float value = 0.0f;
            for (int n = 1; n <= 10; ++n) {
              // A pluck's harmonics fall as 1/n; a strike's are flatter; stiffness sharpens them.
              float weight = exciter == StringGenerator::kStrike ? 1.0f / std::sqrt(static_cast<float>(n)) : 1.0f / n;
              float sharp = n * std::sqrt(1.0f + stiffness * 0.02f * n * n);
              float dying = std::exp(-across * (fade + damping * (n - 1) * (bowed ? 0.0f : 3.0f)));
              if (bowed)
                weight *= 1.0f - damping * (n - 1) / 10.0f;
              value += weight * dying * std::sin(juce::MathConstants<float>::twoPi * cycles * across * sharp);
            }
            float x = plot.getX() + plot.getWidth() * across;
            float y = plot.getCentreY() - value * 0.62f * (0.5f + 0.5f * level) * plot.getHeight() * 0.42f;
            if (i == 0)
              wave.startNewSubPath(x, y);
            else
              wave.lineTo(x, y);
          }
          glowCurve(g, wave, plot, colour_, plot.getCentreY());
        }
    };

    // The modal generator's modes: a bar each, placed by pitch, as tall as it is woken and
    // fading with how soon it dies.
    class ModesPart : public PartBase {
      public:
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRect(bounds);
          auto plot = bounds.reduced(bounds.getWidth() * 0.05f, bounds.getHeight() * 0.16f);
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(plot.getX(), plot.getBottom(), plot.getWidth(), 1.0f);
          int body = juce::jlimit(0, ModalGenerator::kNumBodies - 1, juce::roundToInt(param("body", 1.0f)));
          int modes = juce::jlimit(1, ModalGenerator::kMaxModes, juce::roundToInt(param("modes", 16.0f)));
          float position = 0.02f + 0.48f * juce::jlimit(0.0f, 1.0f, param("position", 0.3f));
          float damping = juce::jlimit(0.0f, 1.0f, param("damping", 0.4f)) * ModalGenerator::material(body);
          float inharmonic = juce::jlimit(0.0f, 1.0f, param("inharmonic"));
          float top = std::log2(std::max(2.0f, ModalGenerator::ratio(body, modes - 1, inharmonic)));
          for (int m = 0; m < modes; ++m) {
            float multiple = ModalGenerator::ratio(body, m, inharmonic);
            float woken = std::abs(std::sin(juce::MathConstants<float>::pi * position * (m + 1)));
            float lasting = 1.0f / (1.0f + damping * 4.0f * (multiple - 1.0f));
            float x = plot.getX() + plot.getWidth() * std::log2(std::max(1.0f, multiple)) / top;
            float height = plot.getHeight() * (0.06f + 0.94f * woken);
            g.setColour(colour_.withAlpha(0.3f + 0.7f * std::sqrt(lasting)));
            g.fillRoundedRectangle(x - 1.5f, plot.getBottom() - height, 3.0f, height, 1.5f);
          }
        }
    };

    // The harmonic generator's partials: bars to draw on, for set A or B, with ticks showing
    // what sounds once morph, tilt and the odd / even balance have had their say.
    class PartialsPart : public PartBase {
      public:
        using PartBase::PartBase;

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRect(bounds);
          layout();
          // The strip: which set is being drawn, and two things to do to it.
          g.setFont(fonts::label(11.0f));
          for (int set = 0; set < 2; ++set) {
            g.setColour(set == editing_ ? colour_ : colours::kInset);
            g.fillRoundedRectangle(tab_[set].toFloat(), 3.0f);
            g.setColour(set == editing_ ? colours::kOutline : colours::kText);
            g.drawText(set == 0 ? "A" : "B", tab_[set], juce::Justification::centred);
          }
          for (int action = 0; action < 2; ++action) {
            g.setColour(colours::kInset);
            g.fillRoundedRectangle(action_[action].toFloat(), 3.0f);
            g.setColour(colours::kText);
            g.drawText(action == 0 ? (editing_ == 0 ? "Copy A To B" : "Copy B To A") : "Randomise", action_[action],
                       juce::Justification::centred);
          }

          int count = HarmonicGenerator::partialCount(juce::roundToInt(param("partials", 3.0f)));
          float morph = juce::jlimit(0.0f, 1.0f, param("morph"));
          float tilt = juce::jlimit(-1.0f, 1.0f, param("tilt"));
          float odd_even = juce::jlimit(-1.0f, 1.0f, param("odd_even"));
          Sets sets = read();
          auto plot = plot_.toFloat();
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(plot.getX(), plot.getBottom(), plot.getWidth(), 1.0f);
          float cell = plot.getWidth() / count;
          float bar = std::max(1.0f, cell * 0.7f);
          float loudest = 1e-6f;
          for (int k = 0; k < count; ++k)
            loudest = std::max(loudest, sounding(sets, k, morph, tilt, odd_even));
          for (int k = 0; k < count; ++k) {
            float x = plot.getX() + cell * k + (cell - bar) * 0.5f;
            float level = sets.level[editing_][static_cast<size_t>(k)];
            float height = plot.getHeight() * level;
            g.setColour(colour_.withAlpha(0.85f));
            g.fillRect(x, plot.getBottom() - std::max(1.0f, height), bar, std::max(1.0f, height));
            // What this partial contributes, against the loudest one.
            float heard = sounding(sets, k, morph, tilt, odd_even) / loudest;
            g.setColour(colours::kBrightText.withAlpha(0.75f));
            g.fillRect(x, plot.getBottom() - plot.getHeight() * heard - 0.5f, bar, 1.0f);
          }
        }

        void mouseDown(const juce::MouseEvent& event) override {
          layout();
          auto at = event.getPosition();
          drawing_ = false;
          for (int set = 0; set < 2; ++set) {
            if (tab_[set].contains(at)) {
              editing_ = set;
              repaint();
              return;
            }
          }
          if (action_[0].contains(at) || action_[1].contains(at)) {
            Sets sets = read();
            if (action_[0].contains(at))
              sets.level[1 - editing_] = sets.level[editing_];
            else {
              // A random set that still falls away upwards, so it stays musical.
              juce::Random random;
              for (int k = 0; k < PartialSets::kSize; ++k)
                sets.level[editing_][static_cast<size_t>(k)] =
                    k == 0 ? 1.0f : random.nextFloat() * random.nextFloat() * std::min(1.0f, 4.0f / (k + 1) + 0.15f);
            }
            write(sets);
            return;
          }
          if (!plot_.expanded(0, 6).contains(at))
            return;
          drawing_ = true;
          last_index_ = -1;
          erasing_ = event.mods.isPopupMenu() || event.mods.isAltDown();
          context_.editor().beginGesture();
          draw(event);
        }

        void mouseDrag(const juce::MouseEvent& event) override {
          if (drawing_)
            draw(event);
        }

        void mouseUp(const juce::MouseEvent&) override {
          if (drawing_)
            context_.editor().endGesture();
          drawing_ = false;
        }

      private:
        struct Sets {
            std::array<std::vector<float>, 2> level;
        };

        static float sounding(const Sets& sets, int k, float morph, float tilt, float odd_even) {
          float a = sets.level[0][static_cast<size_t>(k)], b = sets.level[1][static_cast<size_t>(k)];
          return std::max(0.0f, a + (b - a) * morph) * HarmonicGenerator::weight(k + 1, tilt, odd_even);
        }

        void layout() {
          auto bounds = getLocalBounds().reduced(8, 6);
          auto strip = bounds.removeFromTop(20);
          tab_[0] = strip.removeFromLeft(26);
          strip.removeFromLeft(3);
          tab_[1] = strip.removeFromLeft(26);
          action_[1] = strip.removeFromRight(74);
          strip.removeFromRight(4);
          action_[0] = strip.removeFromRight(84);
          bounds.removeFromTop(8);
          plot_ = bounds;
        }

        // The module's two sets (the defaults when it has none saved).
        Sets read() const {
          Sets sets;
          PartialSets defaults;
          for (int set = 0; set < 2; ++set) {
            std::vector<float>& level = sets.level[static_cast<size_t>(set)];
            level.resize(PartialSets::kSize);
            for (int k = 0; k < PartialSets::kSize; ++k)
              level[static_cast<size_t>(k)] = (set == 0 ? defaults.a : defaults.b)[k].load();
          }
          const patch::Module* module = context_.patch().findModule(module_id_);
          if (module && module->state.is_object()) {
            for (int set = 0; set < 2; ++set) {
              const char* key = set == 0 ? "a" : "b";
              if (module->state.count(key) == 0 || !module->state[key].is_array())
                continue;
              std::vector<float>& level = sets.level[static_cast<size_t>(set)];
              std::fill(level.begin(), level.end(), 0.0f);
              size_t k = 0;
              for (const json& value : module->state[key]) {
                if (k >= level.size())
                  break;
                level[k++] = value.is_number() ? juce::jlimit(0.0f, 1.0f, value.get<float>()) : 0.0f;
              }
            }
          }
          return sets;
        }

        void write(const Sets& sets) {
          json state;
          state["a"] = sets.level[0];
          state["b"] = sets.level[1];
          context_.check(context_.editor().setState(module_id_, state));
          repaint();
        }

        void draw(const juce::MouseEvent& event) {
          int count = HarmonicGenerator::partialCount(juce::roundToInt(setting("partials", 3.0f)));
          auto plot = plot_.toFloat();
          int index = juce::jlimit(0, count - 1, static_cast<int>((event.position.x - plot.getX()) / plot.getWidth() * count));
          float level = erasing_ ? 0.0f : juce::jlimit(0.0f, 1.0f, (plot.getBottom() - event.position.y) / plot.getHeight());
          Sets sets = read();
          std::vector<float>& levels = sets.level[static_cast<size_t>(editing_)];
          // Fill the bars a fast drag skipped, sloping from the last one drawn.
          int from = last_index_ < 0 ? index : last_index_;
          int step = from <= index ? 1 : -1;
          for (int k = from;; k += step) {
            float t = from == index ? 1.0f : static_cast<float>(k - from) / (index - from);
            levels[static_cast<size_t>(k)] = last_index_ < 0 ? level : last_level_ + (level - last_level_) * t;
            if (k == index)
              break;
          }
          last_index_ = index;
          last_level_ = level;
          write(sets);
        }

        int editing_ = 0;
        juce::Rectangle<int> tab_[2], action_[2], plot_;
        bool drawing_ = false, erasing_ = false;
        int last_index_ = -1;
        float last_level_ = 0.0f;
    };

    // The multisample generator's instrument: its name (click to choose one), how much is in
    // it, and its regions laid over the keys (across) and velocities (up).
    class KeyMapPart : public PartBase {
      public:
        using PartBase::PartBase;

        juce::Rectangle<float> header() const {
          return getLocalBounds().toFloat().removeFromTop(getHeight() * 0.24f).reduced(getWidth() * 0.02f, 0.0f);
        }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(bounds, 3.0f);
          std::shared_ptr<const MultisampleData> data = instrument();
          auto head = header();
          g.setColour(colours::kText);
          g.setFont(fonts::light(juce::jlimit(12.0f, 22.0f, head.getHeight() * 0.66f)));
          g.drawFittedText(data ? juce::String(data->name) : juce::String("Import SFZ..."), head.toNearestInt(),
                           juce::Justification::centred, 1, 0.7f);
          auto body = bounds.withTrimmedTop(bounds.getHeight() * 0.25f).reduced(8.0f, 4.0f);
          auto counts = body.removeFromBottom(16.0f);
          g.setFont(fonts::label(10.5f));
          g.setColour(colours::kDimText);
          if (!data) {
            g.drawText("No instrument: click to import an SFZ file", body, juce::Justification::centred);
            return;
          }
          g.drawText(juce::String(static_cast<int>(data->zones.size())) + " SAMPLES    " + juce::String(data->layers) +
                         (data->layers == 1 ? " LAYER" : " LAYERS"),
                     counts, juce::Justification::centredLeft);
          body.removeFromBottom(3.0f);
          // Octave lines, then each region as a box.
          for (int key = 0; key <= 127; key += 12) {
            g.setColour(themed(0x14bbbbbb));
            g.fillRect(body.getX() + body.getWidth() * key / 128.0f, body.getY(), 1.0f, body.getHeight());
          }
          for (const MultisampleData::Zone& zone : data->zones) {
            float x = body.getX() + body.getWidth() * zone.low_key / 128.0f;
            float right = body.getX() + body.getWidth() * (zone.high_key + 1) / 128.0f;
            float bottom = body.getBottom() - body.getHeight() * zone.low_velocity / 128.0f;
            float top = body.getBottom() - body.getHeight() * (zone.high_velocity + 1) / 128.0f;
            juce::Rectangle<float> box(x, top, std::max(1.5f, right - x), std::max(1.5f, bottom - top));
            g.setColour(colour_.withAlpha(0.28f));
            g.fillRect(box.reduced(0.5f));
            g.setColour(colour_.withAlpha(0.8f));
            g.drawRect(box.reduced(0.5f), 1.0f);
          }
        }

        void mouseDown(const juce::MouseEvent&) override {
          juce::PopupMenu menu;
          juce::Component::SafePointer<KeyMapPart> safe(this);
          menu.addItem("Import SFZ...", [safe] {
            if (!safe)
              return;
            safe->chooser_ = std::make_unique<juce::FileChooser>("Import an SFZ instrument", safe->folder(), "*.sfz");
            safe->chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                        [safe](const juce::FileChooser& chooser) {
                                          if (safe && chooser.getResult().existsAsFile())
                                            safe->load(chooser.getResult());
                                        });
          });
          // Instruments kept beside the presets.
          juce::Array<juce::File> files = folder().findChildFiles(juce::File::findFiles, true, "*.sfz");
          files.sort();
          juce::PopupMenu library;
          for (const juce::File& file : files)
            library.addItem(file.getRelativePathFrom(folder()).upToLastOccurrenceOf(".", false, false), [safe, file] {
              if (safe)
                safe->load(file);
            });
          menu.addSubMenu("Multisamples", library, !files.isEmpty());
          menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
        }

      private:
        juce::File folder() const { return context_.library().root().getSiblingFile("Multisamples"); }

        std::shared_ptr<const MultisampleData> instrument() const {
          graph::Node* node = context_.host().builder().node(module_id_);
          return node ? graph::nodeMultisample(*node) : nullptr;
        }

        // Reads it here first, to say what went wrong; the engine then gets it from the cache.
        void load(const juce::File& file) {
          std::string error, warning;
          std::shared_ptr<const MultisampleData> loaded = patch::loadSfz(file, &error, &warning);
          if (!loaded) {
            if (context_.report)
              context_.report(error);
            return;
          }
          if (!warning.empty() && context_.report)
            context_.report(warning);
          json state;
          state["sfz"] = file.getFullPathName().toStdString();
          context_.check(context_.editor().setState(module_id_, state));
          repaint();
        }

        std::unique_ptr<juce::FileChooser> chooser_;
    };

    // The six-operator generator's voice: its name, algorithm and feedback; the wiring drawn
    // as the operators stack; a row per operator (on or off, output level, frequency and the
    // envelope's shape). Right-click for SysEx banks and the voice itself.
    class Fm6Part : public PartBase {
      public:
        using PartBase::PartBase;

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRect(bounds);
          layout();
          patch::Fm6Voice voice = read();
          int algorithm = voice[134];

          // Header: the name, then the algorithm and feedback with arrows.
          g.setColour(colours::kBrightText);
          g.setFont(fonts::light(juce::jlimit(12.0f, 20.0f, name_.getHeight() * 0.8f)));
          juce::String name(patch::fm6VoiceName(voice));
          g.drawFittedText(name.isEmpty() ? juce::String("Untitled") : name, name_, juce::Justification::centredLeft, 1,
                           0.8f);
          drawStepper(g, algorithm_box_, "ALG", algorithm + 1);
          drawStepper(g, feedback_box_, "FB", voice[135]);

          drawDiagram(g, voice);
          for (int n = 1; n <= 6; ++n)
            drawRow(g, voice, n);
        }

        void mouseDown(const juce::MouseEvent& event) override {
          layout();
          dragging_ = 0;
          auto at = event.getPosition();
          if (event.mods.isPopupMenu()) {
            for (int n = 1; n <= 6; ++n) {
              Row row = rowOf(n);
              if (row.number.getUnion(row.envelope).contains(at)) {
                showFm6OperatorMenu(context_, module_id_, n, this);
                return;
              }
            }
            showMenu();
            return;
          }
          patch::Fm6Voice voice = read();
          auto step = [&](juce::Rectangle<int> box, int index, int top) {
            if (!box.contains(at))
              return false;
            int delta = at.x < box.getCentreX() ? -1 : 1;
            voice[static_cast<size_t>(index)] = static_cast<uint8_t>(juce::jlimit(0, top, voice[static_cast<size_t>(index)] + delta));
            write(voice);
            return true;
          };
          // The algorithm: its arrows step, its middle opens the picker.
          if (algorithm_box_.contains(at)) {
            float arrow = std::min(static_cast<float>(algorithm_box_.getHeight()), 13.0f) + 4.0f;
            if (at.x > algorithm_box_.getX() + arrow && at.x < algorithm_box_.getRight() - arrow) {
              showFm6AlgorithmPicker(context_, module_id_, *this);
              return;
            }
          }
          if (step(algorithm_box_, 134, 31) || step(feedback_box_, 135, 7))
            return;
          if (name_.contains(at)) {
            showMenu();
            return;
          }
          // An operator in the wiring opens it in the drawer.
          auto boxes = fm6WiringBoxes(fm6Wiring(voice[134]), diagramArea());
          for (int i = 0; i < 6; ++i) {
            if (boxes[static_cast<size_t>(i)].expanded(4.0f).contains(at.toFloat())) {
              toggleFm6Drawer(context_, module_id_, 5 - i);
              return;
            }
          }
          for (int n = 1; n <= 6; ++n) {
            Row row = rowOf(n);
            if (row.level.expanded(0, 3).contains(at)) {
              dragging_ = n;
              context_.editor().beginGesture();
              setLevel(event);
              return;
            }
            if (row.number.getUnion(row.envelope).contains(at)) {
              toggleFm6Drawer(context_, module_id_, n - 1);
              return;
            }
          }
        }

        void mouseDrag(const juce::MouseEvent& event) override {
          if (dragging_ > 0)
            setLevel(event);
        }

        void mouseUp(const juce::MouseEvent&) override {
          if (dragging_ > 0)
            context_.editor().endGesture();
          dragging_ = 0;
        }

        void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override {
          layout();
          patch::Fm6Voice voice = read();
          int delta = wheel.deltaY > 0.0f ? 1 : (wheel.deltaY < 0.0f ? -1 : 0);
          if (delta == 0)
            return;
          if (algorithm_box_.contains(event.getPosition()))
            voice[134] = static_cast<uint8_t>(juce::jlimit(0, 31, voice[134] + delta));
          else if (feedback_box_.contains(event.getPosition()))
            voice[135] = static_cast<uint8_t>(juce::jlimit(0, 7, voice[135] + delta));
          else
            return;
          write(voice);
        }

      private:
        struct Row {
            juce::Rectangle<int> number, level, frequency, envelope;
        };

        void layout() {
          auto bounds = getLocalBounds().reduced(8, 6);
          auto head = bounds.removeFromTop(juce::jlimit(20, 30, bounds.getHeight() / 8));
          feedback_box_ = head.removeFromRight(juce::jmin(64, head.getWidth() / 5));
          head.removeFromRight(6);
          algorithm_box_ = head.removeFromRight(juce::jmin(74, head.getWidth() / 4));
          head.removeFromRight(8);
          name_ = head;
          bounds.removeFromTop(6);
          diagram_ = bounds.removeFromLeft(static_cast<int>(bounds.getWidth() * 0.33f));
          bounds.removeFromLeft(10);
          rows_ = bounds;
        }

        Row rowOf(int n) const {
          int height = rows_.getHeight() / 6;
          auto line = rows_.withHeight(height).withY(rows_.getY() + height * (n - 1)).reduced(0, 2);
          Row row;
          int width = line.getWidth();
          int box = juce::jmin(24, line.getHeight());
          row.number = line.removeFromLeft(box).withSizeKeepingCentre(box, juce::jmin(22, line.getHeight()));
          line.removeFromLeft(6);
          row.level = line.removeFromLeft(static_cast<int>(width * 0.30f));
          line.removeFromLeft(6);
          row.frequency = line.removeFromLeft(static_cast<int>(width * 0.28f));
          line.removeFromLeft(4);
          row.envelope = line;
          return row;
        }

        void drawStepper(juce::Graphics& g, juce::Rectangle<int> box, const char* label, int value) const {
          auto area = box.toFloat();
          g.setColour(colours::kInset);
          g.fillRoundedRectangle(area, 3.0f);
          float arrow = std::min(area.getHeight(), 13.0f);
          skin::drawChevron(g, area.withWidth(arrow), false, colours::kDimText, false);
          skin::drawChevron(g, area.withTrimmedLeft(area.getWidth() - arrow), true, colours::kDimText, false);
          g.setColour(colours::kText);
          g.setFont(fonts::label(juce::jlimit(9.5f, 12.0f, area.getHeight() * 0.5f)));
          g.drawText(juce::String(label) + " " + juce::String(value), area.reduced(arrow, 0.0f), juce::Justification::centred);
        }

        void drawDiagram(juce::Graphics& g, const patch::Fm6Voice& voice) const {
          int open = fm6DrawerTab(context_, module_id_);
          drawFm6Wiring(g, diagramArea(), voice[134], &voice, colour_, theme_.widget, open >= 0 && open < 6 ? 5 - open : -1);
        }

        juce::Rectangle<float> diagramArea() const { return diagram_.toFloat().reduced(4.0f, 2.0f); }

        static juce::String frequencyText(const patch::Fm6Voice& voice, int i) {
          int coarse = voice[static_cast<size_t>(i * 21 + 18)], fine = voice[static_cast<size_t>(i * 21 + 19)];
          if (voice[static_cast<size_t>(i * 21 + 17)] != 0) {
            double hertz = std::pow(10.0, (coarse & 3) + fine / 100.0);
            return hertz >= 1000.0 ? juce::String(hertz / 1000.0, 2) + " kHz" : juce::String(hertz, hertz < 10.0 ? 2 : 1) + " Hz";
          }
          double ratio = (coarse == 0 ? 0.5 : coarse) * (1.0 + fine / 100.0);
          juce::String text = juce::String::fromUTF8("\xc3\x97") + juce::String(ratio, 2);
          int detune = voice[static_cast<size_t>(i * 21 + 20)] - 7;
          if (detune != 0)
            text << (detune > 0 ? " +" : " ") << detune;
          return text;
        }

        void drawRow(juce::Graphics& g, const patch::Fm6Voice& voice, int n) const {
          int i = 6 - n;
          Row row = rowOf(n);
          if (fm6DrawerTab(context_, module_id_) == n - 1) {
            auto whole = row.number.getUnion(row.envelope).toFloat().expanded(3.0f, 1.0f);
            g.setColour(colour_.withAlpha(0.12f));
            g.fillRoundedRectangle(whole, 4.0f);
            g.setColour(colour_.withAlpha(0.5f));
            g.drawRoundedRectangle(whole, 4.0f, 1.0f);
          }
          bool on = (voice[155] & (1u << i)) != 0;
          bool carrier = fm6::Core::isCarrier(voice[134], i);
          float text = juce::jlimit(9.5f, 13.0f, row.number.getHeight() * 0.55f);
          auto number = row.number.toFloat();
          g.setColour(on ? (carrier ? colour_ : colours::kInset) : colours::kInset.withAlpha(0.5f));
          g.fillRoundedRectangle(number, 3.0f);
          g.setColour(on ? (carrier ? colours::kOutline : colours::kText) : colours::kDimText);
          g.setFont(fonts::label(text));
          g.drawText(juce::String(n), row.number, juce::Justification::centred);

          // Output level 0..99: the number, then a bar to drag.
          auto level_area = row.level.toFloat();
          auto value_area = level_area.removeFromLeft(juce::jmax(18.0f, level_area.getWidth() * 0.32f));
          level_area.removeFromLeft(4.0f);
          auto bar = level_area.withSizeKeepingCentre(level_area.getWidth(), juce::jmin(8.0f, level_area.getHeight() * 0.4f));
          float level = voice[static_cast<size_t>(i * 21 + 16)] / 99.0f;
          g.setColour(on ? colours::kText : colours::kDimText);
          g.setFont(fonts::label(text));
          g.drawText(juce::String(voice[static_cast<size_t>(i * 21 + 16)]), value_area, juce::Justification::centredRight);
          g.setColour(colours::kInset);
          g.fillRoundedRectangle(bar, bar.getHeight() * 0.5f);
          g.setColour((on ? colour_ : colours::kDimText).withAlpha(on ? 0.9f : 0.5f));
          g.fillRoundedRectangle(bar.withWidth(std::max(bar.getHeight(), bar.getWidth() * level)), bar.getHeight() * 0.5f);

          g.setColour(on ? colours::kText : colours::kDimText);
          g.setFont(fonts::label(text));
          g.drawFittedText(frequencyText(voice, i), row.frequency, juce::Justification::centredLeft, 1, 0.8f);

          // The envelope: up to L1, L2, L3 (held), then down to L4, segments as long as their
          // rates make them (roughly), levels as the DX scales them (about 0.75 dB a step).
          auto env = row.envelope.toFloat().reduced(1.0f, 2.0f);
          float times[4];
          float from = voice[static_cast<size_t>(i * 21 + 7)]; // L4: where a note starts from
          float total = 0.0f;
          for (int s = 0; s < 4; ++s) {
            float to = voice[static_cast<size_t>(i * 21 + 4 + s)];
            float rate = voice[static_cast<size_t>(i * 21 + s)];
            times[s] = std::log1p(std::exp((99.0f - rate) * 0.06f) * (0.1f + std::abs(to - from) / 99.0f));
            total += times[s];
            from = to;
          }
          float hold = std::max(0.25f * total, 0.5f);
          total += hold;
          float scale = env.getWidth() / std::max(total, 1e-3f);
          auto y = [&](float level) { return env.getBottom() - env.getHeight() * level / 99.0f; };
          juce::Path path;
          float x = env.getX();
          path.startNewSubPath(x, y(voice[static_cast<size_t>(i * 21 + 7)]));
          for (int s = 0; s < 4; ++s) {
            if (s == 3) {
              x += hold * scale;
              path.lineTo(x, y(voice[static_cast<size_t>(i * 21 + 6)]));
            }
            x += times[s] * scale;
            path.lineTo(x, y(voice[static_cast<size_t>(i * 21 + 4 + s)]));
          }
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(env.getX(), env.getBottom(), env.getWidth(), 1.0f);
          g.setColour((on ? colour_ : colours::kDimText).withAlpha(0.85f));
          g.strokePath(path, juce::PathStrokeType(1.3f));
        }

        void setLevel(const juce::MouseEvent& event) {
          Row row = rowOf(dragging_);
          auto bar = row.level.toFloat();
          bar.removeFromLeft(juce::jmax(18.0f, bar.getWidth() * 0.32f) + 4.0f);
          int level = juce::jlimit(0, 99, juce::roundToInt((event.position.x - bar.getX()) / bar.getWidth() * 99.0f));
          patch::Fm6Voice voice = read();
          size_t index = static_cast<size_t>((6 - dragging_) * 21 + 16);
          if (voice[index] == level)
            return;
          voice[index] = static_cast<uint8_t>(level);
          write(voice);
        }

        patch::Fm6Voice read() const {
          const patch::Module* module = context_.patch().findModule(module_id_);
          return patch::fm6VoiceFromState(module ? module->state : json());
        }

        void write(const patch::Fm6Voice& voice) {
          context_.check(context_.editor().setState(module_id_, patch::fm6VoiceToState(voice)));
          repaint();
        }

        juce::File folder() const { return context_.library().root().getSiblingFile("SysEx"); }

        // The bank last read (any panel), so its other voices are a click away.
        struct Bank {
            juce::String name;
            std::vector<patch::Fm6Voice> voices;
        };
        static Bank& lastBank() {
          static Bank bank;
          return bank;
        }

        void showMenu() {
          juce::PopupMenu menu;
          juce::Component::SafePointer<Fm6Part> safe(this);
          menu.addItem("Load SysEx...", [safe] {
            if (!safe)
              return;
            safe->folder().createDirectory();
            safe->chooser_ = std::make_unique<juce::FileChooser>("Load six-operator voices", safe->folder(), "*.syx;*.SYX");
            safe->chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                        [safe](const juce::FileChooser& chooser) {
                                          if (safe && chooser.getResult().existsAsFile())
                                            safe->loadBank(chooser.getResult());
                                        });
          });
          juce::Array<juce::File> files = folder().findChildFiles(juce::File::findFiles, true, "*.syx;*.SYX");
          files.sort();
          juce::PopupMenu library;
          for (const juce::File& file : files)
            library.addItem(file.getRelativePathFrom(folder()).upToLastOccurrenceOf(".", false, false), [safe, file] {
              if (safe)
                safe->loadBank(file);
            });
          menu.addSubMenu("SysEx Banks", library, !files.isEmpty());
          // Our own voices (the ones Twist's six-operator models play).
          juce::PopupMenu factory;
          for (int b = 0; b < fm6::kFactoryBanks; ++b) {
            juce::PopupMenu voices;
            for (int v = 0; v < fm6::kBankVoices; ++v) {
              juce::String name(patch::fm6VoiceName(fm6::factoryVoice(b, v)));
              voices.addItem(juce::String(v + 1) + "  " + name, [safe, b, v] {
                if (safe)
                  safe->write(fm6::factoryVoice(b, v));
              });
            }
            factory.addSubMenu(fm6::factoryBankName(b), voices);
          }
          menu.addSubMenu("Modulith Voices", factory);
          const Bank& bank = lastBank();
          if (!bank.voices.empty())
            menu.addSubMenu("Voices in " + bank.name, bankMenu(), true);
          menu.addSeparator();
          menu.addItem("Save Voice As SysEx...", [safe] {
            if (!safe)
              return;
            safe->folder().createDirectory();
            juce::String name(patch::fm6VoiceName(safe->read()));
            juce::File suggested = safe->folder().getChildFile(juce::File::createLegalFileName(name.isEmpty() ? "Voice" : name) + ".syx");
            safe->chooser_ = std::make_unique<juce::FileChooser>("Save the voice as SysEx", suggested, "*.syx");
            safe->chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                                        [safe](const juce::FileChooser& chooser) {
                                          juce::File file = chooser.getResult();
                                          if (!safe || file == juce::File())
                                            return;
                                          std::vector<uint8_t> bytes = patch::writeFm6SingleVoice(safe->read());
                                          if (!file.replaceWithData(bytes.data(), bytes.size()) && safe->context_.report)
                                            safe->context_.report("Could not write " + file.getFullPathName().toStdString());
                                        });
          });
          menu.addItem("Copy Voice", [safe] {
            if (safe)
              juce::SystemClipboard::copyTextToClipboard(patch::fm6VoiceToState(safe->read()).dump());
          });
          menu.addItem("Paste Voice", [safe] {
            if (!safe)
              return;
            std::string text = juce::SystemClipboard::getTextFromClipboard().toStdString();
            json state = json::parse(text, nullptr, false);
            if (state.is_object() && state.count("voice") > 0)
              safe->write(patch::fm6VoiceFromState(state));
            else if (safe->context_.report)
              safe->context_.report("The clipboard holds no six-operator voice.");
          });
          menu.addItem("Init Voice", [safe] {
            if (safe)
              safe->write(fm6::initVoice());
          });
          menu.addSeparator();
          menu.addItem("All Operators On", [safe] {
            if (!safe)
              return;
            patch::Fm6Voice voice = safe->read();
            voice[155] = 0x3f;
            safe->write(voice);
          });
          menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
        }

        juce::PopupMenu bankMenu() {
          juce::PopupMenu voices;
          juce::Component::SafePointer<Fm6Part> safe(this);
          const Bank& bank = lastBank();
          for (size_t v = 0; v < bank.voices.size(); ++v) {
            juce::String name(patch::fm6VoiceName(bank.voices[v]));
            voices.addItem(juce::String(static_cast<int>(v + 1)) + "  " + (name.isEmpty() ? juce::String("Untitled") : name),
                           [safe, v] {
                             if (safe && v < lastBank().voices.size())
                               safe->write(lastBank().voices[v]);
                           });
          }
          return voices;
        }

        void loadBank(const juce::File& file) {
          juce::MemoryBlock data;
          if (!file.loadFileAsData(data) || data.getSize() > (1u << 22)) {
            if (context_.report)
              context_.report("Could not read " + file.getFileName().toStdString());
            return;
          }
          auto* begin = static_cast<const uint8_t*>(data.getData());
          patch::Fm6SysexResult result = patch::readFm6Sysex(std::vector<uint8_t>(begin, begin + data.getSize()));
          if (!result.error.empty()) {
            if (context_.report)
              context_.report(file.getFileName().toStdString() + ": " + result.error);
            return;
          }
          if (result.bad_checksums > 0 && context_.report)
            context_.report(file.getFileName().toStdString() + ": read, though its checksum is wrong.");
          lastBank() = { file.getFileNameWithoutExtension(), result.voices };
          if (result.voices.size() == 1) {
            write(result.voices[0]);
            return;
          }
          bankMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
        }

        juce::Rectangle<int> name_, algorithm_box_, feedback_box_, diagram_, rows_;
        int dragging_ = 0;
        std::unique_ptr<juce::FileChooser> chooser_;
    };

    // The twist generator's sound: its models run here, off the audio thread, on a low note.
    // Held models show two cycles; struck ones show the hit dying away.
    class TwistWavePart : public PartBase {
      public:
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(theme_.widget);
          g.fillRect(bounds);
          auto plot = bounds.reduced(0.0f, bounds.getHeight() * 0.2f);
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);

          TwistVoice::Settings settings;
          settings.model = juce::jlimit(0, TwistVoice::kNumModels - 1, juce::roundToInt(param("model")));
          settings.note = 45.0f; // 110 Hz
          settings.harmonics = param("harmonics", 0.5f);
          settings.timbre = param("timbre", 0.5f);
          settings.morph = param("morph", 0.5f);
          float mix = juce::jlimit(0.0f, 1.0f, param("aux_mix"));
          bool struck = TwistVoice::struck(settings.model);
          // Past the start for a held sound (two cycles of it); from the start for a struck one.
          int skip = struck ? 0 : 100;
          int blocks = struck ? 500 : juce::roundToInt(2.0f * TwistVoice::kRate / 110.0f / TwistVoice::kBlock);
          std::vector<float> samples;
          samples.reserve(static_cast<size_t>(blocks * TwistVoice::kBlock));
          models_.start();
          for (int b = 0; b < skip + blocks; ++b) {
            float out[TwistVoice::kBlock], aux[TwistVoice::kBlock];
            models_.render(settings, out, aux);
            if (b >= skip)
              for (int i = 0; i < TwistVoice::kBlock; ++i)
                samples.push_back(out[i] + (aux[i] - out[i]) * mix);
          }
          float peak = 0.05f;
          for (float sample : samples)
            peak = std::max(peak, std::abs(sample));
          int points = std::max(64, juce::roundToInt(plot.getWidth() * 2.0f));
          juce::Path wave;
          for (int i = 0; i <= points; ++i) {
            float at = static_cast<float>(i) / points * (samples.size() - 1);
            size_t index = std::min(samples.size() - 2, static_cast<size_t>(at));
            float value = samples[index] + (samples[index + 1] - samples[index]) * (at - index);
            float x = plot.getX() + plot.getWidth() * i / points;
            float y = plot.getCentreY() - value / peak * plot.getHeight() * 0.42f;
            if (i == 0)
              wave.startNewSubPath(x, y);
            else
              wave.lineTo(x, y);
          }
          glowCurve(g, wave, plot, colour_, plot.getCentreY());
        }

      private:
        TwistVoice models_;
    };

    class RandomPart : public PartBase {
      public:
        using PartBase::PartBase;
        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(bounds, 6.0f);
          auto area = bounds.reduced(8.0f, bounds.getHeight() * 0.12f);
          int style = juce::roundToInt(param("style"));
          std::mt19937 random(static_cast<unsigned>(std::hash<std::string>{}(module_id_)));
          std::uniform_real_distribution<float> next(0.0f, 1.0f);
          juce::Path path;
          int steps = 16;
          std::vector<float> values(steps + 2);
          for (float& value : values)
            value = next(random);
          for (int i = 0; i <= 200; ++i) {
            float t = i / 200.0f;
            float position = t * steps;
            int index = static_cast<int>(position);
            float frac = position - index;
            float v = 0.5f;
            switch (style) {
              case 1: v = values[index]; break; // sample and hold
              case 2: v = 0.5f + 0.5f * std::sin(t * juce::MathConstants<float>::twoPi * 3.0f); break; // sine
              case 3: v = 0.5f + 0.45f * std::sin(t * 23.0f) * std::cos(t * 7.0f); break; // lorenz-like
              default: { // perlin: smooth between points
                float s = frac * frac * (3.0f - 2.0f * frac);
                v = values[index] + (values[index + 1] - values[index]) * s;
              }
            }
            float x = area.getX() + area.getWidth() * t;
            float y = area.getBottom() - v * area.getHeight();
            if (i == 0)
              path.startNewSubPath(x, y);
            else
              path.lineTo(x, y);
          }
          // Live: a strip chart of what the generator has been putting out, the newest
          // value entering at the left and sliding right (about a second across).
          if (filled_ > 1) {
            path.clear();
            for (int i = 0; i < filled_; ++i) {
              float value = history_[static_cast<size_t>((head_ - 1 - i + kHistory * 2) % kHistory)];
              float x = area.getX() + area.getWidth() * i / (kHistory - 1);
              float y = area.getBottom() - juce::jlimit(0.0f, 1.0f, value) * area.getHeight();
              if (i == 0)
                path.startNewSubPath(x, y);
              else
                path.lineTo(x, y);
            }
            fillCurve(g, path, area, colour_, bounds.getBottom());
            return;
          }
          g.setColour(colour_);
          g.strokePath(path, juce::PathStrokeType(std::max(1.5f, bounds.getHeight() * 0.008f), juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
        }

        void animate() override {
          float value = 0.0f;
          if (context_.liveOutput(module_id_, 0, value)) {
            // Two points a tick (the midpoint, then the value) keep the reference's
            // 60-points-a-second scroll.
            float last = filled_ > 0 ? history_[static_cast<size_t>((head_ - 1 + kHistory) % kHistory)] : value;
            for (float point : { 0.5f * (last + value), value }) {
              history_[static_cast<size_t>(head_)] = point;
              head_ = (head_ + 1) % kHistory;
              filled_ = std::min(filled_ + 1, kHistory);
            }
            repaint();
          } else if (filled_ > 0) {
            filled_ = 0; // silent: back to the sketch of the style
            repaint();
          }
          PartBase::animate();
        }

      private:
        static constexpr int kHistory = 64;
        std::array<float, kHistory> history_{};
        int head_ = 0;
        int filled_ = 0;
    };

    // Effect displays: small pictures of what the effect does.
    class EffectPart : public PartBase {
      public:
        EffectPart(UiContext& context, std::string id, juce::Colour colour, Part kind) :
            PartBase(context, std::move(id), colour), kind_(kind) { }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(bounds, 10.0f);
          auto area = bounds.reduced(bounds.getWidth() * 0.04f, bounds.getHeight() * 0.1f);
          float stroke = juce::jlimit(1.2f, 2.0f, bounds.getHeight() * 0.008f);
          switch (kind_) {
            case Part::kCompressor: {
              // Three bands: the gap between lower and upper thresholds, hatched.
              const char* bands[] = { "low", "band", "high" };
              float column = area.getWidth() / 3.0f;
              for (int b = 0; b < 3; ++b) {
                auto box = juce::Rectangle<float>(area.getX() + b * column, area.getY(), column, area.getHeight())
                               .reduced(column * 0.06f, 0.0f);
                g.setColour(colour_.withAlpha(0.15f));
                g.fillRect(box);
                auto level = [&](float db) {
                  return box.getBottom() - juce::jlimit(0.0f, 1.0f, (db + 80.0f) / 80.0f) * box.getHeight();
                };
                float upper = level(param((std::string(bands[b]) + "_upper_threshold").c_str(), -10.0f));
                float lower = level(param((std::string(bands[b]) + "_lower_threshold").c_str(), -35.0f));
                g.setColour(colour_.withAlpha(0.55f));
                for (float y = upper; y < lower; y += std::max(3.0f, box.getHeight() * 0.025f))
                  g.drawHorizontalLine(juce::roundToInt(y), box.getX(), box.getRight());
                g.setColour(colour_);
                g.drawHorizontalLine(juce::roundToInt(upper), box.getX(), box.getRight());
                g.drawHorizontalLine(juce::roundToInt(lower), box.getX(), box.getRight());

                // Live meters, left and right of the column's centre: a bar up to the level
                // coming out, a line at the level going in (mean square, -80 to 0 dB).
                float bar = box.getWidth() * 0.2f;
                for (int lane = 0; lane < 2; ++lane) {
                  float in = 0.0f, out = 0.0f;
                  if (!context_.liveOutput(module_id_, b, in, lane) || !context_.liveOutput(module_id_, 3 + b, out, lane))
                    continue;
                  auto db = [](float mean_square) { return 20.0f * std::log10(std::max(1e-4f, std::sqrt(std::max(0.0f, mean_square)))); };
                  float x = lane == 0 ? box.getCentreX() - bar - 1.0f : box.getCentreX() + 1.0f;
                  float top = level(db(out));
                  g.setColour(themed(0xdd109a6e));
                  g.fillRoundedRectangle(x, top, bar, std::max(0.0f, box.getBottom() - top), std::min(3.0f, bar * 0.3f));
                  g.setColour(themed(0xff10f0a8));
                  g.fillRect(x, level(db(in)), bar, 1.0f);
                }
              }
              break;
            }
            case Part::kDelayTaps: {
              float feedback = juce::jlimit(0.0f, 1.0f, param("feedback", 0.5f));
              float level = 1.0f;
              for (int i = 0; i < 10 && level > 0.02f; ++i) {
                float x = area.getX() + area.getWidth() * i / 10.0f;
                g.setColour(colour_.withAlpha(0.35f + 0.65f * level));
                g.fillRect(x, area.getBottom() - level * area.getHeight(), std::max(2.0f, stroke * 1.8f),
                           level * area.getHeight());
                level *= feedback;
              }
              break;
            }
            case Part::kDelayFilter:
            case Part::kReverb: {
              juce::Path curve;
              for (int i = 0; i <= 100; ++i) {
                float t = i / 100.0f;
                float v = kind_ == Part::kReverb ? std::exp(-t * (5.0f - 4.0f * juce::jlimit(0.0f, 1.0f, param("decay_time") / 4.0f)))
                                                 : 0.8f * std::exp(-std::pow((t - 0.5f) * 2.6f, 4.0f));
                float x = area.getX() + area.getWidth() * t;
                float y = area.getBottom() - v * area.getHeight();
                if (i == 0)
                  curve.startNewSubPath(x, y);
                else
                  curve.lineTo(x, y);
              }
              fillCurve(g, curve, area, colour_, bounds.getBottom());
              break;
            }
            case Part::kChorus: {
              // Live: one bar per delay line at its delay, sliding as the chorus's own LFO moves
              // them. Silent: where the lines rest. Across: no delay to a little past the
              // longest the lines reach, so they spread over the display.
              int pairs = juce::jlimit(1, 4, juce::roundToInt(param("voices", 4.0f)));
              juce::Colour bar = colour_.withAlpha(0.55f);
              auto mid = area.withSizeKeepingCentre(area.getWidth(), area.getHeight() * 0.5f);
              float depth = juce::jlimit(0.0f, 1.0f, param("mod_depth", 0.5f));
              float d1 = std::pow(2.0f, param("delay_1", 0.0f)), d2 = std::pow(2.0f, param("delay_2", 0.0f));
              float span = juce::jlimit(0.004f, 0.07f, 1.35f * std::max(d1, d2) * (1.0f + 0.5f * depth));
              {
                // Behind them, the sweep: each line's delay over time (down the display), swinging
                // around its base delay by the depth, the lines a little out of step.
                for (int pair = 0; pair < pairs; ++pair) {
                  for (int lane = 0; lane < 4; ++lane) {
                    float base = lane < 2 ? d1 : d2;
                    float swing = base * 0.5f * depth;
                    float phase = lane * 0.25f + pair * 0.11f;
                    juce::Path sweep;
                    for (int i = 0; i <= 48; ++i) {
                      float t = i / 48.0f;
                      float delay = base + swing * std::sin(juce::MathConstants<float>::twoPi * (1.5f * t + phase));
                      float x = area.getX() + juce::jlimit(0.0f, 1.0f, delay / span) * area.getWidth();
                      float y = area.getY() + t * area.getHeight();
                      if (i == 0)
                        sweep.startNewSubPath(x, y);
                      else
                        sweep.lineTo(x, y);
                    }
                    g.setColour(colour_.withAlpha(0.28f));
                    g.strokePath(sweep, juce::PathStrokeType(std::max(1.0f, stroke * 0.8f)));
                  }
                }
              }
              for (int pair = 0; pair < pairs; ++pair) {
                for (int lane = 0; lane < 4; ++lane) {
                  float frequency = 0.0f;
                  float delay = 0.0f;
                  if (context_.liveOutput(module_id_, pair, frequency, lane) && frequency > 1.0f) {
                    delay = 1.0f / frequency;
                  } else {
                    float d1 = param("delay_1", 0.0f), d2 = param("delay_2", 0.0f);
                    delay = std::pow(2.0f, lane < 2 ? d1 : d2); // the two base delays (seconds, log2)
                  }
                  float x = area.getX() + juce::jlimit(0.0f, 1.0f, delay / span) * area.getWidth();
                  g.setColour(bar);
                  g.fillRect(x - stroke, mid.getY(), stroke * 2.0f, mid.getHeight());
                }
              }
              break;
            }
            case Part::kSweep: {
              // Phaser: notches around the swept cutoff. Flanger: a comb sliding with the swept
              // delay. Frequency runs MIDI note 8 to 137 across; gain -30 to +20 dB.
              bool phaser = param("blend", -100.0f) > -50.0f; // only the phaser has a blend
              float feedback = juce::jlimit(-0.95f, 0.95f, param("feedback", 0.5f));
              float mix = juce::jlimit(0.0f, 1.0f, param("dry_wet", 0.5f));
              for (int lane = 1; lane >= 0; --lane) {
                float live = 0.0f;
                bool has_live = context_.liveOutput(module_id_, 0, live, lane);
                if (lane == 1 && !has_live)
                  continue;
                float centre = param("center", 64.0f);
                float cutoff_hz = phaser ? utils::midiNoteToFrequency(has_live ? live : centre)
                                         : (has_live ? std::max(1.0f, live) : utils::midiNoteToFrequency(centre));
                juce::Path curve;
                for (int i = 0; i <= 512; ++i) {
                  float t = i / 512.0f;
                  float frequency = utils::midiNoteToFrequency(8.0f + t * 129.0f);
                  std::complex<float> wet;
                  if (phaser) {
                    // Twelve first-order all-pass stages with feedback around them.
                    float angle = -24.0f * std::atan(frequency / cutoff_hz);
                    std::complex<float> all_pass = std::polar(1.0f, angle);
                    wet = all_pass / (std::complex<float>(1.0f, 0.0f) - feedback * all_pass);
                  } else {
                    std::complex<float> delayed = std::polar(1.0f, -juce::MathConstants<float>::twoPi * frequency / cutoff_hz);
                    wet = delayed / (std::complex<float>(1.0f, 0.0f) - feedback * delayed);
                  }
                  float gain = std::abs(std::complex<float>(1.0f - mix, 0.0f) + mix * wet);
                  float db = juce::jlimit(-30.0f, 20.0f, 20.0f * std::log10(std::max(gain, 1e-4f)));
                  float x = area.getX() + area.getWidth() * t;
                  float y = area.getBottom() - (db + 30.0f) / 50.0f * area.getHeight();
                  if (i == 0)
                    curve.startNewSubPath(x, y);
                  else
                    curve.lineTo(x, y);
                }
                if (lane == 1) {
                  g.setColour(colour_.withMultipliedAlpha(0.5f));
                  g.strokePath(curve, juce::PathStrokeType(stroke));
                } else {
                  fillCurve(g, curve, area, colour_, bounds.getBottom());
                }
              }
              break;
            }
            case Part::kDistortion: {
              float drive = std::pow(10.0f, param("drive", 0.0f) / 20.0f);
              juce::Path curve;
              for (int i = 0; i <= 100; ++i) {
                float in = i / 50.0f - 1.0f;
                float out = std::tanh(in * drive);
                float x = area.getX() + area.getWidth() * (in + 1.0f) * 0.5f;
                float y = area.getCentreY() - out * area.getHeight() * 0.5f;
                if (i == 0)
                  curve.startNewSubPath(x, y);
                else
                  curve.lineTo(x, y);
              }
              g.setColour(colours::kGrid);
              g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());
              g.setColour(colour_);
              g.strokePath(curve, juce::PathStrokeType(stroke * 1.4f));
              break;
            }
            case Part::kEq: {
              juce::Path curve;
              auto band = [&](float f, const char* name) {
                float cutoff = utils::midiNoteToFrequency(param((std::string(name) + "_cutoff").c_str(), 60.0f));
                float gain = param((std::string(name) + "_gain").c_str(), 0.0f);
                float distance = std::log2(f / cutoff);
                return gain * std::exp(-distance * distance * 1.5f);
              };
              for (int i = 0; i <= 120; ++i) {
                float t = i / 120.0f;
                float f = 20.0f * std::pow(1000.0f, t);
                float db = band(f, "low") + band(f, "band") + band(f, "high");
                float x = area.getX() + area.getWidth() * t;
                float y = area.getCentreY() - juce::jlimit(-1.0f, 1.0f, db / 24.0f) * area.getHeight() * 0.5f;
                if (i == 0)
                  curve.startNewSubPath(x, y);
                else
                  curve.lineTo(x, y);
              }
              fillCurve(g, curve, area, colour_, area.getCentreY());
              break;
            }
            default: break;
          }
        }

        void animate() override {
          // The meters and sweeps move for as long as the effect is running.
          if (kind_ == Part::kCompressor || kind_ == Part::kChorus || kind_ == Part::kSweep) {
            float unused = 0.0f;
            bool live = context_.liveOutput(module_id_, 0, unused);
            if (live || was_live_)
              repaint();
            was_live_ = live;
          }
          PartBase::animate();
        }

      private:
        Part kind_;
        bool was_live_ = false;
    };

    // A rate: the tempo division (or Hz) as text, with a note button to choose the sync mode.
    class TempoPart : public PartBase {
      public:
        bool isDisplay() const override { return false; } // on the panel, not a display
        TempoPart(UiContext& context, std::string id, juce::Colour colour, std::string frequency, std::string tempo,
                  std::string sync) :
            PartBase(context, std::move(id), colour),
            frequency_(std::move(frequency)), tempo_(std::move(tempo)), sync_(std::move(sync)) { }

        int syncMode() const { return juce::roundToInt(param(sync_.c_str(), 1.0f)); }
        juce::Rectangle<float> noteArea() const {
          auto bounds = getLocalBounds().toFloat();
          return bounds.removeFromRight(std::min(bounds.getWidth() * 0.28f, bounds.getHeight()));
        }

        void paintPart(juce::Graphics& g) override {
          useTheme();
          auto bounds = getLocalBounds().toFloat();
          auto note = noteArea();
          bounds.removeFromRight(note.getWidth());
          int mode = syncMode();
          juce::String text;
          if (mode == 0) {
            if (const graph::ParamSpec* spec = specOf(context_, module_id_, frequency_))
              text = formatValue(*spec, param(frequency_.c_str()));
          } else if (mode == 4) {
            text = "Key";
          } else if (const graph::ParamSpec* spec = specOf(context_, module_id_, tempo_)) {
            text = formatValue(*spec, param(tempo_.c_str()));
          }
          g.setColour(hover_ ? colours::kBrightText : colours::kText.withAlpha(0.9f));
          g.setFont(fonts::light(juce::jlimit(11.0f, 22.0f, bounds.getHeight() * 0.55f)));
          g.drawFittedText(text, bounds.toNearestInt(), juce::Justification::centred, 1, 0.7f);
          g.setColour(colours::kGrid);
          g.drawVerticalLine(juce::roundToInt(note.getX()), note.getY() + note.getHeight() * 0.2f,
                             note.getBottom() - note.getHeight() * 0.2f);
          if (mode == 0) {
            g.setColour(colours::kDimText);
            g.setFont(fonts::label(note.getHeight() * 0.38f));
            g.drawText("Hz", note, juce::Justification::centred);
          } else {
            skin::drawNote(g, note.reduced(note.getWidth() * 0.18f, note.getHeight() * 0.15f), colour_, mode);
          }
        }

        void mouseEnter(const juce::MouseEvent&) override {
          hover_ = true;
          repaint();
        }
        void mouseExit(const juce::MouseEvent&) override {
          hover_ = false;
          repaint();
        }

        void mouseDown(const juce::MouseEvent& event) override {
          if (noteArea().contains(event.position) || event.mods.isPopupMenu()) {
            const graph::ParamSpec* spec = specOf(context_, module_id_, sync_);
            if (!spec || !spec->details || !spec->details->string_lookup)
              return;
            juce::PopupMenu menu;
            int count = static_cast<int>(spec->max - spec->min) + 1;
            for (int i = 0; i < count; ++i)
              menu.addItem(i + 1, spec->details->string_lookup[i], true, i == syncMode());
            juce::Component::SafePointer<TempoPart> safe(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int result) {
              if (safe != nullptr && result > 0) {
                safe->context_.check(
                    safe->context_.editor().setParam(safe->module_id_, safe->sync_, static_cast<float>(result - 1)));
                safe->repaint();
              }
            });
            return;
          }
          start_y_ = event.position.y;
          start_value_ = param(target().c_str());
          context_.editor().beginGesture();
          dragging_ = true;
        }

        void mouseDrag(const juce::MouseEvent& event) override {
          if (!dragging_)
            return;
          const graph::ParamSpec* spec = specOf(context_, module_id_, target());
          if (!spec)
            return;
          float range = spec->max - spec->min;
          float delta = (start_y_ - event.position.y) / 150.0f * range;
          float value = juce::jlimit(spec->min, spec->max, start_value_ + delta);
          if (syncMode() != 0)
            value = std::round(value);
          context_.editor().setParam(module_id_, target(), value);
          repaint();
        }

        void mouseUp(const juce::MouseEvent&) override {
          if (dragging_)
            context_.editor().endGesture();
          dragging_ = false;
        }

        void mouseDoubleClick(const juce::MouseEvent&) override {
          if (const graph::ParamSpec* spec = specOf(context_, module_id_, target()))
            context_.check(context_.editor().setParam(module_id_, target(), spec->default_value));
          repaint();
        }

      private:
        std::string target() const { return syncMode() == 0 ? frequency_ : tempo_; }

        std::string frequency_;
        std::string tempo_;
        std::string sync_;
        bool hover_ = false;
        bool dragging_ = false;
        float start_y_ = 0.0f;
        float start_value_ = 0.0f;
    };
  } // namespace

  // ---------------------------------------------------------------- face

  std::unique_ptr<Face> Face::create(UiContext& context, juce::Component& panel, const patch::Module& module,
                                     std::vector<ParamControl*> controls, FaceHost host) {
    const FaceSpec* spec = findSpec(module.type);
    if (!spec)
      return nullptr;
    return std::unique_ptr<Face>(new Face(context, panel, module, *spec, std::move(controls), std::move(host)));
  }

  Face::Face(UiContext& context, juce::Component& panel, const patch::Module& module, const FaceSpec& spec,
             std::vector<ParamControl*> controls, FaceHost host) :
      context_(context), panel_(panel), module_id_(module.id), type_(module.type), spec_(spec), host_(std::move(host)) {
    colour_ = skin::sectionColour(module.type);
    for (ParamControl* control : controls) {
      controls_[control->spec().name] = control;
      control->setVisible(false);
    }
    for (const FaceItem& item : spec.items) {
      auto found = controls_.find(item.param);
      if (found == controls_.end() || item.h <= 0.0f)
        continue;
      ParamControl* control = found->second;
      if (std::string(item.param) == "distortion_phase")
        control->setTickMarker(true);
      if (std::string(item.param) == "detune_power") {
        // The unison lines are drawn over it; dragging bunches them to the middle or the edges.
        control->setBare();
        control->setFormatter([](float value) { return "Spread curve " + juce::String(value, 2); });
        control->setTooltip("Drag: how the unison voices are spaced across the detune");
      }
      if (item.icon != Icon::kNone)
        control->setIcon(item.icon);
      else
        control->setStyle(item.style);
      if (item.label)
        control->setLabel(item.label);
      else if (item.style == Style::kKnob && type_ == "mod.macro")
        control->setLabel(module.name);
      else if (item.style == Style::kKnob)
        control->setLabel(control->spec().details ? paramLabel(control->spec()) : juce::String());
      if (item.format == Format::kVoices)
        control->setFormatter([](float value) { return juce::String(juce::roundToInt(value)) + "v"; });
      else if (item.format == Format::kNote)
        control->setFormatter(
            [](float value) { return juce::MidiMessage::getMidiNoteName(juce::roundToInt(value), true, true, 3); });
      else if (item.format == Format::kRatio)
        control->setFormatter([](float value) {
          bool whole = std::abs(value - std::round(value)) < 0.005f;
          juce::String number = whole ? juce::String(juce::roundToInt(value)) : juce::String(value, 2);
          return juce::String(juce::CharPointer_UTF8("\xc3\x97")) + number;
        });
      else if (item.format == Format::kMidiHertz)
        control->setFormatter([](float value) {
          float hz = 440.0f * std::pow(2.0f, (value - 69.0f) / 12.0f);
          return hz < 1000.0f ? juce::String(juce::roundToInt(hz)) + " Hz" : juce::String(hz / 1000.0f, hz < 10000.0f ? 1 : 0) + " kHz";
        });
      else if (item.format == Format::kFixedHertz)
        control->setFormatter([](float value) {
          float hertz = FmGenerator::fixedFrequency(value);
          return (hertz < 10.0f ? juce::String(hertz, 1) : juce::String(juce::roundToInt(hertz))) + " Hz";
        });
      else if (item.format == Format::kWhole) {
        const graph::ParamSpec* param = &control->spec();
        control->setFormatter([param](float value) {
          double number = displayNumber(*param, value);
          juce::String units = param->details ? juce::String(param->details->display_units) : juce::String();
          return juce::String(juce::roundToInt(number)) + units.trim();
        });
      }
      control->setVisible(true);
    }
    for (const FacePart& part : spec.parts) {
      std::unique_ptr<juce::Component> component;
      switch (part.kind) {
        case Part::kWave: component = std::make_unique<WavePart>(context, module.id, colour_, host_); break;
        case Part::kSample: component = std::make_unique<SamplePart>(context, module.id, colour_, host_); break;
        case Part::kFilter: component = std::make_unique<FilterPart>(context, module.id, colour_); break;
        case Part::kEnvelope: component = std::make_unique<EnvelopePart>(context, module.id, colour_); break;
        case Part::kLfoShape: component = std::make_unique<LfoShapePart>(context, module.id, colour_); break;
        case Part::kShapeName: component = std::make_unique<ShapeNamePart>(context, module.id, colour_, host_); break;
        case Part::kRandom: component = std::make_unique<RandomPart>(context, module.id, colour_); break;
        case Part::kFilterModel:
          component = std::make_unique<FilterModelPart>(context, module.id, colour_, host_, false);
          break;
        case Part::kFilterStyle:
          component = std::make_unique<FilterModelPart>(context, module.id, colour_, host_, true);
          break;
        case Part::kAnalogWave: component = std::make_unique<AnalogWavePart>(context, module.id, colour_); break;
        case Part::kNoise: component = std::make_unique<NoisePart>(context, module.id, colour_); break;
        case Part::kString: component = std::make_unique<StringPart>(context, module.id, colour_); break;
        case Part::kFmWave: component = std::make_unique<FmWavePart>(context, module.id, colour_); break;
        case Part::kSineWave: component = std::make_unique<SineWavePart>(context, module.id, colour_); break;
        case Part::kAliasWave: component = std::make_unique<AliasWavePart>(context, module.id, colour_); break;
        case Part::kModes: component = std::make_unique<ModesPart>(context, module.id, colour_); break;
        case Part::kPartials: component = std::make_unique<PartialsPart>(context, module.id, colour_); break;
        case Part::kTwistWave: component = std::make_unique<TwistWavePart>(context, module.id, colour_); break;
        case Part::kFm6: component = std::make_unique<Fm6Part>(context, module.id, colour_); break;
        case Part::kKeyMap:
          component = std::make_unique<KeyMapPart>(context, module.id, colour_);
          component->setMouseCursor(juce::MouseCursor::PointingHandCursor);
          break;
        case Part::kKeyDots:
          component = std::make_unique<KeyDotsPart>(context, module.id, colour_);
          component->setMouseCursor(juce::MouseCursor::PointingHandCursor);
          break;
        case Part::kUnison: component = std::make_unique<UnisonPart>(context, module.id, colour_); break;
        case Part::kLimiter: component = std::make_unique<LimiterPart>(context, module.id, colour_); break;
        case Part::kTableShaper: component = std::make_unique<TableShaperPart>(context, module.id, colour_); break;
        case Part::kTableFilter: component = std::make_unique<TableFilterPart>(context, module.id, colour_); break;
        case Part::kAirwindowsScope: component = std::make_unique<AirwindowsScopePart>(context, module.id, colour_); break;
        case Part::kAirwindows:
          component = std::make_unique<AirwindowsPart>(context, module.id, colour_);
          component->setMouseCursor(juce::MouseCursor::PointingHandCursor);
          break;
        case Part::kTempo: component = std::make_unique<TempoPart>(context, module.id, colour_, part.a, part.b, part.c); break;
        default: component = std::make_unique<EffectPart>(context, module.id, colour_, part.kind); break;
      }
      panel.addAndMakeVisible(*component);
      parts_.push_back(std::move(component));
    }
    if (type_ == "fx.airwindows")
      nameAirwindows();
  }

  Face::~Face() = default;

  Face::Chrome Face::chrome() const {
    return spec_.chrome;
  }

  // Breathing room above and below the face's contents, inside the module's border.
  constexpr int kFacePadding = 5;

  int Face::heightForWidth(int width) const {
    return juce::roundToInt(width * spec_.height / spec_.width) + 2 * kFacePadding;
  }

  int Face::widthForHeight(int height) const {
    return juce::roundToInt(std::max(1, height - 2 * kFacePadding) * spec_.width / spec_.height);
  }

  // Face units to pixels, inside the padded content area.
  juce::Rectangle<float> Face::scaled(float x, float y, float w, float h) const {
    // With a strip width given in pixels, the strip takes that and the rest of the face is
    // fitted into what is left.
    if (strip_pixels_ > 0.0f && spec_.strip > 0.0f && spec_.width > spec_.strip) {
      float rest = (bounds_.getWidth() - strip_pixels_) / (spec_.width - spec_.strip);
      auto place = [&](float at) {
        return at < spec_.strip ? at * strip_pixels_ / spec_.strip : strip_pixels_ + (at - spec_.strip) * rest;
      };
      float left = place(x);
      return { bounds_.getX() + left, bounds_.getY() + kFacePadding + y * scale_y_, place(x + w) - left, h * scale_y_ };
    }
    return { bounds_.getX() + x * scale_x_, bounds_.getY() + kFacePadding + y * scale_y_, w * scale_x_, h * scale_y_ };
  }
  float Face::stripWidth() const {
    return strip_pixels_ > 0.0f ? strip_pixels_ : spec_.strip * scale_x_;
  }
  // The side strip runs the module's whole height, padding included.
  juce::Rectangle<float> Face::stripArea() const {
    return { static_cast<float>(bounds_.getX()), static_cast<float>(bounds_.getY()), stripWidth(),
             static_cast<float>(bounds_.getHeight()) };
  }

  void Face::layout(juce::Rectangle<int> bounds, juce::Component* power, juce::Component* handle) {
    bounds_ = bounds;
    scale_x_ = bounds.getWidth() / spec_.width;
    scale_y_ = std::max(1, bounds.getHeight() - 2 * kFacePadding) / spec_.height;
    for (const FaceItem& item : spec_.items) {
      auto found = controls_.find(item.param);
      if (found == controls_.end() || item.h <= 0.0f)
        continue;
      auto area = scaled(item.x, item.y, item.w, item.h).toNearestInt();
      if (auto moved = placed_.find(item.param); moved != placed_.end())
        area = scaled(moved->second.getX(), moved->second.getY(), moved->second.getWidth(), moved->second.getHeight()).toNearestInt();
      // Slider bars are thin: they get a few pixels either side to be grabbed by, and are
      // drawn thicker while the mouse is over them.
      bool bar = (item.style == Style::kHSlider || item.style == Style::kVSlider) &&
          std::string(item.param) != "detune_power" && std::string(item.param) != "distortion_phase";
      if (bar) {
        constexpr int kGrow = 3;
        bool vertical = item.style == Style::kVSlider;
        found->second->setRestThickness(static_cast<float>(vertical ? area.getWidth() : area.getHeight()));
        area = vertical ? area.expanded(kGrow, 0) : area.expanded(0, kGrow);
      }
      found->second->setBounds(area);
    }
    // A large knob's box may reach under a selector or a value beside it (only its shadow is
    // there): those stay in front so they keep their clicks.
    for (const FaceItem& item : spec_.items) {
      auto found = controls_.find(item.param);
      if (found != controls_.end() && item.h > 0.0f && item.style != Style::kKnob && item.style != Style::kBigKnob)
        found->second->toFront(false);
    }
    for (size_t i = 0; i < spec_.parts.size(); ++i) {
      const FacePart& part = spec_.parts[i];
      parts_[i]->setBounds(scaled(part.x, part.y, part.w, part.h).toNearestInt());
    }
    float strip = spec_.strip;
    if (power) {
      switch (spec_.chrome) {
        case Chrome::kSourceStrip:
        case Chrome::kEffectStrip: power->setBounds(scaled(strip * 0.2f, 14, strip * 0.6f, strip * 0.6f).toNearestInt()); break;
        case Chrome::kFilterHeader: power->setBounds(scaled(10, 8, 40, 40).toNearestInt()); break;
        // Centred at the top of the strip, above the drag handle.
        case Chrome::kModulatorStrip: power->setBounds(scaled(strip * 0.5f - 18, 16, 36, 36).toNearestInt()); break; // (ModulatorStrip::power)
        default: power->setBounds({}); break;
      }
    }
    if (handle) {
      if (spec_.chrome == Chrome::kModulatorStrip)
        handle->setBounds(scaled(strip * 0.5f - 25, 74, 50, 50).toNearestInt()); // centred, under the on/off dot
      else
        handle->setBounds({});
    }
  }

  bool Face::inChrome(juce::Point<int> position) const {
    auto local = position - bounds_.getPosition();
    switch (spec_.chrome) {
      case Chrome::kSourceStrip:
      case Chrome::kEffectStrip:
      case Chrome::kModulatorStrip: return local.x < stripWidth();
      case Chrome::kFilterHeader: return local.y < spec_.strip * scale_y_ && local.x < 280 * scale_x_;
      default: return false;
    }
  }

  namespace {
    // Section titles as the reference shows them: "OSC 1", "ENV 2", "LFO 1".
    juce::String shortName(const juce::String& name) {
      juce::String result = name;
      result = result.replace("Oscillator", "Osc").replace("Envelope", "Env").replace("Sampler", "Smp");
      result = result.replace("Global LFO", "LFO").replace("Global Random", "Random");
      return result.toUpperCase();
    }
  } // namespace

  void Face::paint(juce::Graphics& g, const juce::String& full_name, bool enabled, const juce::String& meter) {
    juce::String name = shortName(full_name);
    auto area = bounds_.toFloat();
    if (filled_) {
      g.setColour(skin::kBody);
      g.fillRect(area);
    }
    // The bands behind a heading and its values; in a two-tone theme, dark readouts set into
    // the deck (their text is drawn on the display surface too).
    bool two_tone = themeHasSurfaces();
    for (const auto& header : spec_.headers) {
      auto band = scaled(header.getX(), header.getY(), header.getWidth(), header.getHeight());
      if (two_tone) {
        ScopedSurface display(Surface::kDisplay);
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(band, 3.0f);
        insetDisplay(g, band, 3.0f);
      }
      else {
        g.setColour(themed(0x0abbbbbb));
        g.fillRoundedRectangle(band, 3.0f);
      }
    }
    juce::Colour title = enabled ? skin::theme(type_).heading : colours::kDisabled;
    float strip = spec_.strip;
    auto meterText = [&](juce::Rectangle<float> where) {
      if (meter.isEmpty())
        return;
      g.setColour(colours::kDimText);
      g.setFont(fonts::label(juce::jlimit(8.0f, 11.0f, where.getHeight() * 0.6f)));
      g.drawText(meter, where, juce::Justification::centred);
    };
    switch (spec_.chrome) {
      case Chrome::kSourceStrip:
      case Chrome::kEffectStrip: {
        auto side = stripArea();
        g.setColour(themed(0x08bbbbbb)); // Widget Accent 2: barely lighter than the body
        g.fillRect(side);
        auto text = side.withTrimmedTop(strip * scale_y_ + 6.0f).withTrimmedBottom(12.0f + strip_foot_);
        // As large as the strip allows, shrinking long names to fit its height.
        float size = juce::jlimit(9.0f, 24.0f, side.getWidth() * 0.55f);
        juce::Font font = fonts::light(size);
        float width = juce::GlyphArrangement::getStringWidth(font, name);
        if (width > text.getHeight() && width > 0.0f)
          font = fonts::light(std::max(8.0f, size * text.getHeight() / width));
        skin::drawVerticalText(g, name, text, font, title);
        // The CPU reading sits just above the remove button.
        side.removeFromBottom(strip_foot_ > 0.0f ? strip_foot_ + 4.0f : 0.0f);
        meterText(side.removeFromBottom(14.0f));
        break;
      }
      case Chrome::kModulatorStrip: {
        auto side = stripArea();
        g.setColour(themed(0xff19191b));
        g.fillRect(side.removeFromRight(1.0f));
        {
          // The name reads up the strip, like a generator's or an effect's, in the
          // modulator's own colour, between the drag handle and the collapse button.
          auto text = side.withTrimmedTop(140.0f * scale_y_ + kFacePadding).withTrimmedBottom(ModulatorStrip::kTitleFoot + strip_foot_);
          float size = juce::jlimit(9.0f, 22.0f, side.getWidth() * 0.5f);
          juce::Font font = fonts::light(size);
          float width = juce::GlyphArrangement::getStringWidth(font, name);
          if (width > text.getHeight() && width > 0.0f)
            font = fonts::light(std::max(8.0f, size * text.getHeight() / width));
          skin::drawVerticalText(g, name, text, font, enabled ? skin::theme(type_).line.withAlpha(1.0f) : juce::Colour(colours::kDisabled));
        }
        meterText(scaled(0, spec_.height - 40, strip, 30).translated(0.0f, -22.0f - strip_foot_));
        if (source_live_) {
          auto track = stripArea().withWidth(4.0f).translated(2.0f, 0.0f).reduced(0.0f, 3.0f);
          float now = track.getBottom() - source_level_ * track.getHeight();
          float was = track.getBottom() - source_smooth_ * track.getHeight();
          float top = std::min(now, was) - 1.5f, bottom = std::max(now, was) + 1.5f;
          g.setColour(skin::theme(type_).line);
          g.fillRoundedRectangle(track.getX(), top, track.getWidth(), bottom - top, 2.0f);
        }
        break;
      }
      case Chrome::kFilterHeader: {
        auto header = scaled(55, 8, 220, 40);
        g.setColour(title);
        g.setFont(fonts::light(juce::jlimit(12.0f, 26.0f, header.getHeight() * 0.68f)));
        g.drawFittedText(name, header.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        meterText(scaled(620, 290, 80, 0).withHeight(12.0f));
        // The blend slider's ends: low-pass on the left, high-pass on the right.
        g.setColour(skin::kBodyText);
        for (bool high : { false, true }) {
          auto glyph = scaled(high ? 636.0f : 26.0f, 56.0f, 30.0f, 20.0f);
          float w = glyph.getWidth(), h = glyph.getHeight();
          juce::Path path;
          float xs[] = { 0.0f, 0.38f, 0.58f, 1.0f };
          float ys[] = { 0.35f, 0.35f, 0.0f, 0.85f };
          for (int i = 0; i < 4; ++i) {
            float px = high ? glyph.getRight() - xs[i] * w : glyph.getX() + xs[i] * w;
            float py = glyph.getY() + ys[i] * h * 0.8f + h * 0.1f;
            if (i == 0)
              path.startNewSubPath(px, py);
            else
              path.lineTo(px, py);
          }
          g.strokePath(path, juce::PathStrokeType(juce::jlimit(1.0f, 2.0f, h * 0.1f), juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
        }
        break;
      }
      default: break;
    }
    for (const FaceText& text : spec_.texts) {
      auto where = scaled(text.x, text.y, text.w, text.h);
      // A heading on a two-tone readout band is the display's light text.
      bool on_band = false;
      if (two_tone)
        for (const auto& header : spec_.headers)
          on_band = on_band || scaled(header.getX(), header.getY(), header.getWidth(), header.getHeight()).intersects(where);
      ScopedSurface surface(on_band ? Surface::kDisplay : currentSurface());
      g.setColour(skin::kBodyText);
      g.setFont(fonts::label(juce::jlimit(12.0f, 17.0f, where.getHeight() * 0.78f)));
      g.drawFittedText(text.text, where.toNearestInt(), juce::Justification::centred, 1, 0.75f);
    }
  }

  // An Airwindows effect's controls are named and counted by the effect chosen.
  void Face::nameAirwindows() {
    const patch::Module* module = context_.patch().findModule(module_id_);
    const std::vector<graph::AirwindowsInfo>& all = graph::airwindowsAlgorithms();
    if (!module || all.empty())
      return;
    auto chosen = module->params.find("algorithm");
    int algorithm = juce::jlimit(0, static_cast<int>(all.size()) - 1,
                                 chosen == module->params.end() ? graph::kAirwindowsDefault : juce::roundToInt(chosen->second));
    if (algorithm == airwindows_shown_)
      return;
    airwindows_shown_ = algorithm;
    const graph::AirwindowsInfo& info = all[static_cast<size_t>(algorithm)];
    for (int i = 0; i < graph::kAirwindowsControls; ++i) {
      auto found = controls_.find("control_" + std::to_string(i + 1));
      if (found == controls_.end())
        continue;
      ParamControl* control = found->second;
      bool used = i < static_cast<int>(info.params.size());
      control->setVisible(used);
      if (!used)
        continue;
      control->setLabel(info.params[static_cast<size_t>(i)]);
      control->setFormatter([algorithm, i](float value) { return juce::String(graph::airwindowsDisplay(algorithm, i, value)); });
    }
    // The grid: its controls then Blend, in two rows, four to a row as the table effects have
    // them (five or six when there are more).
    int count = std::min(static_cast<int>(info.params.size()), graph::kAirwindowsControls) + 1;
    int columns = count <= 8 ? 4 : count <= 10 ? 5 : 6;
    float step = columns == 4 ? 150.0f : columns == 5 ? 128.0f : 108.0f;
    float width = columns == 4 ? 120.0f : columns == 5 ? 112.0f : 100.0f;
    float left = columns == 4 ? 430.0f : 418.0f;
    for (const FaceItem& item : spec_.items) {
      std::string name = item.param;
      bool control = name.rfind("control_", 0) == 0;
      if (!control && name != "mix")
        continue;
      int slot = control ? std::stoi(name.substr(8)) - 1 : count - 1;
      if (control && slot >= count - 1)
        continue;
      juce::Rectangle<float> place(left + step * static_cast<float>(slot % columns), slot < columns ? 2.0f : 133.0f, width,
                                   slot < columns ? 128.0f : 132.0f);
      placed_[name] = place;
      if (!bounds_.isEmpty())
        if (auto found = controls_.find(name); found != controls_.end())
          found->second->setBounds(scaled(place.getX(), place.getY(), place.getWidth(), place.getHeight()).toNearestInt());
    }
  }

  void Face::refresh() {
    if (type_ == "fx.airwindows")
      nameAirwindows();
    for (auto& part : parts_)
      part->repaint();
  }

  void Face::animate() {
    for (auto& part : parts_)
      if (auto* display = dynamic_cast<PartBase*>(part.get()))
        display->animate();
    if (spec_.chrome == Chrome::kModulatorStrip) {
      // The source meter: a pill in the strip between the level now and where it was
      // (smoothed a quarter of the way a frame at 60 Hz).
      float level = 0.0f;
      bool live = context_.liveOutput(module_id_, 0, level);
      level = juce::jlimit(0.0f, 1.0f, level);
      float smooth = live ? source_smooth_ + 0.44f * (level - source_smooth_) : level;
      bool moved = live != source_live_ || std::abs(level - source_level_) > 0.002f || std::abs(smooth - source_smooth_) > 0.002f;
      source_live_ = live;
      source_level_ = level;
      source_smooth_ = smooth;
      if (moved)
        panel_.repaint(stripArea().withWidth(14.0f).toNearestInt());
    }
  }
} // namespace modulith::ui2
