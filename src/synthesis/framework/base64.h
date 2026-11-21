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

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// RFC 4648 base64 (standard alphabet, '=' padding), byte-for-byte compatible with
// juce::Base64 so presets saved by earlier builds decode identically.
namespace modulith::base64 {
  std::string encode(const void* data, size_t size);

  // Decodes until the end of the text or the first invalid character (as juce::Base64
  // did); returns false if decoding stopped early. Bytes decoded so far are kept.
  bool decode(const std::string& text, std::vector<uint8_t>& result);
} // namespace modulith::base64
