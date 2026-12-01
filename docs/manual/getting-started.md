---
title: Getting started
nav_order: 2
description: "Install Modulith, build it from source, find its files and play your first sound."
---

# Getting started
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## What you get

Modulith comes as two plugins and a standalone app:

| Part | What it is | Formats |
|:--|:--|:--|
| **Modulith** | The synthesizer (an instrument that plays MIDI notes) | VST3, AU (macOS), LV2 (Linux), Standalone |
| **Modulith FX** | The lanes, effects and modulation as an audio effect | VST3, AU (macOS), LV2 (Linux), Standalone |

Modulith is developed on macOS first. The source also builds on Windows 10 or later and
Linux.

## Installing from GitHub Releases

Download the latest build from the [Releases page](https://github.com/oti4me/modulith/releases).
Builds are early testing versions, marked as pre-releases.

| Platform | Download | Contains |
|:--|:--|:--|
| macOS 12 or later (Apple Silicon and Intel) | `Modulith-<version>-macOS.pkg` (installer) | VST3, Audio Unit and standalone, for Modulith and Modulith FX |
| macOS, to place the files yourself | `Modulith-<version>-macOS.zip` | The same, with an `INSTALL.txt` |
| Windows 10 or later (experimental) | `Modulith-<version>-Windows.zip` | VST3 and standalone |
| Linux x86_64 (experimental) | `Modulith-<version>-Linux-x86_64.tar.gz` | VST3, LV2 and standalone, with an install script |

### macOS: the installer

Open `Modulith-<version>-macOS.pkg` and follow the steps. It installs, for each of Modulith
and Modulith FX, the VST3 plugin, the Audio Unit and the standalone app:

| Part | Installed in (for all users) | Installed in (for you only) |
|:--|:--|:--|
| VST3 | `/Library/Audio/Plug-Ins/VST3` | `~/Library/Audio/Plug-Ins/VST3` |
| Audio Unit | `/Library/Audio/Plug-Ins/Components` | `~/Library/Audio/Plug-Ins/Components` |
| Standalone app | `/Applications` | `~/Applications` |

Choose **Customize** to leave any part out. Installing for all users asks for an
administrator password. When it is done, restart your music software or rescan its plugins.

{: .warning }
The installer is not signed with an Apple Developer ID yet, so the first time you open it
macOS says it can't be opened. Click **Done**, open **System Settings > Privacy & Security**,
and click **Open Anyway** next to the message about the installer. What the installer puts in
place then opens normally; there is nothing else to allow.

### macOS: placing the files yourself

If you prefer the zip, copy each item from it into the folders in the table above. Files
copied by hand keep macOS's download flag, so run this once in Terminal before opening them
(and change the paths if you copied to `/Library`):

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Modulith*.vst3 ~/Library/Audio/Plug-Ins/Components/Modulith*.component /Applications/Modulith*.app
```

### Linux

The Linux download needs x86_64 Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12,
Fedora 36 or newer), with ALSA (and JACK if you use it), FreeType, fontconfig and X11.
Unpack it, then run its install script from the unpacked folder:

```bash
tar xzf Modulith-<version>-Linux-x86_64.tar.gz
cd Modulith-<version>-Linux-x86_64
./install.sh
```

| Part | Installed in (for you only) | With `sudo ./install.sh --system` (all users) |
|:--|:--|:--|
| VST3 | `~/.vst3` | `/usr/local/lib/vst3` |
| LV2 | `~/.lv2` | `/usr/local/lib/lv2` |
| Standalone apps | `~/.local/bin/modulith`, `~/.local/bin/modulith-fx` | `/usr/local/bin` |

It also adds Modulith and Modulith FX to your applications menu. Run it again to install a
newer version over the old one. `./install.sh --uninstall` removes everything it installed
(add `--system`, with `sudo`, for an all-users install). Your presets and files are kept.

### Windows

The Windows download has an `INSTALL.txt` saying where its files go.

The Windows and Linux builds have not been tested on those systems yet. If you try one,
please say how it went in the [issues](https://github.com/oti4me/modulith/issues).

You can also build Modulith yourself, as described below.

## Building from source

### What you need

- CMake 3.22 or later
- Ninja
- A C++20 compiler
- macOS 12 or later, Windows 10 or later, or Linux (with JUCE's Linux dependencies)
- git

On macOS the Command Line Tools are enough. You do not need a full Xcode install.

### Get the code

The JUCE framework is a git submodule, so clone with submodules:

```bash
git clone --recurse-submodules https://github.com/oti4me/modulith.git
cd modulith
```

If you already cloned without them, fetch them afterwards:

```bash
git submodule update --init --depth 1
```

### Build

```bash
cmake --preset release
cmake --build --preset release
```

The `release` preset also builds the tests. You can run them with `ctest --preset release`,
but you do not need to. If you only want the product, use the `package` preset instead
(`cmake --preset package` and `cmake --build --preset package`); everything below works the
same with `package` in place of `release`.

Builds go into `build/<preset>/`. The plugins end up in
`build/release/src/modulith_plugin_artefacts/Release/` (Modulith) and
`build/release/src/modulith_fx_artefacts/Release/` (Modulith FX), one folder per format.

### Install the plugins

A build never installs anything on its own. Copy the plugins into your plugin folders with
the install script, passing the preset you built:

```bash
scripts/install-plugins.sh release
```

On macOS this copies:

| File | To |
|:--|:--|
| `Modulith.vst3`, `Modulith FX.vst3` | `~/Library/Audio/Plug-Ins/VST3` |
| `Modulith.component`, `Modulith FX.component` | `~/Library/Audio/Plug-Ins/Components` |

It also restarts the macOS Audio Unit registry so hosts see the AU without logging out.

On Linux the VST3 bundles go to `~/.vst3` and the LV2 bundles to `~/.lv2`. On Windows the
VST3 bundles go to `%LOCALAPPDATA%\Programs\Common\VST3`.

If you have fetched the piano samples (see [The sampled pianos](#the-sampled-pianos)), the
same script also installs them.

### The standalone app

The standalone app is built with the plugins. On macOS it is
`build/release/src/modulith_plugin_artefacts/Release/Standalone/Modulith.app`. You can run
it from there or copy it to your Applications folder.

## Where your files live

Modulith keeps everything you make in a `Modulith` folder inside your Music folder. On macOS
that is `~/Music/Modulith`. The folders are made the first time they are needed.

| Folder | What is in it |
|:--|:--|
| `Presets` | Your synth presets (`.modulith` files), in any folders you like. The factory presets are written into `Presets/Factory`. |
| `FX Presets` | Modulith FX presets, with its factory set in `FX Presets/Factory`. |
| `Themes` | Theme files (`.modulith-theme`). See [Themes]({{ '/manual/themes.html' | relative_url }}). |
| `Wavetables` | Wavetables you save or import (`.modtable`). |
| `Samples` | Audio files for the Sampler and Granular generators (`.wav`, `.aif`, `.aiff`, `.flac`). |
| `Multisamples` | SFZ instruments for the Multisample generator. The factory piano goes in `Multisamples/Factory`. |
| `Shapes` | LFO shapes you save (`.modshape`). |
| `Shaper Curves` | Tables for the Table Shaper effect. |
| `Filter Tables` | Tables for the Table Filter effect. |
| `SysEx` | Six-operator FM voice banks (`.syx`) for the 6-Op FM generator. |

The library folders are siblings of `Presets`, so the synth and Modulith FX share the
wavetables, tables and themes.

Your choice of theme and the keyboard settings are kept in a small settings file,
`interface.json`, in a `Modulith` folder in your user application-data folder (on macOS,
`~/Library/Modulith/interface.json`).

{: .note }
A factory preset you change, rename or delete stays that way. Modulith remembers which
factory presets it has written (in `Presets/Factory/.factory_installed.json`) and only adds
presets that are new in a later version. It never overwrites a file that is already there.

## Your first sound

1. Open your DAW and add **Modulith** to an instrument (MIDI) track.
2. Play a note from a MIDI keyboard, or put a few notes in a clip.

You hear the starting patch, called **Init**: one wavetable oscillator in *Generator 1*,
going through *Lane A* to the master, with *Envelope 1* opening its level for each note.

3. Click the preset name in the middle of the top bar to open the preset browser. Pick a
   folder on the left and click a preset to load it. The `<` and `>` arrows either side of the
   name step through the presets without opening the browser.

{: .note }
The keyboard along the bottom of the window shows the notes being played. It does not play
notes itself when you click it. Use a MIDI keyboard, your DAW's on-screen keyboard or a clip.

In the standalone app, choose your audio output and MIDI input in the app's audio and MIDI
settings before you play.

## The sampled pianos

Two factory presets in the *Pianos* folder, **Living Room Upright** and **Late Night
Upright**, play a real recorded piano: the *Upright Piano KW* by FreePats, released into the
public domain (CC0 1.0). The recordings are about 33 MB, so they are not kept in the
Modulith source. Without them those two presets are silent.

To add them, from the source folder:

```bash
scripts/fetch-samples.sh
scripts/install-plugins.sh release
```

`fetch-samples.sh` downloads the instrument (with git, at the exact version the presets were
made with) into `samples/`. `install-plugins.sh` then copies it to
`~/Music/Modulith/Multisamples/Factory/Upright Piano KW`.

If you would rather copy it yourself, the presets look for
`Multisamples/Factory/Upright Piano KW/UprightPianoKW-20220221.sfz` inside your Modulith
folder.

## Next steps

- [Interface tour]({{ '/manual/interface.html' | relative_url }}): what is where in the window.
- [Generators]({{ '/manual/generators.html' | relative_url }}): the sound sources.
- [Modulation]({{ '/manual/modulation.html' | relative_url }}): making controls move.
