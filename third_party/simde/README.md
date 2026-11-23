# simde (SIMD Everywhere)

SSE intrinsics implemented on other processors, used by `third_party/sst` on ARM. MIT
License: see `COPYING`.

Taken unmodified from https://github.com/simd-everywhere/simde at tag `v0.8.2`: the
top-level headers and the x86 headers up to SSE 4.2 (`mmx`, `sse`, `sse2`, `sse3`, `ssse3`,
`sse4.1`, `sse4.2`). The rest of the library is not needed and is left out.
