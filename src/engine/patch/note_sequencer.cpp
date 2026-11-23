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

#include "note_sequencer.h"

#include "node_library.h"

#include <algorithm>
#include <cmath>

namespace modulith::patch {
  namespace {
    long long floorMod(long long value, long long size) {
      long long m = value % size;
      return m < 0 ? m + size : m;
    }
  } // namespace

  void NoteSequencer::setPattern(const Sequencer& pattern) {
    version_.fetch_add(1, std::memory_order_acq_rel); // odd: being written
    shared_ = pattern;
    version_.fetch_add(1, std::memory_order_acq_rel);
  }

  double NoteSequencer::stepStart(const Sequencer& pattern, long long count) {
    // Every second step is late by up to a third of a step.
    bool off_beat = floorMod(count, 2) == 1;
    return static_cast<double>(count) + (off_beat ? std::clamp(pattern.swing, 0.0f, 1.0f) / 3.0 : 0.0);
  }

  int NoteSequencer::patternStep(const Sequencer& pattern, long long count) {
    long long length = std::clamp(pattern.length, 1, kSequenceSteps);
    switch (pattern.direction) {
      case 1: return static_cast<int>(length - 1 - floorMod(count, length));
      case 2: {
        long long period = std::max<long long>(1, 2 * length - 2);
        long long at = floorMod(count, period);
        return static_cast<int>(at < length ? at : period - at);
      }
      case 3: {
        // The same step every time the song passes the same place.
        unsigned long long hash = static_cast<unsigned long long>(count) * 0x9e3779b97f4a7c15ull;
        hash ^= hash >> 29;
        return static_cast<int>((hash >> 8) % static_cast<unsigned long long>(length));
      }
      default: return static_cast<int>(floorMod(count, length));
    }
  }

  bool NoteSequencer::begin() MODULITH_NONBLOCKING {
    for (int attempt = 0; attempt < 3; ++attempt) {
      unsigned before = version_.load(std::memory_order_acquire);
      if (before == taken_)
        break;
      if (before & 1u)
        continue;
      Sequencer copy = shared_;
      if (version_.load(std::memory_order_acquire) == before) {
        bool was_on = pattern_.enabled;
        pattern_ = copy;
        taken_ = before;
        if (was_on && !pattern_.enabled) {
          // Switched off: nothing it started is left sounding.
          silence(0);
          running_ = false;
          num_keys_ = 0;
          playing_step_.store(-1, std::memory_order_relaxed);
        }
        break;
      }
    }
    return pattern_.enabled;
  }

  int NoteSequencer::sampleAt(double beat) const {
    double length = block_end_ - block_start_;
    if (length <= 0.0 || block_samples_ <= 0)
      return 0;
    int sample = static_cast<int>((beat - block_start_) / length * block_samples_);
    return std::clamp(sample, 0, block_samples_ - 1);
  }

  void NoteSequencer::silence(int sample) {
    for (Hit& hit : hits_) {
      if (hit.used && hit.sounding)
        voices_.noteOff(hit.note, 0.5f, sample, 0);
      hit.used = false;
    }
  }

  void NoteSequencer::keyDown(int note, float velocity, int sample) MODULITH_NONBLOCKING {
    for (int i = 0; i < num_keys_; ++i)
      if (keys_[static_cast<size_t>(i)].note == note)
        return;
    if (num_keys_ < kMaxKeys)
      keys_[static_cast<size_t>(num_keys_++)] = { note, velocity };
    root_ = { note, velocity }; // the newest key leads
    if (!running_) {
      running_ = true;
      // Started at the next process(), from this sample.
      next_ = -1;
      expected_ = -1.0;
      (void)sample;
    }
  }

  void NoteSequencer::keyUp(int note, int) MODULITH_NONBLOCKING {
    for (int i = 0; i < num_keys_; ++i) {
      if (keys_[static_cast<size_t>(i)].note != note)
        continue;
      for (int j = i; j + 1 < num_keys_; ++j)
        keys_[static_cast<size_t>(j)] = keys_[static_cast<size_t>(j + 1)];
      num_keys_--;
      break;
    }
    if (num_keys_ > 0)
      root_ = keys_[static_cast<size_t>(num_keys_ - 1)]; // back to the newest still held
    else if (pattern_.keys != 2) {
      // Not latched: no more steps; what is sounding plays out its length.
      running_ = false;
      for (Hit& hit : hits_)
        if (hit.used && !hit.sounding)
          hit.used = false;
      playing_step_.store(-1, std::memory_order_relaxed);
    }
  }

  // The first step after a start or a jump: the one under way if it has only just begun
  // (a key played on the beat, or a hair after it, gets its step), else the next.
  void NoteSequencer::start(double beat, int sample) {
    double position = beat / step_beats_;
    long long count = static_cast<long long>(std::floor(position));
    double begun = position - stepStart(pattern_, count);
    if (begun >= 0.0 && begun < 0.3) {
      fire(count, beat, sample);
      next_ = count + 1;
    }
    else
      next_ = begun < 0.0 ? count : count + 1;
  }

  void NoteSequencer::fire(long long count, double beat, int) {
    int index = patternStep(pattern_, count);
    playing_step_.store(index, std::memory_order_relaxed);
    const SequenceStep& step = pattern_.steps[static_cast<size_t>(index)];
    if (step.notes == 0)
      return;
    random_ = random_ * 1664525u + 1013904223u;
    float roll = static_cast<float>(random_ >> 8) / 16777216.0f;
    if (roll >= step.chance)
      return;
    int root = pattern_.keys == 1 ? pattern_.root : root_.note;
    float velocity = std::clamp(step.velocity * std::max(0.05f, root_.velocity), 0.01f, 1.0f);
    int repeat = std::clamp(step.repeat, 1, 4);
    double each = step_beats_ / repeat;
    double gate = std::max(0.05, static_cast<double>(step.gate) * pattern_.gate);
    for (int hit_index = 0; hit_index < repeat; ++hit_index) {
      double on = beat + hit_index * each;
      // A repeat's hits each take their share of the step; only the last may tie on.
      double length = hit_index + 1 < repeat ? std::min(gate, 0.9) * each : gate * each;
      for (int row = 0; row < kSequenceRows; ++row) {
        if (!(step.notes & (1u << row)))
          continue;
        int note = root + sequenceRowSemitones(pattern_.scale, row) + 12 * step.octave;
        if (note < 0 || note > 127)
          continue;
        for (Hit& hit : hits_) {
          if (hit.used)
            continue;
          hit = { on, on + length, note, velocity, false, true };
          break;
        }
      }
    }
  }

  void NoteSequencer::process(int samples, double sample_rate, double beats_per_second, bool host_playing,
                              double song_seconds) MODULITH_NONBLOCKING {
    step_beats_ = graph::sequenceRateBeats(static_cast<float>(pattern_.rate));
    double advance = samples / sample_rate * beats_per_second;
    if (host_playing != was_host_playing_) {
      // The transport started or stopped: the pattern starts again on the new clock.
      was_host_playing_ = host_playing;
      silence(0);
      free_beat_ = 0.0;
      next_ = -1;
      expected_ = -1.0;
    }
    if (!host_playing && running_ && next_ < 0) {
      // Stopped: the first key starts the pattern from its first step, on a fresh clock.
      silence(0);
      free_beat_ = 0.0;
    }
    block_start_ = host_playing ? song_seconds * beats_per_second : free_beat_;
    block_end_ = block_start_ + advance;
    block_samples_ = samples;
    free_beat_ += advance;

    // The song jumped (a loop, a locate): nothing hangs, and the steps pick up from there.
    if (expected_ >= 0.0 && std::abs(block_start_ - expected_) > 0.02) {
      silence(0);
      next_ = -1;
    }
    expected_ = block_end_;

    if (running_ && next_ < 0)
      start(block_start_, 0);
    while (running_) {
      double at = stepStart(pattern_, next_) * step_beats_;
      if (at >= block_end_)
        break;
      fire(next_, std::max(at, block_start_), 0);
      next_++;
    }

    // Ends first, so a note that ends as it is played again is released before it restarts.
    for (Hit& hit : hits_) {
      if (hit.used && hit.sounding && hit.off < block_end_) {
        voices_.noteOff(hit.note, 0.5f, sampleAt(hit.off), 0);
        hit.used = false;
      }
    }
    for (Hit& hit : hits_) {
      if (!hit.used || hit.sounding || hit.on >= block_end_)
        continue;
      int sample = sampleAt(hit.on);
      // The same note still sounding from an earlier step ends here.
      for (Hit& other : hits_) {
        if (&other != &hit && other.used && other.sounding && other.note == hit.note) {
          voices_.noteOff(other.note, 0.5f, sample, 0);
          other.used = false;
        }
      }
      voices_.noteOn(hit.note, hit.velocity, sample, 0);
      hit.sounding = true;
    }
  }
} // namespace modulith::patch
