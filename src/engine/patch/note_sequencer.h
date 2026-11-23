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

// The note sequencer: plays the patch's step pattern into the voices while keys are held.
// The pattern is set from the message thread; everything else runs on the audio thread.

#pragma once

#include "patch.h"
#include "voice_allocator.h"

#include <array>
#include <atomic>

namespace modulith::patch {
  class NoteSequencer {
    public:
      explicit NoteSequencer(graph::VoiceAllocator& voices) : voices_(voices) { }

      // ---- Message thread ----
      void setPattern(const Sequencer& pattern);
      // The step of the pattern last played (-1: not running). Any thread.
      int playingStep() const { return playing_step_.load(std::memory_order_relaxed); }

      // ---- Audio thread ----
      // Takes the newest pattern; returns whether the sequencer is on (keys then go to it).
      bool begin() MODULITH_NONBLOCKING;
      void keyDown(int note, float velocity, int sample) MODULITH_NONBLOCKING;
      void keyUp(int note, int sample) MODULITH_NONBLOCKING;
      // Plays what falls in the next `samples`. `song_seconds` is the engine's position at
      // their start; while the host plays, the pattern is locked to it, else it runs from
      // the first key.
      void process(int samples, double sample_rate, double beats_per_second, bool host_playing,
                   double song_seconds) MODULITH_NONBLOCKING;

      // When step `count` (counted from the start of the song, or of the run) begins, in
      // steps: the off-beats late by the swing. And which step of the pattern it plays.
      static double stepStart(const Sequencer& pattern, long long count);
      static int patternStep(const Sequencer& pattern, long long count);

    private:
      struct Key {
          int note = -1;
          float velocity = 0.0f;
      };
      struct Hit {
          double on = 0.0; // in beats
          double off = 0.0;
          int note = 0;
          float velocity = 0.0f;
          bool sounding = false;
          bool used = false;
      };
      static constexpr int kMaxKeys = 16;
      static constexpr int kMaxHits = 96;

      void start(double beat, int sample);
      void fire(long long count, double beat, int sample);
      void silence(int sample);
      int sampleAt(double beat) const;

      graph::VoiceAllocator& voices_;
      // The pattern: written whole by the message thread, copied by the audio thread when
      // the count around it shows no write was under way.
      std::atomic<unsigned> version_{ 0 };
      Sequencer shared_;
      unsigned taken_ = 0;
      std::atomic<int> playing_step_{ -1 };

      // Audio thread.
      Sequencer pattern_;
      std::array<Key, kMaxKeys> keys_;
      int num_keys_ = 0;
      Key root_; // the key the pattern follows
      bool running_ = false;
      bool was_host_playing_ = false;
      double free_beat_ = 0.0; // the clock while the host is stopped
      double block_start_ = 0.0, block_end_ = 0.0;
      double expected_ = -1.0; // where this block should start, if nothing jumped
      int block_samples_ = 0;
      double step_beats_ = 0.25;
      long long next_ = 0; // the next step to play
      std::array<Hit, kMaxHits> hits_;
      unsigned random_ = 0x2545f491u;
  };
} // namespace modulith::patch
