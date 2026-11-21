# 03 — Testing strategy

*Stage S5 in the [roadmap](00-roadmap.md). Prerequisite for every refactor and
optimization after it.*

The aim is to make it safe to change the engine without accidentally changing the sound,
breaking presets, or getting slower.

## Test layers

| Layer | Tool | Runs | Catches |
|-------|------|------|---------|
| Unit (DSP/engine) | Catch2 (FetchContent, pinned commit; registered with `catch_discover_tests`), linked against the split libraries (`modulith_dsp`, later `modulith_engine`). Never the plugin target | Every PR, seconds | Math/DSP regressions in processors, filters, oscillators, utils; serialization |
| Unit (legacy) | Existing JUCE `UnitTest` suites in [`tests/`](../tests/), via CTest | Every PR | Whatever they covered before (synthesis, interface, stress) |
| Golden audio | `modulith_headless` + compare tool | Every PR | Any audible change to preset output |
| Preset round-trip | `modulith_headless --roundtrip` | Every PR | Serialization/migration bugs |
| Plugin validation | [pluginval](https://github.com/Tracktion/pluginval) | Every PR (VST3/AU) | Host-compat bugs, threading misuse, state save/restore |
| RT safety | RealtimeSanitizer (Clang `-fsanitize=realtime`) or custom alloc/lock hooks | Nightly | Allocations/locks/syscalls on the audio thread |
| Sanitizers | ASan + UBSan, TSan | Nightly | Memory errors, UB, data races |
| Benchmarks | Google Benchmark + headless CPU timing | Nightly + on demand | Performance regressions ([06](06-performance-plan.md)) |
| Fuzzing (later) | libFuzzer on preset JSON / wavetable import | Nightly (optional) | Crashes on malformed files |

## Golden-audio suite

The central safety net.

### Corpus
- **≥ 30 presets** to start, chosen to cover every module: each oscillator mode
  (wavetable, spectral morphs, distortion/FM/RM/sync types), sampler, each filter model,
  each effect, all modulator types, macros, MPE, unison, portamento/legato, oversampling
  settings.
- Must use presets we are allowed to commit (our own; not the upstream factory presets).
- Stored in `tests/golden/presets/*.modulith`.

### Render spec
Deterministic, defined in `tests/golden/spec.json` per preset:
- sample rate (44.1k and 48k for a subset), block size (including odd sizes like 37 and
  host-typical 512 split by `kMaxBufferSize` = 128),
- MIDI script (notes, velocities, durations, mod wheel / pitch bend / aftertouch moves),
- BPM, length (2–6 s), random seed (any randomness must be seedable — audit `TriggerRandom`,
  `RandomLfo`, unison phase randomization).

### Comparison
- Baselines stored as 32-bit float WAV under `tests/golden/baseline/` (Git LFS if the set
  gets large).
- Compare tool reports, per preset: max abs diff, RMS diff (dBFS), and spectral diff
  (per-band magnitude, catches phase-only changes vs real tonal changes).
- Thresholds: **bit-exact expected** for pure refactors on the same platform/compiler;
  tolerance (e.g. RMS diff < −100 dBFS) across platforms and for optimizations that
  reorder float ops.
- Intentional sound changes: regenerate baselines in a dedicated commit with a note in
  the PR explaining why.

### Headless additions needed
[`src/apps/headless/main.cpp`](../src/apps/headless/main.cpp) already renders to file. Add:
- `--spec <json>` (MIDI script, sample rate, block size, seed),
- `--roundtrip` (load → save → load → render; must match direct render),
- `--compare <baseline.wav>` returning a non-zero exit code on failure,
- `--bench` (time N renders, report µs per block — feeds [06](06-performance-plan.md)).

### S5 as built (2026-11-21)

- **Cases:** `tests/golden/cases/*.json`, 66 of them at S5 (69 with the MPE cases, 72 with the
  S8 rack cases). Each case is a partial preset: control overrides, modulation routes and
  optionally an `"effects"` rack layout applied on top of the init preset (or a
  `"preset"` file), loaded through the normal `PresetSerializer::jsonToState` path. It also holds
  the render script: sample rate, block size, BPM, length, seed, and events (note on/off,
  mod wheel, pitch bend, aftertouch, channel pressure, sustain, parameter automation).
  - One file per case replaced the planned `presets/*.modulith` + `spec.json` pair, so
    each case is a separate CTest test and needs no binary preset files.
  - Unknown controls and modulation endpoints are errors, so a typo cannot silently test
    the init patch.
  - Format reference: [`src/apps/headless/render_spec.h`](../src/apps/headless/render_spec.h).
- **Coverage:**
  - Oscillators: every spectral morph and phase-distortion type, unison and stack style,
    three oscillators.
  - Sampler; every filter model; serial dual filters; FX filter.
  - Each effect alone, plus the full chain.
  - Modulators: LFO (synced and free), random styles, envelope shapes, macros, mod
    wheel / pitch bend / aftertouch, velocity, note.
  - Voices: portamento/legato, 32 voices, voice stealing, sustain pedal, velocity
    tracking.
  - Engine: oversampling 1×/4×/8×; 44.1/48/96 kHz; block sizes 1, 37, 128, 512.
  - MPE (added later): per-note pitch bend, per-note pressure and slide driving
    modulation, and release velocity (lift). Each note is on its own channel; the
    `slide` event type was added for this.
- **Tests:** `golden.<case>` (label `golden`) and `roundtrip.<case>` (label `roundtrip`)
  in [`tests/golden/CMakeLists.txt`](../tests/golden/CMakeLists.txt). The legacy runner is
  labelled `unit`. `ctest --preset release` runs all 133 in about 16 s.
- **Baselines and comparison:** per-platform 24-bit FLAC plus a JSON sidecar. Exact mode
  for the baseline's own build, tolerance mode otherwise
  ([D-012](decisions.md#d-012-golden-audio-baselines-and-comparison)).
  - Regenerate with `cmake --build --preset release --target golden-update`.
  - Limit regeneration to some cases with `-DGOLDEN_CASES=<regex>` at configure time.
  - Only `darwin-arm64` baselines exist so far. Linux and Windows skip until their
    `golden-renders-*` CI artifacts are committed.
- **Headless flags:**
  - `--spec`;
  - `-o` (float WAV / 24-bit FLAC);
  - `--write-baseline`, `--compare`, `--compare-mode`;
  - `--roundtrip`, which also checks that two renders in one process match;
  - `--bench`, `--dump-state`, `--build-info`.
- **JUCE-free DSP tests (S6/F2):** `modulith_dsp_tests` is Catch2, label `dsp`, one CTest
  test per `TEST_CASE`. New DSP tests go here.
- **Bugs found:** two sample-save bugs, fixed in
  [D-013](decisions.md#d-013-preset-save-fixes-found-by-the-round-trip-test).

## Preset compatibility

- **Built in S6/F3** (`modulith_engine_tests`, label `engine`):
  - `PresetMigrations` is an ordered table of 31 steps. The tests check its order and
    names.
  - A current-version preset must pass through unchanged.
  - The table must match the verbatim upstream migration
    (`tests/engine/legacy_migration.cpp`) on 520 generated old presets.
  - Selected steps have hand-checked expectations. New migration steps get one.
- Keep a **migration corpus**: presets saved by each historic upstream version that matters
  (`synth_version` field). We can only commit presets we are allowed to; until such a
  corpus exists, the generated presets above stand in for it.
- From M1 onward ([05](05-modular-roadmap.md)) the v1 → v2 converter is tested on the
  whole corpus: converted preset must render identically to the original.

## Test infrastructure

- Tests are configured only in **developer mode** (`MODULITH_DEVELOPER_MODE`, on in the
  `dev` and CI presets), so product builds don't fetch or build test dependencies.
- New tests use **Catch2 v3** from `cmake/Dependencies.cmake` (FetchContent, pinned by
  commit; see [D-011](decisions.md#d-011-dependency-management)). Each test file is
  discovered individually, so `ctest` reports per-test results.
- The legacy JUCE `UnitTest` runner stays a single CTest test until its suites are
  ported. GUI suites get a separate CTest label (`gui`) so headless CI can skip them.
- Tests link libraries, not the plugin: the F1 library split
  ([02 §F1](02-modernization-plan.md#f1-library-split-and-physical-layout)) is what makes
  DSP/engine unit tests possible. Until then, new tests compile the specific sources they
  need.
- A placeholder test (`REQUIRE(true)`) doesn't count as a test layer. A layer is "on"
  only when it exercises real code.

## Unit test priorities (new tests)

1. `framework/`: `ProcessorRouter` add/remove/reorder, voice cloning, `poly_float` ops
   (SSE2 and NEON paths both covered in CI).
2. Parameter registry: names, ranges, skew/unskew round-trips, string lookups.
3. Modulation: connect/disconnect, bipolar/stereo, power curves, line mapping.
4. Serialization: every control round-trips; unknown keys are tolerated.
5. Later (M2+): module add/remove at runtime, ID stability, automation-slot mapping.

## Known issues with the legacy suite (found in S1)

- **The interface "Stress Random Controls" tests open real windows** with an OpenGL
  context and run the message loop. They can't run headless, so CI needs a GUI session
  (macOS runners have one; Linux needs Xvfb). Split them into a separate CTest label so
  they can be skipped.
- **Intermittent debug-only abort:** `SynthSection::renderOpenGlComponents` asserts
  `glGetError() == GL_NO_ERROR` after each component renders. In Debug builds this
  fired intermittently on macOS 27 (the macOS GL layer is deprecated). It did not
  reproduce in two later runs with logging in place of the assertion. Release builds
  compile the assertion out. To do in S5: log the failing component and error code
  instead of aborting, and find the real source.
- **Fixed in S1:** a null `modulation_manager_` dereference on the OpenGL render
  thread when `FullInterface` is built with the section-only test constructor
  (`full_interface.cpp`).
- **Fixed in S2:** `tests/main.cpp` now holds one `ScopedJuceInitialiser_GUI` for the
  whole run. Sections created before a GUI test and destroyed after it no longer outlive
  JUCE's GUI shutdown, which JUCE 9 turned into use-after-free crashes and
  message-manager assertions.
- **Fixed in S2:** `tests/interface/periodic_events.mm` clears AppKit periodic events
  before re-entering the dispatch loop. JUCE's `stopDispatchLoop()` leaves them running,
  and the next test then aborts with `NSInternalInconsistencyException`.
- Use the `release` test preset as the gate until the above are resolved.

## CI gates

| Gate | PR | Nightly |
|------|----|---------|
| Build (macOS/Win/Linux) | required | required |
| Unit tests | required | required |
| Golden audio + round-trip | required | required |
| pluginval | required | required (higher strictness) |
| `format-check`, `spell-check` | required | — |
| clang-tidy | advisory → required for `modulith_dsp` | — |
| Coverage report | artifact (informational) | artifact |
| ASan/UBSan, TSan, RTSan | — | required |
| Benchmarks | optional (label-triggered) | trend artifact on CI runners (too noisy to gate); the > 5% gate runs with `scripts/bench.py compare` on reference machines |
