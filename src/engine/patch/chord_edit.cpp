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

#include "chord_edit.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <numeric>
#include <random>
#include <set>

namespace modulith::patch {
  namespace {
    int pitchClass(int note) { return ((note % 12) + 12) % 12; }
    // Whether a value is a number (not infinite, not NaN), by its bits: fast-math lets the
    // compiler assume std::isfinite always is.
    bool isNumber(float value) {
      // Read through a volatile, so the compiler cannot reason the bits away either.
      volatile float held = value;
      float copy = held;
      uint32_t bits = 0;
      std::memcpy(&bits, &copy, sizeof(bits));
      volatile uint32_t exponent = bits & 0x7f800000u;
      return exponent != 0x7f800000u;
    }
    bool inRange(int note) { return note >= kChordNoteLowest && note <= kChordNoteHighest; }
    bool validChord(const Sequencer& seq, int start) {
      return start >= 0 && start < kSequenceSteps && seq.current().chords[static_cast<size_t>(start)].length > 0;
    }
    const std::vector<int>& scaleOf(const Sequencer& seq) {
      const std::vector<SequenceScale>& scales = sequenceScales();
      return scales[static_cast<size_t>(std::clamp(seq.scale, 0, static_cast<int>(scales.size()) - 1))].semitones;
    }
    const std::vector<int>& scaleNotesOf(int scale) {
      const std::vector<SequenceScale>& scales = sequenceScales();
      return scales[static_cast<size_t>(std::clamp(scale, 0, static_cast<int>(scales.size()) - 1))].semitones;
    }
    // The picked notes of each chord.
    std::map<int, std::set<int>> byChord(const Sequencer& seq, const NoteSelection& picked) {
      std::map<int, std::set<int>> out;
      for (const NoteRef& ref : validNotes(seq, picked))
        out[ref.chord].insert(ref.note);
      return out;
    }
    std::vector<int> validStarts(const Sequencer& seq, const std::vector<int>& starts) {
      std::vector<int> out;
      for (int start : starts)
        if (validChord(seq, start))
          out.push_back(start);
      std::sort(out.begin(), out.end());
      out.erase(std::unique(out.begin(), out.end()), out.end());
      return out;
    }
    // Fixes these chords' notes as they sound now, every one read before any is written: an
    // automatic chord leads on from the one before it, so writing one would move the next.
    void freeze(Sequencer& seq, const std::vector<int>& starts) {
      std::vector<std::pair<int, std::vector<ChordNote>>> lists;
      for (int start : starts)
        if (validChord(seq, start) && seq.current().chords[static_cast<size_t>(start)].note_count == 0)
          lists.push_back({ start, chordNoteList(seq, start) });
      for (auto& [start, list] : lists)
        setChordNoteList(seq, start, list);
    }
    void freezeNotes(Sequencer& seq, const NoteSelection& picked) { freeze(seq, chordsOf(picked)); }
    // Writes a chord's notes, those in `first` given before the rest (so they win a merge).
    void writeNotes(Sequencer& seq, int start, const std::vector<ChordNote>& first, const std::vector<ChordNote>& rest) {
      std::vector<ChordNote> all = first;
      all.insert(all.end(), rest.begin(), rest.end());
      setChordNoteList(seq, start, all);
    }
    // A note's effective length in a chord of `span` steps.
    float effectiveLength(const ChordNote& note, int span) {
      return note.length > 0.0f ? note.length : std::max(kShortestChordNote, static_cast<float>(span) - note.start);
    }

    // ---- Naming chords from their notes ----
    struct Template {
        const char* suffix; // after the root's name
        std::vector<int> intervals;
        int quality; // 0 major, 1 minor, 2 diminished, 3 augmented
    };
    const std::vector<Template>& templates() {
      static const std::vector<Template> list = {
        { "maj9", { 0, 2, 4, 7, 11 }, 0 }, { "9", { 0, 2, 4, 7, 10 }, 0 },     { "m9", { 0, 2, 3, 7, 10 }, 1 },
        { "maj7", { 0, 4, 7, 11 }, 0 },    { "7", { 0, 4, 7, 10 }, 0 },        { "m7", { 0, 3, 7, 10 }, 1 },
        { "mMaj7", { 0, 3, 7, 11 }, 1 },   { "m7b5", { 0, 3, 6, 10 }, 2 },     { "dim7", { 0, 3, 6, 9 }, 2 },
        { "7sus4", { 0, 5, 7, 10 }, 0 },   { "add9", { 0, 2, 4, 7 }, 0 },      { "madd9", { 0, 2, 3, 7 }, 1 },
        { "6", { 0, 4, 7, 9 }, 0 },        { "m6", { 0, 3, 7, 9 }, 1 },        { "", { 0, 4, 7 }, 0 },
        { "m", { 0, 3, 7 }, 1 },           { "dim", { 0, 3, 6 }, 2 },          { "aug", { 0, 4, 8 }, 3 },
        { "sus2", { 0, 2, 7 }, 0 },        { "sus4", { 0, 5, 7 }, 0 },         { "5", { 0, 7 }, 0 },
      };
      return list;
    }
    const char* const kNames[] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };

    // The chord the notes make: its root (semitones from the sequencer's root, 0 .. 11) and
    // template. False when they make none of these.
    bool detect(const std::vector<int>& notes, int& root, const Template*& found) {
      if (notes.empty())
        return false;
      std::set<int> classes;
      for (int note : notes)
        classes.insert(pitchClass(note));
      int bass = pitchClass(*std::min_element(notes.begin(), notes.end()));
      double best = 1e9;
      found = nullptr;
      const std::vector<Template>& list = templates();
      for (int candidate : classes) {
        std::set<int> intervals;
        for (int c : classes)
          intervals.insert(pitchClass(c - candidate));
        for (size_t t = 0; t < list.size(); ++t) {
          const Template& shape = list[t];
          if (shape.intervals.size() == 2 && classes.size() != 2)
            continue; // a bare fifth only names two notes
          // Every note of the shape there (a shape may do without its fifth, for a price).
          int missing = 0;
          bool fifth_only = true;
          for (int interval : shape.intervals)
            if (!intervals.count(interval)) {
              missing++;
              fifth_only = fifth_only && interval == 7;
            }
          if (missing > 1 || (missing == 1 && (!fifth_only || shape.intervals.size() < 4)))
            continue;
          int extras = static_cast<int>(intervals.size()) - static_cast<int>(shape.intervals.size() - missing);
          double score = extras * 10.0 + missing * 5.0 + (candidate == bass ? 0.0 : 1.0) + t * 0.01;
          if (score < best) {
            best = score;
            root = candidate;
            found = &shape;
          }
        }
      }
      return found != nullptr && best < 15.0;
    }
    std::string noteName(const Sequencer& seq, int semitones) { return kNames[pitchClass(seq.root + semitones)]; }

    // A chord's root (semitones from the sequencer's root, 0 .. 11) and quality: from its
    // notes when placed by hand, else from its degree.
    void rootOf(const Sequencer& seq, int start, int& root, int& quality) {
      const SequenceChord& chord = seq.current().chords[static_cast<size_t>(start)];
      quality = sequenceChordQuality(seq, chord);
      if (chord.note_count > 0) {
        std::vector<int> notes(chord.notes.begin(), chord.notes.begin() + chord.note_count);
        const Template* shape = nullptr;
        if (detect(notes, root, shape)) {
          quality = shape->quality;
          return;
        }
      }
      if (sequenceChromatic(seq))
        root = pitchClass(chord.degree);
      else
        root = pitchClass(sequenceRowSemitones(seq.scale, ((chord.degree % 7) + 7) % 7));
    }
    // Where a pitch class sits in the scale (-1: not in it).
    int placeInScale(const Sequencer& seq, int pitch) {
      const std::vector<int>& scale = scaleOf(seq);
      for (size_t i = 0; i < scale.size(); ++i)
        if (pitchClass(scale[i]) == pitchClass(pitch))
          return static_cast<int>(i);
      return -1;
    }
    // The chord's tone `steps` above its root (2 third, 4 fifth, 5 sixth, 6 seventh, 1 second,
    // 3 fourth), as a pitch class from the sequencer's root: the scale's when the root is in a
    // seven-note scale, else by the chord's quality.
    int toneOf(const Sequencer& seq, int root, int quality, int steps) {
      const std::vector<int>& scale = scaleOf(seq);
      int place = placeInScale(seq, root);
      if (!sequenceChromatic(seq) && scale.size() == 7 && place >= 0)
        return pitchClass(sequenceRowSemitones(seq.scale, place + steps));
      int interval = 0;
      bool minor = quality == 1 || quality == 2;
      switch (steps) {
        case 1: interval = 2; break;
        case 2: interval = minor ? 3 : 4; break;
        case 3: interval = 5; break;
        case 4: interval = quality == 2 ? 6 : quality == 3 ? 8 : 7; break;
        case 5: interval = 9; break;
        case 6: interval = minor ? 10 : (root == 0 || root == 5 ? 11 : 10); break;
        default: interval = 0; break;
      }
      return pitchClass(root + interval);
    }
    // Where to add a pitch class to a chord: above its lowest note, nearest its middle (or
    // over its top, `above`); kChordNoteLowest - 1 when it has no room.
    int placeTone(const std::vector<ChordNote>& notes, int pitch, bool above) {
      int lowest = kChordNoteHighest, highest = kChordNoteLowest;
      double middle = 0.0;
      for (const ChordNote& n : notes) {
        lowest = std::min(lowest, n.note);
        highest = std::max(highest, n.note);
        middle += n.note;
      }
      middle = notes.empty() ? 0.0 : middle / static_cast<double>(notes.size());
      int best = kChordNoteLowest - 1;
      double distance = 1e9;
      for (int note = kChordNoteLowest; note <= kChordNoteHighest; ++note) {
        if (pitchClass(note) != pitch || note <= lowest)
          continue;
        bool taken = std::any_of(notes.begin(), notes.end(), [note](const ChordNote& n) { return n.note == note; });
        if (taken)
          continue;
        double away = above ? (note > highest ? note - highest : 100.0 + std::abs(note - middle)) : std::abs(note - middle);
        if (away < distance) {
          distance = away;
          best = note;
        }
      }
      return best;
    }
    // The cost of moving from one chord's notes to another's: each voice to its nearest.
    double leadCost(const std::vector<int>& from, const std::vector<int>& to) {
      if (from.empty() || to.empty())
        return 0.0;
      if (from.size() == to.size()) {
        double cost = 0.0;
        for (size_t i = 0; i < from.size(); ++i)
          cost += std::abs(from[i] - to[i]);
        return cost;
      }
      double cost = 0.0;
      for (int a : to) {
        int nearest = 99;
        for (int b : from)
          nearest = std::min(nearest, std::abs(a - b));
        cost += nearest;
      }
      for (int b : from) {
        int nearest = 99;
        for (int a : to)
          nearest = std::min(nearest, std::abs(a - b));
        cost += nearest * 0.5;
      }
      return cost;
    }
    // The notes close above the lowest (doubled notes kept an octave apart), each note's
    // data with it.
    std::vector<ChordNote> closeVoiced(std::vector<ChordNote> notes) {
      if (notes.empty())
        return notes;
      std::sort(notes.begin(), notes.end(), [](const ChordNote& a, const ChordNote& b) { return a.note < b.note; });
      int lowest = notes.front().note;
      std::set<int> used = { lowest };
      for (size_t i = 1; i < notes.size(); ++i) {
        int note = lowest + pitchClass(notes[i].note - lowest);
        while (used.count(note))
          note += 12;
        used.insert(note);
        notes[i].note = note;
      }
      std::sort(notes.begin(), notes.end(), [](const ChordNote& a, const ChordNote& b) { return a.note < b.note; });
      return notes;
    }
    // Moves the whole chord by octaves until it fits the roll; false if it cannot.
    bool fitOctaves(std::vector<ChordNote>& notes) {
      for (int attempt = 0; attempt < 4; ++attempt) {
        int lowest = kChordNoteHighest + 1, highest = kChordNoteLowest - 1;
        for (const ChordNote& n : notes) {
          lowest = std::min(lowest, n.note);
          highest = std::max(highest, n.note);
        }
        if (lowest >= kChordNoteLowest && highest <= kChordNoteHighest)
          return true;
        int shift = lowest < kChordNoteLowest ? 12 : -12;
        if (highest - lowest > kChordNoteHighest - kChordNoteLowest)
          return false;
        for (ChordNote& n : notes)
          n.note += shift;
      }
      return false;
    }
    // Every inversion of a chord's notes, in every octave that fits.
    std::vector<std::vector<ChordNote>> inversionsOf(const std::vector<ChordNote>& notes) {
      std::vector<std::vector<ChordNote>> out;
      std::vector<ChordNote> close = closeVoiced(notes);
      for (size_t k = 0; k < close.size(); ++k) {
        std::vector<ChordNote> turned = close;
        for (size_t i = 0; i < k; ++i)
          turned[i].note += 12;
        std::sort(turned.begin(), turned.end(), [](const ChordNote& a, const ChordNote& b) { return a.note < b.note; });
        for (int shift = -3; shift <= 3; ++shift) {
          std::vector<ChordNote> moved = turned;
          bool fits = true;
          for (ChordNote& n : moved) {
            n.note += 12 * shift;
            fits = fits && inRange(n.note);
          }
          if (fits)
            out.push_back(moved);
        }
      }
      return out;
    }
    std::vector<int> notesOnly(const std::vector<ChordNote>& notes) {
      std::vector<int> out;
      for (const ChordNote& n : notes)
        out.push_back(n.note);
      std::sort(out.begin(), out.end());
      return out;
    }
    double middleOf(const std::vector<int>& notes) {
      return notes.empty() ? 0.0 : std::accumulate(notes.begin(), notes.end(), 0.0) / static_cast<double>(notes.size());
    }
    // The chord before `start` (or -1).
    int chordBefore(const Sequencer& seq, int start) {
      int before = -1;
      for (int s : chordStarts(seq))
        if (s < start)
          before = s;
      return before;
    }
    int chordAfter(const Sequencer& seq, int start) {
      int next = start + chordSpan(seq, start);
      return validChord(seq, next) ? next : -1;
    }
  } // namespace

  // ---------------------------------------------------------------- chords and notes

  std::vector<int> chordStarts(const Sequencer& seq) {
    std::vector<int> out;
    for (int step = 0; step < kSequenceSteps; ++step)
      if (seq.current().chords[static_cast<size_t>(step)].length > 0)
        out.push_back(step);
    return out;
  }

  int chordSpan(const Sequencer& seq, int start) {
    if (!validChord(seq, start))
      return 0;
    const auto& chords = seq.current().chords;
    int end = std::min(kSequenceSteps, start + chords[static_cast<size_t>(start)].length);
    for (int at = start + 1; at < end; ++at)
      if (chords[static_cast<size_t>(at)].length > 0)
        return at - start;
    return end - start;
  }

  std::vector<ChordNote> chordNoteList(const Sequencer& seq, int start) {
    std::vector<ChordNote> out;
    if (!validChord(seq, start))
      return out;
    std::array<ChordVoicing, kSequenceSteps> voiced;
    sequenceChordVoicings(seq, voiced);
    const ChordVoicing& voicing = voiced[static_cast<size_t>(start)];
    const SequenceChord& chord = seq.current().chords[static_cast<size_t>(start)];
    for (int i = 0; i < voicing.count; ++i)
      out.push_back({ voicing.notes[static_cast<size_t>(i)], chord.level(i), chord.noteStart(i), chord.noteLength(i), chord.noteChance(i) });
    return out;
  }

  void setChordNoteList(Sequencer& seq, int start, std::vector<ChordNote> notes) {
    if (!validChord(seq, start))
      return;
    SequenceChord& chord = seq.current().chords[static_cast<size_t>(start)];
    std::stable_sort(notes.begin(), notes.end(), [](const ChordNote& a, const ChordNote& b) { return a.note < b.note; });
    notes.erase(std::unique(notes.begin(), notes.end(), [](const ChordNote& a, const ChordNote& b) { return a.note == b.note; }), notes.end());
    if (notes.size() > static_cast<size_t>(kMaxChordNotes))
      notes.resize(kMaxChordNotes);
    if (notes.empty()) {
      chord = {};
      return;
    }
    float span = static_cast<float>(std::max(1, chordSpan(seq, start)));
    SequenceChord shaped = chord;
    shaped.notes = {};
    shaped.note_count = static_cast<int>(notes.size());
    shaped.levels.fill(1.0f);
    shaped.starts.fill(0.0f);
    shaped.lengths.fill(0.0f);
    shaped.chances.fill(1.0f);
    for (size_t i = 0; i < notes.size(); ++i) {
      ChordNote n = notes[i];
      // Nothing that is not a number gets in.
      if (!isNumber(n.level))
        n.level = 1.0f;
      if (!isNumber(n.start))
        n.start = 0.0f;
      if (!isNumber(n.length))
        n.length = 0.0f;
      if (!isNumber(n.chance))
        n.chance = 1.0f;
      shaped.notes[i] = std::clamp(n.note, -36, 48);
      shaped.levels[i] = std::clamp(n.level, 0.0f, 1.0f);
      float from = std::clamp(n.start, 0.0f, std::max(0.0f, span - kShortestChordNote));
      // Timing that cannot be seen at a quarter of a step is none.
      if (from < 1e-4f)
        from = 0.0f;
      shaped.starts[i] = from;
      float length = n.length > 0.0f ? std::clamp(n.length, kShortestChordNote, span - from) : 0.0f;
      shaped.lengths[i] = length >= span - from - 1e-4f ? 0.0f : length;
      shaped.chances[i] = std::clamp(n.chance, 0.0f, 1.0f);
    }
    chord = shaped;
  }

  NoteSelection allChordNotes(const Sequencer& seq) {
    NoteSelection out;
    for (int start : chordStarts(seq))
      for (const ChordNote& n : chordNoteList(seq, start))
        if (inRange(n.note)) // a note an automatic voicing put off the roll cannot be seen to be picked
          out.push_back({ start, n.note });
    return out;
  }

  NoteSelection orderedByTime(const Sequencer& seq, const NoteSelection& picked) {
    std::vector<std::pair<float, NoteRef>> ordered;
    for (const NoteRef& ref : validNotes(seq, picked))
      for (const ChordNote& n : chordNoteList(seq, ref.chord))
        if (n.note == ref.note)
          ordered.push_back({ ref.chord + n.start + ref.note * 1e-4f, ref });
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    NoteSelection out;
    for (const auto& [at, ref] : ordered)
      out.push_back(ref);
    return out;
  }

  void makeAutomatic(SequenceChord& chord) {
    chord.note_count = 0;
    chord.notes = {};
    chord.starts.fill(0.0f);
    chord.lengths.fill(0.0f);
    chord.chances.fill(1.0f);
  }

  NoteSelection validNotes(const Sequencer& seq, const NoteSelection& picked) {
    NoteSelection out;
    std::map<int, std::vector<ChordNote>> lists;
    for (const NoteRef& ref : picked) {
      if (!validChord(seq, ref.chord))
        continue;
      auto found = lists.find(ref.chord);
      if (found == lists.end())
        found = lists.emplace(ref.chord, chordNoteList(seq, ref.chord)).first;
      if (std::any_of(found->second.begin(), found->second.end(), [&ref](const ChordNote& n) { return n.note == ref.note; }))
        out.push_back(ref);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
  }

  std::vector<int> chordsOf(const NoteSelection& picked) {
    std::vector<int> out;
    for (const NoteRef& ref : picked)
      out.push_back(ref.chord);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
  }

  NoteSelection notesInBox(const Sequencer& seq, float from, float to, int low, int high) {
    NoteSelection out;
    if (to < from)
      std::swap(from, to);
    if (high < low)
      std::swap(high, low);
    for (int start : chordStarts(seq)) {
      int span = chordSpan(seq, start);
      for (const ChordNote& n : chordNoteList(seq, start)) {
        float on = start + n.start, off = on + effectiveLength(n, span);
        if (n.note >= low && n.note <= high && inRange(n.note) && off > from && on < to)
          out.push_back({ start, n.note });
      }
    }
    return out;
  }

  void keepOtherVoicings(Sequencer& seq, const Sequencer& before) {
    // In order, so a chord kept counts for the automatic chords after it.
    for (int start : chordStarts(seq)) {
      const SequenceChord& now = seq.current().chords[static_cast<size_t>(start)];
      if (now.note_count > 0 || !validChord(before, start))
        continue; // placed by hand (as an edit leaves the chords it touched), or new
      const SequenceChord& was = before.current().chords[static_cast<size_t>(start)];
      bool same_chord = was.degree == now.degree && was.colour == now.colour && was.inversion == now.inversion &&
                        was.quality == now.quality && was.note_count == 0;
      if (!same_chord)
        continue; // changed on purpose: it sounds as it now says
      std::vector<ChordNote> sounded = chordNoteList(before, start);
      if (notesOnly(chordNoteList(seq, start)) != notesOnly(sounded))
        setChordNoteList(seq, start, sounded); // it would have moved: kept as it was
    }
  }

  // ---------------------------------------------------------------- the scale

  bool noteInScale(const Sequencer& seq, int note) {
    if (sequenceChromatic(seq))
      return true;
    return placeInScale(seq, note) >= 0;
  }

  int scaleStep(const Sequencer& seq, int note, int direction) {
    int step = direction >= 0 ? 1 : -1;
    if (sequenceChromatic(seq))
      return note + step;
    for (int moved = note + step, tries = 0; tries < 12; moved += step, ++tries)
      if (noteInScale(seq, moved))
        return moved;
    return note + step;
  }

  int nearestInScale(const Sequencer& seq, int note) {
    for (int away = 0; away < 12; ++away) {
      if (noteInScale(seq, note - away))
        return note - away;
      if (noteInScale(seq, note + away))
        return note + away;
    }
    return note;
  }

  int scaleSteps(const Sequencer& seq, int note, int steps) {
    int out = note;
    for (int i = 0; i < std::abs(steps); ++i)
      out = scaleStep(seq, out, steps);
    return out;
  }

  // ---------------------------------------------------------------- phase 1

  bool transposeNotes(Sequencer& seq, const NoteSelection& picked, Transpose how, int direction, NoteSelection& moved) {
    freezeNotes(seq, picked);
    moved.clear();
    auto groups = byChord(seq, picked);
    if (groups.empty() || direction == 0)
      return false;
    auto target = [&](int note) {
      switch (how) {
        case Transpose::kScaleStep: return scaleStep(seq, note, direction);
        case Transpose::kSemitone: return note + (direction > 0 ? 1 : -1);
        default: return note + (direction > 0 ? 12 : -12);
      }
    };
    for (const auto& [start, notes] : groups)
      for (int note : notes)
        if (!inRange(target(note)))
          return false; // at the edge of the roll: nothing moves
    for (const auto& [start, notes] : groups) {
      std::vector<ChordNote> shifted, rest;
      for (ChordNote n : chordNoteList(seq, start)) {
        if (notes.count(n.note)) {
          n.note = target(n.note);
          moved.push_back({ start, n.note });
          shifted.push_back(n);
        }
        else
          rest.push_back(n);
      }
      writeNotes(seq, start, shifted, rest);
    }
    moved = validNotes(seq, moved);
    return true;
  }

  bool shiftNotes(Sequencer& seq, const NoteSelection& picked, int delta, bool snap, NoteSelection& moved) {
    freezeNotes(seq, picked);
    moved.clear();
    auto groups = byChord(seq, picked);
    if (groups.empty())
      return false;
    auto target = [&](int note) { return snap ? nearestInScale(seq, note + delta) : note + delta; };
    for (const auto& [start, notes] : groups)
      for (int note : notes)
        if (!inRange(target(note)))
          return false;
    for (const auto& [start, notes] : groups) {
      std::vector<ChordNote> shifted, rest;
      for (ChordNote n : chordNoteList(seq, start)) {
        if (notes.count(n.note)) {
          n.note = target(n.note);
          moved.push_back({ start, n.note });
          shifted.push_back(n);
        }
        else
          rest.push_back(n);
      }
      writeNotes(seq, start, shifted, rest);
    }
    moved = validNotes(seq, moved);
    return true;
  }

  bool copyNotesBy(Sequencer& seq, const NoteSelection& picked, int delta, NoteSelection& added) {
    freezeNotes(seq, picked);
    added.clear();
    auto groups = byChord(seq, picked);
    if (groups.empty() || delta == 0)
      return false;
    for (const auto& [start, notes] : groups) {
      std::vector<ChordNote> list = chordNoteList(seq, start), copies;
      for (const ChordNote& n : list)
        if (notes.count(n.note) && inRange(n.note + delta)) {
          ChordNote copy = n;
          copy.note += delta;
          copies.push_back(copy);
          added.push_back({ start, copy.note });
        }
      writeNotes(seq, start, list, copies);
    }
    added = validNotes(seq, added);
    return !added.empty();
  }

  void deleteNotes(Sequencer& seq, const NoteSelection& picked) {
    freezeNotes(seq, picked);
    for (const auto& [start, notes] : byChord(seq, picked)) {
      std::vector<ChordNote> kept;
      for (const ChordNote& n : chordNoteList(seq, start))
        if (!notes.count(n.note))
          kept.push_back(n);
      setChordNoteList(seq, start, kept); // none left: the chord goes
    }
  }

  ChordClipboard copyNotes(const Sequencer& seq, const NoteSelection& picked) {
    ChordClipboard out;
    for (const auto& [start, notes] : byChord(seq, picked)) {
      std::vector<ChordNote> chord;
      for (const ChordNote& n : chordNoteList(seq, start))
        if (notes.count(n.note))
          chord.push_back(n);
      if (!chord.empty())
        out.push_back(chord);
    }
    return out;
  }

  NoteSelection pasteNotes(Sequencer& seq, const ChordClipboard& clipboard, int target) {
    NoteSelection pasted;
    std::vector<int> into;
    for (int start : chordStarts(seq))
      if (start >= target || (start < target && start + chordSpan(seq, start) > target))
        into.push_back(start);
    freeze(seq, std::vector<int>(into.begin(), into.begin() + static_cast<long>(std::min(into.size(), clipboard.size()))));
    for (size_t k = 0; k < clipboard.size() && k < into.size(); ++k) {
      int start = into[k];
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (const ChordNote& n : clipboard[k])
        pasted.push_back({ start, n.note });
      writeNotes(seq, start, list, clipboard[k]);
    }
    return validNotes(seq, pasted);
  }

  std::vector<int> duplicateChords(Sequencer& seq, const std::vector<int>& starts) {
    std::vector<int> chosen = validStarts(seq, starts), placed;
    if (chosen.empty())
      return placed;
    int first = chosen.front();
    int end = chosen.back() + chordSpan(seq, chosen.back());
    int block = end - first;
    if (end >= kSequenceSteps || block <= 0)
      return placed; // no room after them
    SequencePattern& pattern = seq.current();
    // What the copies are, before anything is replaced.
    std::vector<std::pair<int, SequenceChord>> copies;
    std::vector<std::vector<ChordNote>> sounding; // each copy's notes as its chord sounds them
    for (int start : chosen) {
      SequenceChord copy = pattern.chords[static_cast<size_t>(start)];
      copy.length = chordSpan(seq, start);
      copies.push_back({ start - first + end, copy });
      sounding.push_back(chordNoteList(seq, start));
    }
    for (int at = end; at < std::min(kSequenceSteps, end + block); ++at)
      pattern.chords[static_cast<size_t>(at)] = {};
    for (auto& [at, copy] : copies) {
      if (at >= kSequenceSteps)
        continue;
      copy.length = std::min(copy.length, kSequenceSteps - at);
      pattern.chords[static_cast<size_t>(at)] = copy;
      placed.push_back(at);
    }
    for (size_t i = 0; i < copies.size(); ++i)
      if (copies[i].first < kSequenceSteps)
        setChordNoteList(seq, copies[i].first, sounding[i]);
    pattern.length = std::clamp(std::max(pattern.length, end + block), 1, kSequenceSteps);
    return placed;
  }

  bool invertChords(Sequencer& seq, const std::vector<int>& starts, int direction) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      std::vector<ChordNote> list = chordNoteList(seq, start);
      if (list.empty())
        continue;
      size_t which = direction > 0 ? 0 : list.size() - 1;
      ChordNote moved = list[which];
      moved.note += direction > 0 ? 12 : -12;
      if (!inRange(moved.note))
        continue;
      list.erase(list.begin() + static_cast<long>(which));
      writeNotes(seq, start, { moved }, list);
      changed = true;
    }
    return changed;
  }

  bool fitToScale(Sequencer& seq, const NoteSelection& picked) {
    freezeNotes(seq, picked);
    bool changed = false;
    for (const auto& [start, notes] : byChord(seq, picked)) {
      std::vector<ChordNote> fitted, rest;
      for (ChordNote n : chordNoteList(seq, start)) {
        if (notes.count(n.note) && !noteInScale(seq, n.note)) {
          int to = nearestInScale(seq, n.note);
          if (inRange(to)) {
            n.note = to;
            changed = true;
          }
          fitted.push_back(n);
        }
        else
          rest.push_back(n);
      }
      writeNotes(seq, start, rest, fitted); // a note already there keeps its place
    }
    return changed;
  }

  void setNoteLevels(Sequencer& seq, const NoteSelection& picked, float level, float ramp_from) {
    freezeNotes(seq, picked);
    NoteSelection notes = validNotes(seq, picked);
    // In order: by when they start, then by pitch.
    NoteSelection ordered = orderedByTime(seq, notes);
    std::map<NoteRef, float> wanted;
    for (size_t i = 0; i < ordered.size(); ++i) {
      float value = level;
      if (ramp_from >= 0.0f && ordered.size() > 1)
        value = ramp_from + (level - ramp_from) * static_cast<float>(i) / static_cast<float>(ordered.size() - 1);
      wanted[ordered[i]] = std::clamp(value, 0.0f, 1.0f);
    }
    for (int start : chordsOf(notes)) {
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (ChordNote& n : list) {
        auto found = wanted.find({ start, n.note });
        if (found != wanted.end())
          n.level = found->second;
      }
      setChordNoteList(seq, start, list);
    }
  }

  void offsetNoteLevels(Sequencer& seq, const Sequencer& before, const NoteSelection& picked, float delta) {
    NoteSelection notes = validNotes(before, picked);
    for (int start : chordsOf(notes)) {
      std::vector<ChordNote> list = chordNoteList(before, start);
      for (ChordNote& n : list)
        if (std::find(notes.begin(), notes.end(), NoteRef{ start, n.note }) != notes.end())
          n.level = std::clamp(n.level + delta, 0.0f, 1.0f);
      setChordNoteList(seq, start, list);
    }
  }

  // ---------------------------------------------------------------- phase 2

  bool voiceChords(Sequencer& seq, const std::vector<int>& starts, Voicing voicing) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      std::vector<ChordNote> notes = closeVoiced(chordNoteList(seq, start));
      size_t n = notes.size();
      if (n < 2)
        continue;
      switch (voicing) {
        case Voicing::kClose: break;
        case Voicing::kOpen:
          for (size_t i = 1; i < n; i += 2)
            notes[i].note += 12;
          break;
        case Voicing::kDrop2:
          if (n < 3)
            continue;
          notes[n - 2].note -= 12;
          break;
        case Voicing::kDrop3:
          if (n < 4)
            continue;
          notes[n - 3].note -= 12;
          break;
        case Voicing::kDrop24:
          if (n < 4)
            continue;
          notes[n - 2].note -= 12;
          notes[n - 4].note -= 12;
          break;
        case Voicing::kSpread:
          for (size_t i = 1; i < n; i += 2)
            notes[i].note += 12;
          notes[0].note -= 12;
          break;
      }
      if (!fitOctaves(notes))
        continue;
      std::vector<int> was = notesOnly(chordNoteList(seq, start));
      setChordNoteList(seq, start, notes);
      changed = changed || notesOnly(chordNoteList(seq, start)) != was;
    }
    return changed;
  }

  bool voiceLeadChords(Sequencer& seq, const std::vector<int>& starts) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      int before = chordBefore(seq, start);
      if (before < 0)
        continue; // the first chord leads; there is nothing to lead from
      std::vector<int> from = notesOnly(chordNoteList(seq, before));
      std::vector<ChordNote> current = chordNoteList(seq, start);
      double middle = middleOf(notesOnly(current));
      double best = 1e9;
      std::vector<ChordNote> chosen;
      for (const std::vector<ChordNote>& trial : inversionsOf(current)) {
        std::vector<int> to = notesOnly(trial);
        double cost = leadCost(from, to) + 0.01 * std::abs(middleOf(to) - middle);
        if (cost < best - 1e-9) {
          best = cost;
          chosen = trial;
        }
      }
      if (chosen.empty() || notesOnly(chosen) == notesOnly(current))
        continue;
      setChordNoteList(seq, start, chosen);
      changed = true;
    }
    return changed;
  }

  bool setChordTone(Sequencer& seq, const std::vector<int>& starts, ChordTone tone) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      int root = 0, quality = 0;
      rootOf(seq, start, root, quality);
      std::vector<ChordNote> list = chordNoteList(seq, start);
      std::vector<int> was = notesOnly(list);
      int third_minor = pitchClass(root + 3), third_major = pitchClass(root + 4);
      int third = toneOf(seq, root, quality, 2), fifth = toneOf(seq, root, quality, 4);
      auto add = [&](int steps, bool above) {
        int pitch = toneOf(seq, root, quality, steps);
        if (std::any_of(list.begin(), list.end(), [pitch](const ChordNote& n) { return pitchClass(n.note) == pitch; }))
          return;
        if (static_cast<int>(list.size()) >= kMaxChordNotes)
          return;
        int at = placeTone(list, pitch, above);
        if (at >= kChordNoteLowest)
          list.push_back({ at });
      };
      switch (tone) {
        case ChordTone::kSixth: add(5, false); break;
        case ChordTone::kSeventh: add(6, false); break;
        case ChordTone::kNinth: add(1, true); break;
        case ChordTone::kSus2:
        case ChordTone::kSus4: {
          int pitch = toneOf(seq, root, quality, tone == ChordTone::kSus2 ? 1 : 3);
          bool replaced = false;
          for (ChordNote& n : list) {
            int p = pitchClass(n.note);
            if (p == third_minor || p == third_major || p == third) {
              int moved = n.note + (pitchClass(pitch - p) > 6 ? pitchClass(pitch - p) - 12 : pitchClass(pitch - p));
              if (inRange(moved)) {
                n.note = moved;
                replaced = true;
              }
            }
          }
          if (!replaced)
            add(tone == ChordTone::kSus2 ? 1 : 3, false);
          break;
        }
        case ChordTone::kTriad: {
          std::vector<ChordNote> kept;
          for (const ChordNote& n : list) {
            int p = pitchClass(n.note);
            if (p == root || p == third || p == fifth)
              kept.push_back(n);
          }
          if (kept.empty() && !list.empty())
            kept.push_back(list.front());
          list = kept;
          break;
        }
      }
      setChordNoteList(seq, start, list);
      changed = changed || notesOnly(chordNoteList(seq, start)) != was;
    }
    return changed;
  }

  bool addInterval(Sequencer& seq, const NoteSelection& picked, Interval interval, NoteSelection& added) {
    freezeNotes(seq, picked);
    added.clear();
    bool chromatic = sequenceChromatic(seq);
    auto target = [&](int note) {
      switch (interval) {
        case Interval::kThirdUp: return chromatic ? note + 4 : scaleSteps(seq, note, 2);
        case Interval::kFourthUp: return chromatic ? note + 5 : scaleSteps(seq, note, 3);
        case Interval::kFifthUp: return chromatic ? note + 7 : scaleSteps(seq, note, 4);
        case Interval::kOctaveUp: return note + 12;
        default: return note - 12;
      }
    };
    for (const auto& [start, notes] : byChord(seq, picked)) {
      std::vector<ChordNote> list = chordNoteList(seq, start), extra;
      for (const ChordNote& n : list) {
        if (!notes.count(n.note))
          continue;
        ChordNote copy = n;
        copy.note = target(n.note);
        bool there = std::any_of(list.begin(), list.end(), [&copy](const ChordNote& o) { return o.note == copy.note; });
        if (inRange(copy.note) && !there && list.size() + extra.size() < static_cast<size_t>(kMaxChordNotes)) {
          extra.push_back(copy);
          added.push_back({ start, copy.note });
        }
      }
      writeNotes(seq, start, list, extra);
    }
    added = validNotes(seq, added);
    return !added.empty();
  }

  std::vector<ChordSubstitute> chordSubstitutes(const Sequencer& seq, int start) {
    std::vector<ChordSubstitute> out;
    if (!validChord(seq, start))
      return out;
    std::vector<ChordNote> current = chordNoteList(seq, start);
    std::vector<int> current_notes = notesOnly(current);
    std::set<int> current_classes;
    for (int note : current_notes)
      current_classes.insert(pitchClass(note));
    int root = 0, quality = 0;
    rootOf(seq, start, root, quality);
    const std::vector<int>& scale = scaleOf(seq);
    bool minor_key = std::find(scale.begin(), scale.end(), 3) != scale.end() && std::find(scale.begin(), scale.end(), 4) == scale.end();
    std::set<std::set<int>> seen = { current_classes };
    auto offer = [&](int chord_root, const std::vector<int>& intervals, const std::string& suffix, const std::string& kind) {
      std::set<int> classes;
      std::vector<ChordNote> notes;
      for (int interval : intervals) {
        classes.insert(pitchClass(chord_root + interval));
        notes.push_back({ chord_root + interval });
      }
      if (!seen.insert(classes).second)
        return;
      // Voiced near the chord it would replace.
      double best = 1e9;
      std::vector<int> voiced;
      for (const std::vector<ChordNote>& trial : inversionsOf(notes)) {
        std::vector<int> to = notesOnly(trial);
        double cost = leadCost(current_notes, to);
        if (cost < best) {
          best = cost;
          voiced = to;
        }
      }
      if (voiced.empty())
        return;
      out.push_back({ noteName(seq, chord_root) + suffix, kind, voiced });
    };
    static const std::vector<int> kMajor = { 0, 4, 7 }, kMinor = { 0, 3, 7 }, kDominant = { 0, 4, 7, 10 };
    // Chords of the key sharing two notes with it: a third below and a third above.
    int place = placeInScale(seq, root);
    if (!sequenceChromatic(seq) && scale.size() == 7 && place >= 0) {
      for (int steps : { 5, 2 }) {
        int other = pitchClass(sequenceRowSemitones(seq.scale, place + steps));
        int t = pitchClass(sequenceRowSemitones(seq.scale, place + steps + 2) - other);
        int f = pitchClass(sequenceRowSemitones(seq.scale, place + steps + 4) - other);
        offer(other, { 0, t, f }, t == 3 ? (f == 6 ? "dim" : "m") : "", "In the key, shares two notes");
      }
    }
    // The same root, major for minor or minor for major.
    offer(root, quality == 1 || quality == 2 ? kMajor : kMinor, quality == 1 || quality == 2 ? "" : "m", "Borrowed: the other quality");
    // Leading into the chord after it: its dominant, and the dominant a tritone away.
    int next = chordAfter(seq, start);
    if (next >= 0) {
      int next_root = 0, next_quality = 0;
      rootOf(seq, next, next_root, next_quality);
      offer(pitchClass(next_root + 7), kDominant, "7", "Leads to the next chord (its V7)");
      offer(pitchClass(next_root + 1), kDominant, "7", "Tritone substitute into the next chord");
    }
    // Borrowed from the parallel key.
    if (minor_key) {
      offer(5, kMajor, "", "Borrowed from major (IV)");
      offer(7, kMajor, "", "Borrowed from harmonic minor (V)");
      offer(1, kMajor, "", "Neapolitan (bII)");
    }
    else {
      offer(5, kMinor, "m", "Borrowed from minor (iv)");
      offer(8, kMajor, "", "Borrowed from minor (bVI)");
      offer(10, kMajor, "", "Borrowed from minor (bVII)");
    }
    // Suspended.
    offer(root, { 0, 2, 7 }, "sus2", "Suspended");
    offer(root, { 0, 5, 7 }, "sus4", "Suspended");
    return out;
  }

  void applySubstitute(Sequencer& seq, int start, const ChordSubstitute& substitute) {
    if (!validChord(seq, start) || substitute.notes.empty())
      return;
    std::vector<ChordNote> list;
    for (int note : substitute.notes)
      list.push_back({ note });
    setChordNoteList(seq, start, list);
    // Its degree follows its root where the scale has it (for the drawer and the numeral).
    SequenceChord& chord = seq.current().chords[static_cast<size_t>(start)];
    std::vector<int> notes(chord.notes.begin(), chord.notes.begin() + chord.note_count);
    int root = 0;
    const Template* shape = nullptr;
    if (detect(notes, root, shape)) {
      if (sequenceChromatic(seq)) {
        chord.degree = root;
        chord.quality = shape->quality;
      }
      else if (placeInScale(seq, root) >= 0)
        chord.degree = placeInScale(seq, root);
    }
  }

  void refitPlacedNotes(Sequencer& seq, int old_scale) {
    if (old_scale == seq.scale)
      return;
    const std::vector<int>& was = scaleNotesOf(old_scale);
    const std::vector<int>& now = scaleOf(seq);
    bool to_chromatic = now.size() == 12, from_chromatic = was.size() == 12;
    if (to_chromatic)
      return; // every note is in a chromatic scale
    int shown = seq.pattern;
    for (int pattern = 0; pattern < kSequencePatterns; ++pattern) {
    seq.pattern = pattern; // every pattern's notes, not only the one shown
    for (int start : chordStarts(seq)) {
      if (seq.current().chords[static_cast<size_t>(start)].note_count == 0)
        continue;
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (ChordNote& n : list) {
        int pitch = pitchClass(n.note);
        int place = -1;
        for (size_t i = 0; i < was.size(); ++i)
          if (pitchClass(was[i]) == pitch)
            place = static_cast<int>(i);
        int moved = n.note;
        if (from_chromatic || place < 0)
          moved = nearestInScale(seq, n.note);
        else {
          int mapped = static_cast<int>(static_cast<long long>(place) * static_cast<long long>(now.size()) / static_cast<long long>(was.size()));
          moved = n.note - pitch + now[static_cast<size_t>(std::clamp(mapped, 0, static_cast<int>(now.size()) - 1))];
        }
        if (inRange(moved))
          n.note = moved;
      }
      setChordNoteList(seq, start, list);
    }
    }
    seq.pattern = shown;
  }

  std::string placedChordName(const Sequencer& seq, const SequenceChord& chord) {
    if (chord.note_count <= 0)
      return sequenceChordName(seq, chord);
    std::vector<int> notes(chord.notes.begin(), chord.notes.begin() + chord.note_count);
    int root = 0;
    const Template* shape = nullptr;
    if (!detect(notes, root, shape)) {
      // No chord these: the notes, lowest first (a few).
      std::string names;
      std::vector<int> sorted = notes;
      std::sort(sorted.begin(), sorted.end());
      for (size_t i = 0; i < sorted.size() && i < 3; ++i)
        names += (i ? " " : "") + noteName(seq, sorted[i]);
      return names;
    }
    std::string name = noteName(seq, root) + shape->suffix;
    int bass = pitchClass(*std::min_element(notes.begin(), notes.end()));
    if (bass != root)
      name += "/" + noteName(seq, bass);
    return name;
  }

  std::string placedChordNumeral(const Sequencer& seq, const SequenceChord& chord) {
    if (chord.note_count <= 0)
      return sequenceChordNumeral(seq, chord);
    std::vector<int> notes(chord.notes.begin(), chord.notes.begin() + chord.note_count);
    int root = 0;
    const Template* shape = nullptr;
    if (!detect(notes, root, shape))
      return "?";
    static const char* const kUpper[] = { "I", "II", "III", "IV", "V", "VI", "VII" };
    static const char* const kUpperChromatic[] = { "I", "bII", "II", "bIII", "III", "IV", "bV", "V", "bVI", "VI", "bVII", "VII" };
    std::string numeral;
    const std::vector<int>& scale = scaleOf(seq);
    int place = placeInScale(seq, root);
    if (sequenceChromatic(seq) || scale.size() != 7)
      numeral = kUpperChromatic[root];
    else if (place >= 0)
      numeral = kUpper[place];
    else {
      int above = placeInScale(seq, root + 1), below = placeInScale(seq, root - 1);
      numeral = above >= 0 ? std::string("b") + kUpper[above] : below >= 0 ? std::string("#") + kUpper[below] : kUpperChromatic[root];
    }
    bool lower = shape->quality == 1 || shape->quality == 2;
    if (lower)
      for (char& c : numeral)
        if (c == 'I' || c == 'V')
          c = static_cast<char>(c - 'A' + 'a');
    std::string suffix = shape->suffix;
    if (lower && !suffix.empty() && suffix[0] == 'm' && suffix.rfind("maj", 0) != 0)
      suffix = suffix.substr(1); // the lower case says minor
    if (suffix == "dim")
      suffix = "\xc2\xb0";
    else if (suffix == "dim7")
      suffix = "\xc2\xb0" "7";
    else if (suffix == "7b5")
      suffix = "\xc3\xb8" "7";
    else if (suffix == "aug")
      suffix = "+";
    else if (suffix == "Maj7")
      suffix = "maj7";
    return numeral + suffix;
  }

  // ---------------------------------------------------------------- phase 3

  bool moveNoteStarts(Sequencer& seq, const NoteSelection& picked, float delta) {
    freezeNotes(seq, picked);
    bool changed = false;
    for (const auto& [start, notes] : byChord(seq, picked)) {
      int span = chordSpan(seq, start);
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (ChordNote& n : list) {
        if (!notes.count(n.note))
          continue;
        float length = effectiveLength(n, span);
        float moved = std::clamp(n.start + delta, 0.0f, std::max(0.0f, span - kShortestChordNote));
        if (std::abs(moved - n.start) < 1e-5f)
          continue;
        // Moved earlier, a note that ran to the end keeps its length (it no longer reaches it).
        if (n.length <= 0.0f && delta < 0.0f)
          n.length = length;
        n.start = moved;
        if (n.length > 0.0f)
          n.length = std::min(n.length, span - moved);
        changed = true;
      }
      setChordNoteList(seq, start, list);
    }
    return changed;
  }

  bool resizeNotes(Sequencer& seq, const NoteSelection& picked, float delta) {
    freezeNotes(seq, picked);
    bool changed = false;
    for (const auto& [start, notes] : byChord(seq, picked)) {
      int span = chordSpan(seq, start);
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (ChordNote& n : list) {
        if (!notes.count(n.note))
          continue;
        float length = effectiveLength(n, span);
        float sized = std::clamp(length + delta, kShortestChordNote, std::max(kShortestChordNote, span - n.start));
        if (std::abs(sized - length) < 1e-5f)
          continue;
        n.length = sized;
        changed = true;
      }
      setChordNoteList(seq, start, list);
    }
    return changed;
  }

  bool setNoteTiming(Sequencer& seq, const Sequencer& before, const NoteSelection& picked, NoteRef dragged, float start_delta,
                     float length_delta) {
    NoteSelection moving = validNotes(before, picked);
    if (std::find(moving.begin(), moving.end(), dragged) == moving.end())
      moving = validNotes(before, { dragged });
    if (moving.empty())
      return false;
    for (int start : chordsOf(moving)) {
      int span = chordSpan(before, start);
      std::vector<ChordNote> list = chordNoteList(before, start);
      for (ChordNote& n : list) {
        if (std::find(moving.begin(), moving.end(), NoteRef{ start, n.note }) == moving.end())
          continue;
        float length = effectiveLength(n, span);
        float moved = std::clamp(n.start + start_delta, 0.0f, std::max(0.0f, span - kShortestChordNote));
        if (length_delta != 0.0f)
          n.length = std::clamp(length + length_delta, kShortestChordNote, std::max(kShortestChordNote, span - moved));
        else if (n.length > 0.0f)
          n.length = std::min(n.length, span - moved);
        else if (start_delta < 0.0f)
          n.length = length;
        n.start = moved;
      }
      setChordNoteList(seq, start, list);
    }
    return true;
  }

  bool strumChords(Sequencer& seq, const std::vector<int>& starts, Strum direction, float amount) {
    freeze(seq, starts);
    bool changed = false;
    int order = 0;
    for (int start : validStarts(seq, starts)) {
      std::vector<ChordNote> list = chordNoteList(seq, start); // lowest first
      int span = chordSpan(seq, start);
      size_t n = list.size();
      float gap = std::max(0.0f, amount);
      if (n > 1 && (n - 1) * gap > span - kShortestChordNote)
        gap = std::max(0.0f, (span - kShortestChordNote) / static_cast<float>(n - 1));
      bool up = direction == Strum::kUp || (direction == Strum::kAlternate && order % 2 == 0);
      for (size_t i = 0; i < n; ++i) {
        list[i].start = gap * static_cast<float>(up ? i : n - 1 - i);
        list[i].length = 0.0f; // each rings to the chord's end
      }
      setChordNoteList(seq, start, list);
      changed = true;
      order++;
    }
    return changed;
  }

  bool humaniseChords(Sequencer& seq, const std::vector<int>& starts, float amount, unsigned seed) {
    freeze(seq, starts);
    amount = std::clamp(amount, 0.0f, 1.0f);
    if (amount <= 0.0f)
      return false;
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      std::mt19937 random(seed * 2654435761u + static_cast<unsigned>(start) * 40503u);
      std::uniform_real_distribution<float> unit(0.0f, 1.0f);
      int span = chordSpan(seq, start);
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (ChordNote& n : list) {
        // Mostly a little late, now and then a little early (where there is room).
        float drift = (unit(random) - 0.3f) * 0.4f * amount;
        n.start = std::clamp(n.start + drift, 0.0f, std::max(0.0f, span - kShortestChordNote));
        n.level = std::clamp(n.level * (1.0f + (unit(random) - 0.5f) * 0.4f * amount), 0.05f, 1.0f);
      }
      setChordNoteList(seq, start, list);
      changed = true;
    }
    return changed;
  }

  bool resetTiming(Sequencer& seq, const std::vector<int>& starts) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (ChordNote& n : list) {
        changed = changed || n.start > 0.0f || n.length > 0.0f;
        n.start = 0.0f;
        n.length = 0.0f;
      }
      setChordNoteList(seq, start, list);
    }
    return changed;
  }

  int splitChord(Sequencer& seq, int start) {
    int span = chordSpan(seq, start);
    if (span < 2)
      return -1;
    std::vector<ChordNote> list = chordNoteList(seq, start);
    for (ChordNote& n : list) {
      n.start = 0.0f;
      n.length = 0.0f;
    }
    int half = span / 2;
    SequencePattern& pattern = seq.current();
    SequenceChord second = pattern.chords[static_cast<size_t>(start)];
    pattern.chords[static_cast<size_t>(start)].length = half;
    second.length = span - half;
    pattern.chords[static_cast<size_t>(start + half)] = second;
    setChordNoteList(seq, start, list);
    setChordNoteList(seq, start + half, list);
    return start + half;
  }

  bool joinChords(Sequencer& seq, const std::vector<int>& starts) {
    std::vector<int> chosen = validStarts(seq, starts);
    if (chosen.empty())
      return false;
    SequencePattern& pattern = seq.current();
    bool changed = false;
    auto absorb = [&](int start) {
      int next = chordAfter(seq, start);
      if (next < 0)
        return false;
      int length = chordSpan(seq, start) + chordSpan(seq, next);
      pattern.chords[static_cast<size_t>(next)] = {};
      pattern.chords[static_cast<size_t>(start)].length = length;
      return true;
    };
    if (chosen.size() == 1)
      return absorb(chosen.front());
    // Several: each run of chords one after another becomes one.
    std::set<int> picked(chosen.begin(), chosen.end());
    for (int start : chosen) {
      if (!validChord(seq, start))
        continue;
      while (true) {
        int next = chordAfter(seq, start);
        if (next < 0 || !picked.count(next))
          break;
        absorb(start);
        changed = true;
      }
    }
    return changed;
  }

  bool legatoChords(Sequencer& seq, const std::vector<int>& starts) {
    freeze(seq, starts);
    bool changed = false;
    SequencePattern& pattern = seq.current();
    for (int start : validStarts(seq, starts)) {
      int end = kSequenceSteps;
      for (int at = start + 1; at < kSequenceSteps; ++at)
        if (pattern.chords[static_cast<size_t>(at)].length > 0) {
          end = at;
          break;
        }
      if (end == kSequenceSteps && start < pattern.length)
        end = pattern.length; // the last chord to the pattern's end
      std::vector<ChordNote> list = chordNoteList(seq, start);
      pattern.chords[static_cast<size_t>(start)].length = std::max(1, end - start);
      for (ChordNote& n : list)
        n.length = 0.0f;
      setChordNoteList(seq, start, list);
      changed = true;
    }
    return changed;
  }

  // ---------------------------------------------------------------- phase 4

  void setNoteChances(Sequencer& seq, const NoteSelection& picked, float chance) {
    freezeNotes(seq, picked);
    for (const auto& [start, notes] : byChord(seq, picked)) {
      std::vector<ChordNote> list = chordNoteList(seq, start);
      for (ChordNote& n : list)
        if (notes.count(n.note))
          n.chance = std::clamp(chance, 0.0f, 1.0f);
      setChordNoteList(seq, start, list);
    }
  }

  bool setChordRhythm(Sequencer& seq, const std::vector<int>& starts, int rhythm) {
    rhythm = std::clamp(rhythm, 0, static_cast<int>(sequenceRhythms().size()) - 1);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      SequenceChord& chord = seq.current().chords[static_cast<size_t>(start)];
      changed = changed || chord.rhythm != rhythm;
      chord.rhythm = rhythm;
    }
    return changed;
  }

  bool arpeggiateChords(Sequencer& seq, const std::vector<int>& starts, Arpeggio style, unsigned seed) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      std::vector<ChordNote> list = chordNoteList(seq, start); // lowest first
      size_t n = list.size();
      if (n == 0)
        continue;
      int span = chordSpan(seq, start);
      float slot = std::max(kShortestChordNote, static_cast<float>(span) / static_cast<float>(n));
      std::vector<size_t> order(n);
      std::iota(order.begin(), order.end(), 0);
      if (style == Arpeggio::kDown || style == Arpeggio::kDownHeld)
        std::reverse(order.begin(), order.end());
      else if (style == Arpeggio::kRandom) {
        std::mt19937 random(seed * 2654435761u + static_cast<unsigned>(start));
        std::shuffle(order.begin(), order.end(), random);
      }
      bool held = style == Arpeggio::kUpHeld || style == Arpeggio::kDownHeld;
      for (size_t k = 0; k < n; ++k) {
        ChordNote& note = list[order[k]];
        note.start = std::min(slot * static_cast<float>(k), std::max(0.0f, span - kShortestChordNote));
        note.length = held ? 0.0f : slot;
      }
      setChordNoteList(seq, start, list);
      changed = true;
    }
    return changed;
  }

  bool connectChords(Sequencer& seq, const std::vector<int>& starts) {
    bool changed = false;
    std::map<int, std::vector<int>> next_of;
    for (int start : validStarts(seq, starts)) {
      int next = chordAfter(seq, start);
      if (next >= 0)
        next_of[start] = notesOnly(chordNoteList(seq, next));
    }
    freeze(seq, starts);
    for (int start : validStarts(seq, starts)) {
      if (!next_of.count(start))
        continue;
      std::vector<ChordNote> list = chordNoteList(seq, start);
      std::vector<int> next_notes = next_of[start];
      if (list.empty() || next_notes.empty() || static_cast<int>(list.size()) >= kMaxChordNotes)
        continue;
      int from = notesOnly(list).back(), to = next_notes.back();
      if (std::abs(to - from) <= 2)
        continue; // a step apart already: nothing to pass through
      // The note of the scale between them nearest halfway.
      double halfway = (from + to) / 2.0;
      int passing = kChordNoteLowest - 1;
      double distance = 1e9;
      for (int note = std::min(from, to) + 1; note < std::max(from, to); ++note) {
        bool taken = std::any_of(list.begin(), list.end(), [note](const ChordNote& n) { return n.note == note; });
        if (!noteInScale(seq, note) || taken || !inRange(note))
          continue;
        if (std::abs(note - halfway) < distance) {
          distance = std::abs(note - halfway);
          passing = note;
        }
      }
      if (passing < kChordNoteLowest)
        continue;
      int span = chordSpan(seq, start);
      ChordNote pass;
      pass.note = passing;
      pass.start = std::max(0.0f, static_cast<float>(span) - std::min(1.0f, span / 2.0f));
      list.push_back(pass);
      setChordNoteList(seq, start, list);
      changed = true;
    }
    return changed;
  }

  bool addBass(Sequencer& seq, const std::vector<int>& starts) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      std::vector<ChordNote> list = chordNoteList(seq, start);
      if (list.empty() || static_cast<int>(list.size()) >= kMaxChordNotes)
        continue;
      int root = 0, quality = 0;
      rootOf(seq, start, root, quality);
      int lowest = notesOnly(list).front();
      int bass = lowest - 1;
      while (pitchClass(bass) != root)
        bass--;
      if (!inRange(bass))
        continue;
      list.push_back({ bass });
      setChordNoteList(seq, start, list);
      changed = true;
    }
    return changed;
  }

  bool addTopLine(Sequencer& seq, const std::vector<int>& starts, unsigned seed) {
    freeze(seq, starts);
    bool changed = false;
    for (int start : validStarts(seq, starts)) {
      std::vector<ChordNote> list = chordNoteList(seq, start);
      if (list.empty())
        continue;
      int span = chordSpan(seq, start);
      int top = notesOnly(list).back();
      // The notes of the chord over its top, and the scale's between them.
      std::set<int> classes;
      for (const ChordNote& n : list)
        classes.insert(pitchClass(n.note));
      std::vector<int> tones, passing;
      for (int note = top + 1; note <= std::min(kChordNoteHighest, top + 12); ++note) {
        if (classes.count(pitchClass(note)))
          tones.push_back(note);
        else if (noteInScale(seq, note))
          passing.push_back(note);
      }
      if (tones.empty() && passing.empty())
        continue;
      std::mt19937 random(seed * 2654435761u + static_cast<unsigned>(start) * 7919u);
      int wanted = span >= 8 ? 3 : 2;
      float each = static_cast<float>(span) / static_cast<float>(wanted + 1);
      int added = 0;
      for (int k = 0; k < wanted && static_cast<int>(list.size()) < kMaxChordNotes; ++k) {
        // Chord tones on the strong places, a passing note now and then.
        const std::vector<int>& from = (k % 2 == 1 && !passing.empty()) || tones.empty() ? passing : tones;
        int note = from[static_cast<size_t>(random() % from.size())];
        if (std::any_of(list.begin(), list.end(), [note](const ChordNote& n) { return n.note == note; }))
          continue;
        ChordNote line;
        line.note = note;
        line.start = each * static_cast<float>(k + 1);
        line.length = std::max(kShortestChordNote, each * 0.9f);
        line.level = 0.8f;
        list.push_back(line);
        added++;
      }
      if (added == 0)
        continue;
      setChordNoteList(seq, start, list);
      changed = true;
    }
    return changed;
  }
} // namespace modulith::patch
