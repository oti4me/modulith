---
title: Modulith FX
nav_order: 11
description: "Modulith FX, the effect-plugin version: input and sends, lanes and the master, the Mix control, modulation without notes, and its presets."
---

# Modulith FX
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## What it is

**Modulith FX** is Modulith's lanes, effects and modulation built as an audio effect. Put it on
any audio track, bus or the master in your DAW. It is the same engine and editor as the synth,
without the generators, the keyboard, the sequencer and the voice settings.

It is built and installed together with Modulith (see
[Getting started]({{ '/manual/getting-started.html' | relative_url }})), and appears in your host
as **Modulith FX**.

![Modulith FX]({{ '/assets/images/fx-plugin.png' | relative_url }})

## The window

The top bar reads **MODULITH FX** and has two pages: **EFFECTS** and **MATRIX**. Next to the
tabs is the **MIX** fader. The preset name, save, menu, undo, redo and master volume work as in
the synth (see [The top bar]({{ '/manual/interface.html' | relative_url }}#the-top-bar)).

The macro column and the modulation section are the same as in the synth. There is no voice
bar and no keyboard.

## The Effects page

### The overview

Along the top of the Effects page is an overview of the whole effect, left to right:

**INPUT**

- **Gain**: the level coming in.
- **IN**: a meter of what comes in, left over right, with the peak in dB above it (red near
  0 dB).
- **SENDS**: a knob for each lane, **A**, **B** and **C**: how much of the input goes into that
  lane. An empty dashed circle marks a lane not yet made.

**The lanes**: up to three, each a column with:

- its name, an **M** button to mute it, and its menu (**...**);
- its effects, in order, as a list (it scrolls when long). Each row has a coloured dot (grey
  while the effect is off) and an **x** to remove it;
- **+ EFFECT** and **TO**, where the lane goes (the master or another lane: click to change);
- its level along the foot.

**MASTER**: the same, sending **TO** the output.

**+ LANE**: a dashed column while there is room for another lane (up to three).

A new lane takes none of the input until you turn up its send. In a new effect, Lane A takes all
of it.

### Choosing and arranging effects

- Click a lane's column to choose it. Its effects appear full size under the overview, two to a
  row, in signal order.
- Click an effect in a list to choose it: it is outlined in its list and on its panel, and the
  panels scroll to it. A click anywhere on a panel chooses it too.
- **Drag** an effect's row to move it: within its lane, into another lane, or into the master.
  A bright line shows where it will land.
- Right-click a column, or click its **...** (or, on a lane, its **TO** box), for the lane menu: **Output
  To**, **Rename Lane...**, **Remove All Effects** and **Remove Lane** (the master has only
  **Remove All Effects**).
- **+ Effect** under the panels adds an effect to the chosen lane, as does **+ EFFECT** in a
  column. The new effect is chosen and scrolled into view.

The effects are the same as in the synth. See
[Lanes and effects]({{ '/manual/lanes-and-effects.html' | relative_url }}#the-add-effect-menu).

### Mix

**MIX** in the top bar blends the lanes against the dry input. The dry signal is lined up with
the lanes' delay, so the two stay in time as you blend.

## Modulation without notes

An effect gets no notes, so only modulators that run without them are offered: **Global LFO**
and **Global Random**, plus the sixteen **macros**. Everything else about modulation, the
Matrix page, MIDI learn and host automation works as in the synth. See
[Modulation]({{ '/manual/modulation.html' | relative_url }}).

## Presets

Modulith FX keeps its presets in their own library: `FX Presets` in `~/Music/Modulith` (on
macOS). It shares the wavetables, tables and themes with the synth.

Its factory set of 20 presets is written into `FX Presets/Factory`:

| Folder | Presets |
|:--|:--|
| **Space** | Big Hall, Small Room, Shimmer Wash, Dotted Echo, Ping Pong Dub |
| **Character** | Warm Drive, Fold Grit, Crushed, Tube Glue, Telephone |
| **Motion** | Trance Gate, Sidechain Pump, Auto Wah, Talking Vowels, Slow Phaser, Jet Flanger |
| **Parallel** | Parallel Crush, New York Compression, Verb Send |
| **Master** | Loud and Safe |

A synth preset opened in Modulith FX is made to fit: its lanes (three at most), its master and
the modulators that run without notes come across; the generators stay behind.
