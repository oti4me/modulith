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

#include "fm6_voice.h"

#include <algorithm>

namespace modulith::patch {
  namespace {
    constexpr uint8_t kSysexStart = 0xf0;
    constexpr uint8_t kSysexEnd = 0xf7;
    constexpr uint8_t kYamaha = 0x43;
    constexpr int kBulkSize = 4096; // 32 packed voices of 128 bytes
    constexpr int kSingleSize = 155; // one unpacked voice

    uint8_t checksum(const uint8_t* data, int size) {
      int sum = 0;
      for (int i = 0; i < size; ++i)
        sum += data[i];
      return static_cast<uint8_t>((128 - (sum & 127)) & 127);
    }

    void readBulk(const uint8_t* data, std::vector<Fm6Voice>& voices) {
      for (int v = 0; v < 32; ++v)
        voices.push_back(fm6::unpackVoice(data + v * 128));
    }

    Fm6Voice readSingle(const uint8_t* data) {
      Fm6Voice voice = {};
      for (int i = 0; i < kSingleSize; ++i)
        voice[static_cast<size_t>(i)] = static_cast<uint8_t>(data[i] & 0x7f);
      voice[155] = 0x3f;
      fm6::sanitise(voice.data());
      return voice;
    }
  } // namespace

  Fm6Voice fm6VoiceFromState(const json& state) {
    Fm6Voice voice = fm6::initVoice();
    if (!state.is_object() || state.count("voice") == 0 || !state["voice"].is_array())
      return voice;
    const json& values = state["voice"];
    size_t count = std::min<size_t>(values.size(), fm6::kPatchSize);
    for (size_t i = 0; i < count; ++i) {
      if (values[i].is_number()) {
        double value = values[i].get<double>();
        if (value == value) // not NaN
          voice[i] = static_cast<uint8_t>(std::clamp(value, 0.0, 127.0));
      }
    }
    // A 155-value voice (no operator switches) plays every operator.
    if (count < fm6::kPatchSize)
      voice[155] = 0x3f;
    fm6::sanitise(voice.data());
    return voice;
  }

  json fm6VoiceToState(const Fm6Voice& voice) {
    json values = json::array();
    for (uint8_t value : voice)
      values.push_back(static_cast<int>(value));
    json state = json::object();
    state["voice"] = values;
    return state;
  }

  std::string fm6VoiceName(const Fm6Voice& voice) {
    std::string name;
    for (int i = 145; i < 155; ++i) {
      char c = static_cast<char>(voice[static_cast<size_t>(i)]);
      name += c >= 32 && c <= 126 ? c : ' ';
    }
    while (!name.empty() && name.back() == ' ')
      name.pop_back();
    return name;
  }

  void setFm6VoiceName(Fm6Voice& voice, const std::string& name) {
    for (int i = 0; i < 10; ++i) {
      char c = i < static_cast<int>(name.size()) ? name[static_cast<size_t>(i)] : ' ';
      voice[static_cast<size_t>(145 + i)] = static_cast<uint8_t>(c >= 32 && c <= 126 ? c : ' ');
    }
  }

  Fm6SysexResult readFm6Sysex(const std::vector<uint8_t>& data) {
    Fm6SysexResult result;
    const int size = static_cast<int>(data.size());
    // A bare bulk block (some librarians save just the voice data).
    if (size == kBulkSize && data[0] != kSysexStart) {
      readBulk(data.data(), result.voices);
      return result;
    }
    for (int start = 0; start + 6 <= size; ++start) {
      if (data[static_cast<size_t>(start)] != kSysexStart || data[static_cast<size_t>(start + 1)] != kYamaha)
        continue;
      const uint8_t* header = data.data() + start;
      // Status: 0n (a dump on channel n). Format 9 (32 voices) or 0 (one voice), then the size.
      if ((header[2] & 0xf0) != 0)
        continue;
      int format = header[3];
      int count = (header[4] << 7) | header[5];
      const uint8_t* body = header + 6;
      int available = size - (start + 6);
      if (format == 9 && count == kBulkSize && available >= kBulkSize) {
        if (available > kBulkSize && body[kBulkSize] != checksum(body, kBulkSize))
          result.bad_checksums++;
        readBulk(body, result.voices);
        start += 6 + kBulkSize;
      }
      else if (format == 0 && count == kSingleSize && available >= kSingleSize) {
        if (available > kSingleSize && body[kSingleSize] != checksum(body, kSingleSize))
          result.bad_checksums++;
        result.voices.push_back(readSingle(body));
        start += 6 + kSingleSize;
      }
    }
    if (result.voices.empty())
      result.error = data.empty() ? "The file is empty." : "No six-operator voices were found in this file.";
    return result;
  }

  std::vector<uint8_t> writeFm6SingleVoice(const Fm6Voice& voice) {
    std::vector<uint8_t> message = { kSysexStart, kYamaha, 0x00, 0x00, 0x01, 0x1b };
    for (int i = 0; i < kSingleSize; ++i)
      message.push_back(static_cast<uint8_t>(voice[static_cast<size_t>(i)] & 0x7f));
    message.push_back(checksum(message.data() + 6, kSingleSize));
    message.push_back(kSysexEnd);
    return message;
  }
} // namespace modulith::patch
