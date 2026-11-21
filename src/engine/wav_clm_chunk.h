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

#include "juce_engine.h"

namespace modulith {

  // Wavetable WAV files carry a "clm " chunk (e.g. "<!>2048 ...") that tells wavetable
  // synths the frame size. JUCE's WavAudioFormat doesn't write custom chunks, so the file
  // is written normally and the chunk is spliced in afterwards, just before the "data"
  // chunk. The chunk payload is the UTF-8 text plus a null terminator, padded to an even
  // length, matching the layout of the JUCE patch this replaces.
  namespace wav_clm_chunk {
    inline uint32 readUint32(const uint8* data) {
      return (uint32)data[0] | ((uint32)data[1] << 8) | ((uint32)data[2] << 16) | ((uint32)data[3] << 24);
    }

    inline void writeUint32(uint8* data, uint32 value) {
      data[0] = (uint8)(value & 0xff);
      data[1] = (uint8)((value >> 8) & 0xff);
      data[2] = (uint8)((value >> 16) & 0xff);
      data[3] = (uint8)((value >> 24) & 0xff);
    }

    // Returns the WAV bytes with the chunk inserted, or an empty block if `wav` isn't a
    // well-formed RIFF/WAVE file with a "data" chunk.
    inline MemoryBlock insertClmChunk(const MemoryBlock& wav, const String& clm_text) {
      const uint8* bytes = static_cast<const uint8*>(wav.getData());
      size_t size = wav.getSize();
      if (size < 12 || memcmp(bytes, "RIFF", 4) != 0 || memcmp(bytes + 8, "WAVE", 4) != 0)
        return {};

      size_t position = 12;
      size_t data_chunk_position = 0;
      while (position + 8 <= size) {
        uint32 chunk_size = readUint32(bytes + position + 4);
        if (memcmp(bytes + position, "data", 4) == 0) {
          data_chunk_position = position;
          break;
        }
        position += 8 + chunk_size + (chunk_size & 1);
      }
      if (data_chunk_position == 0)
        return {};

      MemoryOutputStream payload;
      payload.writeString(clm_text);
      if (payload.getDataSize() & 1)
        payload.writeByte(0);

      MemoryOutputStream chunk;
      chunk.write("clm ", 4);
      chunk.writeInt((int)payload.getDataSize());
      chunk.write(payload.getData(), payload.getDataSize());

      MemoryBlock result;
      result.append(bytes, data_chunk_position);
      result.append(chunk.getData(), chunk.getDataSize());
      result.append(bytes + data_chunk_position, size - data_chunk_position);

      uint8* result_bytes = static_cast<uint8*>(result.getData());
      writeUint32(result_bytes + 4, (uint32)(result.getSize() - 8));
      return result;
    }

    inline bool addToFile(const File& file, const String& clm_text) {
      MemoryBlock wav;
      if (!file.loadFileAsData(wav))
        return false;

      MemoryBlock with_chunk = insertClmChunk(wav, clm_text);
      if (with_chunk.isEmpty())
        return false;

      return file.replaceWithData(with_chunk.getData(), with_chunk.getSize());
    }
  } // namespace wav_clm_chunk
} // namespace modulith
