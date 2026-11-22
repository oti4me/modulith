# 07 — Engine v2 (Phase Plant model)

Replaces the remaining work of S10–S13 and supersedes the migration approach in
[04](04-modular-architecture.md) and [05](05-modular-roadmap.md). Decision:
[D-014](decisions.md#d-014-engine-v2-rewrite).

## Why

S8–S13 added dynamic modules **beside** the upstream fixed voice (3 oscillators → 2 filters
→ fixed effect chain, `env_1` as amp envelope). That kept every upstream preset
bit-identical, but it leaves two kinds of module ("classic" and "added") and it cannot
express the Phase Plant model: any number of generators, each with its own poly inserts
and output lane, any generator modulating any other, any envelope shaping the level, and
edits that do not interrupt playback.

Compatibility with the upstream synth is no longer a goal (D-006 revised). So the parts
of the old design that force workarounds are rewritten, not extended.

## Audit: keep or rewrite

Measured with the profiling build (`MODULITH_PROFILE=ON`, `stress_classic`, 3 s, Low
Power Mode, inclusive % of real time):

| | % real time | instances |
|---|---:|---:|
| Voice handler total | 8.9 | 1 |
| Oscillators + sampler (`SynthOscillator`, `SampleSource`) | 4.2 | 68 |
| Filters (`LadderFilter`, `SallenKeyFilter`) | 2.7 | 70 |
| Envelopes, LFOs, random | 0.7 | 306 |
| Graph glue (`Add`, `Multiply`, `ModulationSum`, `cr::*`, `Square`, …) | ≈ 2.3 | ≈ 13 600 |
| Effect rack | 3.6 | 1 |

The DSP kernels do the real work and are efficient (4-wide SIMD, two stereo voices per
vector). The glue is ≈ 20–25 % of voice time on a fixed patch, and it grows with every
module: each modulatable parameter costs 4–5 processors per voice pair even when nothing
modulates it (5 905 `cr::VariableAdd` instances here). The timings include a clock read
per call, which inflates the glue share somewhat, but the instance counts are exact.

| Part | Verdict | Reason |
|---|---|---|
| DSP kernels: `producers/`, `filters/`, `effects/`, `modulators/`, `lookups/`, `poly_values.h`, `poly_utils.h`, `futils.h` | **Keep** | Fast, tested, golden-covered. Hosted as leaf kernels. |
| `Processor` / `Output` / `Input` | **Keep as the kernel interface only** | Kernels read inputs from `Output` buffers; nodes own those buffers. |
| `ProcessorRouter`, `SynthModule`, `ModuleData`, `Feedback` | **Replace** | Fine-grained per-voice clones of every tiny processor; dependency reordering and voice cloning allocate on the audio thread after an edit; string maps rebuilt per query. |
| `VoiceHandler` | **Replace** (port the note/voice logic) | Built on `SynthModule`; one hard-wired "voice killer". |
| `SynthVoiceHandler`, `ProducersModule`, `FiltersModule`, `SoundEngine`, `EffectRack`, `*_module.cpp` wiring | **Replace** | The hand-wired fixed graph. |
| Parameter system (`synth_parameters.cpp` table, `Value` per control, `createPolyModControl` chains) | **Replace** | Schema moves to each module type; parameters become slots inside nodes; modulation sums become flat loops. |
| Modulation bank (`ModulationConnectionProcessor` × 256) | **Replace**, keep the math | Routings become a list in the compiled program; curve/bipolar/stereo/line-map math is reused. |
| `SynthBase`, `preset_serializer`, `preset_migrations` (1 180 lines), legacy loading | **Replace / delete** | New patch model and preset format; no upstream migrations. |
| Host parameters | **Replace** | Automation slots + macros + a few globals only (D-005 revised). |
| UI widgets (sliders, wavetable editor, LFO/envelope editors, OpenGL components) | **Keep** | Reused inside new panels. |
| UI layout (`FullInterface` tabs, fixed sections), `ModulationManager` wiring | **Rewrite** | Phase Plant layout; addresses instead of fixed names. |

## Design

### Patch (message thread, source of truth)

```
Patch
 ├─ generators[]   ordered column of blocks (see "Generator column")
 ├─ lanes[]        id, name, chain[] of effect instances, output → master | lane, gain, mute, solo, poly
 ├─ master         chain[] of effect instances, output gain
 ├─ modulators[]   id, type (lfo, envelope, random, …), scope (per voice | global), params, state
 ├─ macros[16]     name, value
 ├─ routings[]     id, source, target "<id>.<param>" | "<routing>.amount", amount, bipolar, curve, stereo, bypass
 ├─ voice          polyphony, legato, glide, priority, pitch-bend range, oversampling
 └─ automation_slots[128]  slot → address
```

- Every module, including the ones a new patch starts with, is an ordinary instance with
  a stable id (`osc1`, `flt2`, `lfo3`, `fx7`, `lane2`). Ids are never reused within a
  patch.
- Parameters are addressed `<id>.<param>`. Each module type declares its parameter schema
  (name, range, default, scale, display, audio-rate or control-rate, poly or mono).
- Edits go through one command API (add, remove, move, set, route) that records undo.

### Generator column

The voice is a column of **chains**. A chain is:

```
sources (summed) → poly inserts (any number) → output (lane | master | none, gain, pan)
```

- **Sources:** wavetable, sampler, noise, and later analog and granular. Several sources
  in one chain are summed.
- **Inserts:** filters (every upstream filter model: analog, dirty, ladder, digital, diode,
  formant, comb, phaser), distortion, waveshapers, ring mod, and any effect that makes
  sense per voice.
- **Output:** one lane (or master) with gain and pan; "none" makes a chain silent, so its
  sources only serve as FM sources.
- **Cross-modulation:** any source can FM, PM, RM, AM or sync any other source, in any
  chain. The compiler orders sources topologically. A cycle goes through an explicit
  one-block feedback buffer.

### Lanes and master

- Lanes are effect chains after the voice sum. A lane outputs to master or to another lane
  (the patch model rejects cycles). Gain, mute and solo per lane.
- **Poly lanes:** a lane can run per voice, so its effects get per-note modulation. This
  costs voices × effects, and the UI shows that.
- The master chain runs last, then the output gain and the limiter.

### Runtime

- **Node:** one object per module instance. A poly node holds one kernel state per voice
  pair (17 pairs for 32 voices plus the steal slot), allocated when the node is prepared.
  Its `process()` is one virtual call per voice pair per block, not one per parameter.
- **Parameter slot:** an atomic base value (written by the UI or host), the smoothing
  state, and an optional modulation buffer. An unmodulated control-rate parameter is a
  single smoothed value, with no processors and no buffer.
- **Program:** the compiled form of a patch:
  - the node schedule (poly part and mono part);
  - the routing tables;
  - the buffer arena;
  - the lane order.

  It is built on a background thread from the patch and handed to the audio thread
  through a lock-free single-slot exchange. The audio thread never allocates, sorts or
  frees.
- **Node identity survives edits:** a new program reuses the existing node objects (with
  their voice states) for every id that still exists. Adding or removing one module does
  not reset any other module.
- **Glitch-free edits:**
  - A new node fades in over 5 ms.
  - A removed node fades out over 5 ms and then goes back to the message thread through a
    garbage queue.
  - Routing changes crossfade the affected destination.
  - There is no `pauseProcessing` anywhere.
- **Voice allocator:** the upstream note/voice logic ported to a standalone class
  (priority, steal, legato, sustain, sostenuto, MPE, per-note pitch bend, slide).
- **Voice lifetime:** a released voice ends when every envelope that modulates something
  in it has finished, or when its output stays silent for one block. A patch with no
  envelope ends notes on release with a 5 ms fade. Any envelope can be the "amp"
  envelope; a new patch routes `env1 → osc1.level`.
- **Modulation:** each block, per voice pair:
  1. evaluate the modulators that something uses;
  2. walk the routing list (curve, amount, bipolar, stereo);
  3. accumulate into the target slot's buffer.

  Audio-rate targets get a buffer; control-rate targets get one value. Routings can
  target another routing's amount (modulating modulation depth). Global modulators run
  once per block.
- **MIDI sources:** note, velocity, release velocity, aftertouch, slide, mod wheel, pitch
  wheel, random per note, voice index, note count. These are modulation sources without
  a module.
- **Oversampling:** a patch setting as today (1×–8×), applied to the poly part. Per-node
  oversampling can come later.
- **Metering:** each node accumulates its own time per block into an atomic counter. The
  UI shows per-module and total CPU.

### Host interface

- 128 automation slots, 16 macros, plus globals: master volume, bypass, polyphony and
  pitch-bend range. Nothing else is a host parameter.
- Plugin state = the patch JSON.

### Preset format v3

```json
{
  "format": 3,
  "generators": [
    { "id": "chain1", "sources": [ { "id": "osc1", "type": "gen.wavetable", "params": { "level": 0.7 }, "state": { "wavetable": {} } } ],
      "inserts": [ { "id": "flt1", "type": "filter.analog", "params": { "cutoff": 64 } } ],
      "output": { "to": "lane1", "gain": 1.0, "pan": 0.0 } }
  ],
  "lanes": [ { "id": "lane1", "chain": [ { "id": "fx1", "type": "fx.reverb", "params": { "mix": 0.3 } } ], "output": "master" } ],
  "master": { "chain": [], "gain": 1.0 },
  "modulators": [ { "id": "env1", "type": "mod.envelope", "scope": "voice", "params": { "attack": 0.01 } } ],
  "macros": [ { "name": "Macro 1", "value": 0.0 } ],
  "routings": [ { "id": "r1", "source": "env1", "target": "osc1.level", "amount": 1.0 } ],
  "voice": { "polyphony": 8, "legato": false },
  "automation_slots": { "0": "flt1.cutoff" }
}
```

- Values are stored in display units. Fields left out take the schema default, so adding
  a parameter never needs a migration.
- Format-2 Modulith presets are dropped too. An optional one-way importer for upstream
  presets can be added later as a separate tool; the engine never sees the old format.

### UI (Phase Plant layout)

- One page:
  - the generator column on the left, with each chain showing its sources, inserts and
    output picker, collapsible and drag-to-reorder;
  - lanes on the right;
  - modulators in a strip along the bottom.
- Each modulator panel lists its own targets (amount, curve, remove), and dragging from
  it onto a control adds a routing. The matrix stays as a secondary view.
- The full editors (wavetable, sample, LFO shape) open per instance.
- Panels are created from the module type, so a new module type needs no layout code.

## Stages

Engine v2 is built beside the current engine and becomes the plugin's engine at E5. The
synth stays playable throughout. The old composition layer is deleted at E5.

| Stage | Scope | Exit criteria |
|---|---|---|
| **E1 Runtime core** | Node, parameter slots, program, compiler, program exchange, garbage queue, voice allocator, routing evaluation, voice lifetime | Unit tests for compile/swap/identity/fades/voice logic; no allocation on the audio thread (RTSan); a test node renders through the whole path |
| **E2 Node library** | Wavetable, sampler, noise sources; every filter model; all effects; LFO, envelope, random, macro and MIDI sources | Each node matches its upstream kernel on a fixed input (unit goldens) |
| **E3 Voice graph** | Chains, inserts, outputs, cross-modulation with feedback, lanes (mono and poly), master, oversampling | Golden cases for chain/lane/FM topologies; CPU ≤ old engine on equivalent patches |
| **E4 Patch and presets** | Patch model, command API with undo, format v3, init patch, new golden suite, headless renderer on v2 | Round-trip tests; golden suite re-baselined on v2 |
| **E5 Switch** | Plugin/standalone run engine v2; slots + macros + globals as host parameters; delete the old composition layer, parameter table, migrations, legacy loading | auval + pluginval pass; RT check clean; old engine code gone |
| **E6 UI** | Phase Plant layout, per-instance editors, modulator target lists, module browser | UI tests; manual QA in a DAW |
| **E7 Scale** | CPU meters, lane threading, AVX2 dispatch, voice culling | Benchmarks on the 16-generator stress patch |

## Progress

### E1 — Runtime core (2026-11-21)
In [`src/dsp/graph/`](../src/dsp/graph), beside the shipping engine (nothing uses it yet):
- **`param.h`:** `ParamSpec` (schema) and `ParamSlot`. The base value is atomic. The audio
  thread writes the final value into an `Output` that kernels read: one value at control
  rate, one block at audio rate, optionally ramped.
- **`node.h`:** the `Node` base and `NodeType`. A poly node runs once per voice pair. Audio
  inputs are rebound by the program every block, so wiring lives in the program, not in
  the node.
- **`routing.h`:** a persistent routing with amount and power parameters, bipolar, stereo,
  bypass and a remap curve. The math is the upstream connection processor's. Each voice
  pair keeps its own ramps and snapshot.
- **`voice_allocator.h`:** the upstream note and voice logic without the processor graph:
  priority, stealing, legato, sustain, sostenuto, MPE and slide. All 17 voice pairs exist up
  front. `VoiceSignals` carries the per-voice trigger outputs upstream kernels read, plus a
  random value per note.
- **`program.h`:** `GraphSpec`, `Program` and `compileProgram`:
  - Three phases: global mono nodes, poly nodes per voice pair, then post nodes fed by
    buses. Each phase is sorted topologically.
  - Audio cycles are rejected; feedback arrives in E3.
  - A modulation cycle reads the previous block (snapshot).
  - A poly source read by a mono target uses the newest voice.
  - Diffing against the previous program gives the crossfades: a node input whose source
    changed crossfades from old to new, and new or removed sends and routings fade in or
    out.
  - Removed nodes stay scheduled until their fades finish; a cleanup compile then drops
    them.
- **`graph_engine.h`:** runs the program.
  - Programs are swapped through a lock-free slot and returned through an SPSC garbage
    queue.
  - Fade state carries across the swap.
  - Sends are folded per voice pair, and dead voice lanes are muted.
  - Voice lifetime: while a `kVoiceLifetime` node (an envelope) is routed anywhere, a
    released voice ends when those nodes finish it. Without one, a released or stolen voice
    fades out over 5 ms.
  - `process()` is marked `MODULITH_NONBLOCKING`.
- **Tests:**
  - 12 Catch2 cases in `tests/dsp/graph_tests.cpp`, using small test nodes: voice summing,
    release fade, envelope lifetime, routing math including routing → routing, poly →
    mono through the newest voice, modulation cycles, compile errors, add/remove mid-note
    with node state kept and cleanup freeing the node, input crossfade, polyphony, stealing
    and sustain.
  - `modulith_graph_rtcheck` runs swaps during playback; it is a `realtime` test under the
    rtsan preset. A planted `malloc` in `process()` made RTSan abort, so the check works.
- **Toolchain note:** Catch2 does not compile with the rtsan toolchain (Homebrew clang 22
  with the macOS 27 SDK: `INFINITY` is undefined inside libc++'s `<random>`). That is why
  the RT check is a plain executable.

### E2 — Node library (2026-11-21)
[`src/dsp/graph/nodes/`](../src/dsp/graph/nodes): every module type on the upstream kernels.
- **`KernelNode`** (`graph/kernel_node.h`) hosts upstream Processors directly:
  - A node builds a short chain of prototype kernels once and plugs them into parameter
    slots, voice signals and each other.
  - A poly node gets one clone per voice pair. Clones share buffers and keep their own DSP
    state, as upstream voice clones did.
  - Node outputs are sized for the current oversampling, matching the kernels.
- **Parameters** come from the upstream tables (`node_params.h`: ranges, defaults, display
  metadata), so values keep their meaning. Control-rate parameters get the upstream curve
  after modulation (square, cube, fourth power, root, 2^x), as the old scale processors
  did. Smoothing is the upstream one-pole: 5 Hz per sample at audio rate, 20 Hz per block
  at control rate.
- **Types** (registry: `findNodeType` / `allNodeTypes` / `createNode`):
  - `gen.wavetable`: FM/RM sources A, B and sample are ordinary audio inputs, so any
    generator can FM any other.
  - `gen.sampler`.
  - `voice.pitch`: portamento, pitch bend, voice tune and transpose. Its output is the pitch
    every generator reads; an unconnected generator uses the plain voice note.
  - Filters: one type per model, poly (`filter.*`, an insert) and mono (`fx.filter.*`, a
    lane effect): analog, dirty, ladder, digital, diode, formant, comb, phaser. Each keeps
    keytracking and dry/wet mix; a voice no longer carries every model.
  - Modulators: `mod.envelope` (audio rate, voice lifetime), `mod.lfo` and
    `mod.lfo.global`, `mod.random` and `mod.random.global`, `mod.macro`.
  - Effects: `fx.chorus`, `fx.compressor`, `fx.delay`, `fx.distortion`, `fx.eq`,
    `fx.flanger`, `fx.phaser`, `fx.reverb`.
- **Tests** (`tests/dsp/graph_node_tests.cpp`):
  - schema sanity for every type;
  - every type renders in a patch without NaNs;
  - oscillator pitch (440 Hz within 2%) and the voice pitch node transposing;
  - a low cutoff removing most of a saw;
  - an envelope ending the voice after release;
  - parameter curves;
  - each lane effect changing the signal.
- **RT check:** `modulith_graph_rtcheck` also runs a patch containing every real node type,
  with edits during playback. RTSan found function-local statics, which take a lock on
  first use, on the audio path; they are now at namespace scope.
- **Still on the old framework:** `FormantFilter` and `Phaser` are `ProcessorRouter`
  subclasses internally. They work as kernels, but must be flattened before E5 deletes
  the router.

### E3 — Voice graph (2026-11-21)
- **Oversampling:**
  - As upstream, every phase runs at the voice rate (1×, 2×, 4× or 8×; halved for each
    doubling of the sample rate above 44.1 kHz).
  - The engine decimates the output bus with the upstream half-band stages, sharp on the
    last stage. Changing the oversampling means preparing every node again.
- **Feedback:**
  - A node-to-node input that would close a cycle becomes a feedback input: it reads the
    source's previous block from a per-voice-pair `FeedbackStore`, which survives edits.
    Inputs are visited in patch order, so the later edge is the delayed one.
  - Two oscillators can FM each other.
  - Bus cycles (lane → lane → lane) are still an error; the patch model must prevent them.
- **Mixing:** `mix.gain` (per voice: the end of a generator chain) and `fx.gain` (mono: a lane
  fader). Each has gain (audio rate, smoothed), balance pan and mute, ramped per block.
- **Per-voice inserts:** `insert.distortion` and `insert.eq`. Upstream `Distortion` could not
  be cloned; its state is plain values, so cloning is now allowed. Delay-based effects,
  reverb, phaser and compressor stay mono: their kernels cannot be cloned, and running
  them per voice would cost too much memory.
- **Topology:** generator chains (any sources → poly inserts → mixer → sends to any lanes), lanes (mono effect chains on buses, feeding other lanes or the master) and the master chain are all
  plain `GraphSpec` wiring. Tested end to end (`tests/dsp/graph_voice_tests.cpp`) with 2×
  oversampling.
- **CPU:** `modulith_graph_bench` rebuilds `stress_classic` (3 oscillators × unison 8, sampler, two
  filters, all nine effects, 16 voices, 2× oversampling) in v2:
  - v2: 384 µs per block (14.4% of real time);
  - old engine (`modulith-headless --bench`): 401 µs per block;
  - same machine, Low Power Mode off.

  The v2 patch also routes the envelope to four levels at audio rate, where the old engine
  multiplied once, so the comparison is slightly in the old engine's favour. Exit
  criterion met.

### E4 — Patch model, presets, golden suite (2026-11-21)
In [`src/engine/patch/`](../src/engine/patch):
- **`patch.h`:** the format 3 patch model and its JSON.
  - Parts: voice settings with the `voice` module, generator chains (up to 8 sources →
    inserts → `mix.gain` output → lanes), lanes (effects → `fx.gain` fader → lane or
    master), the master, modulators, 16 macros, routings and 128 automation slots.
  - Ids are never reused. Parameters are stored only when they differ from the default.
  - `validate()` checks module types per container, references, routing targets and lane
    loops. Only `"format": 3` loads.
- **`patch_builder.h`:** `Patch` → `GraphSpec`.
  - Node objects are kept per module id, so rebuilds reuse every surviving module. A new
    sample means a new node, which crossfades in.
  - Wavetables come from a `WavetableCreator` per oscillator; LFO shapes and samples come
    from module state.
  - Disabled modules are left out of the graph, so they fade out and back in.
  - `idle()` runs the cleanup compile.
- **`patch_editor.h`:** every edit as a command:
  - add, remove, move or duplicate a module or chain; lanes; routings;
  - FM sources, chain lanes and lane outputs;
  - state, voice settings and automation slots.

  It keeps 64 undo steps of patch snapshots. Value edits (`setParam`, `setRouting`) go
  straight to parameter slots, and a gesture records one undo step. Failed edits change
  nothing.
- **`engine_host.h`:** what plugins and the headless renderer drive.
  - It splits host blocks into 128-sample chunks and passes MIDI through
    `graph::MidiDispatcher` (ported from the upstream MidiManager, including an MPE lower
    zone).
  - Host parameters: master volume, 16 macros and 128 slots. Each is an immutable binding
    swapped atomically and holding the node; replaced bindings are freed about two seconds
    later.
- **Voice settings:** polyphony, legato, priority and override are atomics on `GraphEngine`,
  applied at the next block.
- **Headless:** a spec with `"patch"` (inline or a path) renders through the engine host and
  supports `--compare`, `--roundtrip`, `--bench` and `--rt-check`.
- **Golden suite v3:**
  - 26 cases (`tests/golden/cases_v3/`, generated by `tests/golden/make_v3_cases.py`): init
    chord, unison at 4× oversampling, FM loop, every filter model, poly inserts, every lane
    effect, lane → lane routing, modulation (global LFO, random, curved envelope, velocity,
    note, macro modulating a routing), MPE, mono legato glide, and a mid-note parameter
    change.
  - Baselines are in `tests/golden/baseline_v3/<platform>/`; regenerate with the
    `golden-update-v3` target.
  - The tests are `golden3.*`, `roundtrip3.*` and, in the rtsan preset, `rtcheck3.*`. All
    pass, and all 26 are real-time clean.
- **Tests:** `tests/engine/patch_v3_test.cpp` (8 cases): init plays, JSON round trip,
  validation, ten edits undone and redone to the exact JSON, removal pruning, value edits
  without a rebuild, live edits without clicks, and the engine host (MIDI in 512-sample
  blocks, master volume, slots, macros).

### E5 — The plugin runs engine v2 (2026-11-21, part)
- `modulith_plugin` (VST3, AU, LV2 and the JUCE Standalone app) is now
  `ModulithProcessor` ([`src/apps/plugin/modulith_processor.h`](../src/apps/plugin/modulith_processor.h))
  on `patch::EngineHost`:
  - Host parameters: master volume, Macro 1–16 and Slot 1–128. A slot's name follows its
    assignment, updated through `updateHostDisplay`.
  - Values the host sets are written back into the patch, so they survive initialisation
    and saving (this was needed for auval).
  - State is the format 3 patch JSON.
  - Changing the oversampling suspends processing while the nodes are prepared again.
- The old plugin sources (`synth_plugin`, `value_bridge`, `automation_slot_bridge`) are
  deleted. auval passes. The standalone app launches.
- **Old engine deleted** (2026-11-21), about 300 files. The deletion list was the include
  closure of the v2 code:
  - Composition layer and modules: `SynthBase`, `SoundEngine`, the voice handler,
    `SynthModule`, every `*_module`, the modulation bank and the S9 module registry.
  - Patch handling: the preset serializer and migrations, and the S9 patch model.
  - App plumbing: `MidiManager`, startup, user config and paths, and the old UI (`src/ui`).
  - The legacy standalone app and its option.
  - Tests: the JUCE UnitTest suites (synthesis, interface, stress), the old engine Catch2
    tests, and the 72 old golden cases with their baselines.
- **What changed to make the cut clean:**
  - The upstream parameter tables stay, because node schemas copy their ranges and display
    data. They now take voice constants from `graph::VoiceAllocator`.
  - `WavetableCreator::updateJson` no longer upgrades upstream wavetable files.
  - The headless renderer is v3-only.
  - The benchmark corpus is regenerated as format 3 patches
    (`benchmarks/make_v3_patches.py`), with new baselines. `stress_classic` runs at
    386 µs per block.
- **Kept, because kernels use them internally:** `ProcessorRouter`, `Feedback`, the
  operators and `Value`. `FormantFilter`, `Phaser` and the half-band decimator are built on
  them.
- **Performance settings (2026-11-22, [D-015](decisions.md#d-015-performance-settings-live-in-the-patch)):**
  - **Microtuning:** the patch's voice settings hold a tuning (Scala `.scl`, keyboard map
    `.kbm` or `.tun`, stored as the `Tuning` state). The builder owns the table the voice
    allocator reads; a new table is swapped in atomically and the old one is freed a
    second later. The top bar's tuning button loads a file or goes back to 12-TET.
  - **MPE:** a patch flag (top bar "MPE"). The headless renderer's `mpe_enabled` still
    forces it on.
  - **MIDI learn:** the patch keeps a controller map (CC → `<module>.<param>`). The host
    applies mapped controllers on the audio thread through immutable bindings, like the
    automation slots, and writes their values back into the patch. Knob menus have "MIDI
    Learn" (the next controller moved is mapped) and "Clear MIDI CC".
  - **Host sync:** nodes get `correctToTime(seconds)` before each block, as upstream did:
    LFO and random sync modes, chorus, flanger and phaser follow the song position. The
    engine counts song time itself; the plugin restates it from the host's PPQ position
    while the transport plays.

### E6 — The engine v2 editor (2026-11-21, part)
[`src/ui2/`](../src/ui2), plain JUCE components (screenshot: [images/engine-v2-editor.png](images/engine-v2-editor.png)):
- **Page:**
  - Generators column on the left: per chain, its sources, "+ Source", inserts,
    "+ Insert", the output fader, and options (send to lanes, remove).
  - One column per lane (effects, "+ Effect", fader, output and remove), then the master.
  - Modulators and the 16 macros along the bottom.
  - Top bar: name, Init, Load and Save (`.modulith`, format 3, in
    `~/Music/Modulith/Presets`), Undo and Redo (also ⌘Z / ⇧⌘Z), the voice panel (glide,
    bend range, tune), legato, polyphony and oversampling.
- **Panels are generated** from each node type's parameter schema: knobs (values shown with
  the upstream display rules), menus for named choices, and toggles. Each panel has a power
  toggle and a menu (duplicate, move up or down, remove).
- **Panel extras:**
  - oscillators: waveform view, wave menu (init, five shapes, "Load audio as wavetable"),
    and FM/RM A and B sources;
  - samplers: load a sample;
  - LFOs: shape view and shape menu.
- **Modulation:**
  - Drag a modulator's or macro's orange handle onto any knob to add a routing (50%).
  - Routings show as orange arcs around the knob.
  - Right-click a knob for each routing's amount, bipolar, bypass and remove; automation
    slot assign or clear; and reset.
- **Rebuilding:** the page is rebuilt when the patch structure changes. Value changes only
  refresh the controls.
- **`modulith_ui_snapshot`** renders the editor off-screen to a PNG (it runs as the
  `ui2_snapshot` test).
- **LFO shapes:** the LFO "Shape" menu has "Edit Shape…": drag points, double-click to add
  one, right-click to remove one. Each drag is one undo step.
- **Envelopes:** the panel shows the envelope's shape.
- **Routing amounts:** each routing's menu has "Edit Amount…", a −100% to +100% slider in a
  call-out.
- **CPU meters (E7):**
  - Each panel header shows its module's share of real time.
  - The top bar shows the total and the voice count.
  - The engine times one block in eight. Per-node timing runs only while the editor is open.
  - Covered by a test and by the RTSan check.
- **Option-drag** on a knob edits the depth of its most recent routing.
- **Copy and paste:** the module menu has "Copy Settings" and "Paste Settings". They use the
  system clipboard, so they work between patches and plugin instances, for modules of the
  same type, with undo.
- **Presets:** "<" and ">" in the top bar step through `~/Music/Modulith/Presets`.
- **Reordering:** drag a source, insert or effect by its header onto another panel to move
  it there, within or between chains, lanes and the master. Moves that don't fit (a reverb
  into a generator chain) are refused with a message.
- **Wavetable view:** the oscillator view stacks up to 16 frames in perspective, with the
  frame the Frame knob selects in front. "Load Audio as Wavetable" offers the upstream
  import modes: splice, vocode, vocode (TTWT) and pitch splice.
- **Preset browser** (2026-11-22, "Browse" in the top bar; screenshot:
  [images/engine-v2-browser.png](images/engine-v2-browser.png)):
  - Patches carry tags. `PresetLibrary` (engine layer) scans `~/Music/Modulith/Presets`
    on a background thread, reusing what it read for unchanged files, and filters by
    folder (with subfolders), tags (all must match) and search words (name, author,
    comments, tags, folder).
  - Left: folders, then the library's tags with counts (click to filter). Middle: the
    presets; a click or the arrow keys load one. Right: the patch's name, author, tags and
    comments, with Save (into the selected folder, asking before replacing another
    preset) and Save As. "New Folder" and "Show Folder".
  - The top bar's "<" and ">" step through the browser's current list.
  - Name, author, comments and tags are one undoable edit (`setInfo`), not a reload.
- **Wavetable editor** (2026-11-22, "Edit Wavetable..." in an oscillator's Wave menu;
  screenshot: [images/engine-v2-wavetable-editor.png](images/engine-v2-wavetable-editor.png)):
  - Edits the oscillator's `WavetableCreator`: groups of sources (wave, line, audio file)
    and modifiers (phase shift, window, frequency filter, slew limiter, folder, warp).
    "+ Source" adds a group; "+ Modifier" adds to the selected group; right-click to move
    or remove.
  - Keyframe timeline for the selected component: click to select, drag to move,
    double-click to add one (it starts as what the component renders there), right-click
    to remove. Clicking elsewhere moves the frame cursor.
  - Per type: draw a wave source's keyframe with the mouse (or load a basic shape); drag a
    line source's points; drag an audio file source's window across the audio. Modifiers
    show their result at the cursor. Controls follow the upstream overlays' ranges.
  - A strip of every eighth rendered frame; click one to move the cursor.
  - Edits render locally at once and reach the oscillator at 15 Hz; a drag is one undo
    step. Module state edits (wavetables, samples, LFO shapes) became value edits applied
    to the node without compiling a new program.
  - Covered by `ui2_wavetable_editor` (adds every source and modifier type, builds every
    control set, checks the patch).
- **Importing upstream presets** (2026-11-22, [D-017](decisions.md#d-017-importing-upstream-presets)):
  "Import .vital..." in the browser converts a folder of `.vital` files (the user's own)
  into the library's `Imported` folder, in the background. The same converter runs as
  `modulith-headless --import-vital <folder> --import-out <folder> [--check]`.
- **Chain inputs** (2026-11-22): a chain can take other chains' sources as input
  (`Chain::inputs`, "Generator Options > Input From"). Their summed sources join this
  chain's own before its inserts, so one source can run through parallel filter paths
  without being computed twice. Loops are refused.
- **Left for E6:** hands-on QA in a DAW.

### E7 — Scale (2026-11-22, part)
- **CPU meters** (see E6).
- **Inactive nodes:** the compiler marks a node inactive when nothing live reads it: no
  live bus it sends to, no live node reading its output, no routing into a live node. The
  output bus, departing nodes and routed voice-lifetime envelopes are the roots. An
  inactive node keeps its step (identity, fades) and the engine skips it. An unrouted
  modulator or a chain sent nowhere costs nothing.
- **Cleanup compiles** also follow fading sends, routings and input crossfades, so
  nothing that faded out stays in the program until the next edit.
- **Parameter blocks:** a settled slot skips smoothing, the block's one-pole is computed
  in closed form, and a settled audio-rate buffer is not refilled every block.
  `init_1voice` runs 16% faster; heavier patches are unchanged within noise, because the
  kernels dominate. A profile of `stress_classic` (390 µs per block) puts the top of the
  stack in the oscillator, ladder, Sallen-Key and phaser filters, reverb and sampler;
  graph glue (`runPhase`, parameter writes, sums) is under 5%.
- **Voice threading (2026-11-22, [D-016](decisions.md#d-016-no-internal-threading-or-avx2-for-now) revised):**
  - Four voice contexts (`GraphEngine::setNumContexts`, fixed for an engine's lifetime and
    the same on every machine). Pair p runs in context p % 4.
  - Each poly node gets a twin per extra context (`Node::twin`): own kernels, clones (only
    for its pairs) and buffers; the node's wavetable, sample and LFO shape are shared
    (`shareStateFrom`); its parameter slots follow the node's (`ParamSlot::follow`) and copy
    the node's smoothing ramp when their context runs.
  - The compiler adds per-context pointers for inputs, crossfade buffers, routing sources,
    feedback writes and modulated slots. A program whose voice pass writes a slot no twin
    owns (a routing's amount) runs its contexts on one thread (`parallel_ok`).
  - Poly sends go to per-pair accumulators, summed in voice order after the pass: the
    output does not depend on the thread count (checked by a test rendering on one and four
    threads, by the golden suite with 0, 1 and 3 workers, and by RTSan and
    ThreadSanitizer).
  - `VoiceWorkerPool` (engine layer): real-time JUCE threads, an atomic wait between
    blocks, a lock-free job ticket, the host's audio workgroup joined on Apple platforms.
    `EngineHost` starts 3 workers on machines with 8+ cores (1 on 4+), or
    `MODULITH_VOICE_WORKERS`. The pass goes parallel above 20 µs of voice work per block.
  - `Wavetable` and `Sample` count their readers (`ActiveData`) instead of upstream's
    single "in use" pointer.
  - Results (M4 Max, µs per 128-sample block): `stress_classic` 389 → 184,
    `poly_32_voices` 57 → 18, `unison_16_three_osc_8_voices` 73 → 21, oversampling 8x
    197 → 69; light patches unchanged.
- **Deferred:** AVX2 dispatch (x86 only; revisit with x86 release builds).

