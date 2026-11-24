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

// Editing the Chords mode's chords note by note, as the advanced piano roll does: selecting,
// transposing, copying, inverting and voicing, chord tones and substitutions, each note's
// timing (strums, arpeggios, humanising), rhythms and chance, and lines drawn from the
// chords. Each works on the pattern shown and leaves the chords it touches with their notes
// placed by hand (lowest first, each note's level, timing and chance kept with it).
//
// Notes are in semitones from the sequencer's root, as SequenceChord::notes are. A chord is
// named by the step it starts on.

#pragma once

#include "patch.h"

#include <string>
#include <vector>

namespace modulith::patch {
  // The notes the roll shows and edits: an octave under the root to two over.
  constexpr int kChordNoteLowest = -12;
  constexpr int kChordNoteHighest = 23;
  constexpr int kMaxChordNotes = 8;
  // The shortest a note's timing makes it, in steps.
  constexpr float kShortestChordNote = 0.25f;

  // A note of a chord with what goes with it.
  struct ChordNote {
      int note = 0;
      float level = 1.0f;
      float start = 0.0f; // steps after the chord's start
      float length = 0.0f; // steps; 0 to the chord's end
      float chance = 1.0f;
      bool operator==(const ChordNote&) const = default;
  };
  // A note picked in the roll: its chord (the step it starts on) and its note.
  struct NoteRef {
      int chord = -1;
      int note = 0;
      bool operator==(const NoteRef&) const = default;
      bool operator<(const NoteRef& other) const { return chord != other.chord ? chord < other.chord : note < other.note; }
  };
  using NoteSelection = std::vector<NoteRef>;

  // ---- The chords and their notes ----
  // The steps chords start on, in order.
  std::vector<int> chordStarts(const Sequencer& seq);
  // How many steps a chord lasts (to its end, or where the next one starts); 0 if none starts there.
  int chordSpan(const Sequencer& seq, int start);
  // A chord's notes as they sound (placed by hand, or worked out), lowest first, with theirs.
  std::vector<ChordNote> chordNoteList(const Sequencer& seq, int start);
  // Places a chord's notes by hand: sorted, a note given twice kept once (the first given),
  // at most eight (the lowest), each note's timing kept inside the chord. None removes the chord.
  void setChordNoteList(Sequencer& seq, int start, std::vector<ChordNote> notes);
  // Every note of every chord.
  NoteSelection allChordNotes(const Sequencer& seq);
  // The picked notes that still exist, sorted and once each.
  NoteSelection validNotes(const Sequencer& seq, const NoteSelection& picked);
  // The picked notes in time order (then by pitch).
  NoteSelection orderedByTime(const Sequencer& seq, const NoteSelection& picked);
  // A chord back to working out its notes: those placed by hand, and their timing and chance, gone.
  void makeAutomatic(SequenceChord& chord);
  // The chords the picked notes are in, in order.
  std::vector<int> chordsOf(const NoteSelection& picked);
  // The notes inside a box of steps [from, to) and notes [low, high].
  NoteSelection notesInBox(const Sequencer& seq, float from, float to, int low, int high);

  // After an edit (from `before`): the automatic chords it did not change, which would now be
  // voiced again from the chord before them, keep the notes they had (fixed as placed by hand),
  // so moving one note moves nothing else in the progression.
  void keepOtherVoicings(Sequencer& seq, const Sequencer& before);

  // ---- The scale ----
  bool noteInScale(const Sequencer& seq, int note);
  // The next note of the scale above (direction > 0) or below; in a chromatic scale, a semitone.
  int scaleStep(const Sequencer& seq, int note, int direction);
  // The note of the scale nearest (a tie goes down).
  int nearestInScale(const Sequencer& seq, int note);
  // The scale's note `steps` places above (or below) `note`, counted from where it sits in the
  // scale (a note between goes to the next first).
  int scaleSteps(const Sequencer& seq, int note, int steps);

  // ---- Phase 1: selection editing ----
  enum class Transpose { kScaleStep, kSemitone, kOctave };
  // Moves the picked notes up (direction > 0) or down. Nothing moves if any would leave the
  // roll. A note landing on one its chord has merges with it. The notes as they now are.
  bool transposeNotes(Sequencer& seq, const NoteSelection& picked, Transpose how, int direction, NoteSelection& moved);
  // Moves each picked note to `note + delta` (snapped to the scale when `snap`), as a drag.
  bool shiftNotes(Sequencer& seq, const NoteSelection& picked, int delta, bool snap, NoteSelection& moved);
  // Copies the picked notes up by `delta` semitones, keeping the originals (Alt-drag).
  bool copyNotesBy(Sequencer& seq, const NoteSelection& picked, int delta, NoteSelection& added);
  // Takes the picked notes out; a chord with none left goes.
  void deleteNotes(Sequencer& seq, const NoteSelection& picked);
  // The clipboard: each chord's picked notes, in order.
  using ChordClipboard = std::vector<std::vector<ChordNote>>;
  ChordClipboard copyNotes(const Sequencer& seq, const NoteSelection& picked);
  // Into the chord at `target` and those after it, one copied chord each (with the notes they
  // have). The notes pasted.
  NoteSelection pasteNotes(Sequencer& seq, const ChordClipboard& clipboard, int target);
  // Duplicates the steps from the first chord to the end of the last right after them
  // (replacing what was there, lengthening the pattern to hold them). The new chords' starts.
  std::vector<int> duplicateChords(Sequencer& seq, const std::vector<int>& starts);
  // Inverts each chord up (its lowest note up an octave) or down (its highest down one).
  bool invertChords(Sequencer& seq, const std::vector<int>& starts, int direction);
  // Each picked note off the scale to the nearest on it.
  bool fitToScale(Sequencer& seq, const NoteSelection& picked);
  // Sets the picked notes' levels: `level` for all, or a ramp from the first (by time, then
  // pitch) to the last when `ramp_from` >= 0.
  void setNoteLevels(Sequencer& seq, const NoteSelection& picked, float level, float ramp_from = -1.0f);
  // Moves the picked notes' levels by `delta` from what they were in `before` (a drag of one).
  void offsetNoteLevels(Sequencer& seq, const Sequencer& before, const NoteSelection& picked, float delta);

  // ---- Phase 2: chords ----
  enum class Voicing { kClose, kOpen, kDrop2, kDrop3, kDrop24, kSpread };
  bool voiceChords(Sequencer& seq, const std::vector<int>& starts, Voicing voicing);
  // Each chord (after the one before it) in the inversion and octave that moves least.
  bool voiceLeadChords(Sequencer& seq, const std::vector<int>& starts);
  enum class ChordTone { kSixth, kSeventh, kNinth, kSus2, kSus4, kTriad };
  bool setChordTone(Sequencer& seq, const std::vector<int>& starts, ChordTone tone);
  enum class Interval { kThirdUp, kFourthUp, kFifthUp, kOctaveUp, kOctaveDown };
  bool addInterval(Sequencer& seq, const NoteSelection& picked, Interval interval, NoteSelection& added);
  // What a chord could be swapped for: a name, why, and its notes voiced near it.
  struct ChordSubstitute {
      std::string name;
      std::string kind;
      std::vector<int> notes;
  };
  std::vector<ChordSubstitute> chordSubstitutes(const Sequencer& seq, int start);
  void applySubstitute(Sequencer& seq, int start, const ChordSubstitute& substitute);
  // The scale changed (from `old_scale`): notes placed by hand keep their places in it.
  void refitPlacedNotes(Sequencer& seq, int old_scale);
  // A chord's name and numeral from its notes, when they were placed by hand (else the
  // name its degree gives). "C/E" when another note is under the root.
  std::string placedChordName(const Sequencer& seq, const SequenceChord& chord);
  std::string placedChordNumeral(const Sequencer& seq, const SequenceChord& chord);

  // ---- Phase 3: timing ----
  // Moves the picked notes' starts by `delta` steps, inside their chords.
  bool moveNoteStarts(Sequencer& seq, const NoteSelection& picked, float delta);
  // Lengthens (or shortens) the picked notes by `delta` steps, inside their chords.
  bool resizeNotes(Sequencer& seq, const NoteSelection& picked, float delta);
  // Sets one note's start and length (a drag in the roll), each picked note following by
  // the same change when `picked` holds it.
  bool setNoteTiming(Sequencer& seq, const Sequencer& before, const NoteSelection& picked, NoteRef dragged, float start_delta, float length_delta);
  enum class Strum { kUp, kDown, kAlternate };
  // Spreads each chord's notes `amount` steps apart (fitted inside the chord); 0 clears.
  bool strumChords(Sequencer& seq, const std::vector<int>& starts, Strum direction, float amount);
  // A little early or late, a little louder or softer: `amount` 0 .. 1, the same every time for a seed.
  bool humaniseChords(Sequencer& seq, const std::vector<int>& starts, float amount, unsigned seed);
  bool resetTiming(Sequencer& seq, const std::vector<int>& starts);
  // Splits a chord in two at its middle (both with its notes). The second's start, or -1.
  int splitChord(Sequencer& seq, int start);
  // Each chord with the one right after it (it keeps its notes, the length of both).
  bool joinChords(Sequencer& seq, const std::vector<int>& starts);
  // Each chord lasts to the next (or the pattern's end), its notes to its end.
  bool legatoChords(Sequencer& seq, const std::vector<int>& starts);

  // ---- Phase 4: ideas ----
  void setNoteChances(Sequencer& seq, const NoteSelection& picked, float chance);
  bool setChordRhythm(Sequencer& seq, const std::vector<int>& starts, int rhythm);
  enum class Arpeggio { kUp, kDown, kUpHeld, kDownHeld, kRandom };
  bool arpeggiateChords(Sequencer& seq, const std::vector<int>& starts, Arpeggio style, unsigned seed);
  // A passing note at the end of each chord, on the way from its top note to the next chord's.
  bool connectChords(Sequencer& seq, const std::vector<int>& starts);
  // The chord's root under it.
  bool addBass(Sequencer& seq, const std::vector<int>& starts);
  // A short line over each chord, from its notes and the scale (the same for a seed).
  bool addTopLine(Sequencer& seq, const std::vector<int>& starts, unsigned seed);
} // namespace modulith::patch
