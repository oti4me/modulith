# Modulith

Modulith is an open-source spectral-warping wavetable synthesizer, being rebuilt into a
fully modular instrument. The aim is to add as many oscillators, filters, effects and
modulators as your machine can run, including several of the same type, and route them
freely.

> **Status: early.** This first release is the starting codebase, cleaned and rebranded.
> It has the same feature set as the code it comes from. The modular rebuild,
> modernized build system and performance work are planned in [`docs/`](docs/README.md).

## Features (today)

- Wavetable oscillators with spectral warping and morphing, plus a sampler
- Filters: analog, dirty, ladder, digital, diode, formant, comb, phaser
- Effects: chorus, compressor, delay, distortion, EQ, filter, flanger, phaser, reverb
- Drag-and-drop modulation with real-time visual feedback: LFOs, envelopes, random
  sources, macros, MPE
- Wavetable editor, including import from audio
- Formats: VST3, AU (macOS), LV2 (Linux), Standalone

## Roadmap

See [`docs/00-roadmap.md`](docs/00-roadmap.md). In short:

1. **Modernize:** CMake build, current JUCE and C++20, CI, tests ([plan](docs/02-modernization-plan.md))
2. **Safety net:** golden-audio regression tests and performance baselines ([plan](docs/03-testing-strategy.md))
3. **Go modular:** dynamic FX rack → module registry → dynamic generators, filters,
   lanes and modulators ([design](docs/04-modular-architecture.md), [phases](docs/05-modular-roadmap.md))
4. **Performance:** real-time safety, DSP and UI optimization, scaling to many modules ([plan](docs/06-performance-plan.md))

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
| `modulith_plugin_VST3` / `_AU` / `_LV2` / `_Standalone` | `src/modulith_plugin_artefacts/<Config>/{VST3,AU,LV2,Standalone}/` (AU on macOS, LV2 on Linux) |
| `modulith_app` | standalone app, `src/modulith_app_artefacts/<Config>/Modulith.app` |
| `modulith_headless` | command-line renderer, `src/modulith_headless_artefacts/<Config>/modulith-headless` |
| `modulith_tests` | unit test runner (run through `ctest`) |

Example: render the init patch as a C-major chord.

```bash
build/release/src/modulith_headless_artefacts/Release/modulith-headless -o chord.wav -l 2 -m C3,E3,G3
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
