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

// One voice of the Twist generator: sixteen sound models behind three controls, from the
// vendored macro-oscillator library (third_party/eurorack, MIT). This header keeps that
// library out of everything that includes it.

#pragma once

#include <memory>

namespace modulith {
  class TwistVoice {
    public:
      // The classic sixteen, then the eight added later (so saved patches keep their model).
      static constexpr int kNumModels = 24;
      static constexpr int kBlock = 12; // frames a render makes
      static constexpr float kRate = 48000.0f; // the rate the models run at, always
      // Struck models (string, bar, drums): a note triggers them and they die away alone.
      static constexpr bool struck(int model) { return model >= 11 && model <= 15; }
      // The six-operator FM models: their envelopes follow the key, down and up.
      static constexpr bool gated(int model) { return model >= 18 && model <= 20; }

      struct Settings {
          int model = 0;
          float note = 60.0f; // MIDI note, fractional
          float harmonics = 0.5f, timbre = 0.5f, morph = 0.5f; // 0..1
          bool held = true; // the key is down (gated models only)
          // Struck models: how hard the note was struck (0..1, the models' "level" input), or
          // below 0 for their fixed accent.
          float accent = -1.0f;
      };

      TwistVoice();
      ~TwistVoice();
      // A new note: clears the models' memory and, for struck models, strikes.
      void start();
      // Renders kBlock frames of the main and the auxiliary output (about -1..1).
      void render(const Settings& settings, float* out, float* aux);

    private:
      struct Impl;
      std::unique_ptr<Impl> impl_;
  };
} // namespace modulith
