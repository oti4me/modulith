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

// Auditions presets: plays each one a phrase suited to it (keys, bass, lead, pad or pluck),
// writes what it played as a WAV to listen to, and measures it: loudness (ITU-R BS.1770
// integrated, LUFS), peak, DC, how long it rings after the last key, and the CPU it took.
// Problems (silence, clipping, non-finite output, a note that never ends, far too quiet or
// loud) fail the run.
//
//   modulith-headless --audition factory|fm6-voices|<folder> [--audition-out <folder>] [--phrase <name>]

namespace modulith::headless {
  int runAudition(int argc, const char* argv[]);
} // namespace modulith::headless
