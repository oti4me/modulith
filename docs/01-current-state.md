# 01 — Current state (audit)

Snapshot of the upstream codebase as forked (v1.0.6 source). Use this as the "before"
picture for every plan. Names and paths below use the Modulith naming
(`modulith::`, `*.jucer` → `modulith.jucer`).

> **Layout changed in S6/F1:** links and paths below use the new layout (`src/dsp`,
> `src/engine`, `src/ui`, `src/apps`). Sizes and descriptions are from the original
> snapshot, when parameters, constants and modulation types still lived in `src/common`
> (now `src/dsp/parameters`).
>
> **Since fixed:** S3 removed the Projucer projects, the root `Makefile`, `debian/`, the
> unity build, the forked effects engine, `third_party/VST_SDK` and all account/download/
> update/store/text-to-wavetable code; the links below point at files that no longer exist
> and are kept as plain text.
>
> **Already fixed in the initial commit (S0):** Firebase SDK removed and auth compiled
> out; generated `JuceLibraryCode/` (128 files) and `builds/` (73 files) removed;
> upstream branding and logos replaced; signing team IDs removed. The audit below
> still describes them so the "before" picture is complete.

## 1. Size and layout

~88k lines of C++ in 209 `.cpp` files.

| Area | Lines | Notes |
|------|------:|-------|
| `src/ui/` | ~51k | JUCE + OpenGL UI. `editor_sections/` 25k, `editor_components/` 16k, `wavetable/` 6k, `look_and_feel/` 4k |
| `src/dsp/` | ~25k | DSP engine. `framework/` 7k, `filters/` 4k, `modules/` 4k, `producers/` 3k, `effects/` 2k |
| `src/engine/` | ~10k | Parameters, `SynthBase`, load/save, MIDI, tuning, wavetable creation |
| `src/apps/plugin/`, `src/apps/standalone/`, `src/apps/headless/` | small | App entry points |

Largest files (refactor candidates):

| File | Lines |
|------|------:|
| [`modulation_manager.cpp`](../src/ui/editor_sections/modulation_manager.cpp) | 1992 |
| [`load_save.cpp`](../src/engine/load_save.cpp) | 1956 |
| [`synth_oscillator.cpp`](../src/dsp/producers/synth_oscillator.cpp) | 1514 |
| [`popup_browser.cpp`](../src/ui/editor_sections/popup_browser.cpp) | 1401 |
| [`modulation_matrix.cpp`](../src/ui/editor_sections/modulation_matrix.cpp) | 1254 |
| [`oscillator_section.cpp`](../src/ui/editor_sections/oscillator_section.cpp) | 1186 |

## 2. Build system

- **Four Projucer projects**: `plugin/modulith.jucer` (443 file
  entries), `standalone/` (454), `headless/` (197), `tests/` (557). A new source file must
  be added to up to four `.jucer` files by hand.
- **Generated code is committed**: 128 files under `*/JuceLibraryCode/` (including
  `BinaryData.cpp`) and 73 exporter files under `*/builds/` (Xcode, VS2017/2019, Linux
  makefiles, iOS).
- **Root `Makefile`** is Linux-only, drives the generated Linux makefiles, and
  references an `effects/` project that does not exist in this repo.
- **Broken ModulithFX target**: `src/unity_build/effects.cpp`
  includes `effects_plugin.cpp` / `effects_editor.cpp`, which are not in the repo. A forked
  engine for it lived in `src/synthesis/effects_engine/`.
- **Hand-maintained unity build** files in `src/unity_build/`.
- **Compiler flags** (from `.jucer`): `-ffast-math -ftree-vectorize -ftree-slp-vectorize
  -funroll-loops -fvisibility=hidden`; LTO enabled only in some configs.
- **Developer machine** (as of 2026-11): Apple Silicon, macOS SDK 27.2, CMake 4.1 and Ninja
  installed, **no full Xcode** → the committed Xcode projects cannot be built here; CMake +
  Ninja + Command Line Tools can.

## 3. Dependencies (`third_party/`)

| Dependency | Version | Size | Status |
|------------|---------|------|--------|
| JUCE | 6.0.5 (2020) | 26 MB, 1668 tracked files | Very likely to fail on current macOS SDKs (untested). May contain upstream-specific patches — diff against upstream before upgrading. |
| Firebase C++ SDK | — | 136 MB, 334 tracked files | Only used for upstream account auth (forks must not contact upstream services). **Removed in the initial commit.** |
| VST_SDK (VST3) | — | 4 MB | JUCE ships its own VST3 SDK → **remove**. |
| nlohmann/json | ~3.x (2018) | 584 KB | Update and pin. |
| moodycamel concurrentqueue | — | 148 KB | Keep; pin version. |
| kissfft | — | 48 KB | Keep; pin version. Consider platform FFT (vDSP/PFFFT) later — see [06](06-performance-plan.md). |

C++ standard: **C++14** (`cppLanguageStandard="14"`).

## 4. Tests and tooling

- Tests exist under [`tests/`](../tests/) (synthesis, interface, stress) using JUCE
  `UnitTest`, built only via `tests/modulith.jucer`. Not run automatically.
- [`headless`](../src/apps/headless/main.cpp) can render presets to WAV — the basis for the
  golden-audio suite.
- No CI, no `.clang-format`, no `.clang-tidy`, no sanitizer builds, no benchmarks.

## 5. Architecture: fixed slots everywhere

The engine, parameters, presets and UI all assume a compile-time number of each module.

| Limit | Value | Defined in |
|-------|------:|------------|
| Oscillators | 3 (+1 sampler) | [`synth_constants.h:26`](../src/dsp/parameters/synth_constants.h) |
| Filters | 2 (+1 Filter FX) | `synth_constants.h` |
| Effects | 9, one of each | `constants::Effect` enum, [`synth_constants.h:100`](../src/dsp/parameters/synth_constants.h) |
| LFOs / Envelopes / Random LFOs / Macros | 8 / 6 / 4 / 4 | [`synth_constants.h:25-37`](../src/dsp/parameters/synth_constants.h) |
| Modulation connections | 64 | `kMaxModulationConnections` |
| Max polyphony | 33 (32 active) | `kMaxPolyphony` |

These constants are used ~76 times across 37 files. Key couplings:

1. **Parameter identity = fixed string name.** [`synth_parameters.cpp:551-582`](../src/dsp/parameters/synth_parameters.cpp)
   expands parameter groups into names like `osc_2_level`, `lfo_5_frequency` at startup.
   The same names are the engine control keys (`createPolyModControl(name)` in
   [`synth_module.h`](../src/dsp/framework/synth_module.h)), the DAW parameters
   (each becomes a `ValueBridge` in [`synth_plugin.cpp`](../src/apps/plugin/synth_plugin.cpp)),
   and the preset JSON keys.
2. **Effect chain is a fixed array.** [`reorderable_effect_chain.h:53-55`](../src/dsp/modules/reorderable_effect_chain.h)
   holds `effects_[kNumEffects]`; order is one float encoding a permutation index
   (`effect_chain_order`, range `9! - 1`, [`synth_parameters.cpp:333`](../src/dsp/parameters/synth_parameters.cpp)).
3. **Routing is a hard-coded enum.** Oscillators go to `Filter1 / Filter2 / Dual / Effects /
   Direct` ([`producers_module.cpp`](../src/dsp/modules/producers_module.cpp));
   cross-oscillator FM/RM sources are fixed index arithmetic
   (`getFirstModulationIndex`, [`producers_module.h:43`](../src/dsp/modules/producers_module.h)).
4. **Graph built once, cloned per voice.** `VoiceHandler::init()` clones the voice router
   for every voice ([`voice_handler.cpp:882`](../src/dsp/framework/voice_handler.cpp)).
   The 64 `ModulationConnectionProcessor`s are pre-created in
   [`synth_voice_handler.cpp`](../src/dsp/modules/synth_voice_handler.cpp).
   *Asset:* `ProcessorRouter` already supports `addProcessorRealTime`, `removeProcessor`,
   and lazy per-voice `createAddedProcessors()`.
5. **One UI section per slot.** [`effects_interface.h:105-117`](../src/ui/editor_sections/effects_interface.h)
   has one member per effect; `ModulationManager` builds `slider_model_lookup_` once.
6. **Per-slot side data.** Wavetable creators (per oscillator) and LFO line sources (per
   LFO) are indexed by slot in `SynthBase` / `LoadSave`.

## 6. Threading and real-time safety (observed)

- Preset load (`SynthBase::loadFromJson`, `loadInitPreset`, plugin `setStateInformation`)
  calls `pauseProcessing(true)` → audio drops out while loading.
- `LoadSave::stateToJson` takes the audio callback lock (`getCriticalSection()`), so a host
  saving state on the message thread can stall the audio thread.
- [`synth_section.cpp:636-642`](../src/ui/editor_sections/synth_section.cpp) enters
  the audio callback lock from the UI thread.
- Parameter changes go through `moodycamel::ConcurrentQueue` (good), but control lookups
  are `std::map<std::string, …>`.
- No explicit denormal protection found (`ScopedNoDenormals` / FTZ) in `src/`.

## 7. Performance-relevant facts

- **SIMD:** `poly_float` is 4-wide (SSE2 or NEON) = 2 voices × stereo per vector. AVX2 is
  explicitly unsupported (`static_assert` in [`poly_values.h`](../src/dsp/framework/poly_values.h)).
- **Block size:** engine processes in chunks of `kMaxBufferSize = 128`; oversampling up to
  8× ([`common.h:50-51`](../src/dsp/framework/common.h)).
- **UI:** OpenGL 3.2, `setContinuousRepainting(true)` with `setSwapInterval(0)`
  ([`full_interface.cpp:231-246`](../src/ui/editor_sections/full_interface.cpp)) →
  vsync disabled; the UI redraws as fast as it can while animating. A common source of
  high idle CPU/GPU.
- OpenGL is deprecated on macOS (still functional).

## 8. DSP ↔ JUCE coupling

Only [`common.h`](../src/dsp/framework/common.h) and
[`wavetable.h`](../src/dsp/lookups/wavetable.h) include `JuceHeader.h` in
`src/dsp/`; ~64 files use `JUCE_LEAK_DETECTOR`. The DSP layer can be made JUCE-free
with a small shim (see [02 §F](02-modernization-plan.md#phase-f--code-structure-refactors)).

`JuceHeader.h` is included by 137 files overall.
