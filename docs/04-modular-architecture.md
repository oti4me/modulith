# 04 — Modular architecture (target design)

Goal: turn the fixed-slot synth into a Phase Plant–style modular one. Add as many
oscillators, samplers, filters, effects and modulators as the machine can run, including
several of the same type, and route them freely.

Migration steps are in [05-modular-roadmap.md](05-modular-roadmap.md). The current fixed
design is described in [01 §5](01-current-state.md#5-architecture-fixed-slots-everywhere).

## Reference points

| | Modulith (today) | Serum 2 | Phase Plant | **Target** |
|---|---|---|---|---|
| Oscillators | 3 + sampler, fixed | 3 main + sub + noise, fixed | Unlimited generators | Unlimited generators |
| Filters | 2 fixed + Filter FX | Fixed | Modules anywhere | Modules: per-generator inserts and in lanes |
| Effects | 9 fixed, one each, on/off + reorder | 13 effects + 3 splitters added on demand, duplicates allowed, 2 FX buses | Snapins in 3 lanes, unlimited, duplicates | Unlimited, duplicates, N lanes |
| Modulators | 8 LFO, 6 env, 4 random, 4 macros | Fixed | Unlimited | Unlimited (macros fixed) |
| Mod routings | 64 fixed | Fixed | Unlimited | Unlimited (growable) |
| DAW automation | Every param, fixed list | Fixed list | 64 assignable slots + macros | Fixed pool of assignable slots + macros |

Sources: [Serum 2 What's New](https://static.xferrecords.com/Serum%202%20What's%20New.pdf),
[Phase Plant docs](https://kilohearts.com/docs/phase_plant).

## Core concepts

### Module type
A static description registered once at startup:

```cpp
struct ModuleType {
  std::string_view id;                 // "fx.reverb", "gen.wavetable", "mod.lfo"
  std::string_view display_name;
  ModuleCategory category;             // Generator, Filter, Effect, Modulator, Utility
  Polyphony polyphony;                 // Poly (per voice), Mono (post voice-sum), Either
  std::span<const ValueDetails> params;// parameter schema (reuses ValueDetails)
  std::span<const PortSpec> inputs;    // audio/mod inputs (e.g. sidechain, FM source)
  std::span<const PortSpec> outputs;   // audio out, mod outputs (for modulators)
  std::span<const StateSpec> state;    // non-param state: wavetable, LFO shape, sample
  SynthModule* (*create)(const ModuleContext&);
  std::unique_ptr<SynthSection> (*create_ui)(ModuleInstance&); // registered by modulith_ui
};
```

`ModuleRegistry` holds all types. Adding a new effect = one registration. No edits to
enums, parameter tables, load/save or the UI shell.

### Module instance
- Has a **stable instance ID** (short, unique within a patch, e.g. `fx3`, `osc7`; never
  reused within a patch, so presets and automation stay valid after deletes).
- Parameters are namespaced: **`<instanceId>.<param>`**, e.g. `osc7.level`, `fx3.mix`.
  The engine, mod matrix and UI already resolve controls by string, so they keep working
  with dynamic names.
- Owns its non-parameter state (wavetable creator, LFO line source, sample buffer).
- User-editable display name ("Reverb 2", "Sub osc").

### Patch model (message thread)
Lives in `modulith_engine` and is the source of truth for structure:

```
Patch
 ├─ generators[]      (ordered; each: type, id, params, state, insert_chain[], output_lane)
 ├─ lanes[]           (ordered; each: id, effect_chain[], output → master | lane id, gain, mute/solo)
 ├─ modulators[]      (each: type, id, params, state)
 ├─ macros[8..16]     (fixed)
 ├─ modulations[]     (source id → destination "<id>.<param>", amount, bipolar, stereo, power, line map)
 └─ automation_slots[N] (slot index → "<id>.<param>" or empty)
```

Rules:
- **Generators** are polyphonic. Each has an optional **insert chain** of poly modules
  (filters, distortion, shapers), run per voice.
- **Lanes** are mono (post voice-sum) effect chains. A generator outputs to one lane (or
  splits to several with sends — later). A lane outputs to master or another lane.
  Lane → lane routing must stay acyclic; the patch model rejects cycles.
- **Cross-generator modulation** (FM/RM/PM/sync from another generator) is an input port
  that names a source generator ID. The engine orders generator processing topologically
  (replacing today's fixed `getFirstModulationIndex` scheme). Cycles are allowed only
  through an explicit one-block-delay feedback node.
- **Modulators** expose outputs that can be modulation sources. They can themselves be
  modulated (as today).

### Engine (audio thread)
- `SoundEngine` contains: a generator container (inside the `VoiceHandler`, so cloned per
  voice), a lane container (mono), the master section and the modulation bank.
- Structural edits (add/remove/move module, change routing) are compiled from the patch
  model into an **engine edit**, applied to the audio graph:
  - **v1 (M1–M5):** `pauseProcessing(true)` → apply → resume. Glitch on edit only, never
    during playback of a fixed patch. Simple and safe.
  - **v2 (M6):** build the new module and its per-voice clones off the audio thread, hand
    over through a lock-free queue (`moodycamel::ReaderWriterQueue`), audio thread splices
    pointers in at a block boundary, removed modules go back through a "garbage" queue and
    are deleted on the message thread. Crossfade a few ms on the affected path.
- `ProcessorRouter` already has `addProcessorRealTime`, `removeProcessor`,
  `createAddedProcessors()`; v2 extends this rather than replacing it.

### Modulation bank
- Today: 64 `ModulationConnectionProcessor`s pre-created with parameters
  `modulation_N_amount` / `_power`.
- Target: bank grows in chunks of 64, pre-allocated off the audio thread. Connections are
  referenced by a stable connection ID rather than slot number; amount/power parameters
  become `mod<id>.amount`, `mod<id>.power`.
- Removing a module removes all connections to/from it (patch model enforces).

### DAW automation: slots
DAWs need a fixed parameter list, so dynamic parameters cannot be host parameters
directly.
- Expose a fixed pool: **N automation slots** (proposal: 128, see
  [D-005](decisions.md#d-005-automation-slots-and-macros)) + **macros** + a few globals
  (master volume, bypass, polyphony…).
- User right-clicks any control → "Assign to automation slot". The slot is renamed after
  the parameter (JUCE 7+ supports `updateHostDisplay(ChangeDetails().withParameterInfoChanged(true))`).
- Unassigned slots do nothing. Slot assignments are saved in the preset.
- Legacy presets/sessions: the converter assigns the most-used classic parameters to slots
  so old automation lanes keep a sensible mapping where possible (best effort; see
  [D-006](decisions.md#d-006-backward-compatibility-guarantees)).
- Optional later: CLAP supports per-voice/non-destructive modulation and is a better fit
  for a modular synth ([D-002](decisions.md#d-002-plugin-formats)).

### Preset format v2

```json
{
  "format": 2,
  "synth_version": "x.y.z",
  "modules": [
    { "id": "osc1", "type": "gen.wavetable", "name": "Osc 1",
      "params": { "level": 0.7, "transpose": 0 },
      "state": { "wavetable": { ... } },
      "inserts": ["flt1"], "output_lane": "laneA" },
    { "id": "flt1", "type": "filter.analog", "params": { "cutoff": 64 } },
    { "id": "fx1",  "type": "fx.reverb", "params": { "mix": 0.3 } },
    { "id": "fx2",  "type": "fx.reverb", "params": { "mix": 0.1 } },
    { "id": "lfo1", "type": "mod.lfo", "params": { "frequency": 1.0 }, "state": { "shape": { ... } } }
  ],
  "lanes": [ { "id": "laneA", "chain": ["fx1", "fx2"], "output": "master" } ],
  "macros": [ { "name": "Brightness", "value": 0.5 } ],
  "modulations": [ { "id": "m1", "source": "lfo1", "destination": "flt1.cutoff", "amount": 0.4 } ],
  "automation_slots": { "0": "flt1.cutoff", "1": "fx1.mix" }
}
```

- **Converter v1 → v2:** maps every legacy preset onto the "classic" patch: osc1–3,
  sampler, filter 1/2 as inserts or a shared filter stage matching the old serial/parallel
  routing, the 9 effects in lane A in the saved order (disabled ones included but
  bypassed), 8 LFOs, 6 envelopes, 4 random LFOs, 4 macros. Must render identically
  (verified by the golden suite, [03](03-testing-strategy.md#preset-compatibility)).
- Saving always writes v2. Loading v1 converts on load.

### UI
- **Generator column:** scrollable list of generator panels (one `OscillatorSection` /
  `SampleSection` per instance), "+ Add generator" menu, drag to reorder, collapse.
- **Lane rack:** one rack per lane, effect panels added from a "+ Add effect" menu, drag to
  reorder or move between lanes (generalizing `drag_drop_effect_order`).
- **Modulator area:** tabs or a scrolling strip of LFO/envelope/random panels with "+".
- **Section factory:** `modulith_ui` registers `create_ui` per module type; panels are
  created/destroyed on demand. Requires `ModulationManager` to register/unregister
  sliders and modulation buttons at runtime (today built once).
- **OpenGL lifecycle:** creating sections must create their GL components on the GL
  thread (`initOpenGlComponents`) and destroy them safely; keep this in one helper.
- **Virtualization:** only panels visible on screen render (see
  [06 §P5](06-performance-plan.md#p5--ui-rendering)).

### Limits and resources
"As many as your system can carry" means no hard caps in the design, but:
- **Soft cap** per module category in preferences (default high) as protection against
  runaway memory use: every generator is cloned per voice (33×) and a wavetable
  oscillator carries ~257 frames of data.
- **Per-module CPU meter** and total CPU meter in the UI.
- **Bypassed modules cost nothing** (existing `enable(false)` path).
- See budgets in [06](06-performance-plan.md#budgets-and-targets).

## Key design risks

| Risk | Mitigation |
|------|------------|
| Real-time safety of structural edits | v1 pause-and-rebuild first; v2 lock-free only after the model is stable; RTSan in nightly CI |
| Preset/session breakage | Converter + golden suite on full corpus; automation-slot best-effort mapping; [D-006](decisions.md#d-006-backward-compatibility-guarantees) |
| UI complexity (`ModulationManager` ~2k lines) | Split it in S6 (F3) before M2 adds dynamic registration |
| CPU scaling with many poly modules | Per-module meters, voice culling, SIMD widening, lane threading ([06 §P4](06-performance-plan.md#p4--dsp-and-voice-optimization)) |
| Memory per voice clone | Share read-only data (wavetables, lookup tables) across voice clones; only per-voice state is cloned |
