---
title: Interface tour
nav_order: 3
description: "The Synth page, the top bar, the macro, generator and lane columns, the modulation section, folding panels and right-click menus."
---

# Interface tour
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## The window at a glance

Modulith opens on the **Synth** page. From top to bottom:

![The Synth page]({{ '/assets/images/synth-page.png' | relative_url }})

1. The **top bar**: the page tabs, the preset name, undo, redo and the master volume.
2. Three columns side by side:
   - the **macros** down the left,
   - the **generators** (the sound sources) in the middle,
   - the **lanes** (the effects) on the right.
3. The **keyboard**, a strip of keys from C1 to C6.
4. The **modulation section**: every modulator in a row, with the **voice bar** at its right
   end.
5. The **footer**: the CPU load and the number of voices playing.

The window can be resized from its corner, from 900 by 600 pixels up to 3000 by 2000. It
remembers its size with your project.

## The top bar

![The top bar]({{ '/assets/images/top-bar.png' | relative_url }})

From left to right:

| Part | What it does |
|:--|:--|
| **MODULITH** | The product name. |
| **Page tabs** | **SYNTH**, **MATRIX**, **SEQUENCER** and **ADVANCED**. Click one to change page. The current page is lit. |
| **`<` and `>`** | Load the previous or next preset in the preset browser's current list (or in the whole library, sorted, if the browser has not been opened). |
| **Preset name** | Click it to open the [preset browser]({{ '/manual/presets.html' | relative_url }}). Under the name, a short status line shows messages, such as a prompt during MIDI learn or why a file could not be loaded. |
| **Save** (down-arrow icon) | Saves over the file the preset came from. A preset that has no file yet asks where to save it. |
| **Menu** (three lines) | Browse Presets, Save Preset, Save Preset As..., Open External Preset..., Rename Preset, Initialize Preset, Load Tuning File..., and the **Theme** and **Keyboard** submenus. |
| **Undo**, **Redo** | Step back and forward through your edits (up to 64 steps). Loading a preset starts the history afresh. |
| **MASTER** | The plugin's output volume, with a level meter in its track. It is kept with your project, not with presets, so changing presets never changes it. Double-click the track for 0 dB. The meter turns red for a moment when the output goes over 0 dB. |

## The pages

| Page | What is on it |
|:--|:--|
| **Synth** | Generators, lanes and effects, the macros and the modulators. Most sound design happens here. |
| **Matrix** | Every modulation routing as a row in a table, and a curve to remap each one. See [Modulation]({{ '/manual/modulation.html' | relative_url }}#the-matrix-page). |
| **Sequencer** | The step sequencer, arpeggiator and chord player, and the modulation lanes. See [Sequencer page]({{ '/manual/sequencer.html' | relative_url }}). |
| **Advanced** | Oscillator options, voice settings, oversampling, an analyser, the preset's details and the MIDI and automation assignments. See [Advanced page]({{ '/manual/advanced.html' | relative_url }}). |

The macros, the keyboard and the modulation section stay in view on every page.

## The macro column

The column on the left holds the sixteen **macros**, eight at a time. The button at the top
(**MACROS 1-8**) switches between macros 1 to 8 and 9 to 16.

Each macro cell has a knob, a drag handle (the four-way arrow) under it, and its name at the
foot (shown as **M1**, **M2**... until you rename it). A small ring beside the name counts the
controls the macro drives. Drag the handle onto any control to make the macro drive it.
Double-click the name to rename the macro. Right-click the cell for its menu.

See [Macros]({{ '/manual/modulation.html' | relative_url }}#macros) for the details.

## The generator column

The middle column is where the sound is made. Each **generator** sits on its own plate and
has:

- a **caption** along its top: its name, where it sends ("TO LANE A"), its **LEVEL** fader,
  and small buttons for the amp envelope, adding (**+**) and the options menu (**...**);
- one or more **sources** (oscillators, samplers and so on), each as a panel;
- a row of **inserts** (filters and other processors) under the sources, if it has any.

**+ Generator** under the column adds a new generator.

![The generator column]({{ '/assets/images/generators.png' | relative_url }})

See [Generators]({{ '/manual/generators.html' | relative_url }}) for everything about them.

## The lanes column

The right-hand column shows the effects. Along its top is a tab for each lane (**LANE A**,
**LANE B**...), then **MASTER**, then **+** to add a lane. To the right of the tabs: where the
lane sends ("TO MASTER"), its **LEVEL** fader and its menu (**...**).

Under the tabs, the chosen lane's effects are listed top to bottom in the order the sound
passes through them. **+ Effect** at the foot adds one.

![The lanes column]({{ '/assets/images/lanes.png' | relative_url }})

See [Lanes and effects]({{ '/manual/lanes-and-effects.html' | relative_url }}).

## The keyboard

The keyboard strip shows the keys from C1 to C6. Keys you play light up. On the Sequencer
page, the notes the sequencer is playing light up more softly and the notes of its scale are
marked.

Modulith names notes with middle C (MIDI note 60) as **C3**.

Right-click the keyboard, or open **Keyboard** in the top bar's menu, to choose:

- **Show Keyboard** (on or off),
- **Above the Modulators** (the default) or **Below the Modulators**.

These settings apply to every project. The keyboard is a display only: clicking a key does
not play it.

## The modulation section

Along the bottom is every **modulator** in the patch, side by side: envelopes, LFOs, random
sources, and the sequencer's modulation lanes (shown first, as narrow strips).

![The modulation section]({{ '/assets/images/modulation.png' | relative_url }})

Its header holds:

- an on/off dot that switches **every** modulator on or off at once (it is lit while any
  modulator is on);
- the title **MODULATION**;
- **+** to add a modulator. Right-click **+** for **Expand All Modulators**, **Collapse All
  Modulators** and **Remove All Modulators**.

Each modulator panel has a side strip with an on/off dot, a drag handle (a small ring), its
name and a remove button. Drag the handle onto a control to modulate it. See
[Modulation]({{ '/manual/modulation.html' | relative_url }}).

### The voice bar

The narrow column at the right end of the modulation section is the **voice bar**. It holds
the settings that apply to every note:

| Setting | What it does |
|:--|:--|
| **Voices** | How many notes can sound at once (1 to 32). |
| **Vel Trk** | How much a note's velocity sets its loudness, from -100% to 100%. 0% ignores velocity; below 0% turns it around, so softer notes are louder. Double-click for 0%. |
| **Bend** | The pitch-bend range. |
| **Glide**, **Slope** | Portamento time and the shape of the glide. |
| **Always Glide** | Glide on every note, not only on overlapping ones. |
| **Octave Scale** | Scales the glide time with the distance between notes. |
| **Legato** | Overlapping notes do not restart the envelopes. |
| **MPE** | MIDI Polyphonic Expression: channel 1 is the master channel and channels 2 to 16 carry one note each. |
| **Transpose**, **Tune** | Shift the whole instrument in semitones and fine-tune it. |
| **Tuning** | Shows the tuning in use (12-TET by default). Click it to load a Scala (`.scl`), keyboard map (`.kbm`) or `.tun` file, or go back to 12-TET. |
| **Quality** | Oversampling: 1x, 2x, 4x or 8x. |

The same voice settings, with a few more, are on the
[Advanced page]({{ '/manual/advanced.html' | relative_url }}).

## The footer

The thin bar along the very bottom shows **CPU** (how much of the available time the engine
is using) and **Voices** (how many voices are playing now).

## Resizing the sections

There are three grips. There is no marker on them; the mouse pointer changes when you are
over one, and a faint line appears.

- Between the **generators and the lanes**: drag sideways to give one more width.
- Above the **modulation section**: drag up or down to make it taller or shorter.
- Between the **macros and the generators**: drag sideways to widen or narrow the macro
  column. When it is narrow, its button reads just **1-8** or **9-16**.

## Folding and collapsing

Most panels can be folded out of the way. Folding never changes the sound.

| What | How to fold it | How to open it again |
|:--|:--|:--|
| **The macro column** | Click the panel icon at the top right of the column. | Click the same icon on the narrow strip that is left. |
| **The modulation section** | Double-click its header (there is no button for this). | Click the panel icon at the right of the header bar, or double-click it. |
| **The voice bar** | Click the panel icon at the top right of the voice bar. | Click **Voice** at the right of the modulation header. |
| **A generator** | Double-click its caption, or double-click the side strip of one of its sources, or choose **Collapse** from the caption's right-click menu. A collapsed generator shows only its caption, which lists what is inside. | Double-click the caption again, or choose **Expand**. |
| **A generator's inserts** | Choose **Hide Inserts** from the caption's right-click menu or its options menu (**...**). The caption then says how many are hidden. | Choose **Show Inserts**. |
| **One insert** | Double-click its side strip. It becomes a narrow strip with its name. | Double-click the strip. |
| **A modulator** | Double-click its side strip. The folded strip keeps its on/off dot, drag handle, name and remove button, so it still works. | Double-click the strip. |
| **The amp envelope drawer** | Click the envelope icon in the generator's caption. | Click it again. |

Right-clicking empty space in the generator column or the modulation section also offers
**Expand All** and **Collapse All** for that column.

The arrangement of the window (its size, the sizes of the sections and what is folded or
open) is saved with your project, not with presets.

## Right-click menus

Almost everything has a right-click menu (on a Mac you can also Control-click).

| Right-click on... | What you get |
|:--|:--|
| **A knob or other control** | Its modulations (each with an amount knob and bipolar, bypass and remove buttons), then Assign to Automation Slot, MIDI Learn, Clear MIDI CC and Reset to Default. See [Modulation]({{ '/manual/modulation.html' | relative_url }}#editing-a-routing-from-the-control). |
| **A panel's side strip or background** | The module menu: Rename..., All Parameters..., Collapse, Copy Settings, Paste Settings, Duplicate, Move Up, Move Down and Remove (and more for some modules). |
| **A generator caption** | Expand or Collapse, Show or Hide Amp Envelope, Show or Hide Inserts, Add Source and Add Insert. |
| **Empty space in the generator column** | Add Generator, Expand All Generators, Collapse All Generators, Remove All Generators. |
| **Empty space in an insert row** | Add Insert, Expand All Inserts, Collapse All Inserts, Remove All Inserts. |
| **Empty space in the lanes column** | Add Effect (for the lane shown). |
| **A lane tab** | The lane menu: Output To, Rename Lane..., Remove All Effects, Remove Lane. |
| **Empty space in the modulation section** | Add Modulator, Expand All Modulators, Collapse All Modulators, Remove All Modulators. |
| **A modulator's drag handle** | What it modulates, each with its amount, plus Bypass All Destinations and Remove All Destinations. |
| **A macro** | What it drives, plus Bypass All Destinations, Remove All Destinations, Rename... and MIDI Learn. |
| **The keyboard** | Show Keyboard, and above or below the modulators. |

Press **Escape** to close a modulation menu that is open.
