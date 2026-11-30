---
title: Advanced page
nav_order: 8
description: "Oscillator options, voice settings, polyphony, note priority, tuning, MPE, oversampling, the analyser, preset details and controller assignments."
---

# Advanced page
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## Overview

The **ADVANCED** tab gathers the settings you change less often. On the left: the
oscillators' extra options, then the voice settings, oversampling and an analyser. On the
right: the preset's details, then the MIDI controller and host automation assignments.

![The Advanced page]({{ '/assets/images/advanced-page.png' | relative_url }})

## Oscillators

A row for every **wavetable oscillator** in the patch, named by its generator. (Other source
types do not appear here.)

| Setting | What it does |
|:--|:--|
| **Note Track** | The pitch follows the keys. Off, every note plays at the same pitch. |
| **Hi-Res Wavetable** | A switch kept with the patch. In this version it does not change the sound. |
| **STACK** | The unison stack (also on the oscillator's panel): Unison, Center Drop 12, Center Drop 24, Octave, 2x Octave, Power Chord, 2x Power Chord, Major Chord, Minor Chord, Harmonics or Odd Harmonics. |
| **DETUNE RANGE** | The range the unison **Detune** control covers. |
| **Unison Blend** | The balance between the centre voice and the detuned ones. |
| **Stereo Unison** | How widely the unison voices spread across the stereo field. |
| **Table Spread** | Spreads the unison voices across the wavetable's frames. |
| **Spect Spread** | Spreads the spectral morph amount across the unison voices. |
| **Dist Spread** | Spreads the warp amount across the unison voices. |

If the patch has no wavetable oscillators, the section says so.

## Voice

| Setting | What it does |
|:--|:--|
| **POLYPHONY** | How many notes can sound at once, 1 to 32 (8 by default). Click the arrows. |
| **NOTE PRIORITY** | Which notes keep sounding when there are more notes than voices: **Newest**, **Oldest**, **Highest**, **Lowest** or **Round Robin** (the default). Click for the list. |
| **VOICE OVERRIDE** | What happens to a voice that has to make way: **Kill** (the default) or **Steal**. Click to switch. |
| **TUNING** | The tuning in use. Click it to load a tuning file or go back to the default (see below). |
| **LEGATO** | Overlapping notes do not restart the envelopes. |
| **MPE** | MIDI Polyphonic Expression (see below). |

The voice bar on the Synth page has the same polyphony, legato, MPE, tuning and oversampling
settings, plus velocity tracking, pitch bend, glide, transpose and tune. See
[The voice bar]({{ '/manual/interface.html' | relative_url }}#the-voice-bar).

### Tuning

By default Modulith plays in equal temperament (12-TET). To use another tuning, click
**TUNING** (here or in the voice bar) and choose **Load Tuning File...**, or use **Load Tuning
File...** in the top bar's menu. Modulith reads:

- **Scala scale files** (`.scl`);
- **Scala keyboard maps** (`.kbm`). A keyboard map applies to the scale already loaded;
- **`.tun` files**.

The tuning's name then shows in place of 12-TET. **Default (12-TET)** goes back. The tuning is
saved with the preset. A file that is not a tuning file is refused with a message in the
status line.

The Modulith source includes three example Scala files in its `tunings` folder:
*5 Limit*, *7 Limit* and *Pythagorean*.

### MPE

With **MPE** on, Modulith expects MIDI Polyphonic Expression from an MPE controller: channel 1
is the master channel and channels 2 to 16 carry one note each. Each note's pitch bend,
pressure and slide (CC 74) then belong to that note alone, so they can be routed per note
from the **Aftertouch** and **Slide** voice values and the **Pitch Wheel** on the
[Matrix page]({{ '/manual/modulation.html' | relative_url }}#voice-values).

## Oversampling

How many times the sample rate the engine runs at internally. Higher settings reduce
aliasing in bright sounds and distortion, and use more CPU.

| Setting | |
|:--|:--|
| **1x (Draft)** | Lowest CPU. |
| **2x (Recommended)** | The default. |
| **4x (High CPU)** | |
| **8x (Ultra CPU)** | |

The same setting is **Quality** in the voice bar. It is saved with the preset.

## Analysis

The output as an oscilloscope (triggered on a rising zero crossing, so a steady note stands
still) and a spectrum from 20 Hz to 20 kHz. The spectrum is tilted up 3 dB per octave, so a
natural roll-off reads as level.

## Preset

The current preset's details, saved with it:

- **Name** and **Author**;
- **Comments**: what the macros do, how to play it;
- **Tags**: click a chip to add or remove a tag: bass, lead, pad, pluck, keys, fx, drum and
  sequence, plus any other tags the preset has. **+ TAG** adds a tag of your own;
- **File**: where the preset is saved, or *Not saved yet*.

The preset browser shows and searches the same details. See
[Presets]({{ '/manual/presets.html' | relative_url }}).

## Controllers

Two lists side by side.

**MIDI CONTROLLERS** lists every MIDI mapping in the patch: the CC number (named for common
ones such as Mod Wheel, Breath, Volume, Pan, Expression and Sustain) and the control it drives.
Click the **x** to remove one, or **Clear all**. To add one, right-click any control and choose
**MIDI Learn**.

**HOST AUTOMATION** lists the automation slots in use: the slot number and the control it is
assigned to. Click a slot to point it at another control, or the **x** to free it. Click **+
CHOOSE A CONTROL** to assign the first free slot. Slots appear in your host as Automation 1, 2,
3 and so on.

See [MIDI learn]({{ '/manual/modulation.html' | relative_url }}#midi-learn) and
[Host automation]({{ '/manual/modulation.html' | relative_url }}#host-automation).
