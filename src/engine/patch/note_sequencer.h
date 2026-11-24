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

// The note sequencer: plays the patch's step pattern, or an arpeggio of the keys held, into
// the voices. The pattern is set from the message thread; everything else runs on the
// audio thread.

#pragma once

#include "patch.h"
#include "voice_allocator.h"

#include <array>
#include <atomic>
#include <utility>
#include <vector>

namespace modulith::patch {
  // One pass of a sequencer's pattern as notes, for writing out as MIDI.
  struct SequenceNote {
      double on = 0.0; // in quarter notes from the start
      double length = 0.0;
      int note = 60;
      float velocity = 1.0f;
  };
  struct RenderedSequence {
      std::vector<SequenceNote> notes;
      double beats = 0.0; // the length of the pass
  };
  // The pattern shown, played once through from its root, as it is written: every step
  // played (chance is not rolled), in the order the direction gives it. The arpeggiator, with
  // no keys to go on, plays the root's chord in the scale. Chords are written as voiced,
  // strums spaced at `beats_per_second`, humanised as they would be played (from `seed`, so a
  // seed writes the same file every time). Not for the audio thread.
  RenderedSequence renderSequence(const Sequencer& sequencer, double beats_per_second = 2.0, unsigned seed = 1,
                                  double beats_per_bar = 4.0);

  class NoteSequencer {
    public:
      explicit NoteSequencer(graph::VoiceAllocator& voices) : voices_(voices) { }

      // ---- Message thread ----
      void setPattern(const Sequencer& pattern);
      // Ends a latched run (and anything else it is playing) at the next block.
      void requestStop() { stop_request_.store(true, std::memory_order_relaxed); }
      // The step of the pattern last played (-1: not running). Any thread.
      int playingStep() const { return playing_step_.load(std::memory_order_relaxed); }
      // Whether it is playing (a key is held, or a run is latched). Any thread.
      bool running() const { return is_running_.load(std::memory_order_relaxed); }
      // The keys it arpeggiates now (those held or latched, or the root's chord when the
      // transport runs it with none), in the order they went down; how many. Any thread (a
      // read while they change may mix the old and the new).
      int arpKeys(std::array<int, 16>& out) const {
        int count = std::clamp(arp_key_count_.load(std::memory_order_relaxed), 0, 16);
        for (int i = 0; i < count; ++i)
          out[static_cast<size_t>(i)] = arp_keys_[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        return count;
      }
      // Where the arpeggio is in its order, less the step of the pattern it is on: the place
      // step s plays this pass is s plus this. Any thread.
      int arpOffset() const { return arp_offset_.load(std::memory_order_relaxed); }
      // Whether it is sounding `note` now (as of the last block). Any thread.
      bool sounding(int note) const {
        return note >= 0 && note < 128 && (sounding_[static_cast<size_t>(note >> 5)].load(std::memory_order_relaxed) >> (note & 31)) & 1u;
      }

      // ---- Audio thread ----
      // Takes the newest pattern; returns whether the sequencer is on (keys then go to it).
      bool begin() MODULITH_NONBLOCKING;
      // Whether begin() has just seen it switched on (asked once): the caller releases
      // whatever the keys were playing directly.
      bool takeSwitchedOn() {
        bool was = switched_on_;
        switched_on_ = false;
        return was;
      }
      void keyDown(int note, float velocity, int channel, int sample) MODULITH_NONBLOCKING;
      // False when the key was not one the sequencer took (it was down before it was
      // switched on): the caller passes that release on.
      bool keyUp(int note, int sample) MODULITH_NONBLOCKING;
      // Every key let go and everything silenced (all-notes-off, a stop).
      void allKeysUp(int sample) MODULITH_NONBLOCKING;
      // Plays what falls in the next `samples`. `song_seconds` is the engine's position at
      // their start; while the host plays, the pattern is locked to it, else it runs from
      // the first key.
      void process(int samples, double sample_rate, double beats_per_second, bool host_playing,
                   double song_seconds, double beats_per_bar = 4.0) MODULITH_NONBLOCKING;

      // When step `count` (counted from the start of the song, or of the run) begins, in
      // steps: every second one late by up to a third of a step, by `swing`.
      static double stepStart(float swing, long long count);
      // Which of `length` steps is played at `count`, going in `direction`.
      static int patternStep(int direction, int length, long long count);
      // Where a chord of `length` steps is struck (start, length, in steps from its start):
      // by its rhythm, or `repeat` times evenly. How many (at most kMaxStrikes).
      static constexpr int kMaxStrikes = 64;
      static int chordStrikes(int rhythm, int length, int repeat, std::pair<double, double>* out);

    private:
      // Writes what is sounding where the editor reads it.
      void publishSounding();
      std::array<std::atomic<uint32_t>, 4> sounding_{};
      std::array<std::atomic<int>, 16> arp_keys_{};
      std::atomic<int> arp_key_count_{ 0 };
      std::atomic<int> arp_offset_{ 0 };
      // New each pass: the rows of the pattern in play randomised.
      void freshRows();
      struct Key {
          int note = -1;
          float velocity = 0.0f;
          int channel = 0;
      };
      struct Hit {
          double on = 0.0; // in beats
          double off = 0.0;
          int note = 0;
          int channel = 0;
          float velocity = 0.0f;
          bool sounding = false;
          bool used = false;
      };
      static constexpr int kMaxKeys = 16;
      static constexpr int kMaxHits = 384; // a chord of eight notes struck every sixteenth for a bar fits

      void start(double beat);
      void fire(long long count, double beat);
      void fireChord(long long count, double beat);
      void add(double on, double length, int note, float velocity, int channel);
      void stop();
      // Whether the host's transport is what keeps it running now.
      bool byTransport() const { return pattern_.transport && was_host_playing_; }
      // The root it plays from with no key held.
      Key rootKey() const { return { pattern_.root, 1.0f, 0 }; }
      void silence(int sample);
      int sampleAt(double beat) const;
      float roll();

      graph::VoiceAllocator& voices_;
      // The pattern: written whole by the message thread, copied by the audio thread when
      // the count around it shows no write was under way.
      std::atomic<unsigned> version_{ 0 };
      Sequencer shared_;
      unsigned taken_ = 0;
      std::atomic<int> playing_step_{ -1 };
      std::atomic<bool> is_running_{ false };
      std::atomic<bool> stop_request_{ false };

      // Audio thread.
      Sequencer pattern_;
      bool switched_on_ = false;
      std::array<Key, kMaxKeys> keys_; // held, or kept by the latch, in the order played
      int num_keys_ = 0;
      std::array<int, kMaxKeys> down_; // the keys physically down
      int num_down_ = 0;
      Key root_; // the key the pattern follows
      bool running_ = false;
      bool was_host_playing_ = false;
      double free_beat_ = 0.0; // the clock while the host is stopped
      double block_start_ = 0.0, block_end_ = 0.0;
      double expected_ = -1.0; // where this block should start, if nothing jumped
      int block_samples_ = 0;
      double step_beats_ = 0.25;
      long long next_ = -1; // the next step to play (-1: to be found)
      long long arp_count_ = 0; // steps of the arpeggio played since it started
      // Chords mode: each step's chord as it is voiced, the chord last played and how many
      // steps of it have gone by.
      std::array<ChordVoicing, kSequenceSteps> voiced_;
      int chord_start_ = -1;
      long long chord_run_ = 0;
      double beats_per_second_ = 2.0;
      std::array<Hit, kMaxHits> hits_;
      unsigned random_ = 0x2545f491u;
  };
} // namespace modulith::patch
