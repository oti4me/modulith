---
title: Sequencer page
nav_order: 7
description: "The step sequencer, arpeggiator and chord player: patterns, scales, keys and trigger options, generating, MIDI export and modulation lanes."
---

# Sequencer page
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## Overview

The **SEQUENCER** tab holds a note sequencer with three modes, and below it up to eight
**modulation lanes**.

![The Sequencer page]({{ '/assets/images/sequencer-page.png' | relative_url }})

| Mode | What it plays |
|:--|:--|
| **Sequencer** | A pattern of notes you write on a grid of the scale. |
| **Arpeggiator** | The keys you hold, one step at a time. |
| **Chords** | A progression of chords you build in the scale. |

The page is laid out like the Synth page: a bar along the top, the settings in sections down
the left, and the rows of steps on the right.

{: .note }
The sequencer is off until you switch it on with the dot at the left of its top bar. While it
is on, the keys you play run the sequencer instead of playing their notes directly. It is not
saved with a preset until you have touched it, and while it is on, loading a preset keeps
your sequencer settings.

## The top bar

| Part | What it does |
|:--|:--|
| **On/off dot** | Switches the sequencer on or off. |
| **Sequencer**, **Arpeggiator**, **Chords** | The mode. |
| **Play indicator** | Lit green while the sequencer plays. During a latched run it shows a red square: click it to stop. |
| **Position, time signature, BPM** | Where the host is, and the tempo the sequencer follows. **FROM DAW** shows while it follows the host's transport. |
| **PATTERN A, B, C, D** | Four patterns. Click one to play and edit it. A pattern you have never written is dimmed. Right-click a pattern for **Copy to** another pattern, **Clear the Notes** and **Reset to a New Pattern**. |
| **Reset** | Back to the defaults: the current pattern, its chords (in Chords mode), or **The Whole Sequencer**. |
| **Die** | Randomises every row of the current pattern. |
| **MIDI** | Drag it onto a track in your DAW to drop the pattern there as MIDI. Click it to save it as a `.mid` file instead. |
| **Expand** | Opens the sequencer large, over the whole window, with the keyboard along its foot. Click again or press **Escape** to go back. Right-click it to choose the large view's size: 120%, 140%, 160%, 180% or 200%. |

The panel icon at the top of the settings column folds the settings away to a narrow
**SETTINGS** strip, giving the rows more room. Click it again, or double-click the strip, to
bring them back.

## Settings

### Playback (every mode)

| Control | What it does |
|:--|:--|
| **RATE** | How long each step lasts: 1/32, 1/16T, 1/16, 1/8T, 1/8, 1/4T, 1/4, 1/2, 1 bar, 2 bars or 4 bars. Drag it, or click it for the list. |
| **SWING** | How late every second step is. |
| **GATE** | Scales the length of every step (from 10% to 200%). |
| **Direction** | The order the steps play in: **Forward**, **Backward**, **Pendulum**, **Free Random** (any step), **Random Walk** (a step on or back) or **Scatter Random** (every step once a pass, shuffled). |
| **Steps** | How many steps the pattern has (1 to 16): **-** and **+**, or click the number for a list. |

### Trigger and Keys (Sequencer mode)

**TRIGGER** decides what runs the sequencer:

- **Transport**: it plays whenever your DAW plays, from the root note. A key held transposes
  it.
- **Keys**: only a key held runs it.

**KEYS** decides what the keys do:

- **Transpose**: the key you hold becomes the root.
- **Fixed**: any key plays the pattern as written.
- **Latch**: it keeps playing after you let go of the keys, until you click the stop button.

While the host is playing, the pattern is locked to the host's position. While it is stopped,
the pattern runs from the first key.

### Scale (Sequencer and Chords modes)

In Chords mode this section is called **KEY**.

- **Root**: the note the rows are named from (and played from when Keys is Fixed). Click for a
  list, grouped by octave, or click a key on the small keyboard to set the root.
- **Scale**: **Major**, **Minor**, **Dorian**, **Phrygian**, **Lydian**, **Mixolydian**,
  **Harmonic Minor**, **Major Pentatonic**, **Minor Pentatonic**, **Blues** or **Chromatic**.
  The small keyboard marks the scale's notes and lights the root.
- **Die**: a random key (a root and a scale).
- **Detect key from what you play**: click it, play a phrase or some chords, then click again.
  The root and scale are set to fit what you played.

In Chords mode this section also shows the trigger and keys setting as one button
(for example *Transport · Transpose*); click it to change either.

### Generate (Sequencer mode)

Makes a new pattern.

- Choose the shape it takes: **Random**, **Rising**, **Falling**, **Arch**, **Pedal** or
  **Leaps**.
- Click the die to generate.
- **Keep the rhythm**: change only the notes, not which steps play or how long they are.

### Export (Sequencer mode)

**Drag to your DAW**: drag this onto a track to drop one pass of the pattern there as MIDI, or
click it to save the pass as a MIDI file. The file carries the tempo and time signature.

### Arpeggio and Keys (Arpeggiator mode)

- **ARPEGGIO** style: **Up** (from the lowest key, octave by octave), **Down**, **Up & Down**,
  **Random** (any key each step), **As Played** (in the order the keys went down) or **Chord**
  (all the keys together, an octave up each step).
- **OCTAVES**: how many octaves it climbs, 1 to 4.
- **KEYS**: **Held** (the keys you hold are played) or **Latch** (they keep playing after you
  let go). The stop button ends a latched run.
- **Plays with the DAW too**: while the DAW plays, it runs from the root's chord with no key
  held. A chord you hold takes over.
- **GENERATE**: **All rows** randomises every row (the keys you hold are still the notes).
  **New each pass**: each time round, the rows are randomised afresh (rows you have written
  are kept).

### Performance and Voicing (Chords mode)

- **PERFORMANCE**: **Block** (each chord at once), **Strum** (its notes one after another, low
  to high) or **Arpeggio** (a note a step at a time, with its own style and octaves).
  **STRUM** sets how far apart a strum's notes are (up to 80 ms); **HUMANISE** loosens the
  timing and velocity.
- **VOICING**: **Close** (the chord's notes only), **Root Below** (its root an octave under
  it) or **Wide** (spread out).
- **COLOUR**: **Triads**, **Sevenths** or **Ninths**, for every chord that does not choose its
  own.
- **Smooth voice leading**: chords left on Auto move as little as they can from the chord
  before. Off, each chord is played in root position.

## The rows

The right-hand section has a row for each property of a step, with bar numbers along the top
and a marker over the step that is playing.

| Row | What it holds |
|:--|:--|
| **NOTE** | The notes of each step, on a grid of the scale (13 rows, from the root up). A step can hold several notes. In Arpeggiator mode this row shows the style instead (the keys you hold are the notes); in Chords mode it is the **PROGRESSION**. |
| **OCTAVE** | Each step's octave, from -2 to +2. Drag up or down. |
| **VELOCITY** | Each step's velocity. |
| **GATE** | Each step's length. Over 100% it ties into the next step. |
| **REPEAT** | How many times the step is struck within its length, 1 to 4. Click to step through. |
| **CHANCE** | How likely the step is to play. |

**Writing notes.** Click an empty cell on the note grid to add a note, or click a note to
remove it. Dragging from an empty cell draws notes; dragging from a note rubs them out. Drag
the end of a note to change its length.

**Row tools.** Each row has a die (randomise this row), its length, and a reset button (back to
the defaults). A row can have **its own length**, so it goes round against the notes: right-click
the row (or its label) and choose a length, or **Follow the pattern**.

## Chords mode

![Chords mode]({{ '/assets/images/sequencer-chords.png' | relative_url }})

In Chords mode the top row is the **PROGRESSION**. A new pattern starts with four chords of
four steps each.

- **Add a chord**: click an empty step. The chord starts there.
- **Choose or change a chord**: click it to open its **drawer** at the right.
- **Move a chord**: drag it to another step (it swaps with a chord already there).
- **Change its length**: drag its edge.
- **Generate**: the button over the rows makes a new progression, each chord one that often
  follows the last.
- **Right-click a chord** for **Change...**, **Automatic Notes** (when its notes were placed by
  hand), **Remove Chord** and **Remove All Chords**.

Under the chords, the **VOICE LEADING** strip draws each chord's notes as they are voiced; click
there to choose a chord.

### The chord drawer

The drawer's heading names the chord and the steps it covers. **Remove** takes the chord out;
the **X** (or **Escape**) closes the drawer.

| Section | What it sets |
|:--|:--|
| **CHORD** (or **NOTE** in a chromatic scale) | Which note of the scale the chord is built on, shown as a numeral (I, ii, ...) and a name. |
| **QUALITY** (chromatic scale only) | Auto, Major, Minor, Dim or Aug. |
| **COLOUR** | Auto (the sequencer's colour), Triad, 7, 9, sus2, sus4, add9 or 6. |
| **INVERSION** | Auto (the one nearest the chord before), Root, 1st, 2nd or 3rd. |
| **LENGTH** | How many steps, up to the next chord. |
| **NEXT** | Chords that often follow this one. Click one to put it in the steps after this chord. |
| **KEY** | The key's chords, on the circle of fifths. Click one to make the selected chord that chord; double-click one to make its note the key. |

### Advanced: the piano roll

Switch on **Advanced** over the rows to edit each chord's notes by hand on a piano roll.
**Snap to the scale** makes dragged notes land only on the scale's notes; off, they land on any
semitone.

- Click empty space to add a note (or start a chord); drag to draw a box around notes.
- Click a note to pick it (Shift-click adds to or takes from the picked notes); drag to move
  the picked notes, drag a note's end to change its length, and hold **Option** (Alt) while
  dragging to copy. Hold **Cmd** while dragging along to move by quarter steps.
- Double-click a note to remove it.
- Under the roll, the **VELOCITY** and **CHANCE** tabs show a stem for each note: drag it to set
  that note's level or chance (Shift-drag makes a ramp across the picked notes).

**Keys in the piano roll** (with notes picked):

| Key | What it does |
|:--|:--|
| **Up**, **Down** | Transpose by a scale step. With **Option** (Alt): a semitone. With **Shift**: an octave. |
| **Left**, **Right** | Move the notes by a step. With **Option** (Alt): a quarter step. With **Shift**: change their length. |
| **I**, **Shift+I** | Invert the chord up or down. |
| **Delete** or **Backspace** | Remove the picked notes. |
| **Cmd+A** | Pick every note. |
| **Cmd+C**, **Cmd+X**, **Cmd+V** | Copy, cut and paste notes. |
| **Cmd+D** | Duplicate the chords. |
| **Cmd+E**, **Cmd+J**, **Cmd+L** | Split a chord, join it with the next, make chords legato. |
| **Escape** | Clear the picked notes. |

On Windows and Linux use **Ctrl** in place of **Cmd**.

**Right-click the roll** for a menu of tools: **Select All**, **Copy**, **Cut**, **Paste**,
**Duplicate**, **Delete**; **Transpose** (by scale step, semitone or octave, and **Fit to
Scale**); **Chord** (invert, **Voice-lead from the Chord Before**, **Voicing**: Close, Open, Drop
2, Drop 3, Drop 2 + 4, Spread; **Chord Tones**: Add 6th, Add 7th, Add 9th, Sus2, Sus4, Triad
Only; **Add Interval**; **Substitute**); **Timing** (strums up, down or alternating, tight,
medium or wide; **Humanise** light, medium or heavy; **Reset Timing**; **Split Chord**, **Join
with the Next**, **Legato**); **Velocity** (Ramp Up, Ramp Down, Full, Three Quarters, Half);
**Chance** (100%, 75%, 50%, 25%); **Rhythm** (Held, Quarters, Eighths, Sixteenths, Offbeats,
Stabs, Gallop, Tresillo, Charleston); **Ideas** (arpeggiate up, down, held or at random;
**Passing Notes to the Next Chord**; **Add the Bass**; **Add a Top Line**); **Automatic Notes**,
**Remove Chord** and **Remove All Chords**.

## Modulation lanes

Under the note sequencer are the **MODULATION LANES**: rows of steps in time with the host, each
a modulation source. Click **+ Lane** to add one (up to eight). Each lane has its own colour.

![The Sequencer page with modulation lanes]({{ '/assets/images/sequencer-page.png' | relative_url }})

On each lane:

- **draw the steps** by dragging across them;
- the **die** randomises the lane;
- **Rate**: how long each step lasts (click for the list);
- **Steps**: how many it plays (1 to 16). Lanes with different lengths and rates turn against
  each other;
- **Bipolar**: the steps swing both ways around the middle;
- **Smooth**: how much each step glides in from the one before (drag up or down);
- **Remove** takes the lane out;
- the **handle**: drag it onto any control to modulate it.

Right-click a lane for what it modulates (with amounts), **Disable** or **Enable**, and
**Remove Lane**.

The lanes also appear first in the Synth page's modulation section, as narrow strips you can
drag from. Double-click one there to come back to this page.
