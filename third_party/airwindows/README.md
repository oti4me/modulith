# airwindows (effects by Chris Johnson)

The effects behind Modulith's Airwindows effect. MIT License, copyright Chris Johnson: see
`LICENSE`.

Taken unmodified from `libs/airwindows` of Surge XT
(https://github.com/surge-synthesizer/surge at commit `61e2b74`), which holds the Airwindows
plugins (https://github.com/airwindows/airwindows) adapted to one small base class in place
of the VST2 interface (`include/airwindows/AirWinBaseClass.h`), and a registry that gives
each effect a number that never changes (`src/AirWinBaseClass_pluginRegistry.cpp`). Modulith
keeps those numbers, so a patch made for either synth names the same effect.

Left out: the two scripts for fetching further plugins (`grab.pl`, `grab.py`) and the build
file. `README.upstream.md` is that folder's own README. The library is built with
`SURGE_INCLUDE_AIRWINDOWS`, `AudioEffectX=AirWinBaseClass` and `VstPlugCategory=long` defined, as
that build file does.
