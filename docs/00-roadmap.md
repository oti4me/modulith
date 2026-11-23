# 00 — Roadmap

The single ordered list of every stage of work. Plan docs describe the *how*; this doc
tracks the *order* and *status*.

**Guiding rules**

1. **Always shippable.** Every stage ends with a build that compiles, passes tests and
   plays sound. No long-lived "big bang" branches.
2. **Safety net before surgery.** The golden-audio regression suite (S5) exists before
   any refactor that can change sound.
3. **Measure before optimizing.** Performance work starts from a recorded baseline (S5)
   and every optimization lands with before/after numbers.
4. **Engine before UI.** Within a stage, land the engine change (with tests) first, then
   the UI that exposes it.
5. **No upstream compatibility.** Since [D-014](decisions.md#d-014-engine-v2-rewrite),
   Modulith does not keep compatibility with the upstream synth or its own pre-v2
   presets. Anything in the old design that forces a workaround is rewritten.

## Overview

```
Foundation          S0 ─ S1 ─ S2 ─ S3
                          └─ S4 (tooling, can start after S1)
Safety net                     S5
Refactor                         S6 ──────────────┐
Perf pass 1                      S7 (parallel w/ S8+)
Modular                               S8 ─ S9 ─ (S10–S13 superseded)
Engine v2                                       E1 ─ E2 ─ E3 ─ E4 ─ E5 ─ E6 ─ E7
Release                                                                       S15
```

| Stage | Name | Plan | Depends on | Status |
|-------|------|------|------------|--------|
| S0 | Repo hygiene, clean initial commit, rename | [02 §A0](02-modernization-plan.md#a0-repo-hygiene) | — | ☑ Done (2026-11-21) |
| S1 | CMake build alongside Projucer | [02 §A](02-modernization-plan.md#phase-a--cmake-build-alongside-projucer) | S0 | ☑ Done (2026-11-21) |
| S2 | JUCE upgrade, C++20 | [02 §B](02-modernization-plan.md#phase-b--juce-upgrade-and-c20), [assessment](juce-upgrade.md) | S1 | ◐ Implemented; manual QA pending |
| S3 | Remove dead weight | [02 §C](02-modernization-plan.md#phase-c--remove-dead-weight) | S2 | ☑ Done (2026-11-21) |
| S4 | Tooling and CI | [02 §D](02-modernization-plan.md#phase-d--tooling-and-ci) | S1 (CI needs S2) | ◐ Implemented; first green CI run pending |
| S5 | Test safety net + perf baseline | [03](03-testing-strategy.md), [06 §P0](06-performance-plan.md#p0--measurement-infrastructure-and-baseline) | S2 | ☑ Done (2026-11-21) |
| S6 | Code structure refactors | [02 §F](02-modernization-plan.md#phase-f--code-structure-refactors) | S5 | ☑ Done (2026-11-21) |
| S7 | Performance pass 1 (quick wins, RT safety) | [06 §P1–P3](06-performance-plan.md#p1--real-time-safety) | S5 | ☑ Done (2026-11-21) |
| S8 | Modular M1: dynamic FX rack | [05 §M1](05-modular-roadmap.md#m1--dynamic-fx-rack-serum-2-parity) | S6 (lib split), S5 | ☑ Done (2026-11-21); Ableton hands-on check pending |
| S9 | Modular M2: registry, instance IDs, automation slots | [05 §M2](05-modular-roadmap.md#m2--generalized-module-infrastructure) | S8 | ☑ Done (2026-11-21) |
| S10 | Modular M3: dynamic generators | [05 §M3](05-modular-roadmap.md#m3--dynamic-generators) | S9 | ⊘ Superseded by engine v2 (D-014); work done remains until E5 |
| S11 | Modular M4: filters as modules + lanes | [05 §M4](05-modular-roadmap.md#m4--filters-as-modules-and-lanes) | S10 | ⊘ Superseded by engine v2 (D-014); work done remains until E5 |
| S12 | Modular M5: dynamic modulators | [05 §M5](05-modular-roadmap.md#m5--dynamic-modulators) | S9 | ⊘ Superseded by engine v2 (D-014); work done remains until E5 |
| S13 | Modular M6: glitch-free edits, module presets, UI polish | [05 §M6](05-modular-roadmap.md#m6--glitch-free-graph-edits-module-presets-polish) | S11, S12 | ⊘ Superseded by engine v2 (D-014); work done remains until E5 |
| E1 | Engine v2: runtime core | [07 §Stages](07-engine-v2.md#stages) | S9 | ☑ Done (2026-11-21) |
| E2 | Engine v2: node library | [07](07-engine-v2.md#stages) | E1 | ☑ Done (2026-11-21) |
| E3 | Engine v2: voice graph (chains, inserts, FM, lanes) | [07](07-engine-v2.md#stages) | E2 | ☑ Done (2026-11-21) |
| E4 | Engine v2: patch model, presets v3, golden re-baseline | [07](07-engine-v2.md#stages) | E3 | ☑ Done (2026-11-21) |
| E5 | Engine v2: switch plugin, delete old engine | [07](07-engine-v2.md#stages) | E4 | ☑ Done (2026-11-21): plugin on v2, old engine/UI/app/tests deleted |
| E6 | Engine v2: Phase Plant UI | [07](07-engine-v2.md#stages) | E5 | ◐ Done except hands-on DAW QA: generated editor, LFO/envelope editors, wavetable editor, preset browser |
| E7 | Engine v2: scaling (replaces S14) | [07](07-engine-v2.md#stages), [06 §P4–P7](06-performance-plan.md#p4--dsp-and-voice-optimization) | E5 | ☑ Done (2026-11-22): CPU meters, inactive-node skipping, parameter fast paths, multi-core voice pass; AVX2 deferred (D-016) |
| S15 | Release readiness | [02 §G](02-modernization-plan.md#phase-g--release-readiness) | E7 | ☐ |

Status legend: ☐ not started · ◐ in progress · ☑ done (exit criteria met) · ⊘ superseded.

---

## Stage details

### S0 — Repo hygiene, clean initial commit, rename
Done 2026-11-21 as the initial commit of the new repository (fresh history; no upstream
history carried over):
- Started from the unmodified upstream source (local experimental edits discarded).
- Full rename to Modulith ([D-003](decisions.md#d-003-product-name-and-plugin-identifiers)):
  product, plugin IDs, namespace, macros, file extensions, user folders.
- Upstream logos replaced with original artwork; upstream copyright/GPL notice lines kept.
- Removed: Firebase SDK, generated `JuceLibraryCode/` and `builds/`, signing team IDs.
  Auth compiled out (`NO_AUTH=1`).
- Added `NOTICE`, font licenses (`fonts/README.md`, OFL texts), new `README.md`, `docs/`.
- Branch model: `main` always green; short-lived feature branches per stage.
- **Exit (met):** clean tree, pushed to the new repository.

### S1 — CMake build alongside Projucer
- **Exit (met 2026-11-21):** `cmake --preset release && cmake --build --preset release`
  produces the headless renderer, Standalone (JUCE wrapper and custom app), VST3 and AU
  on macOS arm64 with Command Line Tools only. `ctest --preset release` passes. The
  `.jucer` files are untouched.
- As-built notes and deviations: [02 §A "As built"](02-modernization-plan.md#s1-as-built-2026-11-21).
- Not verified yet: Windows/Linux builds (S4 CI), `auval`/pluginval (S4), LV2 (S2).

### S2 — JUCE upgrade, C++20
- **Exit:** builds against the pinned JUCE version ([D-001](decisions.md#d-001-juce-version)),
  C++20, with the plugin identifiers fixed in S0
  ([D-003](decisions.md#d-003-product-name-and-plugin-identifiers)); presets load and
  render; plugin opens in at least one DAW.
- **Done (2026-11-21):**
  - JUCE 9.0.6 submodule, unmodified; C++20; all targets build on macOS.
  - Headless audio is bit-identical to the JUCE 6 build.
  - `ctest --preset release` passes: 189 test sections, including all 19 GUI stress
    suites.
  - Both standalone apps launch.
  - Details: [juce-upgrade.md](juce-upgrade.md#status-done-2026-11-21).
- **Still open before ☑:**
  - Hands-on UI check at 1×/2× and fractional scale: mouse, drag-and-drop, popups, text
    entry, knob fine-adjust.
  - ~~Plugin opens in a DAW (AU and VST3).~~ Loads and plays in Ableton Live (AU and
    VST3, 2026-11-21); `auval` passes.
  - ~~UI renders incorrectly in Ableton~~ **Fixed (2026-11-21).**
    - Cause: not the scaling redesign. JUCE 6 padded OpenGL textures to a power of two
      and the image-quad maths assumed it. JUCE 7+ allocates exact-size textures, so
      every text/label image was stretched by up to 2× and clipped.
    - Fix: `OpenGlImage::textureDimension()` at all six sites.
    - Checked with the new `MODULITH_UI_SNAPSHOT` frame dump: all four tabs in the
      plugin standalone and the custom app, at 2× display scale. **Confirmed in Ableton**
      (2026-11-21): Voice and Effects tabs render correctly with all text fitting.
  - ~~Linux build~~ **Verified (2026-11-21)** in Ubuntu 24.04 / GCC 13 / arm64
    (`scripts/linux-check.sh`): all 151 tests pass under Xvfb, and the TGZ and DEB packages
    build. Fixes:
    - a missing `<vector>` include;
    - no curl (Modulith makes no web requests);
    - kissfft packing (the Nyquist bin was dropped);
    - GLSL ES default precision;
    - an invalid `mediump` reassignment in the comb-filter shader;
    - shader compile and link errors are now always reported.
  - Windows build: still waits on CI (no local Windows machine).

### S3 — Remove dead weight
- Already done in S0: Firebase SDK, `JuceLibraryCode/`, `builds/` removed; auth compiled out.
- **Exit (met 2026-11-21):** no auth/download/store code, VST_SDK, `.jucer`, root
  Makefile, `debian/` hand-rolled packaging, or `src/unity_build/` (replaced by per-file
  source lists); CMake is the only build.
- Also: install rules + CPack, audio still bit-identical to the JUCE 6 baseline, release
  tests pass. Linux DEB and Windows ZIP packaging wait for CI (S4). Details:
  [02 §C "As built"](02-modernization-plan.md#s3-as-built-2026-11-21).

### S4 — Tooling and CI
- **Exit:**
  - developer mode, `format-check`/`format-fix` and `spell-check`/`spell-fix` targets,
    `clang-tidy`/`cppcheck` presets and per-target strict warnings exist;
  - `.clang-format` applied (commit listed in `.git-blame-ignore-revs`);
  - every preset used by docs, scripts and CI is in `CMakePresets.json`;
  - GitHub Actions runs on `main` and PRs: lint/spell, macOS/Windows/Linux build,
    tests, pluginval, sanitizers;
  - **a green run on `main` exists** (not just a workflow file).
- Conventions: [02 §Build conventions](02-modernization-plan.md#build-conventions).

### S5 — Test safety net + perf baseline
- **Exit:** existing JUCE unit tests run under CTest; golden-audio suite covers ≥ 30
  presets and passes; benchmark baseline (CPU per preset, per module) committed to
  `benchmarks/baseline/`.
- **Done (2026-11-21):**
  - Under CTest (`ctest --preset release`, about 16 s): the legacy unit suite, plus 66
    `golden.*` cases and 66 `roundtrip.*` cases.
  - Baselines exist for `darwin-arm64`. In the baseline's own build every case is
    bit-exact; other builds use a calibrated tolerance
    ([D-012](decisions.md#d-012-golden-audio-baselines-and-comparison)).
  - Benchmark baseline: `benchmarks/baseline/darwin-arm64-apple-m4-max.json`. It covers
    15 heavy patches, plus the 66 single-module cases for per-module cost.
  - The round-trip test found two upstream sample-save bugs, now fixed. Loading is
    unchanged ([D-013](decisions.md#d-013-preset-save-fixes-found-by-the-round-trip-test)).
  - Details: [03 §S5 as built](03-testing-strategy.md#s5-as-built-2026-11-21),
    [06 §P0 as built](06-performance-plan.md#p0-as-built-s5-2026-11-21).
- **Follow-ups:**
  - Commit Linux/Windows baselines from the first CI run's `golden-renders-*` artifacts.
  - ~~Add MPE cases~~ **done:** `mpe_per_note_pitch_bend`, `mpe_pressure_slide`,
    `mpe_lift_release`.
  - ~~Google Benchmark micro-benchmarks~~ **done:** `benchmarks/micro`,
    `scripts/bench.py micro`, plus a micro baseline.

### S6 — Code structure refactors
- **Exit:** `modulith_dsp` builds without JUCE; library dependency direction enforced;
  `load_save.cpp` split; golden-audio suite unchanged.
- **Scope:** the exit needs F1 (library split and layout), F2 (JUCE-free DSP) and F3
  (split `load_save.cpp`). F4–F9 (header hygiene, ownership, threading doc, parameter
  registry, opportunistic C++) are done when the code they touch is next changed, or
  before the modular stage that needs them (F7 before S9).
- **Progress:**
  - **F2 done (2026-11-21):** `modulith_dsp` builds and links without JUCE, has JUCE-free
    Catch2 tests, and the golden suite is bit-exact.
    Details: [02 §F2 as built](02-modernization-plan.md#f2-as-built-2026-11-21).
  - **F1 done (2026-11-21):**
    - Layout is `src/{dsp,engine,ui,apps}` with one CMake target per library.
    - Layering `dsp ← engine ← ui ← apps` is enforced by a CTest/CI check.
    - The golden suite is bit-exact.
    - Details: [02 §F1 as built](02-modernization-plan.md#f1-as-built-2026-11-21).
  - **F3 done (2026-11-21):**
    - `load_save.cpp` is split into `PresetSerializer`, `PresetMigrations` (an ordered,
      tested step table, proven equivalent to the original), `UserConfig` and
      `UserPaths`.
    - D-010 is resolved: the file-format version is decoupled from the product version.
    - Details: [02 §F3 as built](02-modernization-plan.md#f3-as-built-2026-11-21).
- **Exit met (2026-11-21):**
  - `modulith_dsp` builds and links without JUCE.
  - Layering is enforced.
  - `load_save.cpp` is split.
  - All 66 golden cases are bit-exact against the S5 baselines throughout.
- **Carried forward:**
  - ~~The `modulation_manager.cpp` split~~ done.
  - ~~The `full_interface.cpp` split~~ done.
  - F4 (generated JuceHeader removed; per-layer module headers), F5, F6 (threading doc)
    and F7 done (2026-11-21, see 02 §F4–§F7 as built). Remaining: `juce::` qualification,
    with F9, file by file.

### S7 — Performance pass 1
- **Exit:** no locks/allocations on the audio thread in steady state (verified by RT-safety
  checks); denormal protection in place; UI frame rate capped/vsynced; numbers recorded vs
  baseline.
- **Progress:**
  - **RT safety (2026-11-21):** RealtimeSanitizer is clean on the host audio path for all
    69 golden cases. Lock-free keyboard and GUI-notification handoffs are in;
    `docs/threading.md` is written. Details:
    [06 §P1 as built](06-performance-plan.md#p1-as-built-s7-2026-11-21).
  - **Quick wins (2026-11-21):** UI frame pacing cut idle CPU from 36.3% to 10.4% of a
    core. Disabled-module and smoothing costs were verified as already zero.
  - **Preset load:** about 3.3 ms, measured per phase.
  - **Profiling:** per-processor profiling, Tracy and `docs/profiling.md`.
  - **D-009:** budgets decided.
- **Exit met (2026-11-21):**
  - RTSan-clean audio path in steady state.
  - Denormal protection in place (FTZ/DAZ per block).
  - UI frame rate capped and vsynced.
  - Numbers recorded against the baseline (D-009, 06 §P1–P3 as built).
- **Carried forward (documented):**
  - Silence detection for effect tails.
  - Status outputs only with the editor open.
  - Async wavetable generation, once heavy content exists to measure.
  - Thread priorities and audio workgroups.
  - The 60 s interactive RTSan session.

### S8–S13 — Modular migration
See [05-modular-roadmap.md](05-modular-roadmap.md); each phase has its own exit criteria.
- **S8 progress:**
  - **D-006 decided and implemented (2026-11-21).** Legacy upstream presets, wavetables,
    LFOs and banks load by default, are found in the upstream data folder and are
    labelled "(Legacy)"; saves go to Modulith's own format and folder. Engine tests cover
    detection, folder discovery and loading a `.vital` file.
  - **Step 1, `EffectRack` (2026-11-21):** `ReorderableEffectChain` became
    `EffectRack`.
    - Effects are `EffectInstance` records (id, type, module, on-switch) in an ordered
      list. The processing order is reserved storage, so reordering never allocates.
    - A type-name factory covers `fx.chorus` … `fx.filter`.
    - The classic nine keep their ids and follow `effect_chain_order` while the set is
      unchanged.
    - Golden suite bit-exact, RT check clean, plus DSP tests for the structure.
    - Audit of plan item 8: the per-effect oscillator/sample destinations (values 5–13)
      were never routed by the DSP and are not in the UI menu, so "lane input" means
      "Effects".
  - **Step 2, numbered instances and edits (2026-11-21):**
    - Effect modules take a parameter-name prefix. The classic instance keeps
      `chorus_mix` style names; extra instances use `chorus_2_mix`, `chorus_3_…`, whose
      details `ParameterRegistry` derives from the classic ones.
    - `SynthBase::addEffect / duplicateEffect / moveEffect / removeEffect` edit the rack
      with audio paused (the v1 strategy). They then refresh the control map and GUI
      table, and removal first disconnects modulations into the instance.
    - Removed modules are retired (disabled, freed with the rack), because the UI may
      hold pointers into them; M6 adds deferred deletion.
    - The plugin's host parameters follow the first remaining instance of their type, or
      a placeholder if none remains.
    - Engine tests: instance naming, edits, and add-then-remove renders bit-identical.
      The golden suite and RT check are unchanged.
  - **Step 3, preset format v2 hybrid (2026-11-21):**
    - Presets save `"format": 2`, the rack as `"modules"` (id, type) and one
      `"lanes"` entry (`"master"`, chain of ids); every other key stays v1-style.
    - Loading applies the layout before control values, so numbered instances' values
      land. Files without `"modules"` (format 1, legacy `.vital`) and Init reset to the
      classic nine with the legacy order parameter, so they render as before. Files
      with a newer `"format"` are refused.
    - Golden render specs take an `"effects"` list. Three new cases: two reverbs, a
      reordered rack, and three distortions plus EQ with the other classics removed.
      There are now 72 cases, all bit-exact, and the RT check is clean.
    - Engine tests: v2 contents, save → load restores order and values and renders
      identically, v1/Init give the classic rack, and newer formats are rejected.
  - **Step 4, effects UI from the rack (2026-11-21):**
    - The effects tab is built from the rack. There is one list row and one panel per
      instance ("Reverb 2"), with "+ Add effect", right-click Duplicate / Remove / Add,
      and drag to reorder. New panels are created at runtime and become modulation
      destinations. The EQ spectrum is per instance. Details are in
      [05 §M1 UI](05-modular-roadmap.md#ui).
    - Two engine fixes found along the way:
      - `ParameterRegistry::getParameterRange` ignored numbered instances, so connecting
        a modulation to one asserted.
      - `SynthGuiInterface` modulation notifications did not check for a missing GUI.
    - Tests:
      - an interface test drives edits through the real `FullInterface` (registration,
        values, modulation, retirement, preset load, 200 random edits) and then runs
        edits while the window renders;
      - an engine test modulates a numbered instance.
      - Golden output is unchanged.
  - **Step 5, host automation (2026-11-21):**
    - Host parameters follow the first instance of their type, in rack order.
    - Bindings swap atomically, so hosts are safe on any thread.
    - Automation writes reach the bound instance, and GUI or MIDI changes to it notify the
      host.
    - Engine test for the resolution. `auval` passes.
  - **Exit criteria met:**
    - 2+ instances of a type, with reorder and remove, all modulatable (engine and
      interface tests).
    - Every golden case renders bit-exact (72, including 3 rack cases).
    - The RT check finds no audio-thread allocation or locking (72 cases).
    - Still to check by hand in Ableton: the rack UI (add, duplicate, remove, drag) and
      automating an effect parameter after removing its classic instance.

- **S9 progress:**
  - **D-005 automation slots and a larger modulation bank (2026-11-21):**
    - 128 host automation slots after the classic parameters, assignable from any
      control's right-click menu, renamed in the host, and saved in presets
      ([D-005](decisions.md#d-005-automation-slots-and-macros)).
    - Up to 256 modulation connections (was 64). The engine wires 64 at start and 64 more
      at a time when a connection or preset needs them, so unused capacity costs nothing.
      Connections 65+ are saved only when used, and their parameters are not host
      parameters.
    - `ModulationSum` returns early once it has output exact zeros with nothing
      connected. Golden output is unchanged, and the heavy patches are 1–6% faster.
    - Benchmark note: this Mac was in Low Power Mode (`pmset powermode 1`), so every
      number, unchanged DSP micro-benchmarks included, is about 50% above the S5
      baseline. All comparisons were made like-for-like on the same machine state.
  - **Module registry, patch model, full preset v2 (2026-11-21):**
    - `ModuleRegistry` (dsp) describes every module type: 9 effects, which carry their
      factory functions (the effects rack builds through it), plus the classic generator,
      filter, modulator, connection and global types.
    - `PatchModel` (engine) lists a patch's instances and addresses every control as
      `<id>.<param>` (`osc_1.level`, `chorus_2.dry_wet`, `synth.volume`).
    - Presets now store values per module (`modules[].params`) plus `globals`, and
      automation slots name addresses. Loading flattens first, so v1 files, hybrid files
      and migrations are unchanged.
    - Converter verified on every golden case and benchmark patch, and locally (files not
      copied) on a 75-preset legacy library: every preset renders identically after
      conversion to v2.
    - Fixed: a classic rack with a custom `effect_chain_order` was saved in the default
      order if no audio had run since loading, because the rack decodes that order on the
      audio thread. Saving now decodes it directly (`SynthBase::effectOrderIds`).
    - Finding: `--roundtrip` reports differences for presets that use random phases or
      noise. Their random draws depend on what the synth loaded before. This is
      pre-existing and expected for random features, not data loss: the same presets
      match when loaded the same way.
    - Presets leave out Modulith-only parameters at their defaults.
    - Engine tests: slot assignment, presets, cleanup on effect removal, 100 connections
      saved and restored, host list order. `auval` passes and lists the slots. Golden
      output is unchanged.

- **S10 progress (2026-11-21):**
  - Wavetable oscillators can be added beyond `osc_1..3` (`osc_4` … `osc_16`) and removed
    again, with audio paused for the edit. Each added oscillator has the full classic
    parameter set (`osc_4_*`, details derived from `osc_1_*`), its own wavetable and
    `WavetableCreator`, and the same destinations (Filter 1/2/both/effects/direct).
  - `ProducersModule` keeps its oscillator list in data shared by every voice's copy, so
    oscillators added later reach all voices. The classic three keep their processing
    order (golden output is bit-exact), and added ones run after them.
  - Presets list added oscillators as `gen.wavetable` modules, and `wavetables` covers
    every slot. Init and classic presets drop added oscillators.
  - The new "OSC+" tab lists added oscillators, with "+ Add oscillator" and right-click
    Remove, and shows a full oscillator panel for each. Panels are modulation
    destinations. Wavetables from the browser or a preset and the default wavetable work.
  - Fixed along the way: the engine's merged modulation maps (sources, destinations,
    readouts) were insert-only. A module removed and re-created under the same names (a
    re-added effect from S8, or an oscillator) kept resolving to the old module. They are
    now rebuilt from the current module tree on each query, and the voice handler
    registers readouts for new outputs.
  - Memory: about 33 MB resident per added oscillator (wavetable data plus per-voice
    oscillator state), so at most about 430 MB for the 13 extra slots.
  - **Not done yet (M3 items still open):**
    - Classic `osc_1..3` cannot be removed (they can be switched off).
    - Added oscillators take FM/RM from `osc_1` and `osc_2` only; no cross-modulation by
      ID or topological ordering yet.
    - Added oscillators have no wavetable editor, advanced-settings panel or audio-file
      import.
    - Routing is still the classic destination selector; lane routing comes with M4.
    - Voices clone a new oscillator on their first block after the edit (v1 edit
      strategy; M6 moves this off the audio thread).
  - Tests: engine (parameters, sound, exact restore on removal, FM, presets, slot cap,
    memory) and interface (panels, registration, retirement, Init, random add/remove
    while rendering).

- **S11 progress (2026-11-21):**
  - Effect lanes: up to 7 parallel lanes (`lane_2` … `lane_8`) beside the master chain.
    Each is fed the voice output scaled by `<lane>_send` (taken before the master chain),
    runs its own effect chain and is mixed into the output scaled by `<lane>_gain`
    unless `<lane>_mute`. Send and gain ramp per block, so changes do not click. With no
    lanes, the signal path is unchanged (golden output is bit-exact).
  - Lanes are effect racks owned by the master rack. Effect ids are unique across all
    lanes, and add / duplicate / move / remove find the right lane by id. Removing a lane
    removes its effects and the modulations into them.
  - Presets: `lanes` lists every lane's chain, lane send / gain / mute live with the
    lane's module (`mix.lane`), and lane effects are listed as `fx.*` modules. Classic
    presets and Init have no lanes. The `filter` effect (`fx.filter`) is the mono filter
    module usable in any lane.
  - UI: the rack list has a lane header ("Lane: Master") whose menu selects a lane, adds
    one or removes the current one. The list and panels show the selected lane's chain;
    a lane shows a LANE panel with Send / Gain / Mute first. Panels of other lanes are
    kept while hidden.
  - **Not done yet (M4 items still open):**
    - Filters as poly inserts per generator; the classic `FiltersModule` / destination
      routing is unchanged.
    - Routing a generator to a lane (lanes take a send of the whole voice output).
    - Lane-to-lane routing and solo.
  - Tests: engine (controls, cap, unique ids across lanes, parallel sound and exact
    restore when muted, removal, presets) and interface (lane selection, lane controls,
    lane effects kept while hidden, removal).

- **S12 progress (2026-11-21):**
  - LFOs, envelopes and random LFOs can be added beyond the classic sets (`lfo_9` …
    `lfo_16`, `env_7` … `env_12`, `random_5` … `random_8`) and removed. Removing one
    disconnects modulations from it and into its parameters.
  - Each added modulator is a poly module with the classic parameters (details derived
    from `lfo_1_*` and so on), a modulation source, readouts and, for LFOs, its own shape.
    Like the classic ones, it is enabled only while something modulates from it.
  - Presets list added modulators as `mod.lfo` / `mod.env` / `mod.random` modules (in
    canonical order), and `lfos` holds every LFO's shape by number. Init and classic
    presets drop them.
  - The "OSC+" tab is now "MODULES": added oscillators and modulators, each modulator
    panel with a drag-to-modulate button. `ModulationManager` registers sources at
    runtime (button, readout, callout, meter headroom).
  - Fixed: enabling or disabling a modulation source that no longer exists dereferenced
    null; a retired panel's button could trigger it.
  - **Not done yet (M5 items still open):**
    - `env_1` stays the voice amplitude envelope (no assignable amp-envelope role yet).
    - Macros stay at 4 (D-005).
    - An LFO's shape editor is small in the MODULES panel height.
  - Tests: engine (numbering, caps, modulation and exact restore for each kind,
    presets, LFO shapes, a higher-numbered modulator listed alone) and interface (panels,
    sources registered and removed, random edits mixing oscillators and modulators while
    rendering).

- **S13 progress (2026-11-21):**
  - Undo / redo for every structural edit: add, remove, duplicate or move an effect;
    add or remove an oscillator, modulator or lane; paste module settings. Each keeps a
    snapshot of the patch from before the edit (up to 16 steps). Failed edits are not
    recorded, loading a preset or Init clears the history, and a new edit clears redo.
    Keys: Cmd/Ctrl+Z and Cmd/Ctrl+Shift+Z.
  - Module copy / paste and module presets: right-click an effect row, or a row in the
    MODULES tab, for Copy settings / Paste settings (system clipboard, so it works across
    patches and plugin instances) and Save / Load module preset (`.modulithmodule` files in
    the user "Modules" folder). Settings include the wavetable for oscillators and the
    shape for LFOs; pasting needs a module of the same type.
  - Adding a module at a cap now shows a message instead of doing nothing.
  - The modulation matrix's source and destination menus follow the patch: added
    oscillators, modulators, effects and lanes appear (and removed ones go) as the patch
    changes. Rows keep their connections.
  - Every compressor / chorus / phaser / flanger instance has meter readouts, in any lane
    (S8 left them for the classic instances only). They follow the rack as instances are
    added or removed.
  - **Not done yet (M6 items still open):**
    - Glitch-free edits during playback: building modules off the audio thread, a
      lock-free hand-over and a crossfade. Edits still pause audio briefly (v1 strategy).
    - Per-module CPU meters in the UI (per-processor timings exist in profiling builds,
      `--profile`).
    - Collapsible panels, search in add menus, and a lane preset (a whole lane).
  - Tests: engine (every edit kind undone and redone, exact patch restore, failed edits
    not recorded, history cleared by loads, cap, module copy / paste with LFO shapes) and
    interface (random undo / redo mixed with rack edits while rendering).

### S14 — Performance pass 2
- **Exit:** a stress patch (e.g. 16 generators, 32 effects, 32 modulators, 32 voices)
  runs within the CPU budget defined in [06 §Budgets](06-performance-plan.md#budgets-and-targets);
  per-module CPU meters shipped.

### S15 — Release readiness
- **Exit:** signed/notarized macOS builds, Windows installer, Linux packages; preset
  migration verified on the full factory/user preset corpus; user docs published.

## Backlog — sound generators

Researched on 2026-11-22 against Surge XT (GPL-3.0-or-later; read from its repository and
manual) and three commercial synths (Serum 2, Phase Plant, Pigments 7; read from their
makers' product and manual pages). Today Modulith has two generator types: the wavetable
oscillator and the sampler.

**Ground rules**
- Each entry is a new generator type beside `gen.wavetable` and `gen.sampler`, so it gets
  pitch, level, pan, inserts, lanes and modulation like any other generator.
- Surge XT's code may be ported (same licence) with its copyright notices kept. For the
  simpler oscillators we write our own in the engine's style instead, since Surge's lean on
  its own support libraries.
- From the commercial synths we take ideas only: no code, samples or presets.
- Each new generator's panel is drawn on the design canvas before it is built.

**In build order**

| # | Generator | What it is | Seen in |
|---|---|---|---|
| 1 | Classic (analogue) oscillator | Saw, pulse or dual saw with a sub-oscillator, pulse width and sync | Surge XT (Classic, Modern), Phase Plant (Analog), Pigments (Virtual Analog) |
| 1 | Noise generator | Coloured noise with a slope control, plus stepped and smooth keytracked noise | Phase Plant, Surge XT (mixer noise), Pigments (Utility) |
| 2 | Sample player upgrades | Loop modes (sustain, ping-pong, reverse) with crossfade, unison; later loop-point snapping and slicing | Phase Plant, Serum 2 |
| 3 | Generator-to-generator modulation | Any generator modulates another at audio rate: phase (classic FM), pitch (exponential FM), level (ring modulation) | Phase Plant; covers Surge XT's FM routing and ring-mod channels |
| 4 | String | Karplus-Strong plucked or excited string, two strings | Surge XT |
| 5 | Granular | Short grains of a sample: grain length, envelope, spawn rate, random position / pitch / level / pan / reverse | Serum 2, Phase Plant, Pigments |
| 6 | FM2 / FM3 | A self-contained FM voice: a sine carrier with two or three modulators | Surge XT |
| 7 | Harmonic (additive) | The sound built from individual partials | Pigments |
| 8 | Sine, S&H Noise, Alias | Sine with shape variants and feedback; a pulse train with random levels; deliberately aliased digital waves | Surge XT |
| 9 | Modal | Physical modelling (exciter and resonator) | Pigments |
| 10 | Multisample | Real instruments mapped across the keyboard, imported from SFZ | Serum 2 |
| 11 | Spectral | Real-time resynthesis of a sample at the harmonic level | Serum 2 |
| 12 | Twist | A 16-model macro oscillator | Surge XT |
| 13 | Audio input | External audio into the voice | Surge XT, Pigments |

**Status (2026-11-22)**: all thirteen are built (types `gen.analog`, `gen.noise`,
`gen.string`, `gen.grain`, `gen.fm`, `gen.harmonic`, `gen.sine`, `gen.alias`, `gen.modal`,
`gen.multi`, `gen.spectral`, `gen.input`; the sampler upgrade; drive rows for 3), and so is
Twist (12, `gen.twist`). Left out of what was built:
- S&H Noise: the Noise generator's Stepped kind covers it.
- Sampler slicing.
- Audio input sounds only while a note is held (it is a per-voice source); there is no
  always-on monitoring.
- The classic oscillator and the sampler answer pitch and level drives but not phase; the
  string, modal, noise, harmonic, spectral and input generators answer level only.
- The multisample generator does not resample for large pitch shifts (a recording played
  well above its root can alias) and reads these SFZ opcodes only: sample, key, lokey, hikey,
  lovel, hivel, pitch_keycenter, tune, transpose, volume, pan, offset, loop_mode, loop_start,
  loop_end, seq_length, seq_position, default_path.

**Open points**
- Twist is built (`gen.twist`) on the vendored `third_party/eurorack` library (MIT, Emilie
  Gillet; every vendored file's notice was checked). It offers all 24 of the library's
  models: the classic sixteen, then the eight added later. The models' own low-pass gate
  and decay settings are not on the panel, and the generator answers level drives only.
- The granular generator was rebuilt on 2026-11-22 on the open-source "Clouds" granular
  player (MIT, Emilie Gillet): grains seeded at random moments from an overlap setting, a
  continuous envelope shape, and a level correction that follows the count of sounding
  grains. The gaps the same day's research found against Pigments and Serum 2 were then
  filled: per-grain random size, level, direction and filter cutoff, a signed scan rate,
  tempo-synced grain size, unison grain streams, a per-grain resonant low-pass, a loop that
  grains stay inside (crossfaded at its join) and up to four samples a generator, with each
  grain cut from one. Not done: grain size as a ratio of the density period (density here
  already is an overlap).
  Other MIT sources worth porting from: the same author's "Beads" (staged grain envelope,
  voice-stealing fades).
- **Generator amp envelope (done).** Each generator has its own envelope (`mix.amp`, the
  chain's `envelope` module) acting after the inserts and before the level. Off by default
  and out of the signal path until switched on; while on it also keeps the voice alive.
  Its controls are a drawer under the caption, hidden until the caption's envelope button
  is clicked. Not done: a switch to put it before the inserts; a short key-up fade for
  generators without an envelope while another envelope holds the voice.
- **Themes (done).** `src/ui2/theme.*`: the drawing code stays written in the default
  theme's colours and every one goes through `themed()`, which maps neutrals along the
  theme's anchors and accents to the theme's accent for that kind of module (identity for
  the default). Five built in (Modulith Dark, Graphite, Midnight, Paper, Daylight), chosen
  from the top bar's menu and kept as a preference of the person; `*.modulith-theme` files
  in a Themes folder beside the presets; an importer for the upstream synth's skin files
  (colours and section overrides, not sizes). Not done: an in-app theme editor.
- **Airwindows effect (done).** `fx.airwindows`: the 76 Airwindows effects that Surge XT
  carries (third_party/airwindows, MIT, Chris Johnson), chosen by number (Surge's numbers,
  kept so its patches can be converted), with a blend and up to ten controls named by the
  chosen effect. A lane and master effect. Not done: as a per-voice insert; Airwindows
  effects beyond those 76 (each needs the same small adaptation Surge made); a Surge XT
  patch importer (researched: the format, units and what maps are known; the patches'
  licence is unsettled, so convert a person's installed copy and bundle only CC0 ones).
- **Surge XT patch import (done, in stages).** `src/engine/patch/surge_import.*`, offered
  under Import in the preset browser, converts a person's own .fxp files (nothing of
  Surge's is shipped; its patches' licence is unsettled). Scenes become generators with the
  amp envelope as their own; the whole filter section (both filters, waveshaper, layout,
  feedback, balance) is a **Filter Block** insert built on Surge's own filter and
  waveshaper libraries (third_party/sst, GPL-3.0), in its units; oscillators map to the
  nearest generator, with Classic and Modern blends as layered sources, the Sine
  oscillator's 28 further shapes ported, embedded wavetables carried; the filter envelope,
  LFOs (step sequencers and MSEGs as drawn shapes with their curves) and macros become
  modulators, modulations routings (LFO depth modulation as a routing on a routing's
  amount); key splits by a stepped routing from the note; effects become lanes and master
  effects, Airwindows one to one and the rest onto nine effects of ours with the same
  feature sets (`extra_effect_nodes.cpp`). Of the 3,008 patches installed with Surge XT
  1.3, 3,006 convert; about 2% of a rendered sample are silent.
  Not done, in rough order of how many patches it touches: the wavetable oscillator's
  vertical skew and saturation; modulation of controls with no equivalent (FM depth, some
  effect controls); oscillators that ignore the keyboard; the Window oscillator; Nimbus;
  Alias memory shapes; Tape, Ensemble and Spring Reverb proper (stand-ins are used);
  formula modulators; MSEG wave and random segments; the mixer's per-oscillator filter
  routing. There is no way yet to compare a conversion against Surge itself: its
  command-line player only plays through the sound card.
- Unison modes worth considering for every generator that has unison (from Phase Plant):
  Hard, Smooth, Synthetic, Frequency Stack, Pitch Stack, Shepard, Chords.
- Surge XT's Window oscillator (a wavetable frame multiplied by a window shape) is not
  listed: the wavetable editor's Wave Window modifier already covers the idea.
- The per-oscillator details for Surge XT and Pigments came from summaries of their pages,
  not verbatim text; check the source again before building each one.
