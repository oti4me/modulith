/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "value.h"

#include <string>

namespace modulith {

  constexpr int kNumLfos = 8;
  constexpr int kNumOscillators = 3;
  constexpr int kNumOscillatorWaveFrames = 257;
  constexpr int kNumEnvelopes = 6;
  constexpr int kNumRandomLfos = 4;
  constexpr int kNumMacros = 4;
  constexpr int kNumFilters = 2;
  constexpr int kNumFormants = 4;
  constexpr int kNumChannels = 2;
  constexpr int kMaxPolyphony = 33;
  constexpr int kMaxActivePolyphony = 32;
  constexpr int kLfoDataResolution = 2048;
  // Modulation connections (S9: up from 64). The first 64 keep their host parameters;
  // modulation_65_* and up are reachable from the host through automation slots only.
  constexpr int kMaxModulationConnections = 256;
  constexpr int kClassicModulationConnections = 64;
  // Host automation slots (D-005): fixed host parameters, each assignable to any control.
  constexpr int kNumAutomationSlots = 128;
  // Initial capacity of a processor router's ordering queues (they grow when needed).
  constexpr int kRouterQueueCapacity = 64;

  constexpr int kOscilloscopeMemorySampleRate = 22000;
  constexpr int kOscilloscopeMemoryResolution = 512;
  constexpr int kAudioMemorySamples = 1 << 15;
  constexpr int kDefaultWindowWidth = 1400;
  constexpr int kDefaultWindowHeight = 820;
  constexpr int kMinWindowWidth = 350;
  constexpr int kMinWindowHeight = 205;

  constexpr int kDefaultKeyboardOffset = 48;
  constexpr wchar_t kDefaultKeyboardOctaveUp = 'x';
  constexpr wchar_t kDefaultKeyboardOctaveDown = 'z';
  const std::wstring kDefaultKeyboard = L"awsedftgyhujkolp;'";

  const std::string kPresetExtension = "modulith";
  const std::string kWavetableExtension = "modulithtable";
  const std::string kWavetableExtensionsList = "*." + modulith::kWavetableExtension + ";*.vitaltable;*.wav;*.flac";
  const std::string kSampleExtensionsList = "*.wav;*.flac";
  const std::string kSkinExtension = "modulithskin";
  const std::string kLfoExtension = "modulithlfo";
  const std::string kBankExtension = "modulithbank";

  // Files saved by the upstream synth (same JSON formats). They load everywhere by default
  // and are labelled "Legacy" in the UI; Modulith never writes these extensions (D-006).
  const std::string kLegacyPresetExtension = "vital";
  const std::string kLegacyWavetableExtension = "vitaltable";
  const std::string kLegacyLfoExtension = "vitallfo";
  const std::string kLegacyBankExtension = "vitalbank";

  // What open dialogs and browsers accept (save dialogs use the Modulith extension only).
  const std::string kPresetExtensionsList = "*." + kPresetExtension + ";*." + kLegacyPresetExtension;
  const std::string kLfoExtensionsList = "*." + kLfoExtension + ";*." + kLegacyLfoExtension;
  const std::string kBankExtensionsList = "*." + kBankExtension + ";*." + kLegacyBankExtension;

  namespace constants {
    enum SourceDestination {
      kFilter1,
      kFilter2,
      kDualFilters,
      kEffects,
      kDirectOut,
      kNumSourceDestinations
    };

    static SourceDestination toggleFilter1(SourceDestination current_destination, bool on) {
      if (on) {
        if (current_destination == modulith::constants::kFilter2)
          return modulith::constants::kDualFilters;
        else
          return modulith::constants::kFilter1;
      }
      else if (current_destination == modulith::constants::kDualFilters)
        return modulith::constants::kFilter2;
      else if (current_destination == modulith::constants::kFilter1)
        return modulith::constants::kEffects;

      return current_destination;
    }

    static SourceDestination toggleFilter2(SourceDestination current_destination, bool on) {
      if (on) {
        if (current_destination == modulith::constants::kFilter1)
          return modulith::constants::kDualFilters;
        else
          return modulith::constants::kFilter2;
      }
      else if (current_destination == modulith::constants::kDualFilters)
        return modulith::constants::kFilter1;
      else if (current_destination == modulith::constants::kFilter2)
        return modulith::constants::kEffects;

      return current_destination;
    }

    enum Effect {
      kChorus,
      kCompressor,
      kDelay,
      kDistortion,
      kEq,
      kFilterFx,
      kFlanger,
      kPhaser,
      kReverb,
      kNumEffects
    };

    enum FilterModel {
      kAnalog,
      kDirty,
      kLadder,
      kDigital,
      kDiode,
      kFormant,
      kComb,
      kPhase,
      kNumFilterModels
    };

    enum RetriggerStyle {
      kFree,
      kRetrigger,
      kSyncToPlayHead,
      kNumRetriggerStyles,
    };

    constexpr int kNumSyncedFrequencyRatios = 13;
    constexpr modulith::mono_float kSyncedFrequencyRatios[kNumSyncedFrequencyRatios] = {
      0.0f,        1.0f / 128.0f, 1.0f / 64.0f, 1.0f / 32.0f, 1.0f / 16.0f, 1.0f / 8.0f, 1.0f / 4.0f,
      1.0f / 2.0f, 1.0f,          2.0f,         4.0f,         8.0f,         16.0f
    };

    const poly_float kLeftOne(1.0f, 0.0f);
    const poly_float kRightOne(0.0f, 1.0f);
    const poly_float kFirstVoiceOne(1.0f, 1.0f, 0.0f, 0.0f);
    const poly_float kSecondVoiceOne(0.0f, 0.0f, 1.0f, 1.0f);
    const poly_float kStereoSplit = kLeftOne - kRightOne;
    const poly_float kPolySqrt2 = kSqrt2;
    const poly_mask kFullMask = poly_float::equal(0.0f, 0.0f);
    const poly_mask kLeftMask = poly_float::equal(kLeftOne, 1.0f);
    const poly_mask kRightMask = poly_float::equal(kRightOne, 1.0f);
    const poly_mask kFirstMask = poly_float::equal(kFirstVoiceOne, 1.0f);
    const poly_mask kSecondMask = poly_float::equal(kSecondVoiceOne, 1.0f);

    const cr::Value kValueZero(0.0f);
    const cr::Value kValueOne(1.0f);
    const cr::Value kValueTwo(2.0f);
    const cr::Value kValueHalf(0.5f);
    const cr::Value kValueFifth(0.2f);
    const cr::Value kValueTenth(0.1f);
    const cr::Value kValuePi(kPi);
    const cr::Value kValue2Pi(2.0f * kPi);
    const cr::Value kValueSqrt2(kSqrt2);
    const cr::Value kValueNegOne(-1.0f);
  } // namespace constants
} // namespace modulith
