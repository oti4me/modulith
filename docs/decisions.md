# Decisions

Open decisions and the decision log. When a decision is made, change **Status** to
`Decided (YYYY-MM-DD)`, fill in **Decision** and **Consequences**, and update the docs
that link here.

| ID | Topic | Needed by | Status |
|----|-------|-----------|--------|
| [D-001](#d-001-juce-version) | JUCE version | S2 | Decided (2026-11-21) |
| [D-002](#d-002-plugin-formats) | Plugin formats | S2 | Open |
| [D-003](#d-003-product-name-and-plugin-identifiers) | Product name and plugin identifiers | S0 | Decided (2026-11-21) |
| [D-004](#d-004-effects-plugin-modulithfx) | Effects plugin (ModulithFX) | S3 | Decided (2026-11-21) |
| [D-005](#d-005-automation-slots-and-macros) | Automation slots and macros | S9 | Revised (2026-11-21, D-014) |
| [D-006](#d-006-backward-compatibility-guarantees) | Backward-compatibility guarantees | S8 | Revised (2026-11-21, D-014) |
| [D-007](#d-007-simd-strategy) | SIMD strategy | S14 | Open (needs P0 data) |
| [D-008](#d-008-ui-rendering-backend) | UI rendering backend | Later | Open |
| [D-009](#d-009-performance-budgets) | Performance budgets | S7 | Decided (2026-11-21) |
| [D-010](#d-010-product-version-vs-preset-format-version) | Product version vs preset format version | S6 | Decided (2026-11-21) |
| [D-011](#d-011-dependency-management) | Dependency management | S4 | Decided (2026-11-21) |
| [D-012](#d-012-golden-audio-baselines-and-comparison) | Golden-audio baselines and comparison | S5 | Decided (2026-11-21) |
| [D-013](#d-013-preset-save-fixes-found-by-the-round-trip-test) | Preset save fixes found by the round-trip test | S5 | Decided (2026-11-21) |
| [D-014](#d-014-engine-v2-rewrite) | Engine v2 rewrite (Phase Plant model) | E1 | Decided (2026-11-21) |
| [D-015](#d-015-performance-settings-live-in-the-patch) | Performance settings live in the patch (tuning, MPE, MIDI map) | E5 | Decided (2026-11-22) |
| [D-016](#d-016-no-internal-threading-or-avx2-for-now) | Voice threading and AVX2 | E7 | Revised (2026-11-22): voice threading built; AVX2 deferred |
| [D-017](#d-017-importing-upstream-presets) | Importing upstream presets | E6 | Decided (2026-11-22, user) |

---

## D-001: JUCE version

- **Status:** Decided (2026-11-21); assessment in [juce-upgrade.md](juce-upgrade.md)
- **Context:** Vendored JUCE is 6.0.5 (2020) with 39 upstream patches. The latest
  release is **9.0.6**. A trial build showed the DSP/engine code compiles unchanged
  against 9.0.6. The UI needs about 10 mechanical fixes plus re-implementing upstream's
  patches, chiefly a custom pixel-scaling system. The codebase is GPLv3.
- **Options:**
  - **JUCE 9.0.6 (latest)**: current SDK support (no deployment-target workaround),
    native LV2, newest fixes. Licensed **AGPLv3** or commercial. AGPLv3 can be combined
    with GPLv3 code (GPLv3 §13), but the combined plugin is then distributed under AGPL
    terms. The network clause has no practical effect on a desktop plugin.
  - **JUCE 7 (latest 7.0.x)**: **GPLv3**, matches the codebase's license exactly. Older,
    and the same patch-replacement work applies.
  - **Stay on 6.0.5**: works today with three small patches, but is stuck below macOS
    15 deployment, has no native LV2 and gets no fixes.
- **Recommendation:** JUCE 9.0.6 in a single hop (~2–3 weeks), following the plan in
  [juce-upgrade.md §4](juce-upgrade.md#4-upgrade-plan-s2).
- **Decision (2026-11-21):** **JUCE 9.0.6** (git submodule, unmodified) and **C++20**,
  used under the **AGPLv3**.
- **Consequences:**
  - Distributed binaries fall under AGPLv3 terms ([NOTICE](../NOTICE)).
  - All upstream JUCE patches were replaced or dropped
    ([juce-patches.md](juce-patches.md)).
  - macOS minimum is 12.0.
  - LV2 comes from JUCE's native format.

## D-002: Plugin formats

- **Status:** Open
- **Options:** VST3, AU, Standalone (baseline); LV2 on Linux (native in JUCE 7+);
  **CLAP** via `clap-juce-extensions` (per-voice modulation, good fit for modular);
  AUv3 (needs App Store → not GPL-compatible, see root README); VST2 (Steinberg no longer
  licenses the SDK).
- **Recommendation:** VST3 + AU + Standalone + LV2 (Linux) now; CLAP after M2; drop VST2,
  AUv3 and iOS.
- **Decision:** —

## D-003: Product name and plugin identifiers

- **Status:** Decided (2026-11-21)
- **Context:** Upstream trademarks (product name, company name, author name) may not be
  used for distributed builds. Plugin/manufacturer codes and bundle IDs must be unique so
  Modulith installs next to the upstream synth, and must not change after users save
  sessions.
- **Decision:** full rename in the initial commit.
  - Product / company: **Modulith**
  - Bundle IDs: `io.github.oti4me.modulith` (plugin), `.standalone`, `.headless`, `.tests`
  - AU/VST3 codes: manufacturer `Mdlt`, plugin `Mlth`; AU export prefix `modulith`
  - Code: namespace `modulith::`, macros `MODULITH_*`
  - File extensions: `.modulith`, `.modulithtable`, `.modulithlfo`, `.modulithbank`,
    `.modulithskin`
  - User data folders: `Modulith` / `modulith`
  - Logos: original artwork in `icons/modulith_*.svg`
  - Upstream copyright and GPL notice lines in source headers are kept unchanged (GPLv3
    §4–5). Origin is recorded in `NOTICE`.
- **Consequences:** legacy upstream preset files (`.vital*`) no longer match the file
  filters. Importing them is tracked in [D-006](#d-006-backward-compatibility-guarantees).

## D-004: Effects plugin (ModulithFX)

- **Status:** Decided (2026-11-21)
- **Context:** Makefile and `src/unity_build/effects.cpp` reference ModulithFX sources that
  are not in the repo; a forked engine lived in `src/synthesis/effects_engine/`.
- **Options:** (a) delete; (b) rebuild as a CMake target that uses the main engine with no
  generators (natural once M1 lanes exist — "the FX rack as a plugin").
- **Recommendation:** delete in S3; recreate as (b) after M1 if wanted.
- **Decision:** deleted in S3 (forked engine and unity file removed; the plugin
  sources were never in the repository). Recreate later as option (b), an FX-rack plugin
  built on the main engine once M1 lanes exist, if wanted.

## D-005: Automation slots and macros

- **Revision (2026-11-21, user, D-014):** compatibility with existing DAW sessions is no
  longer required. From E5 the host sees **only** 128 automation slots, **16 macros** and
  a few globals (master volume, bypass, polyphony, pitch-bend range). The classic
  per-parameter host list goes away. The text below records the interim S9 state.

- **Status:** Decided (2026-11-21, S9). Taken while the user was away, as the
  non-breaking option; revisit if the user prefers slots only.
- **Context:** Dynamic parameters cannot be host parameters directly. Phase Plant uses 64
  slots + macros.
- **Proposal:** 128 automation slots, 16 macros (up from 4; convert old macros 1–4 to
  1–4), plus fixed globals (master volume, bypass, polyphony, pitch bend range…).
- **Implementation option:** a fixed slot layout is a natural fit for JUCE's
  `AudioProcessorValueTreeState` (stable parameter IDs, host automation, undo, state
  save/restore), replacing the hand-written `ValueBridge` for host-facing parameters.
  Internal module parameters stay in the engine's own registry.
- **Decision:**
  - **128 automation slots**, appended after the classic host parameters. A slot drives
    any control: right-click a control and choose "Assign to Automation Slot N" or "Clear
    Automation Slot N". The host shows the slot as "Slot N: <parameter>" (renamed through
    `updateHostDisplay`). An unassigned slot does nothing. Assignments are saved in the
    preset (`"automation_slots": { "3": "reverb_2_dry_wet" }`) and cleared when their
    control goes away.
  - **The classic per-parameter host list stays as it was** (same parameters, same
    order), so existing DAW sessions keep their automation (D-006). Parameters that
    Modulith adds (`version_added >= 0x010007`, e.g. `modulation_65_*`) are not host
    parameters; slots reach them.
  - **Macros stay at 4** for now. Raising them to 16 changes modulation sources and the
    UI, so it is deferred to the modulator work (S12).
  - Kept the hand-written `ValueBridge` (no `AudioProcessorValueTreeState`). Slot and
    classic bridges each hold an atomic pointer to an immutable binding, so hosts are
    safe on any thread.

## D-006: Backward-compatibility guarantees

- **Revision (2026-11-21, user, D-014):** compatibility with the upstream synth is
  dropped. From E5 Modulith loads only its own format-3 presets: no `.vital*` files, no
  upstream data folder, no format-1/2 presets, no migrations. An optional one-way
  importer may come later as a separate tool. The text below records the S8 state.

- **Status:** Decided (2026-11-21)
- **Decision:**
  - The proposal below is adopted. For legacy upstream files the choice is **available by
    default and clearly labelled**:
    - Open dialogs and every browser (presets, wavetables, LFOs, banks) accept `.vital`,
      `.vitaltable`, `.vitallfo` and `.vitalbank`.
    - The upstream default data folder is scanned read-only next to Modulith's own, with
      the same pack and `User/` layout, so an existing library appears without importing.
      That folder is `~/Music/Vital` on macOS, `Documents/Vital` on Windows, and
      `$XDG_DATA_HOME/vital` or `~/.local/share/vital` on Linux.
    - Legacy items show " (Legacy)" in the browsers and in the preset selector.
    - Modulith never writes legacy files. Saving over a legacy preset writes
      `<name>.modulith` into the Modulith user presets folder.
  - The upstream names appear only as file extensions and a folder name needed for
    interoperability, never as branding (D-003).
- **Proposal (adopted):**
  - All format-v1 Modulith presets load and render identically (golden-verified).
    **Hard guarantee.**
  - Legacy upstream preset files (`.vital`, `.vitalbank`, `.vitaltable`, `.vitallfo`):
    the JSON format is the same, but the file filters no longer include those
    extensions (renamed in D-003). Proposal: add an "Import legacy preset…" path that
    accepts them (interoperability, not branding). Decide before S8.
  - DAW sessions saved with the upstream synth: not supported (different plugin ID per
    D-003).
  - Sessions saved with Modulith before M2: state loads; host automation lanes for
    classic parameters are mapped to automation slots on a best-effort basis.
  - Presets saved in format v2 are not loadable by the upstream synth (acceptable).
- **Decision:** —

## D-007: SIMD strategy

- **Status:** Open (needs P0 benchmark data)
- **Options:** keep 4-wide `poly_float` and optimize layout/mono paths; or add 8-wide
  AVX2 with runtime dispatch on x86 (NEON stays 4-wide). See
  [06 §P4](06-performance-plan.md#p4--dsp-and-voice-optimization).
- **Decision:** —

## D-008: UI rendering backend

- **Status:** Open (not urgent)
- **Context:** OpenGL 3.2 is deprecated on macOS but still works.
- **Options:** stay on OpenGL; JUCE 8 software/native renderers for non-animated parts;
  Metal/Vulkan via a bgfx-style abstraction for the shader-heavy views.
- **Decision:** —

## D-009: Performance budgets

- **Status:** Decided (2026-11-21, from the S5/S7 measurements)
- **Context:** measured on an Apple M4 Max, the only reference machine so far. The plan
  wanted an M1 base as the slow reference; budgets keep about 2× headroom for that until an
  M1 baseline exists.
- **Decision:**

  | Metric | Measured (M4 Max) | Budget |
  |--------|-------------------|--------|
  | Init preset, 1 voice, 48 kHz / 128 | 14.2 µs/block (0.53% of real time) | no regression > 5% |
  | 32 voices, init patch | 126 µs/block (4.7%) | ≤ 10% of real time |
  | Classic stress patch (`benchmarks/patches/stress_classic`) worst block | 25.3% of block duration | < 50% |
  | Idle UI (window open, not playing) | 10.4% of a core (after frame pacing; was 36.3%) | < 12% now; < 5% by S14 (needs damage-based redraw) |
  | Animated UI (playing) | not yet measured; 60 fps cap | < 15% of a core |
  | Preset load, init-class presets | 3.3 ms | < 10 ms; any preset < 150 ms to audible |
  | Audio thread real-time safety | 0 RealtimeSanitizer violations (69 cases) | stays 0 (`ctest --preset rtsan -L realtime`) |
  | Benchmark gate | — | > 5% slowdown fails, for the heavy-patch and micro corpora |

- **Consequences:**
  - Changes that move these numbers record before/after with `scripts/bench.py` (see
    [profiling.md](profiling.md)).
  - The S14 stress patch (16 generators, 32 effects, …) replaces `stress_classic` once
    M3–M5 exist, keeping the < 50% worst-block budget.

## D-010: Product version vs preset format version

- **Status:** Decided (2026-11-21, S6/F3)
- **Context:** presets store `synth_version = ProjectInfo::versionString`, and
  `LoadSave::updateFromOldVersion` runs every migration whose threshold is above the
  stored version (`compareVersionStrings(version, "0.2.0") < 0`, …). If the product
  version dropped below the upstream `1.0.6` (e.g. to `0.1.0`), Modulith would re-run
  old migrations on its own presets and corrupt them.
- **Decision:** keep the CMake `project(VERSION)` at **1.0.6** until the preset format
  version is decoupled from the product version.
- **Resolution (S6/F3):** file formats no longer use the product version.
  - `PresetMigrations::kFormatVersion = "1.0.6"`, frozen, is what presets
    (`synth_version`), wavetables (`version`) and skins (`synth_version` as `0x10006`) are
    stamped with. Loading and the migrations compare against it.
  - The product version (`project(VERSION)`) is now free to follow its own scheme, e.g.
    `0.x` → `1.0` for the first Modulith release. It still drives the About box and the
    config's "was upgraded" check.
  - Preset v2 adds an explicit `"format": 2`
    ([04](04-modular-architecture.md#preset-format-v2)). Files without it are v1, judged
    by `synth_version`.

## D-011: Dependency management

- **Status:** Decided (2026-11-21)
- **Context:** we compared this build with a `cmake-init`/vcpkg-based JUCE plugin
  project. vcpkg gives a manifest and binary caching. But every contributor has to
  install it and set `VCPKG_ROOT`, its JUCE port lags releases (8.0.7 there vs 9.0.6
  here), and local JUCE fixes become impractical.
- **Decision:**
  - **JUCE:** git submodule pinned to a release tag (shallow clone). No package manager.
  - **Build-time and dev dependencies** (Catch2, Google Benchmark): `FetchContent` in
    `cmake/Dependencies.cmake`, pinned by commit hash, fetched only in developer mode.
    CI tools such as pluginval are downloaded by the workflow as pinned release
    binaries.
  - **Header libraries already in `third_party/`** (nlohmann/json, concurrentqueue,
    kissfft): keep vendored and record versions in `NOTICE`. Move them to FetchContent
    when they are next updated.
  - **No vcpkg/Conan for now.** Revisit if Modulith grows non-trivial compiled
    dependencies (e.g. a codec or CLAP helpers with their own dependencies).
- **Consequences:** a fresh clone builds with `git submodule update --init --depth 1`
  plus CMake and Ninja. CI caches the FetchContent download directory.

## D-012: Golden-audio baselines and comparison

- **Status:** Decided (2026-11-21)
- **Context:** [03](03-testing-strategy.md#comparison) proposed 32-bit float WAV baselines,
  a single tolerance (RMS diff < −100 dBFS), and Git LFS if the set grew large. Measured in
  S5 on the 66-case corpus:
  - Float WAV would be about 15 MB; 24-bit FLAC is 4.4 MB.
  - Two binaries from the same build are bit-exact.
  - Debug vs Release, and LTO on vs off, are never bit-exact. Debug drifts to −68 dBFS
    residual (64 dB below the signal) while every third-octave band stays within 0.1 dB.
    So one fixed RMS threshold is either too strict across builds or too loose within one.
- **Decision:**
  - **Format:** baselines are 24-bit FLAC stored at −18 dB, so engine output above 0 dBFS
    survives. The quantization floor is about −130 dBFS. A JSON sidecar records the FNV-1a
    hash of the float32 output, the build fingerprint, and render metadata. No Git LFS
    while the set stays under about 20 MB.
  - **Per platform:** `tests/golden/baseline/<os>-<arch>/`. A platform without baselines
    skips the golden tests; its baselines come from the CI `golden-renders-*` artifact.
  - **Comparison (auto mode):**
    - Same build fingerprint as the baseline (compiler and version, configuration, LTO,
      fast-math, flags hash): **bit-exact required**.
    - Different build: **tolerance**. The residual RMS must be at least 50 dB below the
      signal, and every third-octave band must be within 0.25 dB.
    - Calibration: the worst cross-build drift measured has 14 dB margin. Deliberate
      changes are all caught: ½ semitone cutoff, 1 cent tune, −0.1 dB level, 1 ms
      timing, +2% reverb decay. The closest is caught by 5 dB.
  - **Seeds:** each render resets `RandomGenerator::next_seed_` after creating the
    lazily-built oscillator random table, so renders are reproducible within and across
    processes.
- **Consequences:**
  - Pure refactors (S6) must stay bit-exact in the developer's own Release build.
  - Optimizations that reorder float math are checked with `--compare-mode tolerance`,
    then baselines are regenerated (`golden-update`) in a dedicated commit.
  - Toolchain upgrades switch the comparison to tolerance mode until baselines are
    regenerated.

## D-013: Preset save fixes found by the round-trip test

- **Status:** Decided (2026-11-21)
- **Context:** the S5 round-trip test (save → load → save must be lossless, and the
  reloaded preset must render identically) found two upstream bugs in how the sampler's
  sample is saved:
  - `Sample::stateToJson` read from the start of a buffer that begins with 4 samples of
    padding. Each save/load cycle shifted the sample 4 samples later and dropped its last
    4 samples.
  - `utils::floatToPcmData` truncated instead of rounding, so pcm → float → pcm moved
    some samples by one 16-bit step. The same function also writes embedded wavetable
    audio (then `load_save.cpp`, now `preset_migrations.cpp`; and `file_source.cpp`).
- **Decision:** fix both. Save from after the padding, and round to nearest.
- **Consequences:**
  - Loading is unchanged, so every existing preset loads and sounds exactly as before
    ([D-006](#d-006-backward-compatibility-guarantees)). Legacy headless renders are
    still byte-identical to the JUCE 6 build.
  - Presets re-saved by Modulith keep their sample exactly instead of degrading on each
    save. Their bytes differ from what the upstream synth would have written.

## D-014: Engine v2 rewrite

- **Status:** Decided (2026-11-21, user)
- **Context:** S8–S13 added dynamic modules beside the upstream fixed voice to keep every
  upstream preset identical. That left "classic" and "added" modules, fixed filter
  routing, a hard-wired amp envelope, FM limited to the first two oscillators, and edits
  that pause audio. The user's direction: build the Phase Plant model properly, rewrite
  anything in the old design that forces a workaround or costs efficiency, and do not
  keep compatibility with the upstream synth.
- **Decision:**
  - Build engine v2 as described in [07](07-engine-v2.md): a patch model compiled into an
    immutable program, one node per module instance, parameter slots with flat
    modulation loops, program exchange without pausing, node identity kept across edits.
  - Keep the upstream DSP kernels (oscillators, filters, effects, modulators, lookups,
    SIMD types). Profiling shows they do the real work efficiently; the graph glue
    around them (≈ 13 600 tiny processors on the stress patch) is what gets replaced.
  - Build v2 beside the current engine, switch the plugin at E5, then delete the old
    composition layer, parameter table, migrations and legacy loading.
- **Consequences:**
  - D-005 and D-006 are revised (see there).
  - The remaining items of S10–S13 move into stages E1–E7 of [07](07-engine-v2.md).
  - The golden suite is re-baselined on v2 at E4. Until E5 the old suite keeps guarding
    the shipping engine; v2 gets its own node-level goldens against the upstream kernels.

## D-015: Performance settings live in the patch

- **Status:** Decided (2026-11-22)
- **Context:** Upstream kept the tuning in the preset, MPE in the global configuration and
  MIDI learn mappings in the user's global settings file. Engine v2 has no global
  configuration file, and plugin state is the patch.
- **Decision:** the patch carries all three: `voice.tuning` (the `Tuning` state, or none
  for 12-TET), `voice.mpe`, and `midi_map` (a list of controller → `<module>.<param>`).
  A parameter has at most one controller; a controller may drive several parameters.
- **Consequences:**
  - A DAW session restores its tuning, MPE mode and controller mappings with the plugin
    state, and a preset can ship with its intended tuning.
  - Loading another preset replaces the mappings. A per-user default mapping can come
    later as an option of the preset browser.

## D-016: No internal threading or AVX2 for now

- **Status:** Revised (2026-11-22, user): voice threading is built (see the revision at the end); AVX2 stays deferred.
- **Context:** E7 listed lane threading and AVX2 dispatch. Measured on `stress_classic`
  (M4 Max, 390 µs per 128-sample block at 48 kHz, 14.6% of real time), the voice phase
  dominates and its cost is in the upstream kernels.
  - Lanes (post phase) are a minority of the cost, so threading them alone gains little.
  - Voice clones share their nodes' input and output buffers (pairs run one after
    another), so threading voices needs per-thread buffer sets and accumulators: a deep
    change to the runtime, with real-time scheduling risks inside hosts that already
    spread tracks across cores.
  - The development and target machines are arm64, where NEON is 128 bits wide, the
    width `poly_float` already uses. AVX2 would only help x86, and needs an 8-lane
    `poly_float` that every kernel's lane logic (stereo pairs, voice swaps, masks)
    assumes is 4 lanes.
- **Decision:** keep processing on the host's audio thread with 4-lane SIMD. Spend E7
  effort on not running work nobody hears (inactive nodes) and on the glue.
- **Consequences:**
  - Revisit voice threading if a profile of real patches shows one instance needing
    more than a core, with per-thread buffers designed in.
  - Revisit AVX2 when x86 builds are a release target (S15).
- **Revision (2026-11-22, user):** the user asked for voice threading, so it was built:
  - Four voice contexts, fixed for every machine; pair p runs in context p % 4. Poly nodes
    get a twin per extra context (own kernels and buffers, shared module data, parameter
    values followed from the node).
  - Poly sends accumulate per pair and are summed in voice order: output is bit-identical
    with any number of threads.
  - Real-time worker threads (`VoiceWorkerPool`) wait on an atomic, take jobs through a
    lock-free ticket and join the host's audio workgroup. The pass goes parallel only when
    it costs more than 20 µs per block.
  - `stress_classic` 389 → 184 µs per block; `poly_32_voices` 57 → 18; light patches
    unchanged; one thread forced costs 2–4%.

## D-017: Importing upstream presets

- **Status:** Decided (2026-11-22, user)
- **Context:** Users moving from the upstream synth have libraries of `.vital` presets
  (their own, factory content and purchased packs). Format 3 does not load them
  (D-006 revised), and Modulith must not ship upstream factory presets.
- **Decision:** a converter (`src/engine/patch/vital_import.*`), run on the user's machine
  from their own files: the browser's "Import .vital..." (into the library's `Imported`
  folder, keeping subfolders) and `modulith-headless --import-vital`. Nothing upstream is
  bundled; converted files stay in the user's library.
- **Consequences:**
  - The mapping is documented in `vital_import.h`. Parameters carry over by name, since
    node schemas copy the upstream table.
  - Approximations: the upstream amplitude stage (squared envelope, velocity tracking)
    becomes Envelope 1 on each chain's output; serial filters use a copy of the second
    filter for sources sent to it alone.
  - Sources set to both filters run once: a "Both Filters" chain with no output feeds both
    filter chains through chain inputs (first conversions duplicated the source, which
    doubled the cost of heavy oscillators: "Ah Eh Ee Oh" 148 -> 98 us per block).
  - Converted files carry an `imported` marker with the importer version. A new import
    refreshes files an older importer wrote that nobody has saved since; "Replace All"
    overwrites everything.
  - All 75 presets in the developer's local library convert and play (checked with
    `--check`, which plays a chord through each).

