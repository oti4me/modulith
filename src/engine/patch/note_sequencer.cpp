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

  RenderedSequence renderSequence(const Sequencer& sequencer) {
    RenderedSequence out;
    const SequencePattern& pattern = sequencer.current();
    int direction = sequencer.direction == 3 ? 0 : sequencer.direction;
    int length = std::clamp(pattern.length, 1, kSequenceSteps);
    // A pendulum's pass is there and back.
    long long steps = direction == 2 ? std::max(1, 2 * length - 2) : length;
    double step_beats = graph::sequenceRateBeats(static_cast<float>(sequencer.rate));
    out.beats = steps * step_beats;
    bool arpeggio = sequencer.mode == 1;
    // The arpeggio's keys: the root, third and fifth of the scale.
    int chord[3];
    for (int i = 0; i < 3; ++i)
      chord[i] = sequencer.root + sequenceRowSemitones(sequencer.scale, i * 2);
    int octaves = std::clamp(sequencer.arp_octaves, 1, 4);
    long long span = 3LL * octaves;
    for (long long count = 0; count < steps; ++count) {
      auto row = [&](int which) -> const SequenceStep& {
        return pattern.steps[static_cast<size_t>(NoteSequencer::patternStep(direction, sequencer.rowLength(which), count))];
      };
      unsigned notes = pattern.steps[static_cast<size_t>(NoteSequencer::patternStep(direction, length, count))].notes;
      if (!arpeggio && notes == 0)
        continue;
      double at = NoteSequencer::stepStart(sequencer.swing, count) * step_beats;
      int octave = std::clamp(row(kSequenceOctave).octave, -2, 2);
      float velocity = std::clamp(row(kSequenceVelocity).velocity, 0.01f, 1.0f);
      int repeat = std::clamp(row(kSequenceRepeat).repeat, 1, 4);
      double each = step_beats / repeat;
      double gate = std::max(0.05, static_cast<double>(row(kSequenceGate).gate) * sequencer.gate);
      for (int hit = 0; hit < repeat; ++hit) {
        double on = at + hit * each;
        double held = hit + 1 < repeat ? std::min(gate, 0.9) * each : gate * each;
        auto add = [&](int note) {
          if (note >= 0 && note <= 127)
            out.notes.push_back({ on, held, note, velocity });
        };
        if (!arpeggio) {
          for (int note_row = 0; note_row < kSequenceRows; ++note_row)
            if (notes & (1u << note_row))
              add(sequencer.root + sequenceRowSemitones(sequencer.scale, note_row) + 12 * octave);
          continue;
        }
        if (sequencer.arp_style == 5) {
          for (int note : chord)
            add(note + 12 * (static_cast<int>(floorMod(count, octaves)) + octave));
          continue;
        }
        long long place = 0;
        switch (sequencer.arp_style) {
          case 1: place = span - 1 - floorMod(count, span); break;
          case 2: {
            long long period = std::max<long long>(1, 2 * span - 2);
            long long along = floorMod(count, period);
            place = along < span ? along : period - along;
            break;
          }
          default: place = floorMod(count, span); break; // up; random and as played have no keys to go by
        }
        add(chord[place % 3] + 12 * (static_cast<int>(place / 3) + octave));
      }
    }
    return out;
  }

  void NoteSequencer::setPattern(const Sequencer& pattern) {
    version_.fetch_add(1, std::memory_order_acq_rel); // odd: being written
    shared_ = pattern;
    version_.fetch_add(1, std::memory_order_acq_rel);
  }

  double NoteSequencer::stepStart(float swing, long long count) {
    bool off_beat = floorMod(count, 2) == 1;
    return static_cast<double>(count) + (off_beat ? std::clamp(swing, 0.0f, 1.0f) / 3.0 : 0.0);
  }

  int NoteSequencer::patternStep(int direction, int length, long long count) {
    long long size = std::clamp(length, 1, kSequenceSteps);
    switch (direction) {
      case 1: return static_cast<int>(size - 1 - floorMod(count, size));
      case 2: {
        long long period = std::max<long long>(1, 2 * size - 2);
        long long at = floorMod(count, period);
        return static_cast<int>(at < size ? at : period - at);
      }
      case 3: {
        // The same step every time the song passes the same place.
        unsigned long long hash = static_cast<unsigned long long>(count) * 0x9e3779b97f4a7c15ull;
        hash ^= hash >> 29;
        return static_cast<int>((hash >> 8) % static_cast<unsigned long long>(size));
      }
      default: return static_cast<int>(floorMod(count, size));
    }
  }

  float NoteSequencer::roll() {
    random_ = random_ * 1664525u + 1013904223u;
    return static_cast<float>(random_ >> 8) / 16777216.0f;
  }

  bool NoteSequencer::begin() MODULITH_NONBLOCKING {
    for (int attempt = 0; attempt < 3; ++attempt) {
      unsigned before = version_.load(std::memory_order_acquire);
      if (before == taken_)
        break;
      if (before & 1u)
        continue;
      Sequencer copy = shared_;
      if (version_.load(std::memory_order_acquire) != before)
        continue;
      bool was_on = pattern_.enabled;
      int old_rate = pattern_.rate;
      int old_mode = pattern_.mode;
      pattern_ = copy;
      taken_ = before;
      if (was_on && !pattern_.enabled)
        allKeysUp(0); // switched off: nothing it started is left sounding
      if (!was_on && pattern_.enabled)
        switched_on_ = true;
      if (pattern_.rate != old_rate)
        next_ = -1; // the steps are another length now: find the place again
      if (pattern_.mode != old_mode)
        arp_count_ = 0;
      // The latch was let go of with no key down: the run ends.
      if (pattern_.keys != 2 && num_down_ == 0 && running_)
        allKeysUp(0);
      break;
    }
    if (stop_request_.exchange(false, std::memory_order_relaxed))
      allKeysUp(0);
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
        voices_.noteOff(hit.note, 0.5f, sample, hit.channel);
      hit.used = false;
    }
  }

  // No more steps; what is sounding plays out its length.
  void NoteSequencer::stop() {
    running_ = false;
    for (Hit& hit : hits_)
      if (hit.used && !hit.sounding)
        hit.used = false;
    playing_step_.store(-1, std::memory_order_relaxed);
    is_running_.store(false, std::memory_order_relaxed);
  }

  void NoteSequencer::allKeysUp(int sample) MODULITH_NONBLOCKING {
    stop();
    silence(sample);
    num_keys_ = 0;
    num_down_ = 0;
  }

  void NoteSequencer::keyDown(int note, float velocity, int channel, int) MODULITH_NONBLOCKING {
    for (int i = 0; i < num_down_; ++i)
      if (down_[static_cast<size_t>(i)] == note)
        return;
    // A latched run takes the next keys played as a new chord, not more of the old one.
    if (num_down_ == 0 && pattern_.keys == 2)
      num_keys_ = 0;
    if (num_down_ < kMaxKeys)
      down_[static_cast<size_t>(num_down_++)] = note;
    bool known = false;
    for (int i = 0; i < num_keys_; ++i)
      known = known || keys_[static_cast<size_t>(i)].note == note;
    if (!known && num_keys_ < kMaxKeys)
      keys_[static_cast<size_t>(num_keys_++)] = { note, velocity, channel };
    root_ = { note, velocity, channel }; // the newest key leads
    if (!running_) {
      running_ = true;
      is_running_.store(true, std::memory_order_relaxed);
      next_ = -1; // found at the next process()
      expected_ = -1.0;
      arp_count_ = 0;
    }
  }

  bool NoteSequencer::keyUp(int note, int) MODULITH_NONBLOCKING {
    bool ours = false;
    for (int i = 0; i < num_down_; ++i) {
      if (down_[static_cast<size_t>(i)] != note)
        continue;
      for (int j = i; j + 1 < num_down_; ++j)
        down_[static_cast<size_t>(j)] = down_[static_cast<size_t>(j + 1)];
      num_down_--;
      ours = true;
      break;
    }
    if (!ours)
      return false;
    if (pattern_.keys == 2)
      return true; // latched: the keys stay in play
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
    else
      stop();
    return true;
  }

  // The first step after a start or a jump: the one under way if it has only just begun
  // (a key played on the beat, or a hair after it, gets its step), else the next.
  void NoteSequencer::start(double beat) {
    double position = beat / step_beats_;
    long long count = static_cast<long long>(std::floor(position));
    double begun = position - stepStart(pattern_.swing, count);
    if (begun >= 0.0 && begun < 0.3) {
      fire(count, beat);
      next_ = count + 1;
    }
    else
      next_ = begun < 0.0 ? count : count + 1;
  }

  void NoteSequencer::add(double on, double length, int note, float velocity, int channel) {
    if (note < 0 || note > 127)
      return;
    for (Hit& hit : hits_) {
      if (hit.used)
        continue;
      hit = { on, on + length, note, channel, velocity, false, true };
      return;
    }
  }

  void NoteSequencer::fire(long long count, double beat) {
    const SequencePattern& pattern = pattern_.current();
    int direction = pattern_.direction;
    int index = patternStep(direction, pattern.length, count);
    playing_step_.store(index, std::memory_order_relaxed);
    // Each row goes round in its own length.
    auto row = [&](int which) -> const SequenceStep& {
      return pattern.steps[static_cast<size_t>(patternStep(direction, pattern_.rowLength(which), count))];
    };
    bool arpeggio = pattern_.mode == 1;
    unsigned notes = pattern.steps[static_cast<size_t>(index)].notes;
    if (!arpeggio && notes == 0)
      return;
    if (arpeggio && num_keys_ == 0)
      return;
    long long arp = arp_count_++;
    if (roll() >= row(kSequenceChance).chance)
      return;

    int octave = std::clamp(row(kSequenceOctave).octave, -2, 2);
    float level = row(kSequenceVelocity).velocity;
    int repeat = std::clamp(row(kSequenceRepeat).repeat, 1, 4);
    double each = step_beats_ / repeat;
    double gate = std::max(0.05, static_cast<double>(row(kSequenceGate).gate) * pattern_.gate);
    auto velocityOf = [&](const Key& key) { return std::clamp(level * std::max(0.05f, key.velocity), 0.01f, 1.0f); };

    // The keys of an arpeggio, lowest first.
    std::array<Key, kMaxKeys> sorted = keys_;
    if (arpeggio)
      std::sort(sorted.begin(), sorted.begin() + num_keys_, [](const Key& a, const Key& b) { return a.note < b.note; });
    int octaves = std::clamp(pattern_.arp_octaves, 1, 4);
    long long span = static_cast<long long>(num_keys_) * octaves;

    for (int hit = 0; hit < repeat; ++hit) {
      double on = beat + hit * each;
      // A repeat's hits each take their share of the step; only the last may tie on.
      double length = hit + 1 < repeat ? std::min(gate, 0.9) * each : gate * each;
      if (!arpeggio) {
        int root = pattern_.keys == 1 ? pattern_.root : root_.note;
        for (int note_row = 0; note_row < kSequenceRows; ++note_row)
          if (notes & (1u << note_row))
            add(on, length, root + sequenceRowSemitones(pattern_.scale, note_row) + 12 * octave, velocityOf(root_), root_.channel);
        continue;
      }
      if (pattern_.arp_style == 5) {
        // The whole chord, an octave higher each step.
        int lift = static_cast<int>(floorMod(arp, octaves));
        for (int i = 0; i < num_keys_; ++i)
          add(on, length, sorted[static_cast<size_t>(i)].note + 12 * (lift + octave), velocityOf(sorted[static_cast<size_t>(i)]),
              sorted[static_cast<size_t>(i)].channel);
        continue;
      }
      long long at = 0;
      switch (pattern_.arp_style) {
        case 1: at = span - 1 - floorMod(arp, span); break;
        case 2: {
          long long period = std::max<long long>(1, 2 * span - 2);
          long long place = floorMod(arp, period);
          at = place < span ? place : period - place;
          break;
        }
        case 3: at = static_cast<long long>(roll() * static_cast<float>(span)) % span; break;
        default: at = floorMod(arp, span); break;
      }
      // As played: in the order the keys went down. The rest: by pitch.
      const Key& key = pattern_.arp_style == 4 ? keys_[static_cast<size_t>(at % num_keys_)] : sorted[static_cast<size_t>(at % num_keys_)];
      add(on, length, key.note + 12 * (static_cast<int>(at / num_keys_) + octave), velocityOf(key), key.channel);
    }
  }

  void NoteSequencer::process(int samples, double sample_rate, double beats_per_second, bool host_playing,
                              double song_seconds) MODULITH_NONBLOCKING {
    step_beats_ = graph::sequenceRateBeats(static_cast<float>(pattern_.rate));
    double advance = samples / sample_rate * beats_per_second;
    if (host_playing != was_host_playing_) {
      // The transport started or stopped: nothing hangs, and the pattern starts again on
      // the new clock. A latched run with no key down ends with the transport.
      was_host_playing_ = host_playing;
      silence(0);
      free_beat_ = 0.0;
      next_ = -1;
      expected_ = -1.0;
      if (!host_playing && running_ && num_down_ == 0)
        allKeysUp(0);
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
      start(block_start_);
    while (running_) {
      double at = stepStart(pattern_.swing, next_) * step_beats_;
      if (at >= block_end_)
        break;
      fire(next_, std::max(at, block_start_));
      next_++;
    }

    // Ends first, so a note that ends as it is played again is released before it restarts.
    for (Hit& hit : hits_) {
      if (hit.used && hit.sounding && hit.off < block_end_) {
        voices_.noteOff(hit.note, 0.5f, sampleAt(hit.off), hit.channel);
        hit.used = false;
      }
    }
    for (Hit& hit : hits_) {
      if (!hit.used || hit.sounding || hit.on >= block_end_)
        continue;
      int sample = sampleAt(hit.on);
      // The same note still sounding from an earlier step ends here.
      for (Hit& other : hits_) {
        if (&other != &hit && other.used && other.sounding && other.note == hit.note && other.channel == hit.channel) {
          voices_.noteOff(other.note, 0.5f, sample, other.channel);
          other.used = false;
        }
      }
      voices_.noteOn(hit.note, hit.velocity, sample, hit.channel);
      hit.sounding = true;
    }
  }
} // namespace modulith::patch
