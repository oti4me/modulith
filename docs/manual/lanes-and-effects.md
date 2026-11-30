---
title: Lanes and effects
nav_order: 5
description: "Effect lanes, the master, routing, every effect in the add-effect menu, Table Shaper and Table Filter, and removing effects."
---

# Lanes and effects
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## Lanes and the master

A **lane** is a chain of effects. Generators send their sound into lanes; each lane runs it
through its effects in order, sets its level, and sends the result on, either to the
**master** or into another lane. The master has its own effects and level, and goes to the
plugin's output (through the [master volume]({{ '/manual/interface.html' | relative_url }}#the-top-bar)).

Unlike [inserts]({{ '/manual/generators.html' | relative_url }}#inserts), which work on each
note separately, lane effects work once on the mixed sound of everything that reaches the
lane.

A patch can have up to **five lanes** (Lane A to Lane E) plus the master. The starting patch
has one, **Lane A**, sending to the master.

![The lanes column]({{ '/assets/images/lanes.png' | relative_url }})

## The lanes column

The header along the top of the right-hand column has:

- a **tab** for each lane, then **MASTER**. Click a tab to show that lane's effects;
- **+** to add a lane (greyed out at five);
- the lane's destination ("TO MASTER", or "TO OUTPUT" for the master);
- the lane's **LEVEL** fader;
- the lane menu (**...**).

Below the header, the lane's effects are listed top to bottom in the order the sound passes
through them. **+ Effect** at the foot adds one at the end. You can also right-click empty
space in the column to add an effect to the lane shown.

## Routing

There are two kinds of routing, both set from menus:

| What | Where to set it |
|:--|:--|
| **Which lanes a generator feeds** | The generator's options menu (**...** in its caption) > **Send To**. Tick one or more lanes, or **Master** to skip the lanes. |
| **Where a lane goes** | The lane menu (**...** in the lanes header, or right-click the lane's tab) > **Output To**: **Master** or another lane. |

By chaining lanes you can build parallel and serial effect paths: for example, send a
generator to both Lane A and Lane B, keep Lane A dry, put a long reverb on Lane B and blend
them with the two lane levels.

## The lane menu

| Item | What it does |
|:--|:--|
| **Output To** | Sends the lane to the master or to another lane. |
| **Rename Lane...** | Gives the lane a name of your own. It appears on its tab and in the routing menus. |
| **Remove All Effects** | Takes every effect out of the lane, as one step you can undo. |
| **Remove Lane** | Takes the lane out. |

The master's menu has only **Remove All Effects**.

## Working with effects

Each effect is a panel with a side strip: an on/off dot, its name and a remove button. An
effect that is switched off passes the sound through unchanged.

Right-click an effect's side strip or background for the module menu: **Rename...**, **All
Parameters...**, **Copy Settings**, **Paste Settings**, **Duplicate**, **Move Up**, **Move Down**
and **Remove**. To change the order, drag an effect by its side strip onto another effect (it
takes that effect's place), or use **Move Up** and **Move Down**.

### Remove All Effects

There are three places to clear a lane in one go, each a single step you can undo:

- the last item of the **add-effect menu** (from **+ Effect**, or right-clicking the lanes
  column). It clears the lane the menu adds to;
- **Remove All Effects** in the lane menu;
- **Remove All Effects** in the master's menu.

## The add-effect menu

The menu lists the common effects first, then two submenus, **Airwindows** and **More**, then
**Remove All Effects**.

### Effects

| Effect | What it does | Main controls |
|:--|:--|:--|
| **Reverb** | A room or hall around the sound. | Size, Decay, Pre Delay, Low Cut, High Cut, Chorus and Chorus Rate (movement in the tail), High Gain, Low Gain, Mix |
| **Delay** | Echoes. | Two delay times (**FREQUENCY**), each free or in time with the tempo; **MODE**: Mono, Stereo, Ping Pong or Mid Ping Pong; Feedback, Mix, and a filter on the echoes (Cutoff, Spread) |
| **Chorus** | Thickens and widens with modulated delays. | Frequency (rate), Voices, Feedback, Mix, Depth, Delay 1, Delay 2, Cutoff |
| **Flanger** | A short swept delay with feedback. | Frequency, Offset, Feedback, Mix, Center, Depth |
| **Phaser** | Swept notches. | Frequency, Offset, Blend, Feedback, Mix, Center, Depth |
| **Distortion** | Clipping, folding and lo-fi. | **TYPE**: Soft Clip, Hard Clip, Linear Fold, Sine Fold, Bit Crush or Down Sample; Drive, Mix; a filter with Cutoff, Resonance, Blend, and **FILTER** order: None, Pre or Post |
| **Compressor** | Evens out the level, in one or three bands. | **MODE**: Multiband, Low Band, High Band or Single Band; Low, Band and High gain; Attack, Release, Mix |
| **Limiter** | Holds the level under a ceiling. | Threshold (how far the signal is pushed up into the ceiling), Ceiling, Release, **LOOK-AHEAD**: 0 ms, 1.5 ms or 5 ms. Its display scrolls the level going in and coming out, with the gain reduction. |
| **EQ** | A three-band equaliser. | Low, Band and High gain, Low Freq, Band Freq, High Freq |
| **Filter** | The same filter as the [Filter insert]({{ '/manual/generators.html' | relative_url }}#the-filter-insert), on the whole lane. | Model and style; Cutoff, Reso, Blend, Drive, Mix, Key Trk (the Formant and Comb models have their own knobs) |
| **Table Shaper** | Distortion from a table of curves. | See [below](#table-shaper-and-table-filter). |
| **Table Filter** | A filter whose response comes from a table. | See [below](#table-shaper-and-table-filter). |

### More

The less-used effects are under **More**. Their panels lay out their controls in rows.

| Effect | What it does | Controls |
|:--|:--|:--|
| **Parametric EQ** | Three bell bands. | Gain, Freq and Width for each of the three bands; Output |
| **Graphic EQ** | Eleven fixed bands. | Bands at 30, 60, 120, 250 and 500 Hz and 1, 2, 4, 8, 12 and 16 kHz; Output |
| **Conditioner** | Quick tone, width and loudness. | Bass, Treble, Width, Balance, then a limiter: Threshold, Attack, Release, Output |
| **Frequency Shifter** | Moves every partial by the same number of Hertz (not musical intervals), for clangorous and detuned effects. | Shift (up to 1000 Hz either way), Right (the right channel's shift as a share of the left's, from -100% to 100%), Delay, Feedback, Mix |
| **Rotary Speaker** | A spinning horn and rotor. The highs waver in pitch and level, the lows in level. | Horn Rate, Rotor Rate, Doppler, Tremolo, Drive, Width, Mix |
| **Ring Modulator** | Multiplies the sound by a sine carrier. | Carrier (as a note), Mix |
| **Mid/Side** | Sets the middle and the sides apart. | Mid, Side, Balance |
| **Comb Bank** | Three tuned combs fed by the sound and some noise. | Noise, Centre (as a note), Offset 2 and Offset 3 (in semitones), Feedback, Tone, Comb 1 to 3 levels, Pan 2, Pan 3, Mix |
| **Resonator** | Three tuned resonant filters. | Freq, Res and Gain for each; Mode: Low Pass, Band Pass, Band + Notch or High Pass; Output, Mix |

### Airwindows

The **Airwindows** submenu holds a large collection of open-source effects by Airwindows (see
[Credits]({{ '/manual/credits.html' | relative_url }})), grouped by kind: **Ambience**, **Clipping**, **Dynamics**, **Filter**, **Lo-Fi**, **Noise**,
**Pitch**, **Saturation**, **Stereo** and **Tape**. Each group lists its effects
alphabetically.

Each Airwindows effect appears as one panel:

- the effect's **name** at the top left, with arrows to step through the effects and a click
  on the name to choose another from a menu, grouped by kind;
- a live picture of what the effect is doing under the name;
- the effect's own controls, as many as it has, named as the effect names them;
- **Blend**, the mix between the dry and processed sound.

## Table Shaper and Table Filter

These two effects take their character from a wavetable. Each is available both as a lane
effect and as a generator insert.

### Table Shaper

A distortion. Each frame of its table is a transfer curve: the input level runs across the
frame and the frame's value is the output.

| Control | What it does |
|:--|:--|
| **Drive** | Pushes the signal along the curve (-12 to +36 dB). |
| **Frame** | Picks the curve in the table. |
| **Bias** | Offsets the signal on the curve. |
| **Smooth** | Rounds the curve off. |
| **Phase** | Slides the curve. |
| **OVERFLOW** | What happens past the curve's ends: **Hold**, **Wrap** or **Fold**. |
| **DC Filter** | Removes any offset the shaping adds. |
| **HQ** | Higher-quality anti-aliasing (more CPU). |
| **Mix** | Dry against shaped. |

It starts on a soft-clip curve.

### Table Filter

A filter. The harmonics of a frame of its table are the filter's response, with the 24th
harmonic at the cutoff.

| Control | What it does |
|:--|:--|
| **Cutoff** | Where the response sits. |
| **Frame** | Morphs between the table's frames. |
| **Reso** | Sharpens the response's peaks. |
| **Key Trk** | Moves the cutoff with the note. |
| **Drive** | Up to 24 dB into the filter. |
| **PHASE** | **Minimum**, **Linear**, or **Original** (the frame's own phases). |
| **Mix** | Dry against filtered. |

It starts on a low-pass response.

### Choosing and editing tables

The table's name is shown at the top left of the panel, over a picture of its curves or
response:

- the arrows either side of the name step through the tables in its folder;
- a click on the name opens the [shape browser]({{ '/manual/generators.html' | relative_url }}#browsing-wavetables-and-shapes)
  on the tables;
- a right-click opens the table menu: **Browse Curves...** (or **Browse Filters...**), **Edit
  Table...** (opens it in the [wavetable editor]({{ '/manual/generators.html' | relative_url }}#the-wavetable-editor)),
  **Back to Soft Clip** (or **Back to Lowpass**) and **Show Folder**.

Your own tables live in the `Shaper Curves` and `Filter Tables` folders beside your presets.
