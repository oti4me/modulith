/* Copyright 2013-2019 Matt Tytel, 2026 Modulith contributors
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

// Engine v2: raw MIDI → voice allocator, following the upstream MidiManager (notes, poly and
// channel pressure, pitch bend, mod wheel, sustain, sostenuto, MPE slide with LSB, all
// notes/sounds off). With MPE on, channel 1 is the lower zone's master and 2–16 its members.

#pragma once

#include "voice_allocator.h"

#include <atomic>
#include <cstdint>

namespace modulith::graph {
  class MidiDispatcher {
    public:
      explicit MidiDispatcher(VoiceAllocator& voices) : voices_(voices) { }

      // Any thread.
      void setMpeEnabled(bool enabled) { mpe_enabled_.store(enabled, std::memory_order_relaxed); }
      bool mpeEnabled() const { return mpe_enabled_.load(std::memory_order_relaxed); }

      // Audio thread. `sample` is the event's offset in the block at the host rate.
      void process(const uint8_t* data, int size, int sample) MODULITH_NONBLOCKING;

      // Latest mod wheel and pitch wheel positions (for the UI).
      mono_float modWheel() const { return mod_wheel_; }
      mono_float pitchWheel() const { return pitch_wheel_; }

    private:
      bool isMaster(int channel) const { return mpeEnabled() && channel == 0; }
      mono_float highResolution(int msb, int lsb) const;

      VoiceAllocator& voices_;
      std::atomic<bool> mpe_enabled_{ false };
      int msb_pressure_[kNumMidiChannels] = {};
      int lsb_pressure_[kNumMidiChannels] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
      int msb_slide_[kNumMidiChannels] = {};
      int lsb_slide_[kNumMidiChannels] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
      mono_float mod_wheel_ = 0.0f;
      mono_float pitch_wheel_ = 0.0f;
  };
} // namespace modulith::graph
