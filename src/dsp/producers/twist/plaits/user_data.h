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

// Stands in for the vendored library's plaits/user_data.h, which reads user wave data from
// the hardware's flash memory. There is none here: every model uses its built-in data.

#pragma once

#include <cstddef>
#include <cstdint>

namespace plaits {
  class UserData {
    public:
      const uint8_t* ptr(int) const { return NULL; }
  };
} // namespace plaits
