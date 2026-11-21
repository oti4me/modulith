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

#include "base64.h"

namespace modulith::base64 {
  namespace {
    constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    constexpr uint8_t kPad = 64;
    constexpr uint8_t kInvalid = 255;

    uint8_t decodeChar(char c) {
      if (c >= 'A' && c <= 'Z')
        return static_cast<uint8_t>(c - 'A');
      if (c >= 'a' && c <= 'z')
        return static_cast<uint8_t>(c - 'a' + 26);
      if (c >= '0' && c <= '9')
        return static_cast<uint8_t>(c - '0' + 52);
      if (c == '+')
        return 62;
      if (c == '/')
        return 63;
      if (c == '=')
        return kPad;
      return kInvalid;
    }
  } // namespace

  std::string encode(const void* data, size_t size) {
    const auto* source = static_cast<const uint8_t*>(data);
    std::string result;
    result.reserve(((size + 2) / 3) * 4);

    for (size_t i = 0; i < size; i += 3) {
      uint32_t chunk = static_cast<uint32_t>(source[i]) << 16;
      if (i + 1 < size)
        chunk |= static_cast<uint32_t>(source[i + 1]) << 8;
      if (i + 2 < size)
        chunk |= source[i + 2];

      result += kAlphabet[(chunk >> 18) & 0x3f];
      result += kAlphabet[(chunk >> 12) & 0x3f];
      result += i + 1 < size ? kAlphabet[(chunk >> 6) & 0x3f] : '=';
      result += i + 2 < size ? kAlphabet[chunk & 0x3f] : '=';
    }
    return result;
  }

  bool decode(const std::string& text, std::vector<uint8_t>& result) {
    result.reserve(result.size() + (text.size() / 4) * 3);
    size_t position = 0;
    while (position < text.size()) {
      uint8_t values[4];
      for (int i = 0; i < 4; ++i) {
        if (position >= text.size())
          return false;
        values[i] = decodeChar(text[position++]);
        if (values[i] == kInvalid || (values[i] == kPad && i <= 1))
          return false;
      }

      result.push_back(static_cast<uint8_t>((values[0] << 2) | (values[1] >> 4)));
      if (values[2] < kPad) {
        result.push_back(static_cast<uint8_t>((values[1] << 4) | (values[2] >> 2)));
        if (values[3] < kPad)
          result.push_back(static_cast<uint8_t>((values[2] << 6) | values[3]));
      }
    }
    return true;
  }
} // namespace modulith::base64
