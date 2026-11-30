---
title: Credits and licence
nav_order: 14
description: "Modulith's licence, its origin, the third-party code, fonts and samples it includes, and the originality of its factory content."
---

# Credits and licence
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## Licence

Modulith is free software. Copyright &copy; 2026 Modulith contributors.

Its source code is licensed under the **GNU General Public License, version 3 or (at your
option) any later version**. You may run it for any purpose, study and change its source, and
share it, with or without changes, under the terms of that licence. The full text is in the
[`LICENSE`](https://github.com/oti4me/modulith/blob/main/LICENSE) file. Modulith comes with no
warranty.

### Licence of distributed binaries

Modulith is built with the JUCE framework (version 9.0.6), which is dual-licensed under the
GNU AGPLv3 and a commercial licence. Modulith uses JUCE under the **AGPLv3**. Modulith's own
source code remains GPLv3-or-later, but binaries that combine Modulith with JUCE are
distributed under the terms of the AGPLv3 (see section 13 of the GNU GPLv3). That requires
offering the complete corresponding source code to everyone who receives a binary. The source
is at [github.com/oti4me/modulith](https://github.com/oti4me/modulith).

## Origin

Modulith is a modified version of GPLv3 source code that is Copyright &copy; 2013-2021 Matt
Tytel. The original copyright and licence notices at the top of each source file are kept
intact, as the GPL requires; the program name in those notices refers to the original program.

Modulith is an independent project. It is not affiliated with, endorsed by or supported by the
original author. It does not use the original product's name or logos, and it does not connect
to any of the original author's web services.

The changes made in the first Modulith release are listed in the
[`NOTICE`](https://github.com/oti4me/modulith/blob/main/NOTICE) file; later changes are recorded
in the git history.

Where this manual mentions "the upstream synth" (for importing its presets, wavetables or skin
files), it means that original program.

## Third-party code

Each component keeps its own licence; the licence files are in its folder in the source.

| Component | Used for | Licence |
|:--|:--|:--|
| **JUCE** 9.0.6 (unmodified, a git submodule) | The plugin and application framework | AGPLv3 (as used by Modulith) |
| **nlohmann/json** | Reading and writing presets, themes and settings | MIT |
| **moodycamel::ConcurrentQueue** | Included in the source tree | Simplified BSD / Boost |
| **KISS FFT** | Fourier transforms | BSD-3-Clause |
| **Macro-oscillator DSP and support code** by Emilie Gillet | The sound models of the **Twist** generator | MIT |
| **Surge Synth Team** filters, waveshapers and support code | The **Filter Block** insert | GPL-3.0 |
| **SIMD Everywhere** | SSE intrinsics on ARM, for the above | MIT |
| **Airwindows** effects by Chris Johnson, as adapted to a common base class by the Surge Synth Team | The **Airwindows** effects | MIT |
| Grain seeding, envelope and level correction adapted from Emilie Gillet's "Clouds" granular player | The **Granular** generator | MIT (notice kept in the file) |
| The six-operator FM engine from Music Synthesizer for Android (Copyright 2012 Google Inc.), as maintained in Dexed (Copyright 2013-2025 Pascal Gauthier) | The **6-Op FM** generator | Apache License 2.0 (notices kept in each file; changes listed in its README) |

The **Import...** converters in the preset browser read preset files of the upstream synth and
of Surge XT; they convert them into Modulith's own modules.

## Fonts

The fonts are bundled into the program as resources. Each keeps its own licence, separate from
the GPLv3 that covers the source code.

| Font | Family | Licence |
|:--|:--|:--|
| Lato Light, Lato Regular | Lato (Łukasz Dziedzic) | SIL Open Font License 1.1 |
| Montserrat Light, Montserrat Regular | Montserrat (The Montserrat Project Authors) | SIL Open Font License 1.1 |
| Barlow Semi Condensed Medium | Barlow Semi Condensed (The Barlow Project Authors), labels in the Modern Metal theme | SIL Open Font License 1.1 |
| Roboto Light, Roboto Regular | Roboto (Google) | Apache License 2.0 |
| Open Sans Light | Open Sans (Google) | Apache License 2.0 |
| Droid Sans Mono | Droid Sans Mono (Google) | Apache License 2.0 |

The OFL allows bundling, embedding and redistribution. The fonts cannot be sold on their own,
and a modified version may not use the reserved font names. The licence texts are in the
[`fonts`](https://github.com/oti4me/modulith/tree/main/fonts) folder of the source.

## Samples

**Upright Piano KW** by FreePats (Roberto and Gonzalo,
[freepats.zenvoid.org](https://freepats.zenvoid.org)), released under the **CC0 1.0** public
domain dedication. It is not part of the Modulith source: `scripts/fetch-samples.sh` fetches
it, and it is installed under `Multisamples/Factory` for the two sampled-piano presets
(*Living Room Upright* and *Late Night Upright*).

## Original content

The factory content shipped with Modulith was made for it:

- **The factory presets** (90 for the synth, 20 for Modulith FX) are original, built from
  Modulith's own modules. Their names are descriptive and use no trademarks.
- **The six-operator voices** (the three banks offered as *Modulith Voices* in the 6-Op FM
  generator, and played by Twist's six-operator models) are Modulith's own 96 voices.
- **The factory wavetables and LFO shapes** are built in code from formulas and lines; nothing
  in them is taken from elsewhere.
- **The sounds of the Nature & Atmosphere presets** are generated in code; they contain no
  recordings.

The only recordings any factory preset uses are the CC0 FreePats piano samples above.

The source also includes three Scala tuning files in its `tunings` folder.

## Contributing

Modulith is developed in the open at
[github.com/oti4me/modulith](https://github.com/oti4me/modulith). Issues and pull requests are
welcome.
