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

#include "common.h"

namespace modulith {

  // The note-to-pitch table the voice handler reads. Filled by Tuning (engine layer), which
  // adds scale/keyboard-map file parsing on top; the DSP only depends on this class.
  class TuningTable {
    public:
      static constexpr int kTuningSize = 2 * kMidiSize;
      static constexpr int kTuningCenter = kMidiSize;

      force_inline mono_float convertMidiNote(int note) const {
        int scale_offset = note - scale_start_midi_note_;
        return tuning_[kTuningCenter + scale_offset] + scale_start_midi_note_ + reference_midi_note_;
      }

    protected:
      TuningTable() = default;
      ~TuningTable() = default;

      int scale_start_midi_note_ = 0;
      float reference_midi_note_ = 0.0f;
      mono_float tuning_[kTuningSize] = {};
  };

} // namespace modulith
