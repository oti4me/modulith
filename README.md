# Modulith

Modulith is a free, open-source modular software synthesizer. Add as many sound sources,
filters, effects and modulators as your computer can run, several of the same type if you
like, and route them where you want. It runs as a VST3 or Audio Unit instrument, or as a
standalone app, and comes with **Modulith FX**, the same lanes, effects and modulation as an
effect plugin.

**[Read the user manual](https://oti4me.github.io/modulith/)**

![The Synth page of Modulith](docs/assets/images/synth-page.png)

> **Status: early testing.** Modulith is developed on macOS first. Download a build from the
> [Releases page](https://github.com/oti4me/modulith/releases) (macOS; Windows and Linux
> builds are experimental), or build it from source (below). Please report problems in the
> issue tracker.

## Features

- **Generators:** sixteen kinds of sound source, among them wavetable (with an editor and
  import from audio), analog-style, noise, sampler, granular, spectral, an SFZ multisample
  player, string and modal physical models, and a six-operator FM engine with its own editor
- **Inserts and effects:** filters with many models, plus reverb, delay, chorus, flanger,
  phaser, distortion, compressor, limiter, EQ, Table Shaper, Table Filter, further effects
  and the Airwindows collection, on up to five effect lanes and the master
- **Modulation:** envelopes, LFOs with a shape library, random sources, sixteen macros, MPE,
  and drag-and-drop routing; a matrix page with bipolar and stereo routings and a drawable
  remap curve for each
- **Sequencer:** Sequencer, Arpeggiator and Chords modes, patterns, scales and modulation
  lanes in time with the host
- **Presets:** a browser with folders, favourites, search and tags, and 90 factory presets
- **Themes:** seven built-in themes, from dark to light to two hardware looks, and themes of
  your own as JSON files
- **Formats:** VST3, AU (macOS), LV2 (Linux), Standalone

## Developer docs

The design notes and plans behind the rebuild are in [`docs/`](docs/README.md), starting
with [`docs/00-roadmap.md`](docs/00-roadmap.md).

## Building

Requirements: CMake ≥ 3.22, Ninja, a C++20 compiler and macOS 12+ / Windows 10+ /
Linux (JUCE's [Linux dependencies](https://github.com/juce-framework/JUCE/blob/master/docs/Linux%20Dependencies.md)).
On macOS the Command Line Tools are enough; a full Xcode install is not needed.

JUCE is a git submodule. Clone with submodules, or initialise them afterwards:

```bash
git submodule update --init --depth 1
```

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
```

Presets (outputs go to `build/<preset>/`):

| Preset | Use |
|--------|-----|
| `debug` / `dev`, `release`, `relwithdebinfo` | Day-to-day work. Developer mode is on: tests, format and spell targets |
| `asan`, `tsan` | Debug builds with sanitizers |
| `tidy`, `cppcheck` | Static analysis while building, best limited to one target (`--target modulith_headless`) |
| `package`, `release-universal` | Product-only release builds for packaging (universal = macOS arm64 + x86_64) |
| `ci-*` | Used by GitHub Actions |

| Target | Output |
|--------|--------|
| `modulith_plugin_VST3` / `_AU` / `_LV2` / `_Standalone` | `src/modulith_plugin_artefacts/<Config>/{VST3,AU,LV2,Standalone}/` (AU on macOS, LV2 on Linux; the standalone app is `Standalone/Modulith.app` on macOS) |
| `modulith_fx_VST3` / `_AU` / `_LV2` / `_Standalone` | Modulith FX, in `src/modulith_fx_artefacts/<Config>/` |
| `modulith_headless` | command-line renderer, `src/modulith_headless_artefacts/<Config>/modulith-headless` |
| `modulith_tests` | unit test runner (run through `ctest`) |

Example: render a render spec (a patch with note events; the golden cases in
`tests/golden/cases_v3` are examples) to a WAV file.

```bash
build/release/src/modulith_headless_artefacts/Release/modulith-headless --spec tests/golden/cases_v3/v3_init_chord.json -o chord.wav
```

Install or package a build (the layout is documented in
[`cmake/ModulithInstall.cmake`](cmake/ModulithInstall.cmake)):

```bash
cmake --install build/release --prefix ~/modulith-install
```

```bash
cmake --preset package && cmake --build --preset package && cpack --config build/package/CPackConfig.cmake
```

### Development helpers

- `scripts/run-standalone.sh` builds (dev preset) and launches the standalone app;
  `scripts/run-quick.sh` launches without building.
- `scripts/install-plugins.sh [preset]` copies the VST3/AU/LV2 into your user plugin
  folders. Builds never install plugins on their own.
- Formatting and spelling, as build targets or plain scripts (CI runs the same thing):

```bash
cmake --build --preset dev --target format-check
```

```bash
cmake --build --preset dev --target format-fix
```

```bash
cmake --build --preset dev --target spell-check
```

  `format-*` needs clang-format 18+, `spell-*` needs `pip install codespell`.
  `.git-blame-ignore-revs` lists the bulk reformat; run
  `git config blame.ignoreRevsFile .git-blame-ignore-revs` once so `git blame` skips it.
- `ccache`/`sccache` are used automatically when installed.

JUCE 9.0.6 is used unmodified (see [`docs/juce-patches.md`](docs/juce-patches.md) for
how upstream's old JUCE patches were replaced). CMake is the only build system.

## Contributing

Issues and pull requests are welcome. Please read [`docs/`](docs/README.md) first.
The plan is staged, and every stage has exit criteria.

## License

Modulith's source code is licensed under the **GNU General Public License v3.0 or
later**. See [`LICENSE`](LICENSE). Binaries are built with JUCE 9, which Modulith uses
under the AGPLv3, so distributed binaries fall under the AGPLv3 terms (details in
[`NOTICE`](NOTICE)).

Modulith is a modified version of GPLv3 source code that is Copyright (C) 2013-2021
Matt Tytel. It is an independent project, not affiliated with or endorsed by the
original author. Origin, modification notices and third-party licenses are listed in
[`NOTICE`](NOTICE) and [`fonts/README.md`](fonts/README.md).
