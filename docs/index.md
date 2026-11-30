---
title: Home
layout: home
nav_order: 1
description: "Modulith is a free, open-source modular software synthesizer for macOS (VST3, AU and standalone)."
permalink: /
---

# Modulith
{: .fs-9 }

A free, open-source modular synthesizer. Add as many sound sources, filters, effects and
modulators as your computer can run, and route them where you like.
{: .fs-6 .fw-300 }

[Get started]({{ '/manual/getting-started.html' | relative_url }}){: .btn .btn-primary .fs-5 .mb-4 .mb-md-0 .mr-2 }
[Modulith on GitHub](https://github.com/oti4me/modulith){: .btn .fs-5 .mb-4 .mb-md-0 }

![The Synth page of Modulith: macros on the left, generators and effect lanes in the middle, the modulation section along the bottom]({{ '/assets/images/synth-page.png' | relative_url }})

---

## What Modulith is

Modulith is a software synthesizer plugin. It runs inside a music program (a DAW) as a
VST3 or Audio Unit instrument, or on its own as a standalone app. It is free software under
the GNU General Public License, version 3 or later, and is built for macOS first.

A Modulith sound is built from a few kinds of parts:

- **Generators** make the sound. Each generator holds one or more sources (wavetable,
  analog-style, sampler, granular, six-operator FM, physical models and more), a row of
  inserts such as filters, an optional amp envelope and a level.
- **Lanes** carry effects. Generators send to one or more lanes, lanes feed the master, and
  the master goes to the output.
- **Modulators** move things: envelopes, LFOs, random sources, sixteen macros, the step
  sequencer's modulation lanes, and what you play (velocity, aftertouch, the wheels, MPE).
  Drag a modulator's handle onto any control to make it move.

## What it can do

- Sixteen kinds of sound source, from classic oscillators to a six-operator FM engine with a
  full editor, an SFZ multisample player, granular and spectral playback of your own samples,
  and string and modal physical models.
- Up to five effect lanes plus the master, with reverb, delay, chorus, compressor, EQs,
  filters, table-based shapers and filters, a set of further effects, and the Airwindows
  collection.
- A modulation matrix with bipolar and stereo routings, curves and a drawable remap for
  every routing.
- A step sequencer with Sequencer, Arpeggiator and Chords modes, four patterns, scales,
  generators and MIDI export, plus up to eight modulation lanes in time with the host.
- A preset browser with folders, favourites, search and tags, and a factory library of 90
  presets.
- Seven built-in themes, and themes of your own as simple JSON files.
- **Modulith FX**, the same lanes, effects and modulation as an effect plugin for any audio
  track.

## Quick links

| If you want to... | Read |
|:--|:--|
| Install Modulith or build it from source | [Getting started]({{ '/manual/getting-started.html' | relative_url }}) |
| Find your way around the window | [Interface tour]({{ '/manual/interface.html' | relative_url }}) |
| Learn what each sound source does | [Generators]({{ '/manual/generators.html' | relative_url }}) |
| Add and route effects | [Lanes and effects]({{ '/manual/lanes-and-effects.html' | relative_url }}) |
| Make things move | [Modulation]({{ '/manual/modulation.html' | relative_url }}) |
| Play patterns, arpeggios and chords | [Sequencer page]({{ '/manual/sequencer.html' | relative_url }}) |
| Set polyphony, tuning, MPE and oversampling | [Advanced page]({{ '/manual/advanced.html' | relative_url }}) |
| Browse, save and organise sounds | [Presets]({{ '/manual/presets.html' | relative_url }}) |
| Change the look | [Themes]({{ '/manual/themes.html' | relative_url }}) |
| Process audio tracks | [Modulith FX]({{ '/manual/modulith-fx.html' | relative_url }}) |
| Look up a gesture | [Shortcuts and gestures]({{ '/manual/shortcuts.html' | relative_url }}) |
| Fix a problem | [Troubleshooting and FAQ]({{ '/manual/troubleshooting.html' | relative_url }}) |
| See the licence and third-party credits | [Credits and licence]({{ '/manual/credits.html' | relative_url }}) |
