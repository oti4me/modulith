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

// Sounds made in code for the Nature & Atmosphere presets: no recordings, so nothing to
// license. Each is a few seconds that loops cleanly enough for the granular generator to
// scatter grains over it, returned as sample state (the Sample class's JSON).

#pragma once

#include "json/json.h"

namespace modulith::patch {
  using json = nlohmann::json;

  json rainSound(); // a soft wash with drops landing on it
  json streamSound(); // water over stones: bubbling, gurgling resonances
  json fireSound(); // a low roar with crackles and pops
  json birdsSound(); // chirps, trills and calls with gaps between
  json chimesSound(); // wind chimes: tuned metal tubes struck now and then
} // namespace modulith::patch
