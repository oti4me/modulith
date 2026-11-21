# 02 — Modernization plan

Goal: a codebase that builds with one command on every platform, uses a current JUCE and
C++ standard, has CI and tests, and is structured so the modular refactor
([04](04-modular-architecture.md)/[05](05-modular-roadmap.md)) is safe to do.

Stage mapping (see [roadmap](00-roadmap.md)): A0 → S0, A → S1, B → S2, C → S3, D → S4,
E → S5 (detailed in [03](03-testing-strategy.md)), F → S6, G → S15.

---

## Target layout

```
CMakeLists.txt
CMakePresets.json
cmake/
  Dependencies.cmake      # JUCE + header libs (FetchContent/CPM, pinned)
  CompilerWarnings.cmake  # per-target warning sets
  Simd.cmake              # SSE2/NEON (later AVX2) flags
  Sanitizers.cmake        # asan/ubsan/tsan options
resources/                # fonts, icons, tunings, default.modulithskin → juce_add_binary_data
src/
  dsp/                    # modulith_dsp     — JUCE-free static lib (today: src/synthesis/*)
  engine/                 # modulith_engine  — params, SynthBase, load/save, MIDI, tuning
  ui/                     # modulith_ui      — interface/*
  apps/
    plugin/               # VST3 / AU / Standalone (+ CLAP, LV2 per D-002)
    headless/             # CLI renderer (golden tests, batch rendering)
tests/
  unit/                   # Catch2 + legacy JUCE UnitTest suites
  golden/                 # golden-audio presets, baselines, compare tool
benchmarks/               # Google Benchmark / custom harness + baselines
docs/
```

Dependency direction is enforced by CMake target links:
`modulith_dsp ← modulith_engine ← modulith_ui ← apps`. `modulith_dsp` must never link JUCE.

> The physical move from `src/synthesis` → `src/dsp` etc. happens in Phase F, after CMake
> is the only build. Phase A builds the existing layout as-is.

---

### A0: Repo hygiene

*Stage S0.*

**Done (2026-11-21)** as the repository's initial commit. See
[roadmap S0](00-roadmap.md#s0--repo-hygiene-clean-initial-commit-rename) for the full list.
In short: started from unmodified upstream source with fresh history, renamed everything
to Modulith, replaced the logos, removed Firebase and the generated Projucer output, and
added `NOTICE`, font licenses and `.gitignore` entries for generated and IDE files.

---

## Phase A — CMake build alongside Projucer

*Stage S1. Projucer files are untouched until Phase C.*

1. **Root `CMakeLists.txt`** (CMake ≥ 3.22):
   - `add_subdirectory(third_party/JUCE)` (vendored 6.0.5 for now — JUCE has native CMake
     since 6.0).
   - `juce_add_binary_data(modulith_resources SOURCES fonts/* icons/* tunings/* default.modulithskin)`
     replacing committed `BinaryData.cpp`.
   - Interface libraries per current folder with explicit source lists (no globbing, so
     new files are a deliberate diff).
2. **Targets, in order:**
   1. `modulith_headless` (console app) — smallest surface, proves DSP + engine compile.
   2. `modulith_plugin` via `juce_add_plugin(FORMATS VST3 AU Standalone)` using the current
      plugin codes temporarily (renamed in Phase B).
   3. `modulith_tests` (legacy JUCE `UnitTest` runner) registered with CTest.
3. **Preprocessor parity:** port every define from `*/JuceLibraryCode/AppConfig.h` and
   `JucePluginDefines.h` into `target_compile_definitions` (e.g. `JUCE_USE_FLAC`,
   `JUCE_OPENGL`, plugin channel config, `NO_AUTH`/`PAID` equivalents).
4. **Compiler flags parity:** `-ffast-math` (revisit — see [06 §P6](06-performance-plan.md#p6--build-and-toolchain-optimization)),
   vectorization flags, `-fvisibility=hidden`, SIMD flags per architecture (`Simd.cmake`:
   NEON on arm64, SSE2 on x86_64).
5. **`CMakePresets.json`:** `debug`, `release`, `relwithdebinfo`, `asan`, `tsan`; Ninja
   generator; `CMAKE_EXPORT_COMPILE_COMMANDS=ON`; universal binary option
   (`CMAKE_OSX_ARCHITECTURES="arm64;x86_64"`).
6. **Unity build:** do not compile `src/unity_build/*`; optionally enable
   `UNITY_BUILD ON` per target in release presets.
7. If JUCE 6.0.5 fails against the macOS 27 SDK, stop and go straight to Phase B
   (record the failure in [decisions.md](decisions.md)).

### As built (2026-11-21)

How S1 was actually done, where it differs from the plan above:

- **JUCE tooling:** the vendored `third_party/JUCE` only had `modules/`, so the 6.0.5
  `CMakeLists.txt` and `extras/Build/` (juceaide, CMake helpers) were copied in from the
  JUCE `6.0.5` tag, plus a `modules/CMakeLists.txt` listing only the vendored modules.
  The vendored modules are **patched** (39 files plus an LV2 wrapper), so they were kept
  instead of switching to clean JUCE. See [juce-patches.md](juce-patches.md).
- **macOS 27 SDK:** JUCE 6.0.5 compiled when the deployment target was below 15.0
  (default 10.13). Three small tooling/JUCE patches were needed (juceaide deployment
  target, AU `Rez` SDK path, macOS version assert). All of them went away with the
  JUCE 9 upgrade in S2.
- **Sources:** S1 compiles the existing `src/unity_build/*.cpp` files, exactly what
  Projucer compiled, for parity. Moving to per-file sources (and enforcing include
  hygiene that unity builds hide) happens in S6.
- **Layout:** `cmake/ModulithTargets.cmake` holds shared settings
  (`modulith_configure_target()`: defines, include dirs, fast-math, `-O3`, LTO);
  `cmake/ModulithSources.cmake` holds source/include lists and `juce_add_binary_data`;
  targets live in `src/CMakeLists.txt` and `tests/CMakeLists.txt`.
- **Targets:** `modulith_headless`, `modulith_plugin` (VST3, AU, Standalone),
  `modulith_app` (the custom standalone app in `src/standalone`) and `modulith_tests`
  (CTest).
- **Not yet:** LV2 (JUCE 6 CMake has no LV2 format; comes with the JUCE upgrade),
  Windows/Linux verification (CI in S4), `Simd.cmake` (not needed: NEON/SSE2 are
  compiler defaults on arm64/x86_64; Linux aarch64 gets `-march=armv8-a`).
- **Product version** stays `1.0.6`; see
  [D-010](decisions.md#d-010-product-version-vs-preset-format-version).

**Exit criteria:** see [roadmap S1](00-roadmap.md#s1--cmake-build-alongside-projucer).

---

## Phase B — JUCE upgrade and C++20

*Stage S2. Version choice: [D-001](decisions.md#d-001-juce-version). Detailed assessment and plan: [juce-upgrade.md](juce-upgrade.md).*

1. **Classify upstream's JUCE patches.** The diff against the `6.0.5` tag is already in
   [juce-patches.diff](juce-patches.diff) and listed in
   [juce-patches.md](juce-patches.md) (done in S1). Record the purpose of each hunk and
   decide per patch: fixed upstream already / re-apply / replace in our code.
2. **Pin JUCE** as a git submodule (`third_party/JUCE`) or `FetchContent` with an exact tag.
   Prefer submodule so patches (if any) live on a fork branch.
3. **Port in two hops** to keep diffs reviewable: 6.0.5 → latest 7.0.x → target 8.x (if
   D-001 = JUCE 8). Expected breakages:
   - `using namespace juce` no longer implicit → keep `juce_generate_juce_header()` for
     now; remove in Phase F.
   - Fonts: `Font(name, size, style)` deprecated → `FontOptions` (JUCE 8). The fonts
     are loaded from binary data in `look_and_feel/fonts.*`.
   - `AudioPlayHead::getCurrentPosition` → `getPosition()` (optional fields).
   - OpenGL context API details; `setSwapInterval` behavior.
   - `AudioProcessorParameter` / host-parameter IDs (VST3 parameter IDs must stay stable
     — see note below).
4. **C++20**: `set(CMAKE_CXX_STANDARD 20)`; fix new warnings (implicit `this` capture in
   `[=]` lambdas, `volatile` deprecations, comparison operator rewrites).
5. **Plugin identity:** the product rename and plugin codes were fixed in S0
   ([D-003](decisions.md#d-003-product-name-and-plugin-identifiers)). Carry them into
   `juce_add_plugin` unchanged (changing codes later breaks users' DAW sessions).
   - Pin the VST3 parameter ID scheme now (JUCE 7+ can hash parameter IDs; choose
     `JUCE_FORCE_USE_LEGACY_PARAM_IDS` deliberately).

### As built (2026-11-21)

- JUCE 9.0.6 is a shallow git submodule; the vendored patched 6.0.5 and the S1 tooling
  patches are gone.
- C++20, macOS deployment target 12.0, LV2 (Linux) via JUCE's native format.
- Upstream JUCE patches were re-implemented in our code or dropped:
  [juce-patches.md](juce-patches.md).
- `juce_generate_juce_header()` is still used (the `using namespace juce` header). Its
  removal stays in Phase F (F4).
- Deprecation warnings (Font constructors, message boxes, writer options, Displays)
  remain and are tracked as follow-up work.

**Exit criteria:** see [roadmap S2](00-roadmap.md#s2--juce-upgrade-c20).

---

## Phase C — Remove dead weight

*Stage S3.*

| Remove | Why | Replace with |
|--------|-----|--------------|
| ~~`third_party/firebase_cpp_sdk/` (136 MB)~~ | Only upstream account auth | **Done in S0** |
| `src/common/authentication.h`, `editor_sections/authentication_section.*`, `UpdateMemory`/download checker paths | Talks to upstream services (forbidden for forks) | Nothing; remove UI entry points |
| `third_party/VST_SDK/` | JUCE bundles VST3 SDK | JUCE's copy |
| `*/modulith.jucer` (generated `JuceLibraryCode/`, `builds/` already removed in S0) | Projucer | CMake |
| Root `Makefile`, `debian/` rules that call it | Linux-only, broken targets | CMake `install()` rules + CPack (DEB/RPM/tar) |
| `src/unity_build/` | Hand-maintained | CMake `UNITY_BUILD` |
| `src/synthesis/effects_engine/` + ModulithFX targets | Sources missing | Decide in [D-004](decisions.md#d-004-effects-plugin-modulithfx): restore as a CMake target sharing the engine, or delete |
| JUCE splash-screen config | Not needed under GPL/AGPL JUCE | — |

**Exit criteria:** see [roadmap S3](00-roadmap.md#s3--remove-dead-weight).

---

## Phase D — Tooling and CI

*Stage S4.*

1. **`.clang-format`** matching the existing style (2-space indent, `force_inline`, 120
   cols — calibrate on a few files so the diff is minimal). Apply once in a dedicated
   commit; add its SHA to `.git-blame-ignore-revs`.
2. **`.clang-tidy`** with a focused set: `bugprone-*`, `performance-*`,
   `modernize-use-override`, `modernize-use-nullptr`, `readability-braces-around-statements`
   (off if too noisy), `cppcoreguidelines-pro-type-member-init`. Warnings only at first;
   gate new libraries (`modulith_dsp`) once clean.
3. **Warnings:** `-Wall -Wextra -Wshadow -Wconversion` (conversion as warning only in
   legacy code); `-Werror` on `modulith_dsp` and new code.
4. **Precompiled headers** for JUCE modules (`target_precompile_headers`) to cut build
   time; measure clean-build and incremental-build times before/after.
5. **ccache/sccache** support via `CMAKE_CXX_COMPILER_LAUNCHER`.
6. **GitHub Actions** (`.github/workflows/ci.yml`):
   - Matrix: macOS arm64 (+ universal), Windows x64 (MSVC), Ubuntu x64 (GCC + Clang).
   - Steps: configure → build → `ctest` → pluginval (strictness 5+) on VST3/AU →
     golden-audio suite → upload artifacts.
   - Nightly: ASan/UBSan and TSan runs, benchmark run with regression check (see [06](06-performance-plan.md)).
7. **Editor support:** `compile_commands.json` for clangd/CLion; `.vscode/` and CLion
   presets optional, not committed by default.
8. **PR template** with checklist: tests, golden suite, perf numbers (if relevant), docs
   updated.

**Exit criteria:** see [roadmap S4](00-roadmap.md#s4--tooling-and-ci).

---

## Phase E — Testing

*Stage S5.* Fully specified in [03-testing-strategy.md](03-testing-strategy.md).

---

## Phase F — Code structure refactors

*Stage S6. Each item is its own PR; the golden-audio suite must pass unchanged.*

### F1. Library split and physical layout
- Move `src/synthesis` → `src/dsp`, `src/common` → `src/engine` (wavetable creation code
  in `common/wavetable` likely belongs with DSP or its own `modulith_wavetable` lib),
  `src/interface` → `src/ui`, entry points → `src/apps/*`.
- One CMake target per library; private vs public include dirs so UI cannot include DSP
  internals it should not touch.

### F2. JUCE-free DSP
- Replace `JUCE_LEAK_DETECTOR` with `MODULITH_LEAK_DETECTOR` (no-op in release, optional
  counter in debug).
- Remove `JuceHeader.h` from [`common.h`](../src/synthesis/framework/common.h) and
  [`wavetable.h`](../src/synthesis/lookups/wavetable.h); replace any JUCE types used
  (`String`, `ScopedPointer`, etc.) with std equivalents.
- `modulith_dsp` builds and its unit tests run without JUCE → DSP tests compile in seconds.

### F3. Split god files
- **`load_save.cpp`** → `preset_serializer` (state ↔ JSON), `preset_migrations`
  (`updateFromOldVersion` as an ordered list of small `migrate_vX_to_vY` functions, each
  unit-tested), `user_paths` (folders, packs, skins), and remove auth/download bits.
- **`modulation_manager.cpp`** → connection model, drag/drop interaction, meter rendering,
  slider registry (the registry is needed for dynamic modules in M2).
- **`full_interface.cpp`** → layout, OpenGL lifecycle, popups/overlays.

### F4. Header hygiene
- Replace `#include "JuceHeader.h"` (137 files) with per-module includes
  (`<juce_gui_basics/juce_gui_basics.h>` etc.) and forward declarations; remove
  `juce_generate_juce_header`.
- Explicit `juce::` qualification (scripted with clang-tidy or sed, reviewed).
- Track build-time improvement.

### F5. Ownership and lifetimes
- `ProcessorRouter::addProcessor(Processor*)` takes ownership implicitly → make it
  explicit (`std::unique_ptr<Processor>` overloads), migrate call sites gradually.
- `SynthModule::data_` is a `shared_ptr` copied into voice clones — document the sharing
  contract (needed for dynamic modules).
- Replace raw owning pointers in UI sections with `std::unique_ptr` (most already are).

### F6. Threading model
- Write `docs/threading.md`: which thread owns `SynthBase`, the engine graph, GUI
  state, OpenGL resources; which queues cross threads.
- Remove UI-thread entry into the audio callback lock
  ([`synth_section.cpp:636`](../src/interface/editor_sections/synth_section.cpp)) — see
  [06 §P1](06-performance-plan.md#p1--real-time-safety).

### F7. Parameter registry object
- Wrap the static `modulith::Parameters` / `ValueDetailsLookup` in an instance-based
  `ParameterRegistry` owned by the synth. Behavior unchanged; this is the seam the
  modular work (M2) extends with dynamic, namespaced parameters.

### F8. Engine duplication
- Per [D-004](decisions.md#d-004-effects-plugin-modulithfx), merge `effects_engine/` into the
  main engine (a "no generators" configuration) or delete it.

### F9. Opportunistic modern C++
Only in files already being changed: `enum class`, `std::string_view` for lookups,
`constexpr`, `[[nodiscard]]`, `std::span` for buffer views, `override`/`final`. No
mass rewrites.

**Exit criteria:** see [roadmap S6](00-roadmap.md#s6--code-structure-refactors).

---

## Phase G — Release readiness

*Stage S15.*

- **macOS:** universal binary, codesign + notarize (`notarytool`) in CI with secrets;
  `.pkg` installer installing AU/VST3/CLAP/Standalone + factory content.
- **Windows:** MSVC build, code signing, Inno Setup or WiX installer.
- **Linux:** CPack DEB/RPM/tarball; LV2 + VST3 + CLAP + Standalone; replace `debian/`
  packaging with CPack or keep as thin wrapper.
- **Versioning:** single source of truth (`project(VERSION x.y.z)` in CMake) feeding
  plugin version, preset `synth_version`, about screen.
- **Content:** own factory presets/wavetables (upstream factory presets must not be
  redistributed).
- **Migration verification:** run every available preset (Modulith, plus legacy upstream
  files if import is supported per [D-006](decisions.md#d-006-backward-compatibility-guarantees))
  through load → save → load → render; compare to baseline.
- **User docs** and changelog.
