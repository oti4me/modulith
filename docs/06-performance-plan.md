# 06 — Performance plan

Covers measurement, real-time safety, DSP/voice optimization, UI rendering, memory,
and build/toolchain tuning. The modular design ([04](04-modular-architecture.md)) makes
performance a feature: "as many modules as your system can carry" only means something if
each module is cheap and its cost is visible.

## Stage mapping

| Phase | Stage ([roadmap](00-roadmap.md)) | When |
|-------|-------|------|
| P0 Measurement + baseline | S5 | Before any optimization |
| P1 Real-time safety | S7 | Before modular work changes the graph |
| P2 Quick wins | S7 | |
| P3 Preset load and state | S7 | |
| P4 DSP and voice optimization | S14 (hot-spot fixes can land any time with numbers) | |
| P5 UI rendering | S7 (frame cap) + S14 (virtualization) | |
| P6 Build and toolchain | S4 (flags parity) + S7 (LTO) + S14 (PGO, dispatch) | |
| P7 Scaling for modular | S10–S14 | Alongside generators/lanes |

## Principles

1. **No optimization without a number.** Every perf PR includes before/after from the
   benchmark harness on the reference machine(s).
2. **Worst case beats average.** Audio fails on the slowest block, not the mean. Track
   p99 and max block time, not just average CPU.
3. **Sound must not change** unless intended: golden suite must pass (tolerance mode
   allowed for float-reordering optimizations; see [03](03-testing-strategy.md#comparison)).
4. **Real-time rules on the audio thread:** no allocation, no locks that the UI can hold,
   no syscalls/file I/O, no unbounded loops, no `std::string`/`std::map` lookups in
   steady state.

## Budgets and targets

**Decided in [D-009](decisions.md#d-009-performance-budgets)** (2026-11-21) from the
measured baseline. The table below is the original proposal, kept for reference.

| Metric | Target |
|--------|--------|
| Idle UI CPU (window open, not playing, no animation) | < 2% of one core |
| Animated UI CPU (playing, meters/visualizers running) | < 10% of one core, vsynced |
| Init preset, 1 voice, 48 kHz / 128 block | ≤ baseline − 0% (no regression) |
| Stress patch* worst-case block time | < 50% of block duration on reference machine |
| Preset load | no audio dropout; < 150 ms to audible (wavetable generation async) |
| Benchmark regression gate | fail CI on > 5% regression of any tracked benchmark |
| Memory per added generator (32 voices) | measured and documented in M3; target set then |

\* Stress patch, defined in `benchmarks/patches/stress.modulith` once M3–M5 exist:
16 generators, 32 effects across 4 lanes, 32 modulators, 32 voices, unison 4. Before
then, use the heaviest classic presets.

Reference machines: Apple Silicon (M1 base — the slowest common Mac), one x86_64
Windows machine (AVX2-capable), CI runners for trends only (noisy).

---

## P0 — Measurement infrastructure and baseline

1. **Headless benchmark mode** (`modulith_headless --bench`): render a preset with a MIDI
   script N times; report µs/block mean, p50, p99, max; CPU % of real time.
2. **Benchmark corpus** in `benchmarks/patches/`: init preset, each oscillator mode at
   high unison, each filter model, each effect alone, heaviest classic presets, full poly
   chord (32 voices), oversampling 1×/2×/4×/8×.
3. **Micro-benchmarks** (Google Benchmark) on `modulith_dsp`: `SynthOscillator` per mode,
   each filter, each effect `process(128)`, `poly_float` utils, lookup tables, FFT.
4. **Per-module profiling:** `MODULITH_PROFILE_SCOPE(name)` macro compiled into
   `relwithdebinfo-profile` builds around each `SynthModule::process` → accumulates
   per-module time per block (lock-free counters read by the UI). This is the data source
   for the per-module CPU meters in M6.
5. **Tracing:** [Tracy](https://github.com/wolfpld/tracy) integration behind a CMake
   option for frame-level audio + UI timelines; Instruments (Time Profiler, Metal/GL
   System Trace) and `perf` documented in `docs/profiling.md`.
6. **Baseline committed** to `benchmarks/baseline/<machine>.json`; nightly CI compares.

**Exit:** baseline exists for all corpus items on the reference machine; nightly
regression check running.

### P0 as built (S5, 2026-11-21)

- **Done:**
  - `modulith-headless --spec <case> --bench N` times N renders after one warm-up.
    - It reports µs per host block: mean, best-run mean, p50, p99, max.
    - It also reports CPU % of real time, worst block as % of the block's duration, and
      the build fingerprint.
  - Corpus:
    - [`benchmarks/patches/`](../benchmarks/patches/): 15 heavy patches at 48 kHz / 128.
      They cover init 1 voice, 32 voices, 3 osc × 16 unison, spectral, FM, dual and
      formant/comb filters, all effects, sampler, oversampling 1/2/4/8×, dense
      modulation, and a stress patch.
    - The 66 golden cases (one module each).
  - [`scripts/bench.py`](../scripts/bench.py) has two commands:
    - `run --save-baseline` writes `benchmarks/baseline/<machine>.json`. The machine id
      is OS, architecture and CPU model, never the host name.
    - `compare` gates on a > 5% slowdown in `best_mean_us`, for the patch corpus only.
      Golden-case timings repeat only to about ±6% (15 µs blocks, 0.5 s renders), so
      they are reported, not gated. Patches repeat within 3%.
  - **Per-module cost:** `module_cost_pct` is each golden case's CPU % minus the init
    case's. It approximates per-module cost until the in-engine counters (item 4) exist.
  - Baseline committed: `benchmarks/baseline/darwin-arm64-apple-m4-max.json`.
    - Init, 1 voice, 48 kHz: 14.2 µs per 128-sample block (0.5% of real time).
    - `stress_classic`: 417 µs per block (15.6% of real time).
  - The nightly workflow uploads a macOS benchmark JSON for trends only.
- **Micro-benchmarks (item 3, done after S6):** `modulith_dsp_benchmarks` uses Google
  Benchmark v1.9.5 and links only `modulith_dsp`.
  - It covers every filter (cutoff MIDI 60, resonance 0.5), every effect processor, the
    FFT round trip, `futils` sin1/exp2/log2/tanh, and `SoundEngine` with 1, 8 and 32
    sampler voices.
  - `scripts/bench.py micro [--save-baseline]` records the median of five repetitions;
    the baseline is `benchmarks/baseline/darwin-arm64-apple-m4-max-micro.json`.
  - Back-to-back runs agree within 1.5%, so `compare --gate micro` is usable.
  - The CTest test `dsp_benchmarks_smoke` (label `bench`) runs each benchmark briefly.
- **Items 4–5 (done in S7):**
  - `MODULITH_PROFILE=ON` gives per-processor timing and `modulith-headless --profile`
    reports it.
  - `MODULITH_TRACY=ON` adds Tracy zones and a frame per host block.
  - Instruments/perf are documented in [profiling.md](profiling.md).
- **Not yet:**
  - A Windows/x86_64 reference baseline.

---

## P1 — Real-time safety

Known issues from the audit ([01 §6](01-current-state.md#6-threading-and-real-time-safety-observed)):

1. **UI thread takes the audio lock** —
   [`synth_section.cpp:636-642`](../src/ui/editor_sections/synth_section.cpp)
   enters `getCriticalSection()`. Replace with a message to the audio thread via the
   existing concurrent queues.
2. **State save takes the audio lock** — `PresetSerializer::stateToJson(this, getCriticalSection())`.
   Instead, keep a message-thread-owned mirror of all control values (already largely
   exists: GUI-side `controls_` values are updated via `ValueChangedCallback`) and
   serialize from that snapshot; wavetable/LFO state is already message-thread owned.
3. **Preset load pauses audio** (`pauseProcessing(true)` in `loadFromJson`,
   `loadInitPreset`, `setStateInformation`). Target: parse + build new state off the audio
   thread, then apply as a batch of control changes through the queue at a block
   boundary (with a short fade-out/in). Structural changes (M-phases) use the engine-edit
   mechanism from [04](04-modular-architecture.md#engine-audio-thread).
4. **Denormals:** add `juce::ScopedNoDenormals` at the top of `processBlock` (FTZ/DAZ on
   x86, FZ on ARM). Note `-ffast-math` does *not* reliably set FTZ on macOS/Clang.
   Benchmark reverb/delay tails and filter decays before/after.
5. **No string lookups on the audio thread:** audit `control_map` (`std::map<std::string,…>`)
   and modulation lookups used during `process`; resolve to pointers at graph-build time.
6. **Allocation audit:** run RealtimeSanitizer (`-fsanitize=realtime`, Clang 20+) or a
   custom `operator new` hook that asserts on the audio thread in debug builds. Fix every
   hit: `ensureBufferSize` growth, `std::vector` growth in voice/modulation paths,
   `CircularQueue` resizes.
7. **Thread priorities:** standalone audio thread priority; join the host audio workgroup
   on macOS when worker threads are introduced (P7).

**Exit:** RTSan/alloc-hook clean during a 60 s scripted session with preset changes, mod
edits and UI interaction; no audio-lock use outside the audio callback.

### P1 as built (S7, 2026-11-21)

- **RealtimeSanitizer is wired in.**
  - The `rtsan` preset needs LLVM clang 20+.
  - `modulith-headless --rt-check` drives a render spec through
    `SynthBase::processHostBlock()`, the exact plugin/standalone audio path, which the
    plugin and the standalone now share, with its events as host MIDI.
  - CTest label `realtime` covers every golden case (69).
  - **Result:** zero violations from the first note on.
- **Violations it found, all fixed:**
  - `MidiKeyboardState::processNextMidiBuffer` locked the keyboard state every block. It
    is replaced by lock-free `SpscQueue`s both ways (UI notes in, host notes out for the
    display).
  - Every MIDI mod-wheel, pitch-bend and MIDI-learn event, and every host automation
    change, heap-allocated a `CallbackMessage` for the GUI. These are now per-control
    atomics drained by a message-thread timer.
  - Three function-local `static` constants (`TempoChooser`, `StereoEncoder`, squeeze
    distortion) took the C++ static-init guard mutex on first use. They are now
    namespace-scope constants; a plain local changed fast-math codegen, and the golden
    suite caught it.
  - The standalone app built a new `MidiBuffer` every callback. It is now reused.
- **Items 1 and 2 (UI thread / state save take the audio lock):**
  - `SynthSection::lockCriticalSection()` had no callers. Removed.
  - `PresetSerializer::stateToJson` never used the lock it was handed. The parameter is
    removed.
- **Items 3 and 4:**
  - Preset load and oversampling changes still pause audio, by design, until M6.
  - Denormals were already handled: `SoundEngine::process` sets FTZ/DAZ every block via
    `utils::disableDenormals()`.
- **Item 5 (no string lookups on the audio thread):** steady state has none; the RT check
  enforces allocation-freedom, and `std::map` lookups with existing keys allocate nothing.
- **Not done:** the 60 s interactive session (UI interaction and preset changes) needs a
  person at the GUI, and item 7 (thread priorities / audio workgroups).

---

## P2 — Quick wins

1. **UI frame rate:** [`full_interface.cpp:231-246`](../src/ui/editor_sections/full_interface.cpp)
   uses `setContinuousRepainting(true)` + `setSwapInterval(0)` (vsync off). Turn vsync on
   (`setSwapInterval(1)`), cap at display refresh (or a user setting: 30/60/120),
   stop continuous repaint when nothing animates, when the window is occluded/minimized,
   or when the plugin editor is closed.
2. **Silence detection / tail-off:** bypass processing of effects whose input and output
   have been below −120 dBFS for longer than their tail (reverb/delay compute tail from
   params). Same for voices: release voices whose output is silent (already partly done
   via voice killer) and modules whose inputs are silent.
3. **Disabled modules:** verify `enable(false)` really removes all per-block cost
   (including control-rate smoothing and modulation readouts).
4. **Modulation readouts/status outputs:** `createStatusOutput` values feed UI meters; only
   update them when the editor is open.
5. **Parameter smoothing:** check smoothing is skipped when values are static.
6. **Oversampling:** default to the lowest setting that keeps factory presets identical;
   expose per-module oversampling later (P4).

---

### P2 as built (S7, 2026-11-21)

- **1. UI frame pacing (done).** JUCE's continuous repainting followed the display refresh
  (120 fps on ProMotion) whether or not anything changed. A 60 Hz timer now requests
  frames:
  - 60 fps while the user interacts (mouse or key within 1 s, GUI notifications) or
    voices sound;
  - 15 fps otherwise;
  - none while hidden.
  - Vsync is on (`setSwapInterval(1)`).
  - **Idle standalone window: 36.3% → 10.4% of a core** (M4 Max, 10 one-second samples
    after 6 s). The rendered frame is pixel-identical. Playing halves the frame rate
    (120 → 60 fps).
- **3. Disabled modules (verified, no change needed):** `ProcessorRouter::process` skips
  processors with `enabled() == false`. A disabled module's smoothing and readouts are its
  own processors, so they are skipped too.
- **5. Static parameter smoothing (verified, no change needed):** audio-rate `SmoothValue`
  disables itself once settled and re-enables on `set()`. The control-rate version
  computes one value per block.
- **Deferred, because each changes rendered audio or needs a decision:**
  - **2. Silence detection.** A generic "input and output silent" bypass would cut delay
    echoes that arrive after a silent block. It needs per-effect tail lengths: delay
    buffer content, reverb decay. Golden baselines would be regenerated.
  - **4. Status outputs only with the editor open.**
  - **6. Oversampling default.** Stays 2× (the upstream "recommended" setting): changing
    it changes the init sound, and there is no Modulith factory content yet to check
    against.

## P3 — Preset load and state

1. Measure load time per preset (parse, control apply, wavetable regeneration, LFO shape
   rebuild, UI refresh).
2. **Async wavetable generation:** `WavetableCreator::render` on a background thread;
   swap the finished table in atomically; keep the previous table playing meanwhile.
3. **UI refresh:** batch `setAllValues` / `updateFullGui` instead of per-control repaints.
4. **Preset browser:** index preset metadata once (cache file) instead of parsing every
   preset JSON on open; lazy thumbnails.
5. **JSON:** nlohmann/json is fine for load sizes here; only revisit (simdjson/glaze) if
   measurements show it matters.

### P3 as built (S7, 2026-11-21)

- **1. Measured.** `modulith-headless --spec <case> --bench-load N` times each phase of
  `PresetSerializer::jsonToState` (median of N). Init-based presets, M4 Max, 20 runs:

  | Phase | ms |
  |-------|----|
  | parse | 0.45 |
  | migrate | 0.13 |
  | controls | 0.13 |
  | modulations | 0.15 |
  | sample (decode + band-limited buffers) | 2.1 |
  | wavetables (init table) | 0.25 |
  | LFO shapes | 0.04 |
  | **total** | **3.3** |

  That is far inside the 150 ms "time to audible" budget.
- **Deferred:**
  - **2. Async wavetable generation:** worth doing only for presets with heavy (imported,
    many-frame) wavetables. None exist to measure yet; revisit with the first factory
    content (S15).
  - **3. UI refresh batching:** not yet measured; needs a GUI timing harness.
  - **4. Preset browser cache:** the browser reads only each file's header for
    author/style (`getAuthorFromFile`), so it stays cheap until libraries are measured
    large.

---

## P4 — DSP and voice optimization

Do these in order of measured cost (P0 tells us which matter).

### Oscillators (likely the biggest cost)
- Profile `SynthOscillator` per mode: wavetable read + interpolation, spectral morph
  (FFT per frame), unison (up to 16 voices per note).
- Cache spectral-morph results when morph params are static across blocks.
- Unison: process unison voices in SIMD lanes more aggressively; skip phase
  randomization work when unchanged.
- Evaluate replacing **kissfft** with platform FFTs (Accelerate/vDSP on Apple, PFFFT or
  pocketfft elsewhere) behind an interface; benchmark both.

### SIMD width
- `poly_float` is 4-wide (SSE2/NEON) = 2 voices × stereo. AVX2 is blocked by a
  `static_assert` in [`poly_values.h`](../src/dsp/framework/poly_values.h).
- Option A: 8-wide AVX2 `poly_float` (4 voices per vector) with **runtime dispatch**
  (build DSP kernels twice, pick at startup) — big win for voice-heavy patches on x86.
  Large change: voice packing/`swapVoices`/masks assume 4 lanes.
- Option B: keep 4-wide, optimize memory layout and mono paths (mono effects currently use
  2 of 4 lanes — pack L/R + mid/side or process two mono chains per vector).
- Decision after P0 data: [D-007](decisions.md#d-007-simd-strategy).

### Voices and modulation
- Skip inactive voice pairs entirely (check `active_mask` early).
- Control-rate vs audio-rate: many modulations can run at control rate; make audio-rate
  opt-in per connection or per destination where it audibly matters.
- Modulation bank: process only enabled connections (already tracked via
  `enabled_modulation_processors_`); keep it O(active) as the bank grows in M2.
- Smarter voice stealing that prefers quietest voices (CPU and sound benefit).

### Filters and effects
- Per-module oversampling instead of global (only distortion/filters that alias need it).
- Check per-sample coefficient recomputation (SVF/ladder) — compute at control rate and
  interpolate where possible.
- Reverb/delay memory access patterns (cache misses on long buffers).

### Math
- Audit `-ffast-math` reliance: it breaks NaN/Inf checks (`utils::isFinite` asserts become
  meaningless). Prefer targeted flags (`-fno-math-errno -fno-trapping-math
  -ffp-contract=fast`) plus explicit fast approximations where intended; validate with
  golden suite.
- Lookup tables (`lookup_table.h`): verify sizes fit L1/L2; share across voice clones.

---

## P5 — UI rendering

1. **Frame cap and vsync** (P2.1).
2. **Draw-call reduction:** count GL draw calls per frame (Instruments / RenderDoc on
   Linux); batch quads per component type; texture atlas for icons/text images.
3. **Render only what is visible:** components in hidden tabs or scrolled-out panels skip
   `renderOpenGlComponents`. Essential once modular UIs hold dozens of panels.
4. **Panel virtualization:** for long generator/effect lists, create GL resources only for
   panels near the viewport; destroy when far away.
5. **Visualizers** (oscilloscope, spectrogram, wavetable 3D view, EQ response): lower update
   rate (30 Hz) and compute FFTs off the GL thread.
6. **Long term:** OpenGL is deprecated on macOS. Track options (JUCE software/Direct2D/
   CoreGraphics renderers in JUCE 8, or a Metal/Vulkan backend such as a bgfx-based
   renderer). Decision: [D-008](decisions.md#d-008-ui-rendering-backend). Not needed
   until OpenGL breaks.

---

## P6 — Build and toolchain optimization

1. **Flags parity** with Projucer in S1, then:
2. **LTO** (`CMAKE_INTERPROCEDURAL_OPTIMIZATION ON`) for release on all platforms.
3. **-O3** for `modulith_dsp`, `-O2` for UI (smaller binary, faster builds).
4. **Architecture tuning:** `-mcpu=apple-m1` baseline for arm64 macOS builds; x86_64
   baseline SSE2 (or SSE4.1) with AVX2 kernels via runtime dispatch (P4); never compile
   the whole binary with `-mavx2` (crashes on older CPUs).
5. **PGO:** profile-guided optimization using the benchmark corpus as the training run
   (Clang `-fprofile-generate/-fprofile-use`, MSVC PGO). Measure; keep only if > ~5%.
6. **Fast-math audit** (P4 Math).
7. **Build times** (developer performance): PCH, ccache, unity build in CI, header
   hygiene (F4). Track clean and incremental build time in CI.

---

## P7 — Scaling for modular

1. **Per-module CPU meters** (data from P0.4) shown in the UI (M6).
2. **Share read-only data across voice clones:** wavetable frames, lookup tables, filter
   coefficient tables. Only per-voice state is cloned. Measure memory per generator.
3. **Lazy voice cloning:** clone a new module into voices as they become active rather
   than all 33 at once, if memory becomes a problem.
4. **Multithreading (careful; opt-in):**
   - **Lanes in parallel:** independent mono lanes can run on worker threads, joined
     before master. Only worthwhile with several heavy lanes.
   - **Voices in parallel:** split active voices across workers for large poly patches.
   - Use a fixed real-time worker pool created at prepare time, wait-free job handoff,
     join the host audio workgroup on macOS (JUCE 7+), fall back to single thread when
     the host block is small or CPU count is low. Many hosts already parallelize across
     tracks; default off and measure.
5. **Module culling:** modules whose output feeds nothing audible (muted lane, zero mix,
   unused modulator) are skipped.
6. **Soft caps** per category (preferences) to prevent runaway memory/CPU.

**Exit (S14):** stress patch within budget on reference machines; per-module meters
shipped; memory per module documented.
