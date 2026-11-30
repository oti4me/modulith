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

// Force-included by MSVC into the Twist library (see src/dsp/CMakeLists.txt): the vendored
// eurorack code marks functions with GCC attributes (always_inline...), which MSVC lacks.
// A function-like macro cannot be given on MSVC's command line, hence this header.

#pragma once

#if defined(_MSC_VER) && !defined(__clang__)
  #define __attribute__(x)
#endif
