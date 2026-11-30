---
title: Troubleshooting and FAQ
nav_order: 13
description: "Answers to common problems: the plugin not showing up, no sound, silent piano presets, the sequencer taking over the keys, themes and presets."
---

# Troubleshooting and FAQ
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## Installing

### Where can I download Modulith?

Ready-made builds are coming soon on the
[GitHub Releases page](https://github.com/oti4me/modulith/releases). For now, build it from
source; see [Getting started]({{ '/manual/getting-started.html' | relative_url }}#building-from-source).

### My DAW does not list Modulith

- A build does not install the plugins on its own. Run `scripts/install-plugins.sh` with the
  preset you built (for example `scripts/install-plugins.sh release`). It prints a line for each
  plugin it installs; if it says "No plugin build found", build first.
- Make your DAW rescan its plugins. Some hosts only scan at start-up, so restart the DAW.
- On macOS, the install script restarts the Audio Unit registry so the AU shows up without
  logging out. If an AU host still does not see it, log out and in again.
- Look under the name **Modulith** (the instrument) and **Modulith FX** (the effect). The
  manufacturer is **Modulith**.

### The build fails at the start

Make sure the JUCE submodule is there: run `git submodule update --init --depth 1` in the
source folder, then build again. You need CMake 3.22 or later, Ninja and a C++20 compiler.

## Sound

### I click the keyboard and nothing happens

The keyboard along the bottom only shows notes; it does not play them. Play from a MIDI
keyboard, from your DAW's on-screen keyboard, or from a clip.

### No sound at all

- Check that MIDI reaches the track Modulith is on (the keys on Modulith's keyboard light up
  when it does).
- Check the **MASTER** fader at the top right. It belongs to your project, so a preset never
  changes it.
- Check that the generators send somewhere: the caption should say "TO LANE A" (or another
  lane, or the master), not "TO NOTHING". Use **...** > **Send To** in the caption.
- Check the levels of the generator, the lane and the master, and that nothing important is
  switched off (a grey on/off dot).
- If the sequencer is on, the keys run the sequencer rather than playing notes. With Trigger set
  to **Transport**, it only plays while the DAW is playing; see below.

### Living Room Upright and Late Night Upright are silent

These two presets play recorded piano samples, which are downloaded separately. Run
`scripts/fetch-samples.sh` and then `scripts/install-plugins.sh` from the source folder. See
[The sampled pianos]({{ '/manual/getting-started.html' | relative_url }}#the-sampled-pianos).

### My keys play a pattern instead of notes

The sequencer is on. Switch it off with the dot at the left of the Sequencer page's top bar.
See [Sequencer page]({{ '/manual/sequencer.html' | relative_url }}).

### A latched arpeggio or pattern will not stop

Click the red square (the play indicator in the Sequencer page's top bar, or the stop button
in the Keys section).

### The CPU load is high

The footer shows the CPU load, and a module's right-click menu shows its own share when it is
noticeable. The usual costs are many voices, many unison voices, high oversampling
and heavy effects. Try lowering **Quality** (oversampling) in the voice bar, or the number of
**Voices**.

## Modulation

### I dragged a modulator onto a knob but nothing seems to move

- The new routing starts at 50%. Right-click the knob to see it and change its amount.
- Check the modulator is switched on (its on/off dot, and the dot in the modulation header).
- An envelope or per-note LFO only moves while notes play.
- Check the routing is not bypassed (a grey ring on the knob, or "(bypassed)" on the Matrix
  page).

### How do I see everything that is modulated?

Open the **MATRIX** page. Every routing is a row there. See
[The Matrix page]({{ '/manual/modulation.html' | relative_url }}#the-matrix-page).

## Presets

### A preset will not load

The status line under the preset name says why ("Not loaded: ..."). Modulith reads its own
`.modulith` files. To bring in presets from other synths, use **Import...** in the preset
browser.

### I changed or deleted a factory preset and want it back

Move or delete the `Factory` folder inside your `Presets` folder (with the hidden
`.factory_installed.json` file in it), then restart your DAW. The factory presets are written
again the next time Modulith loads. See
[Changing the factory presets]({{ '/manual/presets.html' | relative_url }}#changing-the-factory-presets).

### My presets do not appear in the browser

Click **Rescan** at the bottom left of the browser. Presets must be `.modulith` files somewhere
inside your `Presets` folder (Modulith FX reads `FX Presets`).

### Why did my undo history disappear?

Loading a preset starts the undo history afresh.

## Themes and display

### My theme file does not appear in the Theme menu

Check that:

- the file is directly in the `Themes` folder beside your presets (not in a subfolder) and ends
  in `.modulith-theme`;
- it is valid JSON with `"modulith_theme": 1` and a non-empty `name`;
- its `name` is not the same as a built-in theme's or another file's;
- `colours` has every required colour (`border`, `window`, `column`, `body`, `display`, `dim`,
  `text`, `bright`), each written as `"#rrggbb"`.

See [Theme files]({{ '/manual/themes.html' | relative_url }}#theme-files).

### Part of the window is missing

The macro column, the modulation section, the voice bar and the keyboard can each be folded or
hidden. See [Folding and collapsing]({{ '/manual/interface.html' | relative_url }}#folding-and-collapsing)
and [The keyboard]({{ '/manual/themes.html' | relative_url }}#the-keyboard).

### The window is too small or too large

Drag the window's corner. Modulith can be from 900 by 600 to 3000 by 2000 pixels, and remembers
its size with your project.

## About Modulith

### Is Modulith free?

Yes. It is free software under the GNU General Public License, version 3 or later: you may
run it for any purpose, and study, change and share its source under the licence's terms. See
[Credits and licence]({{ '/manual/credits.html' | relative_url }}).

### Where do the factory presets come from?

They were made for Modulith and are distributed with it under its licence. None is copied
from another product. The two sampled-piano presets play the public-domain FreePats
recordings; see [Credits and licence]({{ '/manual/credits.html' | relative_url }}).

### Where do I report a bug or ask for a feature?

Open an issue on [GitHub](https://github.com/oti4me/modulith/issues).
