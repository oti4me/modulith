# eurorack (macro-oscillator DSP)

The sound models behind Modulith's Twist generator. MIT License, copyright Emilie Gillet:
see `LICENSE` and the notice at the top of every file.

Taken from (unmodified but for the change below):

- `plaits/dsp/`, `plaits/resources.cc`, `plaits/resources.h`:
  https://github.com/pichenettes/eurorack at commit `f4cfa7697095a28d292bff758beb51deb49b5a86`
- `stmlib/stmlib.h`, `stmlib/dsp/`, `stmlib/utils/` (without `crc32.h` and `murmurhash3.h`,
  which are not used and are not the same author's):
  https://github.com/pichenettes/stmlib at commit `d18def816c51d1da0c108236928b2bbd25c17481`

Changed for Modulith: the three six-operator patch banks in `plaits/resources.cc`
(`syx_bank_0` to `syx_bank_2`) and the table pointing at them are removed, with their
declarations in `plaits/resources.h`. Twist's six-operator models play Modulith's own voices
instead, defined (with the table, `fm_patches_table`) in `src/dsp/producers/fm6/fm6_banks.cpp`.
The empty `lookup_table_i32_table` in `plaits/resources.cc` is given one null entry, as
MSVC allows no empty array (nothing reads it). Nothing else in the library is changed.

Only the files the generator needs are here: no hardware, firmware, bootloader or user
interface code. `plaits/user_data.h` (which reads the hardware's flash memory) is replaced by
a stub of our own in `src/dsp/producers/twist/plaits/user_data.h`. The library is built with
`TEST` defined, its own switch for building off the hardware.

The upstream project asks that its maker's name and the module's name not be used for
derivative works: Modulith's generator is called Twist and its models have their own names.
