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
      static constexpr int kNumModels = 16;
      static constexpr int kBlock = 12; // frames a render makes
      static constexpr float kRate = 48000.0f; // the rate the models run at, always
      // Models from this one on are struck (strings, bars, drums): a note triggers them.
      static constexpr int kFirstStruck = 11;

      struct Settings {
          int model = 0;
          float note = 60.0f; // MIDI note, fractional
          float harmonics = 0.5f, timbre = 0.5f, morph = 0.5f; // 0..1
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
