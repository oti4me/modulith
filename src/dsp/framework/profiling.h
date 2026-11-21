/* Copyright 2026 Modulith contributors
 *
 * Modulith is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Modulith is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Modulith.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

// Profiling hooks (S7, P0 items 4-5 in docs/06-performance-plan.md). See docs/profiling.md.
//
//   MODULITH_PROFILE=ON  per-processor timing: ProcessorRouter times every process() call
//                        into the processor (inclusive nanoseconds); modulith-headless
//                        --profile prints a per-type report.
//   MODULITH_TRACY=ON    Tracy zones and frame marks (one frame per host audio block).
// Both default OFF and compile to nothing.

#include <chrono>
#include <cstdint>

#if MODULITH_TRACY
#include <tracy/Tracy.hpp>
#define MODULITH_PROFILE_SCOPE(name) ZoneScopedN(name)
#define MODULITH_PROFILE_FRAME() FrameMark
#else
#define MODULITH_PROFILE_SCOPE(name)
#define MODULITH_PROFILE_FRAME()
#endif

#if MODULITH_PROFILE
#define MODULITH_PROFILE_CALL(processor, call) \
  do { \
    auto modulith_profile_start = std::chrono::steady_clock::now(); \
    call; \
    (processor)->addProfileTime(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>( \
                                                          std::chrono::steady_clock::now() - modulith_profile_start) \
                                                          .count())); \
  } while (false)
#else
#define MODULITH_PROFILE_CALL(processor, call) call
#endif
