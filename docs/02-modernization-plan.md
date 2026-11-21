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
  Dependencies.cmake      # FetchContent deps pinned by commit (Catch2, Google Benchmark); JUCE stays a submodule
  ModulithTargets.cmake   # shared target settings (exists since S1)
  CompilerWarnings.cmake  # per-compiler strict warning sets, applied per target
  DevMode.cmake           # MODULITH_DEVELOPER_MODE: tests, lint/spell targets, coverage, docs
  Lint.cmake, Spell.cmake # `cmake -P` scripts: clang-format and codespell check/fix
  Sanitizers.cmake        # asan/ubsan/tsan options
  Coverage.cmake          # llvm-cov / gcovr report target
scripts/                  # run-standalone.sh, run-quick.sh, install-plugins.sh
.github/workflows/        # ci.yml (main + PRs), nightly.yml
resources/                # fonts, icons, tunings, default.modulithskin → juce_add_binary_data
src/
  dsp/                    # modulith_dsp     — JUCE-free static lib
  engine/                 # modulith_engine  — SynthBase, load/save, MIDI, tuning files
  ui/                     # modulith_ui      — editor + GUI bridge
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

> The physical move from `src/synthesis` → `src/dsp` etc. happened in Phase F (S6/F1), after CMake
> is the only build. Phase A builds the existing layout as-is.

### Build conventions

These conventions come from comparing this build with a `cmake-init`-based JUCE plugin
project (2026-11-21). Dependency choices are recorded in
[D-011](decisions.md#d-011-dependency-management).

**Adopt:**
- **Developer mode.** `MODULITH_DEVELOPER_MODE` (off by default, on in the dev and CI
  presets) gates tests, lint/spell targets, coverage and docs. Plain builds only build
  the product.
- **Lint and spell as build targets.** `format-check` / `format-fix` (clang-format) and
  `spell-check` / `spell-fix` (codespell), implemented as `cmake -P` scripts so CI and
  developers run the same thing.
- **Analysis as opt-in presets.** Hidden `clang-tidy` and `cppcheck` configure presets
  that you combine with a build preset.
- **Strict warnings per target.** Per-compiler warning lists (GCC/Clang, AppleClang,
  MSVC) applied with `modulith_enable_strict_warnings(<target>)` to our own libraries.
- **Catch2** for new unit tests, linked against the split libraries (see F1).
- **Convenience scripts** in `scripts/` to build, run and install.

**Avoid:**
- **JUCE through a package manager** (vcpkg/Conan). It adds a setup step for every
  contributor, lags JUCE releases, and blocks local JUCE fixes. JUCE stays a pinned
  submodule.
- **Required presets in `CMakeUserPresets.json`.** Every preset the docs or scripts refer
  to lives in the tracked `CMakePresets.json`. The user file is git-ignored and only for
  personal overrides.
- **Global warning flags** (`CMAKE_CXX_FLAGS`). They also hit JUCE's module sources and
  inherited code. Warnings go on targets.
- **A single monolithic plugin target.** It can't be unit-tested. Shared code lives in
  libraries that the plugin, apps and tests all link (F1).
- **Template leftovers:**
  - placeholder project metadata;
  - stub tests and docs pipelines that aren't wired up;
  - dependencies that nothing uses;
  - CI pointed at the wrong branch. Every CI change is checked with a green run on
    `main` before it is relied on.
- **Side effects in default builds.** `COPY_PLUGIN_AFTER_BUILD` stays off. Installing into
  the system plugin folders is an explicit script/target.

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

### S1 as built (2026-11-21)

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
  `modulith_app` (the custom standalone app in `src/apps/standalone`) and `modulith_tests`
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

### S2 as built (2026-11-21)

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
| ~~`src/common/authentication.h`, `editor_sections/authentication_section.*`, `UpdateMemory`/download checker paths~~ | Talks to upstream services (forbidden for forks) | **Done in S3** (plus download, update-check, expiry, store links and text-to-wavetable) |
| ~~`third_party/VST_SDK/`~~ | JUCE bundles VST3 SDK | **Done in S3** |
| ~~`*/modulith.jucer`~~ | Projucer; stale since S2 | **Done in S3**: CMake is the only build |
| ~~Root `Makefile`, `debian/`~~ | Linux-only, broken targets | **Done in S3**: `cmake/ModulithInstall.cmake` install rules + CPack (TGZ; DEB on Linux; ZIP on Windows) |
| ~~`src/unity_build/`~~ | Hand-maintained, hides missing includes | **Done in S3**: per-file source lists in `cmake/ModulithSources.cmake`; the missing includes it exposed are fixed |
| ~~`src/synthesis/effects_engine/` + ModulithFX targets~~ | Sources missing | **Done in S3**: deleted ([D-004](decisions.md#d-004-effects-plugin-modulithfx)) |
| ~~JUCE splash-screen config~~ | Not needed under GPL/AGPL JUCE | **Done in S2** (JUCE 8+ has no splash screen) |

### S3 as built (2026-11-21)

- **Sources:** `cmake/ModulithSources.cmake` lists every `.cpp` (grouped as common,
  synthesis, interface, plugin, standalone). Compiling files individually exposed headers
  that relied on the unity build's include order. About 30 headers gained the includes
  they actually need. Two classes (`HeaderSection`, `LogoSection`) got out-of-line
  destructors so their `std::unique_ptr` members to forward-declared types compile.
  `popup_browser.cpp` got its own `sortFileArray` helper, which it used to borrow from
  `preset_browser.cpp`.
- **Online services removed:**
  - `authentication.h`, the authentication, download, update-check and expiry overlays;
  - the store / "get more by author" links and the available-packs bookkeeping;
  - the beta-expiry banner and the expiry audio mute in `SynthBase`;
  - the "check for updates" toggle;
  - text-to-wavetable (network speech synthesis) and its settings key;
  - the `NO_AUTH` and `BUILD_DATE` defines.
  The browsers' search box is always visible now (it used to be replaced by "Download
  content" until factory content was downloaded). `LoadSave::hasDataDirectory()` no
  longer requires a downloaded `packs.json`.
- **Kept:** the local "vocoded" wavetable import style (`WavetableCreator::kTtwt`), so
  presets that reference it still load.
- **Packaging:** `cmake/ModulithInstall.cmake` (install layout per platform) +
  `packaging/linux/modulith.desktop`. Verified on macOS: staged install and a CPack TGZ.
  DEB (Linux) and ZIP (Windows) are configured but not yet built (S4 CI).

**Exit criteria:** see [roadmap S3](00-roadmap.md#s3--remove-dead-weight).

---

## Phase D — Tooling and CI

*Stage S4. Follows the [build conventions](#build-conventions).*

1. **Developer mode** (`cmake/DevMode.cmake`): `MODULITH_DEVELOPER_MODE` option. Tests,
   lint/spell targets, coverage and docs are only configured when it is on. The `debug`
   and CI presets turn it on; `release` for packaging leaves it off.
2. **`.clang-format`** matching the existing style (2-space indent, `force_inline`, 120
   cols; calibrate on a few files so the diff is minimal). Apply once in a dedicated
   commit and add its SHA to `.git-blame-ignore-revs`. Exposed as `format-check` /
   `format-fix` targets via `cmake/Lint.cmake` (`cmake -D FIX=YES -P cmake/Lint.cmake`).
3. **Spelling:** `.codespellrc` (skip `third_party/`, binary resources) plus
   `spell-check` / `spell-fix` targets via `cmake/Spell.cmake`.
4. **`.clang-tidy`** with a focused set: `bugprone-*`, `performance-*`,
   `modernize-use-override`, `modernize-use-nullptr`,
   `cppcoreguidelines-pro-type-member-init`, and `readability-braces-around-statements`
   (turned off if too noisy). Exposed as a hidden `clang-tidy` preset
   (`CMAKE_CXX_CLANG_TIDY`, header filter limited to `src/`), plus a `cppcheck` preset.
   Warnings only at first; gate new libraries (`modulith_dsp`) once clean.
5. **Warnings** (`cmake/CompilerWarnings.cmake`): per-compiler lists (GCC/Clang:
   `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
   -Wnon-virtual-dtor -Woverloaded-virtual -Wdouble-promotion -Wimplicit-fallthrough
   …`; MSVC: `/W4 /permissive- …`). Applied per target with
   `modulith_enable_strict_warnings()`, with `-Werror` on `modulith_dsp` and new code.
   Legacy targets get the base set only. Never set them in `CMAKE_CXX_FLAGS`.
6. **Presets hygiene:** all presets used by docs, scripts and CI live in the tracked
   `CMakePresets.json`. Add `dev` (debug + developer mode), `ci-<os>`,
   `ci-sanitize` and `ci-coverage`.
7. **Precompiled headers** for JUCE modules (`target_precompile_headers`) to cut build
   time; measure clean-build and incremental-build times before/after.
8. **ccache/sccache** support via `CMAKE_CXX_COMPILER_LAUNCHER`.
9. **Scripts** (`scripts/`):
   - `run-standalone.sh`: build, then launch the standalone;
   - `run-quick.sh`: launch without building;
   - `install-plugins.sh`: copy VST3/AU/LV2 into the user plugin folders.
   `COPY_PLUGIN_AFTER_BUILD` stays off, behind an opt-in `MODULITH_COPY_PLUGIN_AFTER_BUILD`.
10. **GitHub Actions:**
    - `.github/workflows/ci.yml` triggers on pushes to **`main`** and on pull requests.
    - **Jobs:** `format-check` + `spell-check`; a build matrix (macOS arm64 + universal,
      Windows x64 MSVC, Ubuntu x64 GCC + Clang) that runs configure → build → `ctest` →
      pluginval (strictness 5+) on VST3/AU/LV2 → golden-audio suite → upload artifacts;
      `ci-sanitize` (ASan/UBSan); `ci-coverage` (report uploaded as an artifact).
    - **Submodules:** checkout uses `submodules: true` (shallow) for JUCE.
    - **Nightly (`nightly.yml`):** TSan, RTSan and benchmark regression check (see
      [06](06-performance-plan.md)).
    - **Validation:** lint the workflow files with `actionlint`, and only count CI as done
      after a green run on `main`.
11. **Editor support:** `compile_commands.json` for clangd/CLion; `.vscode/` and CLion
    presets optional, not committed.
12. **PR template** with checklist: tests, golden suite, perf numbers (if relevant), docs
    updated.

### S4 as built (2026-11-21)

- **Developer mode:** `MODULITH_DEVELOPER_MODE` (`cmake/DevMode.cmake`) gates tests,
  `format-check`/`format-fix`, `spell-check`/`spell-fix` and `coverage`. The new
  `package` preset leaves it off.
- **Formatting:** `.clang-format` was calibrated against the inherited code
  (indented namespaces and access modifiers, `else` on its own line, 120 columns, no
  comment reflow so license headers stay intact). Four hand-laid-out files are excluded in
  `.clang-format-ignore`: the SIMD wrapper, the parameter table, the shader strings and the
  UI strings. The bulk reformat touched 432 files and is its own commit, listed in
  `.git-blame-ignore-revs`. Audio stayed byte-identical and tests passed after it.
- **Warnings:** `cmake/CompilerWarnings.cmake` provides `modulith_enable_strict_warnings()`
  for new libraries. The legacy base set is **compiler defaults**: `-Wall` on the inherited
  code produced ~7,900 warnings and would hide new problems. Tightening is planned for S6.
- **Precompiled headers:** the generated `JuceHeader.h` is precompiled for project
  sources (JUCE's own module units are excluded). A clean Release build went from 2:54 to
  2:01 (CPU time −39%). The `tidy`/`cppcheck`/coverage presets turn it off, because
  clang-tidy can't read Apple clang's PCH files.
- **ccache/sccache** are picked up automatically (`MODULITH_USE_CCACHE`).
- **Scripts:** `scripts/run-standalone.sh`, `run-quick.sh`, `install-plugins.sh`.
- **CI:** `.github/workflows/ci.yml` runs on `main` pushes (docs-only changes skipped) and
  PRs:
  - lint (clang-format 18, codespell);
  - Linux/macOS/Windows builds, each running tests (Linux under Xvfb), a headless
    render smoke test, pluginval 1.0.4 at strictness 5 (VST3, plus AU on macOS) and
    CPack, with packages uploaded as artifacts;
  - an ASan+UBSan job.
  `nightly.yml` runs TSan and coverage.
- **Not done, on purpose:** a PR template. The project works directly on `main` without
  PRs. codespell wasn't available locally, so its first real run is in CI.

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
- **Testable by construction:** the plugin, both apps, headless and the tests all link
  the same libraries, so unit tests never need the plugin target.
  - `modulith_dsp` is a plain static library (no JUCE).
  - Code that uses JUCE modules (`modulith_engine`, `modulith_ui`) follows JUCE's CMake
    guidance: JUCE modules are compiled once per final target. So these are INTERFACE
    (or OBJECT) libraries carrying sources and module links, the "SharedCode" pattern
    used by JUCE plugin templates such as Pamplejuce. They are not separate static
    libraries that each compile JUCE.
- Builds on S3's per-file source lists (Phase C removes `src/unity_build/`); each library
  lists its own sources and may opt into `UNITY_BUILD`.

#### F1 as built (2026-11-21)

- **Layout and targets:**

  | Directory | Target | Contents |
  |-----------|--------|----------|
  | `src/dsp/` | `modulith_dsp`, static, no JUCE | `src/synthesis/*`, plus `dsp/parameters` (parameters, constants, modulation types, display strings), `dsp/framework/fourier_transform`, `dsp/modulators/line_generator` |
  | `src/engine/` | `modulith_engine`, INTERFACE | `SynthBase`, load/save, MIDI, tuning files, `wavetable/` creation, `SynthGuiCallbacks` |
  | `src/ui/` | `modulith_ui`, INTERFACE | the editor and the GUI bridge (`SynthGuiInterface`, `BorderBoundsConstrainer`) |
  | `src/apps/{plugin,standalone,headless}/` | final targets in `src/CMakeLists.txt` | entry points |

  - Each library has its own `CMakeLists.txt` with its source list, include directories
    and JUCE module links.
  - App targets link `modulith_ui` (plugin, app, tests) or `modulith_engine` (headless).
  - Artefact paths under `build/<preset>/src/` are unchanged.
- **Dependency direction:** `dsp ← engine ← ui ← apps`, enforced three ways:
  - [`cmake/CheckLayering.cmake`](../cmake/CheckLayering.cmake) is the `layering` CTest
    test and a CI lint step. It rejects includes from a higher layer.
  - The compiler: `modulith_dsp` has no JUCE.
  - The headless build links the engine without JUCE GUI modules.
  - The one engine → UI dependency (SynthBase notifying the GUI) was inverted: the engine
    defines `SynthGuiCallbacks` and `SynthGuiInterface` implements it.
  - `HeadlessSynth` no longer compiles a stubbed GUI interface.
- **Result:** all 66 golden cases are bit-exact; Release and Debug tests pass.
- **Not done:** private vs public headers within a layer (the UI can still include any
  DSP header). Revisit when the M2 module registry defines a public DSP API.

### F2. JUCE-free DSP
- Replace `JUCE_LEAK_DETECTOR` with `MODULITH_LEAK_DETECTOR` (no-op in release, optional
  counter in debug).
- Remove `JuceHeader.h` from [`common.h`](../src/dsp/framework/common.h) and
  [`wavetable.h`](../src/dsp/lookups/wavetable.h); replace any JUCE types used
  (`String`, `ScopedPointer`, etc.) with std equivalents.
- `modulith_dsp` builds and its unit tests run without JUCE → DSP tests compile in seconds.

#### F2 as built (2026-11-21)

- **`modulith_dsp`** is a static library built without JUCE: `JuceHeader.h` is not on its
  include path, so a JUCE include in DSP code fails to compile.
  - Sources: `src/synthesis/**` plus the JUCE-free parts of `src/common`:
    `fourier_transform`, `line_generator`, `synth_parameters`, `synth_types`.
  - Every final target links it from `modulith_configure_target()`.
  - It is compiled with the same flags JUCE targets get (`_modulith_common_compile_settings`).
  - The `DEBUG`/`NDEBUG` and `__SSE2__` definitions are PUBLIC because they change class
    layout.
  - This also delivers F1's first library. The directory moves and the engine/UI targets
    are still F1.
- **Replaced JUCE pieces:**
  - `MODULITH_LEAK_DETECTOR` and `MODULITH_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR`
    (`leak_detector.h`): a counter in debug, nothing in release.
  - `modulith::base64`: byte-compatible with `juce::Base64`, checked against RFC 4648.
  - `utils::disableDenormals()`: the same FTZ/DAZ (SSE) and FPCR.FZ (ARM) bits JUCE set.
  - `FourierTransform` is now out of line in `fourier_transform.cpp`. Backends: vDSP on
    Apple, matching JUCE's AppleFFT bit for bit; kissfft elsewhere, which differs from
    JUCE's fallback by about −108 dB; IPP optional.
    - Keeping it out of line matters. Inlined, fast-math let the compiler re-associate the
      phase-disperse morph, and that one golden case stopped being bit-exact.
  - `TuningTable` (`tuning_table.h`) is the note table the voice handler reads. `Tuning`
    (engine layer) derives from it and keeps the Scala/`.kbm`/`.tun` file parsing.
- **Tests:** `modulith_dsp_tests` (Catch2 v3.16.1 via `cmake/Dependencies.cmake`, label
  `dsp`) links only `modulith_dsp`. Its binary has no JUCE symbols and builds in about
  10 s. It covers base64 vectors, the exhaustive 16-bit PCM round trip, the FFT, and a
  `SoundEngine` render.
- **Result:** all 66 golden cases are bit-exact against the S5 baselines, and the legacy
  headless render is still byte-identical to the JUCE 6 build.
- **Not yet:**
  - DSP suites still in the legacy JUCE runner (`tests/synthesis/`) move to Catch2 when
    touched.
  - The UI and engine still use `JUCE_LEAK_DETECTOR`, which is fine for JUCE code.

### F3. Split god files
- **`load_save.cpp`** → `preset_serializer` (state ↔ JSON), `preset_migrations`
  (`updateFromOldVersion` as an ordered list of small `migrate_vX_to_vY` functions, each
  unit-tested), `user_paths` (folders, packs, skins), and remove auth/download bits.
- **`modulation_manager.cpp`** → connection model, drag/drop interaction, meter rendering,
  slider registry (the registry is needed for dynamic modules in M2).
- **`full_interface.cpp`** → layout, OpenGL lifecycle, popups/overlays.

#### F3 as built (2026-11-21)

- **`load_save.{h,cpp}` is gone.** Its 78 static methods moved, unchanged, into four
  engine classes:

  | Class | File | Responsibility |
  |-------|------|----------------|
  | `PresetSerializer` | `preset_serializer.*` | synth state ↔ preset JSON, preset metadata (author, style, license) |
  | `PresetMigrations` | `preset_migrations.*` | upgrading old presets, version comparison, buffer re-encoding |
  | `UserConfig` | `user_config.*` | settings file, favorites, MIDI map, window/skin/keyboard settings, logs |
  | `UserPaths` | `user_paths.*` | data, user and extra folders; file listing; preset browsing |

  The 32 calling files now include only the headers they use.
- **Migrations:** `updateFromOldVersion` became `PresetMigrations::migrate()` over an
  ordered table of 31 steps.
  - Steps are named `migrate_0_2_0` … `migrate_0_9_0`; the two 0.7.6 blocks are `_a`
    and `_b`.
  - Each step is the original version-gated block moved verbatim into a function, with
    its original condition. It sees the same four values the original kept as locals
    (`settings`, `modulations`, `sample`, `wavetables`).
  - The one unconditional statement between blocks (re-reading `wavetables` after 0.2.1)
    is folded into step 0.2.1. Only that step changes `settings["wavetables"]` before it.
- **Tests:** `modulith_engine_tests` (Catch2, label `engine`).
  - The test-only file `tests/engine/legacy_migration.cpp` keeps the original function
    verbatim. The step table must match it on 520 generated old presets: every step
    version and the version just below it, with random values for all 96 legacy keys
    and random modulation routes. No mismatches; none rejected.
  - Hand-checked expectations for steps 0.2.0, 0.2.4, 0.5.8, 0.7.6, 0.8.1 and 0.9.0.
  - A deliberate one-value change in a step fails both kinds of test.
- **D-010 resolved:** presets, wavetables and skins are stamped with, and compared
  against, `PresetMigrations::kFormatVersion` (`"1.0.6"`), not the product version.
  Saved files are unchanged today, and the product version is now free
  ([D-010](decisions.md#d-010-product-version-vs-preset-format-version)).
- **Not done (follow-ups):**
  - ~~The `modulation_manager.cpp` split~~ **done (2026-11-21):** one class, five files.
    - `modulation_manager.cpp`: `ModulationAmountKnob`, construction, layout;
    - `_connections.cpp`: connection model, amounts, auxiliary connections;
    - `_interaction.cpp`: select, drag, hover, wheel, slider mouse callbacks;
    - `_meters.cpp`: meters and OpenGL drawing;
    - `_sliders.cpp`: the slider registry and placement, which M2 builds on;
    - plus the private `modulation_manager_internal.h` for the local classes.
    UI snapshots are pixel-identical.
  - ~~The `full_interface.cpp` split~~ **done (2026-11-21):** one class, four files:
    - `full_interface.cpp`: construction, skin, values, tabs, files;
    - `_layout.cpp`: HiDPI scaling and placement;
    - `_open_gl.cpp`: context lifecycle, rendering, snapshot hook;
    - `_popups.cpp`: popups and overlays.
    The rendered frame is pixel-identical before and after.

### F4. Header hygiene
- Replace `#include "JuceHeader.h"` (137 files) with per-module includes
  (`<juce_gui_basics/juce_gui_basics.h>` etc.) and forward declarations; remove
  `juce_generate_juce_header`.
- Explicit `juce::` qualification (scripted with clang-tidy or sed, reviewed).
- Track build-time improvement.

#### F4 as built (2026-11-21)

- **Done:** `juce_generate_juce_header` and every `#include "JuceHeader.h"` (147) are
  gone.
  - Engine code, the headless app and engine tests include `src/engine/juce_engine.h`:
    the six modules the engine links, plus graphics only when the target has it (render
    to images).
  - UI code, the plugin, the standalone and the UI tests include `src/ui/juce_ui.h`:
    engine plus GUI, OpenGL and audio-device modules.
  - `ProjectInfo` now comes from CMake definitions, still per target, so the test runner
    keeps its own settings folder.
  - Precompiled headers are built from the layer header.
  - A build with precompiled headers off is clean, so every file includes what it needs.
- **Build time:** unchanged. A clean Release build of all targets on an M4 Max was
  121.1 s before and 120.9 s after; the layer headers include the same modules as the
  generated header did. The gain needs narrower per-file includes.
- **Not done:** explicit `juce::` qualification.
  - `using namespace juce` now lives in one place, `juce_engine.h`.
  - Qualify file by file when files are touched. A blanket rewrite is unsafe:
    `modulith::Value` and `juce::Value` (and similar pairs) currently resolve by scope.

### F5. Ownership and lifetimes
- `ProcessorRouter::addProcessor(Processor*)` takes ownership implicitly → make it
  explicit (`std::unique_ptr<Processor>` overloads), migrate call sites gradually.
- `SynthModule::data_` is a `shared_ptr` copied into voice clones — document the sharing
  contract (needed for dynamic modules).
- Replace raw owning pointers in UI sections with `std::unique_ptr` (most already are).

#### F5 as built (2026-11-21)

- `ProcessorRouter` documents that it owns every processor added to it.
- New `unique_ptr` overloads of `addProcessor` and `addIdleProcessor` make the transfer
  explicit and return the raw pointer for wiring:
  `reverb_ = addIdleProcessor(std::make_unique<Reverb>());`.
  - `VoiceHandler` re-exposes them with `using`.
  - `ReverbModule` is migrated as the reference pattern.
  - The other 107 call sites move as they are touched.
  - A DSP test covers the overloads, and debug builds report leaks.
- `ModuleData` documents the clone-sharing contract: voice clones share it; only the
  original registers controls and endpoints; dynamic modules need one per instance.

### F6. Threading model
- Write `docs/threading.md`: which thread owns `SynthBase`, the engine graph, GUI
  state, OpenGL resources; which queues cross threads.
- Remove UI-thread entry into the audio callback lock
  ([`synth_section.cpp:636`](../src/ui/editor_sections/synth_section.cpp)) — see
  [06 §P1](06-performance-plan.md#p1--real-time-safety).

#### F6 as built (2026-11-21)

- [`docs/threading.md`](threading.md) covers the threads, what each owns, every
  cross-thread mechanism (including the known benign races), the audio-thread rules and
  how to check them.
- The UI-thread entry into the audio lock (`SynthSection::lockCriticalSection`) was dead
  code and is removed; S7 found and fixed the real violations
  ([06 §P1 as built](06-performance-plan.md#p1-as-built-s7-2026-11-21)).

### F7. Parameter registry object
- Wrap the static `modulith::Parameters` / `ValueDetailsLookup` in an instance-based
  `ParameterRegistry` owned by the synth. Behavior unchanged; this is the seam the
  modular work (M2) extends with dynamic, namespaced parameters.

#### F7 as built (2026-11-21)

- `ValueDetailsLookup` became `ParameterRegistry`, an instance type.
  - The built-in set is `ParameterRegistry::classic()`, a function-local static. That
    removes a static-initialisation-order hazard in the old `Parameters::lookup_`.
  - `SoundEngine::parameters()` and `SynthBase::getParameterRegistry()` expose the
    engine's registry.
- Moved to the instance: `SynthBase`, `PresetSerializer`, `MidiManager`, the plugin's
  host-parameter setup and `ValueBridge` (now built from `ValueDetails`).
- The static `Parameters` remains as a forwarding facade for code with no synth to hand:
  DSP module constructors and UI widgets created by name. M2 replaces those when module
  instances register their own parameters.
- Behaviour unchanged: golden bit-exact, and a DSP test checks registry and facade agree.

### F8. Engine duplication
- **Done in S3:** the forked `effects_engine/` was deleted ([D-004](decisions.md#d-004-effects-plugin-modulithfx)). Was: merge `effects_engine/` into the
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
