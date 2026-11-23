# sst (Surge Synth Team DSP libraries)

The filters and waveshapers behind Modulith's Filter Block insert, so that patches made for
Surge XT keep the character of its filters. GPL-3.0, copyright the Surge Synth Team and
contributors: see the licence file in each folder and the notice at the top of every file.

Header-only, taken unmodified (their `include` folders only):

- `sst-filters`: https://github.com/surge-synthesizer/sst-filters at commit `36cd4d2`
- `sst-basic-blocks`: https://github.com/surge-synthesizer/sst-basic-blocks at commit `f38d621`
- `sst-waveshapers`: https://github.com/surge-synthesizer/sst-waveshapers at commit `dd12f31`

They are written with SSE intrinsics; on ARM those come from `third_party/simde`.
