# Threading model

Which thread owns what, and how data crosses between threads. Written in S6/S7 (F6).
Applies to the plugin, the standalone app and the headless renderer.

## Threads

| Thread | Runs | Owns |
|--------|------|------|
| **Audio** (host or device callback) | `SynthBase::processHostBlock()`: modulation changes, MIDI, `SoundEngine::process()`, output | The engine graph while processing; voices; DSP state |
| **Message** (JUCE message thread, the GUI) | UI events, `MidiManager`'s 30 Hz timer, preset load/save, file I/O | `SynthBase` (controls, modulation bank, save info), all `Component`s |
| **OpenGL render** (JUCE `OpenGLContext` thread) | `FullInterface::renderOpenGL()` | GL objects (shaders, textures, buffers) |
| **MIDI input** (standalone only) | `MidiInputCallback` | Nothing. Messages go into JUCE's `MidiMessageCollector` and the audio thread collects them |
| **Host parameter calls** (plugin) | `ValueBridge::setValue()` from automation, on the audio or message thread | Nothing; see "Host automation" |

The headless renderer runs everything on one thread, with no message loop.

## Rules on the audio thread

From the first note on, the audio path must not allocate, take a lock or make a blocking
system call. This is checked by RealtimeSanitizer: `cmake --preset rtsan` (needs LLVM clang
20+, e.g. Homebrew `llvm`; Apple clang does not ship it), then `ctest --preset rtsan -L
realtime`. That runs every golden case through `processHostBlock` with its events as host
MIDI. `MODULITH_NONBLOCKING` marks the checked entry point.

Allowed exceptions, which are state transitions rather than steady state:
- **Preset load** and **oversampling changes** call `pauseProcessing(true)`. In the plugin
  that is JUCE's `suspendProcessing()`: the host gets silence for the duration. In the
  standalone app the loading thread holds the audio callback's lock. The first block after
  an oversampling change resizes buffers (`Decimator` → `setOversampleAmount`).
  Glitch-free graph edits are M6 (05-modular-roadmap.md).
- **Settling:** the RT check exempts the first second after loading a preset (its pre-roll)
  for the same reason.

## Crossing threads

| From → to | What | Mechanism |
|-----------|------|-----------|
| Message → audio | Control values (knobs, host-free parameter changes) | `Value::set()` stores a `poly_float` that the audio thread reads each block. This is a plain store (benign race: a block may see the old or new value). |
| Message → audio | Modulation connect/disconnect | `modulation_change_queue_` (moodycamel `ConcurrentQueue`), drained by `processModulationChanges()` at the start of each block |
| Message → audio | On-screen / computer keyboard notes | `MidiKeyboardState` listener → `MidiManager::keyboard_queue_` (`SpscQueue`) → added to the block's MIDI |
| Audio → message | Notes for the keyboard display | `MidiManager::display_queue_` (`SpscQueue`), applied by the timer |
| Audio / any → message | Controls changed by MIDI learn, wheels or host automation, for the GUI | Per-control atomic value + dirty flag (`SynthBase::notifyGui`), applied by `drainGuiNotifications()` from the timer; repeated changes coalesce |
| Audio → OpenGL | Oscilloscope and spectrum data | `SynthBase::updateMemoryOutput()` writes `StereoMemory` / oscilloscope buffers that the render thread reads without synchronisation (benign race: a frame may mix two blocks) |
| Message ↔ OpenGL | Component visibility and layout while rendering | `SynthSection::open_gl_critical_section_` (taken by both; never by the audio thread) |
| Message → audio | Tuning table | `Tuning` is written in place by the message thread while voices read it (unsynchronised; a note started during a tuning load may use a mix). Low risk, worth a double buffer when tuning becomes per-module. |

Before S7, MIDI-driven GUI updates allocated a JUCE `CallbackMessage` on the audio thread,
and the keyboard took `MidiKeyboardState`'s lock in every block. Both are gone; see the S7
entry in `00-roadmap.md`.

## Host automation

`ValueBridge::setValue()` → `SynthPlugin::parameterChanged()` → `valueChangedExternal()`
sets the control (as above) and calls `notifyGui()`, which is lock-free and allocation-free.
That makes it safe whether the host calls from the audio thread or the message thread.

## Adding code

- **On the audio path:** no `new`/`std::vector` growth/`std::string` building, no locks, no
  `CallbackMessage::post()`, no function-local `static` objects (their first use takes a
  global guard mutex; use namespace-scope constants). Run the rtsan preset.
- **To get data to the GUI:** use the atomic pattern for "latest value" state, or an
  `SpscQueue` for event streams with exactly one producer and one consumer thread.
- **To get data to the audio thread:** use a queue drained at the start of
  `processHostBlock`, never a lock the message thread can hold.
