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
- Formats: VST3, AU, Standalone (LV2/VST on Linux)

## Roadmap

See [`docs/00-roadmap.md`](docs/00-roadmap.md). In short:

1. **Modernize:** CMake build, current JUCE and C++20, CI, tests ([plan](docs/02-modernization-plan.md))
2. **Safety net:** golden-audio regression tests and performance baselines ([plan](docs/03-testing-strategy.md))
3. **Go modular:** dynamic FX rack → module registry → dynamic generators, filters,
   lanes and modulators ([design](docs/04-modular-architecture.md), [phases](docs/05-modular-roadmap.md))
4. **Performance:** real-time safety, DSP and UI optimization, scaling to many modules ([plan](docs/06-performance-plan.md))

## Building

The project still uses Projucer files. A CMake build is the first item on the roadmap.

1. Get **Projucer 6.0.x** (JUCE 6.0.5 is vendored in `third_party/JUCE`).
2. Open one of the project files:
   - `plugin/modulith.jucer` (VST3 / AU / Standalone)
   - `standalone/modulith.jucer`
   - `headless/modulith.jucer` (command-line renderer)
   - `tests/modulith.jucer` (unit tests)
3. Exporters for Xcode, Visual Studio and Linux Makefiles are already configured.
   Save the project to generate `builds/<exporter>/`, then build it from there.

Generated `JuceLibraryCode/` and `builds/` folders are git-ignored.

> JUCE 6.0.5 may not compile with recent macOS SDKs. The JUCE upgrade is stage S2 in
> the roadmap.

## Contributing

Issues and pull requests are welcome. Please read [`docs/`](docs/README.md) first.
The plan is staged, and every stage has exit criteria.

## License

Modulith is licensed under the **GNU General Public License v3.0 or later**. See
[`LICENSE`](LICENSE).

Modulith is a modified version of GPLv3 source code that is Copyright (C) 2013-2021
Matt Tytel. It is an independent project, not affiliated with or endorsed by the
original author. Origin, modification notices and third-party licenses are listed in
[`NOTICE`](NOTICE) and [`fonts/README.md`](fonts/README.md).
