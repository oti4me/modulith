# Decisions

Open decisions and the decision log. When a decision is made, change **Status** to
`Decided (YYYY-MM-DD)`, fill in **Decision** and **Consequences**, and update the docs
that link here.

| ID | Topic | Needed by | Status |
|----|-------|-----------|--------|
| [D-001](#d-001-juce-version) | JUCE version | S2 | Open |
| [D-002](#d-002-plugin-formats) | Plugin formats | S2 | Open |
| [D-003](#d-003-product-name-and-plugin-identifiers) | Product name and plugin identifiers | S0 | Decided (2026-11-21) |
| [D-004](#d-004-effects-plugin-modulithfx) | Effects plugin (ModulithFX) | S3 | Open |
| [D-005](#d-005-automation-slots-and-macros) | Automation slots and macros | S9 | Open |
| [D-006](#d-006-backward-compatibility-guarantees) | Backward-compatibility guarantees | S8 | Open |
| [D-007](#d-007-simd-strategy) | SIMD strategy | S14 | Open (needs P0 data) |
| [D-008](#d-008-ui-rendering-backend) | UI rendering backend | Later | Open |
| [D-009](#d-009-performance-budgets) | Performance budgets | S7 | Open (needs P0 data) |

---

## D-001: JUCE version

- **Status:** Open
- **Context:** Vendored JUCE is 6.0.5 (2020), C++14, likely broken on current macOS SDKs.
  The codebase is GPLv3.
- **Options:**
  - **JUCE 8 (latest 8.x)**: best current-SDK support, newest features (VST3 updates,
    font/text rework, Direct2D on Windows, accessibility). Licensed **AGPLv3** or
    commercial. AGPLv3 can be combined with GPLv3 code (GPLv3 §13), but the combined
    plugin is then distributed under AGPL terms. The network clause has no practical
    effect on a desktop plugin.
  - **JUCE 7 (latest 7.0.x)**: **GPLv3**, matches the codebase's license exactly; older, fewer fixes.
- **Recommendation:** JUCE 8, migrating via 7.0.x as an intermediate step.
- **Decision:** —
- **Consequences:** —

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

- **Status:** Open
- **Context:** Makefile and `src/unity_build/effects.cpp` reference ModulithFX sources that
  are not in the repo; a forked engine lives in `src/synthesis/effects_engine/`.
- **Options:** (a) delete; (b) rebuild as a CMake target that uses the main engine with no
  generators (natural once M1 lanes exist — "the FX rack as a plugin").
- **Recommendation:** delete in S3; recreate as (b) after M1 if wanted.
- **Decision:** —

## D-005: Automation slots and macros

- **Status:** Open
- **Context:** Dynamic parameters cannot be host parameters directly. Phase Plant uses 64
  slots + macros.
- **Proposal:** 128 automation slots, 16 macros (up from 4; convert old macros 1–4 to
  1–4), plus fixed globals (master volume, bypass, polyphony, pitch bend range…).
- **Decision:** —

## D-006: Backward-compatibility guarantees

- **Status:** Open
- **Proposal:**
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

- **Status:** Open (needs P0 baseline)
- **Proposal:** targets in [06 §Budgets](06-performance-plan.md#budgets-and-targets).
- **Decision:** —
