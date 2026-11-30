---
title: Modulation
nav_order: 6
description: "Envelopes, LFOs, random sources, macros, dragging modulation onto controls, amounts, the Matrix page, MIDI learn and host automation."
---

# Modulation
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## How modulation works

A **modulator** is something that moves: an envelope, an LFO, a random source, a macro knob,
a sequencer lane, or a value from what you play, such as velocity. A **routing** connects a
modulator to a control with an **amount**. While the modulator moves, the control moves
around the value you set, by up to that amount.

Any number of routings can go into one control, and one modulator can drive any number of
controls. A routing can even modulate another routing's amount.

## Modulators

### Adding and arranging modulators

Click **+** in the modulation header and choose:

| Modulator | What it is |
|:--|:--|
| **Envelope** | A delay-attack-hold-decay-sustain-release envelope, started by each note. |
| **LFO** | A repeating shape you can draw, running separately for each note. |
| **Global LFO** | The same, but one for the whole instrument: every note shares it, and it keeps running when no note is held. |
| **Random** | Random movement in four styles, separately for each note. |
| **Global Random** | The same, shared by every note and always running. |

Right-click **+**, or empty space in the modulation section, for **Expand All Modulators**,
**Collapse All Modulators** and **Remove All Modulators**.

Each modulator panel has a side strip with:

- an **on/off dot**. While a modulator is off, it modulates nothing;
- a **drag handle** (a small ring, with a filled wedge while it drives something). Drag it
  onto a control to modulate that control;
- its **name**, and a **remove** button.

Double-click the side strip to fold the modulator to a narrow strip; double-click again to
open it. A folded strip keeps its dot, handle and remove button, so it still works.

The dot at the left of the modulation header switches every modulator on or off at once.

### Envelope

![Modulators in the modulation section]({{ '/assets/images/modulation.png' | relative_url }})

Knobs for **Delay**, **Attack**, **Hold**, **Decay**, **Sustain** and **Release**. You can also
drag the drawn envelope: the peak sets the attack time, the corner after it the decay time and
the sustain level, and the end the release time. While notes play, a marker rides the curve.

Further settings, such as the curve of each stage, are in **All Parameters...** in the panel's
right-click menu.

The starting patch has one envelope, *Envelope 1*, routed to *Generator 1*'s level. That is
what makes each note fade in and out.

### LFO and Global LFO

The LFO's **shape** fills most of its panel.

- **Edit the shape in place**: drag its points, double-click to add a point, right-click a point
  to remove it.
- **The shape's name** runs along the top. The `<` and `>` at either end step through the shapes
  in its folder; a click on the name opens the
  [shape browser]({{ '/manual/generators.html' | relative_url }}#browsing-wavetables-and-shapes);
  a right-click opens the shape menu.
- **The shape menu**: **Browse Shapes...**, **Edit Shape...** (a larger editor), and the basic
  shapes **Sine**, **Triangle**, **Saw Up**, **Saw Down** and **Square**.

Under the shape:

| Control | What it does |
|:--|:--|
| **Phase** (the slider under the shape) | Where in the shape it starts. |
| **MODE** | How it runs: **Trigger** (restarts with each note), **Sync** (follows the song's time), **Envelope** (plays through once), **Sustain Envelope**, **Loop Point** or **Loop Hold**. |
| **FREQUENCY** | How fast. See [Frequency displays](#frequency-displays). |
| **Smooth** | Rounds off sudden jumps in the LFO's movement. |
| **Delay** | Waits before starting. |
| **Stereo** | Offsets the left and right channels. |

Fade-in time and key tracking are in **All Parameters...**.

### Random and Global Random

A random source draws its movement in the display.

- **STYLE**: **Perlin** (smooth wandering), **Sample & Hold** (steps), **Sine Interpolate**, or
  **Lorenz Attractor**.
- **FREQUENCY**: how fast it changes.
- **Sync**: follows the song's time instead of starting afresh with each note.
- **Stereo**: different movement on the left and right.

### Frequency displays

LFOs, random sources and the time-based effects (Delay, Chorus, Flanger, Phaser) set their
rate with a **frequency display**. Drag it up or down to change the rate. Click the note
symbol at its right (or right-click it) to choose how the rate is counted: **Seconds**,
**Tempo**, **Tempo Dotted**, **Tempo Triplets** or **Keytrack** (follows the note played).

### Sequencer modulation lanes

The [Sequencer page]({{ '/manual/sequencer.html' | relative_url }}#modulation-lanes) can hold up
to eight **modulation lanes**: rows of steps in time with the host, each a modulator. They
appear first in the modulation section as narrow strips. Drag a strip's handle onto a control
like any other modulator; double-click the strip to go to the Sequencer page to edit it.

## Macros

The **macro column** on the left holds sixteen macros. You see eight at a time: click **MACROS
1-8** at the top to switch between macros 1 to 8 and 9 to 16.

A macro is a knob you set by hand (or from your DAW or a MIDI controller) that drives as many
controls as you like. Use them to give a preset a few performance controls.

Each macro cell has:

- a **knob** for the macro's value;
- a **drag handle** (the four-way arrow) under the knob. Drag it onto a control to connect
  the macro to it. The handle turns amber once the macro drives something;
- the macro's **name** at the foot, shown as **M1**, **M2**... until you rename it, with a small
  ring counting how many controls it drives (where the cell is too narrow, the count is shown
  in brackets).

Double-click the name to rename the macro. Right-click the cell for its menu: what it drives
(see below), **Bypass All Destinations**, **Remove All Destinations**, **Rename...** and **MIDI
Learn**.

All sixteen macros are also host parameters, so your DAW can automate them.

## Voice values

These per-note and performance values can be routed from the
[Matrix page](#the-matrix-page) (under **Voice** in the source menu):

| Source | What it is |
|:--|:--|
| **Velocity** | How hard the note was played. |
| **Note** | The note's pitch. |
| **Note in Octave** | The note's place within its octave. |
| **Lift** | The release velocity (how fast the key came up). |
| **Aftertouch** | Pressure: polyphonic aftertouch or channel pressure (per note with MPE). |
| **Slide** | MIDI CC 74, the MPE slide dimension (per note with MPE). |
| **Mod Wheel** | The modulation wheel. |
| **Pitch Wheel** | The pitch-bend wheel. |
| **Random** | A new random value for each note. |
| **Expression** | MIDI CC 11. It reads full until a value is sent. |
| **Breath** | MIDI CC 2. |

## Connecting a modulator to a control

1. Find the modulator's drag handle: the small ring on a modulator's side strip, or the
   four-way arrow under a macro's knob.
2. Drag it onto any knob, slider or switch. The control is outlined while you are over it.
3. Let go. The routing is made with an amount of **50%**.

A control that is being modulated shows it on its knob:

- an **outer ring** in the modulation colour for each routing, showing how far it can take the
  value (grey while the routing is bypassed);
- an **inner ring** that moves live, showing where modulation has taken the value right now.
  Where the left and right channels differ, both are drawn.

### Editing a routing from the control

Right-click a modulated control. The menu shows a row for each modulation going into it:

- an **amount knob**: drag up for more, down for less (hold **Shift** for fine steps).
  Double-click the row to type the amount;
- **bipolar** (plus over minus): the modulation swings both ways around the control's value,
  instead of only upwards;
- **bypass** (a struck circle): turns the routing off without removing it;
- **remove** (an x).

The menu stays open while you adjust amounts. Click outside it or press **Escape** to close it.

Under the rows are the control's usual items: **Assign to Automation Slot** (or **Clear
Automation Slot**), **MIDI Learn** (or **Cancel MIDI Learn**), **Clear MIDI CC** if one is
mapped, and **Reset to Default**.

{: .tip }
Hold **Option** (Alt on Windows and Linux) and drag a modulated knob to change the amount of
the most recent routing into it, without opening the menu.

### Editing from the source

Right-click a modulator's drag handle (or a macro, or a folded modulator strip) to see
everything it drives, one row per destination, with the same amount knob and buttons. Below
them: **Bypass All Destinations** and **Remove All Destinations**.

## The Matrix page

The **MATRIX** tab shows every routing in the patch as a row in a table, with a curve editor
at the right.

![The Matrix page]({{ '/assets/images/matrix-page.png' | relative_url }})

### The table

| Column | What it does |
|:--|:--|
| **Dot** | The source's colour. Click it to bypass the routing or turn it back on. |
| **#** | The routing's number. |
| **SOURCE** | Click to choose the source: **Modulators**, then **Macros** and **Voice** in submenus. |
| **BIPOLAR** | Click to make the routing swing both ways around the control's value. |
| **STEREO** | Click to make it move the right channel the opposite way to the left. |
| **CURVE** | Bends how the source maps onto the amount. Drag up or down (-10 to 10); double-click for straight (0). |
| **AMOUNT** | A bar that fills from the centre, from -100% to 100%. Drag across it; it snaps to zero near the centre. Double-click to return to zero. A bright tick shows how much the source is sending right now. |
| **DESTINATION** | Click to choose the control: every module's parameters, by module, then **Routing Amounts** to modulate another routing's depth. |
| **x** | Removes the routing. |

To add a routing, click **+ ROUTING** in the first empty row, choose a source, then a
destination. It starts at 50%.

### The remap curve

Click a routing's row to select it. The **REMAP** panel at the right then shows how the
source's value (across, from 0 to **FULL**) is turned into the routing's output (up). A
straight diagonal line changes nothing.

- **Drag** a point to move it. The two end points stay at the edges.
- **Double-click** empty space to add a point; double-click a point, or right-click it, to
  remove it.
- **SHAPE**: click its left or right half to step through **Linear**, **S Curve**,
  **Inverted**, **Triangle** and **Square**.
- **GRID X** and **GRID Y**: drag up or down (1 to 16) to set the grid that points settle on
  when they come close.
- **SMOOTH**: curves between the points instead of straight lines.
- **RESET**: back to a straight line.

## MIDI learn

To control any parameter from a hardware controller:

1. Right-click the control and choose **MIDI Learn**. The status line under the preset name
   asks you to move a controller.
2. Move a knob, fader or wheel on your MIDI controller. That controller (CC 0 to 127) now
   drives the control over its full range.

To undo it, right-click the control and choose **Clear MIDI CC** (the menu names the CC). While
learning, the same item reads **Cancel MIDI Learn**. Macros have **MIDI Learn** in their own
right-click menu.

Every MIDI mapping in the patch is listed on the
[Advanced page]({{ '/manual/advanced.html' | relative_url }}#controllers), with a button to
clear each one or all of them. Mappings are saved with the preset.

## Host automation

Modulith gives your DAW these parameters to automate:

- **Master volume**;
- the sixteen **macros**;
- 128 **automation slots**, listed in the host as Automation 1, 2, 3 and so on.

A slot can be pointed at any control. Right-click the control and choose **Assign to
Automation Slot** (Modulith picks the first free slot and names it in the menu). To free it,
choose **Clear Automation Slot**. The host shows each slot under the name of the control it
is assigned to.

You can also assign slots on the [Advanced page]({{ '/manual/advanced.html' | relative_url }}#controllers):
click **+ CHOOSE A CONTROL** in the host automation list and pick a control from the menu, or
click a used slot to point it somewhere else.
