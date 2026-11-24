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
    unsigned long long mixHash(unsigned long long value) {
      value += 0x9e3779b97f4a7c15ull;
      value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
      value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
      return value ^ (value >> 31);
    }
    long long floorMod(long long value, long long size) {
      long long m = value % size;
      return m < 0 ? m + size : m;
    }
  } // namespace

  RenderedSequence renderSequence(const Sequencer& sequencer, double beats_per_second, unsigned seed, double beats_per_bar) {
    RenderedSequence out;
    beats_per_second = std::max(0.1, beats_per_second);
    // Humanise, as the sequencer does it as it plays: each chord note up to 20 ms late, and
    // up to a fifth louder or softer.
    unsigned random = seed * 2654435761u + 1u;
    auto roll = [&random] {
      random = random * 1664525u + 1013904223u;
      return static_cast<float>(random >> 8) / 16777216.0f;
    };
    float loose = std::clamp(sequencer.humanise, 0.0f, 1.0f);
    auto late = [&] { return loose > 0.0f ? roll() * loose * 0.02 * beats_per_second : 0.0; };
    auto touch = [&](float velocity) {
      return std::clamp(velocity * (1.0f + (loose > 0.0f ? (roll() - 0.5f) * 0.4f * loose : 0.0f)), 0.01f, 1.0f);
    };
    const SequencePattern& pattern = sequencer.current();
    int direction = sequencer.direction;
    int length = std::clamp(pattern.length, 1, kSequenceSteps);
    // A pendulum's pass is there and back.
    long long steps = direction == 2 ? std::max(1, 2 * length - 2) : length;
    double step_beats = graph::sequenceRateBeats(static_cast<float>(sequencer.rate), beats_per_bar);
    out.beats = steps * step_beats;
    if (sequencer.mode == 2) {
      // The chords, as voiced: each where it starts, for its length (or a step at a time).
      std::array<ChordVoicing, kSequenceSteps> voiced;
      sequenceChordVoicings(sequencer, voiced);
      int started = -1;
      long long run = 0;
      for (long long count = 0; count < steps; ++count) {
        int index = NoteSequencer::patternStep(direction, length, count);
        const ChordVoicing& voicing = voiced[static_cast<size_t>(index)];
        if (voicing.count == 0) {
          started = -1;
          continue;
        }
        const SequenceChord& chord = pattern.chords[static_cast<size_t>(voicing.start)];
        if (voicing.start != started) {
          started = voicing.start;
          run = 0;
        }
        int chord_length = std::max(1, chord.length);
        long long within = run++ % chord_length;
        bool as_arpeggio = sequencer.chord_play == 2;
        if (!as_arpeggio && within != 0)
          continue;
        auto row = [&](int which) -> const SequenceStep& {
          return pattern.steps[static_cast<size_t>(NoteSequencer::patternStep(direction, sequencer.rowLength(which), count))];
        };
        double at = NoteSequencer::stepStart(sequencer.swing, count) * step_beats;
        int octave = std::clamp(row(kSequenceOctave).octave, -2, 2);
        float velocity = std::clamp(row(kSequenceVelocity).velocity, 0.01f, 1.0f);
        int repeat = std::clamp(row(kSequenceRepeat).repeat, 1, 4);
        double gate = std::max(0.05, static_cast<double>(row(kSequenceGate).gate) * sequencer.gate);
        // `which`: the note of the chord (lowest first), for its own level.
        auto add = [&](double on, double held, int semitones, int which) {
          int note = sequencer.root + semitones;
          double wait = late();
          if (note >= 0 && note <= 127)
            out.notes.push_back({ on + wait, std::max(0.01, held - wait), note, touch(velocity * chord.level(which)) });
        };
        if (as_arpeggio) {
          double each = step_beats / repeat;
          int octaves = std::clamp(sequencer.arp_octaves, 1, 4);
          long long span = static_cast<long long>(voicing.count) * octaves;
          for (int hit = 0; hit < repeat; ++hit) {
            double held = hit + 1 < repeat ? std::min(gate, 0.9) * each : gate * each;
            if (sequencer.arp_style == 5) {
              for (int i = 0; i < voicing.count; ++i)
                add(at + hit * each, held, voicing.notes[static_cast<size_t>(i)] + 12 * (static_cast<int>(floorMod(within, octaves)) + octave), i);
              continue;
            }
            long long place = sequencer.arp_style == 1 ? span - 1 - floorMod(within, span) : floorMod(within, span);
            if (sequencer.arp_style == 2) {
              long long period = std::max<long long>(1, 2 * span - 2);
              long long along = floorMod(within, period);
              place = along < span ? along : period - along;
            }
            add(at + hit * each, held, voicing.notes[static_cast<size_t>(place % voicing.count)] + 12 * (static_cast<int>(place / voicing.count) + octave),
                static_cast<int>(place % voicing.count));
          }
          continue;
        }
        double strum = sequencer.chord_play == 1 ? std::clamp(sequencer.strum, 0.0f, 0.08f) * beats_per_second : 0.0;
        // As played (every note, chance not rolled): each strike plays the chord's shape.
        std::pair<double, double> strikes[NoteSequencer::kMaxStrikes];
        int lasting = chord_length;
        if (chord.rhythm > 0) {
          int span = 0;
          for (int step_at = voicing.start; step_at < kSequenceSteps && voiced[static_cast<size_t>(step_at)].start == voicing.start; ++step_at)
            span++;
          if (voicing.start < pattern.length)
            span = std::min(span, pattern.length - voicing.start);
          lasting = std::clamp(span, 1, chord_length);
        }
        int count_strikes = NoteSequencer::chordStrikes(chord.rhythm, lasting, repeat, strikes);
        for (int hit = 0; hit < count_strikes; ++hit) {
          double on = at + strikes[hit].first * step_beats;
          double each = strikes[hit].second * step_beats;
          double scale = strikes[hit].second / chord_length;
          double held = std::max(0.05 * step_beats, each - (1.0 - gate) * step_beats);
          for (int i = 0; i < voicing.count; ++i) {
            double from = std::min(static_cast<double>(chord.noteStart(i)), chord_length - 0.25) * step_beats * scale;
            if (from > 0.0 && from >= held)
              continue;
            double until = chord.noteLength(i) > 0.0f ? std::min(held, from + chord.noteLength(i) * step_beats * scale) : held;
            double wait = from + i * strum;
            add(on + wait, std::max(0.05 * step_beats, until - wait), voicing.notes[static_cast<size_t>(i)] + 12 * octave, i);
          }
        }
      }
      return out;
    }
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
    (void)sequenceRhythms(); // built here, on the message thread, before the audio thread reads it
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
      // The random orders are worked out from the place in the song, not drawn as it plays:
      // the same place always gives the same step, so a loop sounds the same each time round
      // and a row with its own length stays in step with the notes.
      case 3: // free random: any step
        return static_cast<int>((mixHash(static_cast<unsigned long long>(count)) >> 8) % static_cast<unsigned long long>(size));
      case 4: {
        // Random walk: one step on or one back from the last, bouncing off the ends. It sets
        // out from the first step again every four passes.
        if (size < 2)
          return 0;
        long long phrase = size * 4;
        long long from = count - floorMod(count, phrase);
        long long position = 0;
        for (long long at = from + 1; at <= count; ++at) {
          position += (mixHash(static_cast<unsigned long long>(at) ^ 0x51ed27u) & 1u) ? 1 : -1;
          if (position < 0)
            position = 1;
          else if (position >= size)
            position = size - 2;
        }
        return static_cast<int>(position);
      }
      case 5: {
        // Scatter random: every step once a pass, in an order shuffled afresh for each pass.
        long long pass = (count - floorMod(count, size)) / size;
        int order[kSequenceSteps];
        for (int i = 0; i < size; ++i)
          order[i] = i;
        unsigned long long seed = mixHash(static_cast<unsigned long long>(pass) ^ 0xa5a5f00dull);
        for (int i = static_cast<int>(size) - 1; i > 0; --i) {
          seed = mixHash(seed);
          std::swap(order[i], order[static_cast<int>(seed % static_cast<unsigned long long>(i + 1))]);
        }
        return order[floorMod(count, size)];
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
      sequenceChordVoicings(pattern_, voiced_);
      if (pattern_.mode != old_mode)
        chord_start_ = -1;
      if (was_on && !pattern_.enabled)
        allKeysUp(0); // switched off: nothing it started is left sounding
      if (!was_on && pattern_.enabled)
        switched_on_ = true;
      if (pattern_.rate != old_rate)
        next_ = -1; // the steps are another length now: find the place again
      if (pattern_.mode != old_mode)
        arp_count_ = 0;
      // The latch was let go of (or the transport stopped driving it) with no key down: the run ends.
      if (pattern_.keys != 2 && num_down_ == 0 && running_ && !byTransport())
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
    publishSounding();
  }

  void NoteSequencer::freshRows() {
    // As the editor's die does: mostly level, now and then a change.
    for (SequenceStep& step : pattern_.current().steps) {
      step.octave = roll() < 0.6f ? 0 : static_cast<int>(roll() * 3.0f) - 1;
      step.velocity = 0.4f + 0.6f * roll();
      step.gate = roll() < 0.15f ? 1.5f : 0.25f + 0.7f * roll();
      step.repeat = roll() < 0.8f ? 1 : 2 + static_cast<int>(roll() * 2.99f);
      step.chance = roll() < 0.6f ? 1.0f : 0.4f + 0.6f * roll();
    }
  }

  void NoteSequencer::publishSounding() {
    // The keys the arpeggio goes by.
    int count = 0;
    if (num_keys_ == 0 && pattern_.mode == 1 && byTransport()) {
      for (int i = 0; i < 3; ++i)
        arp_keys_[static_cast<size_t>(i)].store(pattern_.root + sequenceRowSemitones(pattern_.scale, 2 * i), std::memory_order_relaxed);
      count = 3;
    }
    else {
      count = std::min(num_keys_, 16);
      for (int i = 0; i < count; ++i)
        arp_keys_[static_cast<size_t>(i)].store(keys_[static_cast<size_t>(i)].note, std::memory_order_relaxed);
    }
    arp_key_count_.store(count, std::memory_order_relaxed);
    std::array<uint32_t, 4> bits = {};
    for (const Hit& hit : hits_)
      if (hit.used && hit.sounding && hit.note >= 0 && hit.note < 128)
        bits[static_cast<size_t>(hit.note >> 5)] |= 1u << (hit.note & 31);
    for (size_t i = 0; i < bits.size(); ++i)
      sounding_[i].store(bits[i], std::memory_order_relaxed);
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
      chord_start_ = -1;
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
    else if (byTransport())
      root_ = rootKey(); // the transport plays on, from the root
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

  // Chords mode: the chord over the step. As a block or a strum it is struck where it starts
  // (and again each time its length has gone by) and held for its length; as an arpeggio its
  // notes are played a step at a time.
  void NoteSequencer::fireChord(long long count, double beat) {
    const SequencePattern& pattern = pattern_.current();
    int direction = pattern_.direction;
    int index = patternStep(direction, pattern.length, count);
    playing_step_.store(index, std::memory_order_relaxed);
    const ChordVoicing& voicing = voiced_[static_cast<size_t>(index)];
    if (voicing.count == 0 || voicing.start < 0) {
      chord_start_ = -1;
      return;
    }
    const SequenceChord& chord = pattern.chords[static_cast<size_t>(voicing.start)];
    if (voicing.start != chord_start_) {
      chord_start_ = voicing.start;
      chord_run_ = 0;
    }
    int length = std::max(1, chord.length);
    long long within = chord_run_ % length;
    chord_run_++;
    bool arpeggio = pattern_.chord_play == 2;
    if (!arpeggio && within != 0)
      return;
    auto row = [&](int which) -> const SequenceStep& {
      return pattern.steps[static_cast<size_t>(patternStep(direction, pattern_.rowLength(which), count))];
    };
    if (roll() >= row(kSequenceChance).chance)
      return;
    int root = pattern_.keys == 1 ? pattern_.root : root_.note;
    int octave = std::clamp(row(kSequenceOctave).octave, -2, 2);
    float loose = std::clamp(pattern_.humanise, 0.0f, 1.0f);
    float level = row(kSequenceVelocity).velocity * std::max(0.05f, root_.velocity);
    int repeat = std::clamp(row(kSequenceRepeat).repeat, 1, 4);
    double gate = std::max(0.05, static_cast<double>(row(kSequenceGate).gate) * pattern_.gate);
    // Humanise: each note a little late and a little louder or softer.
    auto late = [&] { return loose > 0.0f ? roll() * loose * 0.02 * beats_per_second_ : 0.0; };
    auto touch = [&](float velocity) {
      float varied = velocity * (1.0f + (loose > 0.0f ? (roll() - 0.5f) * 0.4f * loose : 0.0f));
      return std::clamp(varied, 0.01f, 1.0f);
    };

    if (arpeggio) {
      double each = step_beats_ / repeat;
      int octaves = std::clamp(pattern_.arp_octaves, 1, 4);
      long long span = static_cast<long long>(voicing.count) * octaves;
      for (int hit = 0; hit < repeat; ++hit) {
        double on = beat + hit * each;
        double held = hit + 1 < repeat ? std::min(gate, 0.9) * each : gate * each;
        if (pattern_.arp_style == 5) {
          int lift = static_cast<int>(floorMod(within, octaves));
          for (int i = 0; i < voicing.count; ++i)
            add(on + late(), held, root + voicing.notes[static_cast<size_t>(i)] + 12 * (lift + octave), touch(level * chord.level(i)), root_.channel);
          continue;
        }
        long long at = 0;
        switch (pattern_.arp_style) {
          case 1: at = span - 1 - floorMod(within, span); break;
          case 2: {
            long long period = std::max<long long>(1, 2 * span - 2);
            long long place = floorMod(within, period);
            at = place < span ? place : period - place;
            break;
          }
          case 3: at = static_cast<long long>(roll() * static_cast<float>(span)) % span; break;
          default: at = floorMod(within, span); break;
        }
        int which = static_cast<int>(at % voicing.count);
        if (chord.noteChance(which) < 1.0f && roll() >= chord.noteChance(which))
          continue;
        add(on + late(), held, root + voicing.notes[static_cast<size_t>(which)] + 12 * (static_cast<int>(at / voicing.count) + octave),
            touch(level * chord.level(which)), root_.channel);
      }
      return;
    }
    // Held for the chord's length, less what the gate leaves of its last step (over a full
    // step, it runs on into the next chord); a repeat strikes it again, evenly, in that time,
    // or the chord's rhythm strikes it where it says. Each strike plays the chord's shape (its
    // notes' own starts, lengths and chances) in the time it has.
    double strum = pattern_.chord_play == 1 ? std::clamp(pattern_.strum, 0.0f, 0.08f) * beats_per_second_ : 0.0;
    std::pair<double, double> strikes[kMaxStrikes];
    // A rhythm strikes only while the chord lasts: to where the next one starts, or the pattern ends.
    int lasting = length;
    if (chord.rhythm > 0) {
      int span = 0;
      for (int at = voicing.start; at < kSequenceSteps && voiced_[static_cast<size_t>(at)].start == voicing.start; ++at)
        span++;
      if (voicing.start < pattern.length)
        span = std::min(span, pattern.length - voicing.start);
      lasting = std::clamp(span, 1, length);
    }
    int count_strikes = chordStrikes(chord.rhythm, lasting, repeat, strikes);
    for (int hit = 0; hit < count_strikes; ++hit) {
      double on = beat + strikes[hit].first * step_beats_;
      double each = strikes[hit].second * step_beats_;
      double scale = strikes[hit].second / length; // the shape, fitted to the strike
      double held = std::max(0.05 * step_beats_, each - (1.0 - gate) * step_beats_);
      for (int i = 0; i < voicing.count; ++i) {
        if (chord.noteChance(i) < 1.0f && roll() >= chord.noteChance(i))
          continue;
        double from = std::min(static_cast<double>(chord.noteStart(i)), length - 0.25) * step_beats_ * scale;
        if (from > 0.0 && from >= held)
          continue; // it would start after the chord has let go
        double until = chord.noteLength(i) > 0.0f ? std::min(held, from + chord.noteLength(i) * step_beats_ * scale) : held;
        double wait = from + i * strum + late();
        add(on + wait, std::max(0.05 * step_beats_, until - wait), root + voicing.notes[static_cast<size_t>(i)] + 12 * octave,
            touch(level * chord.level(i)), root_.channel);
      }
    }
  }

  int NoteSequencer::chordStrikes(int rhythm, int length, int repeat, std::pair<double, double>* out) {
    int count = 0;
    length = std::max(1, length);
    const std::vector<SequenceRhythm>& rhythms = sequenceRhythms(); // built once, read here (no allocation)
    if (rhythm > 0 && rhythm < static_cast<int>(rhythms.size())) {
      // As sequenceRhythmHits() lists them.
      const SequenceRhythm& shape = rhythms[static_cast<size_t>(rhythm)];
      for (double cycle = 0.0; cycle < length && count < kMaxStrikes; cycle += shape.cycle)
        for (const auto& [start, held] : shape.hits) {
          double at = cycle + start;
          if (at >= length - 1e-9 || count >= kMaxStrikes)
            continue;
          out[count++] = { at, std::min(static_cast<double>(held), length - at) };
        }
      if (count == 0)
        out[count++] = { 0.0, static_cast<double>(length) };
      return count;
    }
    double each = static_cast<double>(length) / std::max(1, repeat);
    for (int hit = 0; hit < std::max(1, repeat) && count < kMaxStrikes; ++hit)
      out[count++] = { hit * each, each };
    return count;
  }

  void NoteSequencer::fire(long long count, double beat) {
    if (pattern_.mode == 2) {
      fireChord(count, beat);
      return;
    }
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
    // The keys arpeggiated: those held, or (run by the transport with none held) the root's
    // chord in the scale.
    std::array<Key, kMaxKeys> held = keys_;
    int held_count = num_keys_;
    if (arpeggio && held_count == 0 && byTransport()) {
      for (int i = 0; i < 3; ++i)
        held[static_cast<size_t>(i)] = { pattern_.root + sequenceRowSemitones(pattern_.scale, 2 * i), 1.0f, 0 };
      held_count = 3;
    }
    if (arpeggio && held_count == 0)
      return;
    // New each pass: the rows afresh as each pass begins.
    if (arpeggio && pattern_.fresh && count > 0 && floorMod(count, pattern.length) == 0)
      freshRows();
    long long arp = arp_count_++;
    arp_offset_.store(static_cast<int>(arp - index), std::memory_order_relaxed);
    if (roll() >= row(kSequenceChance).chance)
      return;

    int octave = std::clamp(row(kSequenceOctave).octave, -2, 2);
    float level = row(kSequenceVelocity).velocity;
    int repeat = std::clamp(row(kSequenceRepeat).repeat, 1, 4);
    double each = step_beats_ / repeat;
    double gate = std::max(0.05, static_cast<double>(row(kSequenceGate).gate) * pattern_.gate);
    auto velocityOf = [&](const Key& key) { return std::clamp(level * std::max(0.05f, key.velocity), 0.01f, 1.0f); };

    // The keys of an arpeggio, lowest first.
    std::array<Key, kMaxKeys> sorted = held;
    if (arpeggio)
      std::sort(sorted.begin(), sorted.begin() + held_count, [](const Key& a, const Key& b) { return a.note < b.note; });
    int octaves = std::clamp(pattern_.arp_octaves, 1, 4);
    long long span = static_cast<long long>(held_count) * octaves;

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
        for (int i = 0; i < held_count; ++i)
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
      const Key& key = pattern_.arp_style == 4 ? held[static_cast<size_t>(at % held_count)] : sorted[static_cast<size_t>(at % held_count)];
      add(on, length, key.note + 12 * (static_cast<int>(at / held_count) + octave), velocityOf(key), key.channel);
    }
  }

  void NoteSequencer::process(int samples, double sample_rate, double beats_per_second, bool host_playing,
                              double song_seconds, double beats_per_bar) MODULITH_NONBLOCKING {
    step_beats_ = graph::sequenceRateBeats(static_cast<float>(pattern_.rate), beats_per_bar);
    beats_per_second_ = beats_per_second;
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

    // Run by the transport: it plays while the host does, from the root unless a key is held.
    if (byTransport() && !running_) {
      running_ = true;
      is_running_.store(true, std::memory_order_relaxed);
      next_ = -1;
      arp_count_ = 0;
      chord_start_ = -1;
    }
    if (byTransport() && num_keys_ == 0)
      root_ = rootKey();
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
    publishSounding();
  }
} // namespace modulith::patch
