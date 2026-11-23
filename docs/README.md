# Project docs

Planning and architecture docs for turning Modulith into a modern, fully modular
synthesizer.

> Modulith is GPLv3 and derived from upstream GPLv3 code. Distributed builds must not
> use upstream trademarks or contact upstream web services. See [`NOTICE`](../NOTICE)
> and [D-003](decisions.md#d-003-product-name-and-plugin-identifiers).
>
> "Upstream" in these docs means the original codebase Modulith was forked from
> (v1.0.6 source).

## Reading order

| # | Doc | What it covers |
|---|-----|----------------|
| 00 | [Roadmap](00-roadmap.md) | **Start here.** Every stage in order, with entry/exit criteria and status. |
| 01 | [Current state](01-current-state.md) | Audit of the codebase as forked: build, deps, code structure, hard-coded limits, perf hot spots. |
| 02 | [Modernization plan](02-modernization-plan.md) | CMake, JUCE upgrade, dead-weight removal, tooling, CI, code refactors. |
| 03 | [Testing strategy](03-testing-strategy.md) | Unit tests, golden-audio regression, pluginval, benchmarks, sanitizers. |
| 04 | [Modular architecture](04-modular-architecture.md) | Target design: module registry, instance IDs, patch graph, lanes, automation slots, preset v2. |
| 05 | [Modular roadmap](05-modular-roadmap.md) | Phased migration from fixed slots to dynamic modules (FX → generators → filters/lanes → modulators). |
| 07 | [Engine v2](07-engine-v2.md) | **Current plan.** Phase Plant model: audit of what is kept/rewritten, runtime design, preset v3, stages E1–E7. Supersedes 04/05 for remaining work. |
| 08 | [Signal flow](08-signal-flow.md) | Diagrams of the audio path (note, generator, lanes, master) and of modulation, as the engine builds them. |
| 06 | [Performance plan](06-performance-plan.md) | Measurement, DSP/voice/SIMD optimization, real-time safety, UI rendering, memory, build flags. |
| — | [JUCE upgrade assessment](juce-upgrade.md) | Trial build against JUCE 9.0.6: breaks, patch-by-patch plan, estimate. |
| — | [JUCE patches](juce-patches.md) | What is patched in the vendored JUCE and why. |
| — | [Decisions](decisions.md) | Open decisions and the decision log (ADR-style). |

## Conventions

- **Stages** are numbered globally in the roadmap (`S0`, `S1`, …). Each plan doc maps its
  phases onto those stage IDs so status lives in one place.
- Each stage has **exit criteria**. A stage is not done until they are met and checked in
  the roadmap.
- File references are relative links from this folder, e.g.
  [`synth_constants.h`](../src/dsp/parameters/synth_constants.h). Line numbers reflect the code
  at the time of writing and will drift.
- When a decision is made, record it in [decisions.md](decisions.md) and link it from the
  doc that depended on it.
- Keep docs up to date in the same PR as the code change that makes them stale.
