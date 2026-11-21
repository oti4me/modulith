# Profiling and performance tools

How to measure Modulith's performance. Budgets are in
[D-009](decisions.md#d-009-performance-budgets); the plan is
[06-performance-plan.md](06-performance-plan.md).

## Benchmarks (regression tracking)

```bash
cmake --build --preset release
python3 scripts/bench.py run                  # heavy patches + golden cases -> build/bench/latest.json
python3 scripts/bench.py micro                # Google Benchmark DSP micro-benchmarks -> build/bench/micro.json
python3 scripts/bench.py compare benchmarks/baseline/<machine>.json build/bench/latest.json
python3 scripts/bench.py compare benchmarks/baseline/<machine>-micro.json build/bench/micro.json --gate micro
```

- **Gating:** `compare` fails on more than a 5% slowdown in a gated corpus (by default the
  heavy patches). Single-module golden cases are reported only, because they repeat to
  about ±6%.
- **Baselines:** record one with `--save-baseline`. Machine ids come from OS, architecture
  and CPU model.
- **Timing a single spec:** `modulith-headless --spec <case.json> --bench N` reports µs per
  host block (mean, best run, p50, p99, max), CPU % of real time and the worst block.

## Where the time goes

### Per-processor time

```bash
cmake --preset relwithdebinfo -B build/profile -DMODULITH_PROFILE=ON
cmake --build build/profile --target modulith_headless
build/profile/src/modulith_headless_artefacts/RelWithDebInfo/modulith-headless \
    --spec benchmarks/patches/stress_classic.json --profile
```

- **What it measures:** the processor graph times every `process()` call it makes into the
  processor. The report lists inclusive time per processor type, as a percentage of real
  time.
- **Inclusive means overlapping:** a module that runs its own children
  (`getLocalProcessor(x)->process()`, as `ProducersModule` and `FiltersModule` do) includes
  them in its own time, so rows overlap. The engine and voice handler contain almost
  everything.
- **Overhead:** the timing adds a clock read around each call, so use the numbers for
  relative comparisons.
- **Threads:** the counters are plain integers read after the render, which is
  single-threaded. Per-module CPU meters in the UI (M6) will need atomics.

### Tracy

```bash
cmake --preset relwithdebinfo -B build/tracy -DMODULITH_TRACY=ON   # fetches Tracy v0.13.1
cmake --build build/tracy
```

- **Running it:** start the Tracy profiler GUI (same version), then the plugin, standalone
  or headless binary from that build.
- **What you see:** each host audio block is a frame (`processHostBlock`), with zones for
  `SoundEngine::process`, `VoiceHandler::process` and `ReorderableEffectChain::process`.
- **Adding zones:** use `MODULITH_PROFILE_SCOPE("name")` (`src/dsp/framework/profiling.h`)
  anywhere. It is a no-op in normal builds.
- **Networking:** the Tracy client listens on a local port while running. It is a
  developer build only and never in a release.

### System profilers

- **macOS:** Instruments → Time Profiler on the `relwithdebinfo` standalone app or a DAW
  hosting the plugin. Use the Metal/OpenGL System Trace for UI frames.
- **Linux:** `perf record -g` on the `relwithdebinfo` build, then `perf report`.

## Real-time safety

```bash
cmake --preset rtsan            # needs LLVM clang 20+ first on PATH (e.g. Homebrew llvm)
cmake --build --preset rtsan --target modulith_headless
ctest --preset rtsan -L realtime
```

- Every golden case runs through `SynthBase::processHostBlock` (the plugin's audio path)
  with its events as host MIDI.
- Any allocation, lock or blocking call after the one-second settling pre-roll aborts with
  a stack trace.
- `RTSAN_OPTIONS=halt_on_error=false` lists every violation instead of stopping at the
  first.
- See [threading.md](threading.md) for the rules.

## Preset load time

`modulith-headless --spec <case.json> --bench-load N` prints the median time of each load
phase: parse, migrate, controls, modulations, sample, wavetables, LFO shapes, oversampling.

## UI

- **Rendering:** `MODULITH_UI_SNAPSHOT=<file.png>` (optionally `MODULITH_UI_SNAPSHOT_TAB=0..3`)
  makes the editor write a rendered frame, read back from OpenGL, plus a JSON file of its
  scaling state. This needs no screen-recording permission.
- **Idle CPU:** launch the standalone, wait 6 s, then average `ps -o %cpu= -p <pid>` over
  10 one-second samples. That is how the 36.3% → 10.4% frame-pacing result in
  06 §P2 as built was measured.
