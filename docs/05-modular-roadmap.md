# 05 — Modular roadmap

Phased migration from fixed slots to the design in
[04-modular-architecture.md](04-modular-architecture.md). Stages S8–S13 in the
[roadmap](00-roadmap.md).

**Preconditions (must be done first):**
- S5: golden-audio suite + preset round-trip ([03](03-testing-strategy.md)).
- S6: library split, `load_save` split, `ModulationManager` split, `ParameterRegistry`
  object ([02 §F](02-modernization-plan.md#phase-f--code-structure-refactors)).

Each phase ends shippable: old presets load and sound the same, the synth plays.

---

## M1 — Dynamic FX rack (Serum 2 parity)

*Stage S8. Highest value, most self-contained.*

### Engine
1. Introduce `EffectInstance { id, type, SynthModule* module, Value* on }`.
2. Replace the fixed arrays in `ReorderableEffectChain` (now [`EffectRack`](../src/dsp/modules/effect_rack.h))
   (`effects_[kNumEffects]`, `effects_on_[]`, `effect_order_[]`) with an ordered
   `std::vector<EffectInstance>` → rename to `EffectRack`.
3. `createEffectModule(int)` becomes a factory keyed by type string (`fx.chorus`, …),
   including `FilterFxModule`.
4. Effect parameters move from `chorus_mix` style names to `fx<N>.mix`. Each instance
   registers its controls with the `ParameterRegistry` on creation, unregisters on removal.
   **As built (S8 step 2):** the classic instance keeps `chorus_mix`, so v1 presets and
   host automation need no renaming. Extra instances are `chorus_2_mix`, … and the
   registry derives their details from the classic name. M2's module IDs can generalise
   this.
5. Effect order is a list of instance IDs (drop the permutation float
   `effect_chain_order`).
6. Structural edits use v1 strategy: pause → edit → resume.
7. EQ memory / visualizer hooks (`getEqualizerMemory()`) become per-instance.
8. Oscillator/sample destinations that targeted individual effects (destination range
   includes `kNumEffects`) — audit and map to "lane input" semantics.

### Presets
- v2 `modules` + single `lanes[0]` for effects; everything else still v1-style keys
  (hybrid file, `"format": 2`). Full v2 arrives with M2.
- Converter: legacy 9 effects → 9 instances in saved order with their `_on` state.
- **As built (S8 step 3):** `PresetSerializer` writes `"format": 2`, `"modules"`
  `[{ "id": "reverb_2", "type": "fx.reverb" }, …]` and
  `"lanes": [{ "id": "master", "chain": [ids…] }]`. Format 1 needs no conversion step:
  with no `"modules"`, the rack resets to the classic nine, which keep their ids, values
  and `effect_chain_order`. Every v1 preset therefore loads and renders unchanged, and
  re-saving writes the explicit layout. `EffectRack::resetToClassic / setLayout` do the
  rebuild with audio paused.

### DAW automation (interim)
- Legacy effect parameters stay as host parameters mapped to the first instance of each
  type, so existing sessions keep working until automation slots land in M2.
- **As built (S8 step 5):**
  - `SynthBase::hostParameterTarget()` resolves each classic parameter to the control it
    drives: itself, or the first remaining instance of its type in rack order, or nothing.
  - Each `ValueBridge` holds an atomic pointer to an immutable `{name, Value*}` binding
    owned by the processor. Hosts can read and write from any thread while a rack edit or
    preset load rebinds on the message thread. Writes go to the bound control. An unbound
    parameter reads a placeholder and drops writes.
  - GUI and MIDI changes to an instance control reach the host through the bridge bound to
    it (`findBridgeFor`, which uses only fixed tables and the atomic bindings). After a
    rebind the host is sent the parameter's new value.
  - Extra instances beyond the first of each type are not host-automatable until M2
    automation slots.

### UI
- `EffectsInterface`: replace the 9 fixed `std::unique_ptr<…Section>` members with a
  vector of panels created from a section factory; "+ Add effect" menu; remove button;
  drag to reorder (generalize `drag_drop_effect_order`); duplicate.
- `ModulationManager`: register/unregister effect sliders at runtime.
- **As built (S8 step 4):**
  - Effect sections take the instance prefix (`ChorusSection(…, "chorus_2")`, including
    their viewers, the compressor editor and the EQ response). `EffectsInterface` builds
    one panel per rack instance and matches panels to instances by id and engine module.
    A panel whose instance was removed or rebuilt (for example by a preset load) is
    retired: it is hidden, its controls are unregistered, and it is kept until the
    interface closes, because its viewers point into the old module.
  - The rack list (`DragDropEffectOrder`) has one row per instance. Right-click gives
    Duplicate / Remove / Add, and a "+ Add effect" slot sits under the last row. A drag
    commits one `moveEffect` on drop. A new effect starts switched on.
  - Sections added after construction: `SynthSection::addDynamicSubSection` /
    `retireDynamicSubSection` keep every ancestor's control lookups in step. `FullInterface`
    initialises their OpenGL resources on the GL thread before the next frame, under the
    render lock, and registers their sliders with `ModulationManager`.
    `ModulationManager::addModulationDestinations` / `removeModulationDestinations`
    reuse meter slots, with headroom for the effects viewport.
  - The EQ spectrum is per instance (`SynthBase::getEqualizerMemory(id)`).
  - Not yet: modulation-matrix destination menus list only the classic parameters (extra
    instances are modulated by drag and drop); retired panels are freed only when the
    interface closes (M6 deferred deletion).

### Exit criteria
- Can add 2+ instances of the same effect, reorder, remove; all modulatable.
- All golden presets render identically after conversion.
- No audio-thread allocation during playback of a fixed patch.

---

## M2 — Generalized module infrastructure

*Stage S9.*

1. **`ModuleRegistry` / `ModuleType`** (see [04 §Module type](04-modular-architecture.md#module-type)).
   Migrate the M1 effect factory onto it.
2. **Instance IDs everywhere**, namespaced parameters `<id>.<param>` in the
   `ParameterRegistry`; patch model object in `modulith_engine` (structure source of truth).
3. **Growable modulation bank** (chunks of 64, pre-allocated off the audio thread);
   connection IDs instead of slot numbers; automatic cleanup when a module is removed.
   **As built (S9):** up to `kMaxModulationConnections` = 256. All connection objects
   exist from the start, but the voice handler wires (controls, processor, readouts) only
   64 at a time: `SynthBase::ensureModulationConnections` grows the bank, with audio
   paused, when a connection or preset needs more. Slot numbers remain the connection
   identity (`modulation_N_*`), so classic presets keep working.
4. **Automation slots** ([D-005](decisions.md#d-005-automation-slots-and-macros)):
   fixed pool of `ValueBridge`s; right-click assign; slot renaming via host display
   update; saved in preset. Retire per-parameter host exposure (with the legacy mapping
   from [D-006](decisions.md#d-006-backward-compatibility-guarantees)).
5. **Full preset v2** with converter from v1 for all module kinds (even though only
   effects are dynamic yet — generators/modulators are serialized as fixed instances).
   **As built (S9):**
   - The engine keeps its `<id>_<param>` control names; `PatchModel` presents them as
     `<id>.<param>`, where the owner is the instance whose id is the longest prefix and
     everything else belongs to `synth`.
   - Presets: `modules: [{id, type, name, params}]`, `globals`, `lanes`,
     `automation_slots` (addresses), and `settings` for structured state (modulations,
     wavetables, LFO shapes, sample).
   - `PresetSerializer::nestControls` / `flattenControls` convert between the nested and
     flat forms. Loading always flattens first, so the v1 converter is the existing
     migration path.
6. **As built (S9):** `ModulationManager` is keyed by control name, and S8 added runtime
   add/remove of destinations. Runtime modulation sources (mod buttons) arrive with
   dynamic modulators (M5).
6. `ModulationManager` fully dynamic: slider/mod-button registry keyed by
   `<id>.<param>`.

### Exit criteria
- Every parameter in the synth is addressed as `<id>.<param>`.
- Mod connections > 64 work.
- Host sees a stable parameter list; assigning a slot updates its name in the DAW.
- Converter verified on full preset corpus.

---

## M3 — Dynamic generators

*Stage S10.*

1. [`ProducersModule`](../src/dsp/modules/producers_module.cpp): `oscillators_[kNumOscillators]`
   → vector of generator instances (wavetable osc, sampler; later noise, analog, granular).
2. **Cross-modulation by ID:** FM/RM/PM/sync source is an input port naming a generator
   ID; processing order = topological sort, recomputed on structural edit (the current
   loop over `kNumOscillators²` already does a primitive version). Explicit feedback node
   for cycles.
3. **Per-instance state:** wavetable creator, sample buffer move into the instance
   (remove slot-indexed `getWavetableCreator(int)` in `SynthBase`).
4. **Voice cloning:** adding a generator clones it into all voices (`createAddedProcessors`).
   Share read-only data (wavetable frames, lookup tables) across clones.
5. **Output routing:** generator → lane ID (replaces `SourceDestination` for that
   generator; filters still fixed until M4 — map "Filter 1/2" to the existing filter
   stage).
6. UI: generator column with add/remove/reorder; wavetable editor opens per instance.

### Exit criteria
- 1…N generators; duplicate of the same type; FM from any generator.
- Classic presets still identical.
- Memory per added generator measured and documented ([06](06-performance-plan.md)).

---

## M4 — Filters as modules and lanes

*Stage S11.*

1. Filters (`filter.analog`, `filter.ladder`, `filter.comb`, `filter.formant`, …) become
   module types usable as **poly inserts** on a generator or as **mono effects** in a lane.
2. Replace [`FiltersModule`](../src/dsp/modules/filters_module.cpp) and the
   `SourceDestination` enum / `toggleFilter1/2` helpers. The classic serial/parallel
   filter routing is reproduced by the converter (e.g. shared "filter bus" insert stage).
3. **N lanes:** lane list in the patch model; lane output → master or another lane
   (acyclic); per-lane gain/mute/solo; optional sends from generators to multiple lanes.
4. UI: insert chain per generator panel; lane racks side by side or tabbed; routing
   selector per generator and per lane.

### Exit criteria
- Any number of filters per generator and per lane.
- Classic filter routing (serial, parallel, per-osc destinations) converts and renders
  identically.

---

## M5 — Dynamic modulators

*Stage S12. Can run in parallel with M3/M4 once M2 is done.*

1. LFOs, envelopes, random LFOs become instances (`mod.lfo`, `mod.env`, `mod.random`);
   later new types (MIDI/note modulators, step sequencer, follower).
2. LFO line sources per instance (remove slot-indexed `getLfoSource(int)`).
3. The amplitude envelope (`env_1` today, `EnvelopeModule(prefix, i == 0)`) becomes an
   explicit role: each generator (or the voice) has a designated amp envelope; voice
   killing (`setVoiceKiller`) follows it.
4. Macros stay fixed (count per [D-005](decisions.md#d-005-automation-slots-and-macros)).
5. UI: modulator strip with "+", drag-to-modulate from any instance.

### Exit criteria
- N LFOs/envelopes/randoms; modulation by drag works for new instances.
- Voice lifetime correct with custom amp-envelope assignment.

---

## M6 — Glitch-free graph edits, module presets, polish

*Stage S13.*

1. **v2 structural edits** ([04 §Engine](04-modular-architecture.md#engine-audio-thread)):
   off-thread build, lock-free hand-over, garbage queue, short crossfade on affected path.
   Verified with RTSan/TSan.
2. **Module presets:** save/load a single module (effect, generator incl. wavetable,
   modulator incl. shape) and a whole lane.
3. **Copy/paste/duplicate** modules across patches.
4. **Undo/redo** for structural edits (patch model commands).
5. **Per-module CPU meters** in the UI (data from [06 §P0](06-performance-plan.md#p0--measurement-infrastructure-and-baseline)).
6. Soft caps in preferences; graceful message when a cap is hit.
7. UI polish: collapse/expand, search in add-module menu, keyboard shortcuts.

### Exit criteria
- Adding/removing modules during playback produces no clicks or dropouts.
- Undo/redo covers every structural edit.
- Module presets round-trip.
