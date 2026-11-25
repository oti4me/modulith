# Six-operator FM engine

The DX7-compatible engine behind the FM6 generator, ported from Music Synthesizer for Android
(MSFA, Copyright 2012 Google Inc.) as maintained in Dexed (Copyright 2013-2025 Pascal Gauthier),
both under the Apache License, Version 2.0 (`LICENSE-APACHE-2.0` here). Each file keeps the
original copyright and license notice.

Changes made for Modulith (Apache-2.0 section 4b):
- Consolidated the envelope, pitch envelope, LFO, operator kernels, algorithm core, lookup tables
  and note logic into `dx7.h` / `dx7.cpp`, in the `modulith::fm6` namespace.
- Sample-rate dependent constants (envelope rate scale, frequency table, LFO and pitch envelope
  units) are held per engine instance instead of in globals, so instances at different rates
  (oversampling) do not disturb each other; the rate-independent sine and exp2 tables are made
  once, off the audio thread.
- Removed MTS-ESP microtuning, the tuning state, portamento and MPE handling (the host synth
  provides pitch, glide, bend and tuning as a continuous note, applied per block), and the
  NEON kernels.
- The LFO runs per voice (the DX7's is global); its key sync and delay restart with each note.
- Added an offset to modulator output levels ("brightness") and to envelope rates ("time") for
  modulation from the host synth.
- Added patch helpers: `initVoice`, `unpackVoice` / `packVoice` (the bulk dump's packed form),
  `sanitise` and `maximum`, so a damaged or hand-made patch always stays within range. Bounds
  checks were added where a table is indexed by a patch value. `oscSync` also clears the
  feedback memory.
- `isCarrier` is true only for operators that write the output bus (the original also counted
  modulators that add onto a shared bus); it decides which operators the brightness offset
  reaches and when a released voice has finished.

The voice patch format, and the envelope, LFO and pitch tables measured from the original
instrument, are what make existing six-operator patches sound as they were made to. No factory
patches of the original instrument are included.

## Licensing note

Recorded at the project owner's request when the port was approved (2026-11-25):

> Porting instead: the well-known open-source DX7 engine (Google's "MSFA", used by Dexed) is
> Apache-2.0. That licence can go into a GPLv3 project with its notices kept, but it isn't on
> your list of allowed sources, so I'd only port from it with your OK.

The project owner gave that OK. Apache-2.0 code may be combined into a GPLv3 work (the Free
Software Foundation lists Apache-2.0 as compatible with GPLv3); the combined generator is
distributed under GPLv3, and the files here keep their Apache-2.0 notices and the changes
listed above, as section 4 of that licence requires.
