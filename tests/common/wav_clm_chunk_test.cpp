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

#include "JuceHeader.h"
#include "wav_clm_chunk.h"

namespace {
  MemoryBlock writeTestWav(int num_samples) {
    MemoryBlock result;
    {
      // The writer owns the stream and finalizes the WAV header when it is destroyed;
      // the stream writes straight into `result`.
      WavAudioFormat format;
      std::unique_ptr<OutputStream> output = std::make_unique<MemoryOutputStream>(result, false);
      auto options = AudioFormatWriterOptions{}.withSampleRate(44100.0).withNumChannels(1).withBitsPerSample(16);
      std::unique_ptr<AudioFormatWriter> writer = format.createWriterFor(output, options);
      std::vector<float> samples(num_samples);
      for (int i = 0; i < num_samples; ++i)
        samples[i] = std::sin(i * 0.01f) * 0.5f;
      const float* channel = samples.data();
      writer->writeFromFloatArrays(&channel, 1, num_samples);
    }
    return result;
  }

  String readClmChunk(const MemoryBlock& wav) {
    MemoryInputStream input(wav, false);
    if (input.readInt() != (int)ByteOrder::littleEndianInt("RIFF"))
      return "";
    int riff_size = input.readInt();
    if (input.readInt() != (int)ByteOrder::littleEndianInt("WAVE"))
      return "";

    int64 end = 8 + riff_size;
    while (!input.isExhausted() && input.getPosition() < end) {
      int label = input.readInt();
      int size = input.readInt();
      if (label == (int)ByteOrder::littleEndianInt("clm ")) {
        MemoryBlock block;
        input.readIntoMemoryBlock(block, size);
        return block.toString();
      }
      input.setPosition(input.getPosition() + size + (size & 1));
    }
    return "";
  }
} // namespace

class WavClmChunkTest : public UnitTest {
  public:
    WavClmChunkTest() : UnitTest("Wav Clm Chunk", "Common") { }

    void runTest() override {
      const String clm = "<!>2048 20000000 wavetable (modulith)";

      beginTest("Inserts chunk and keeps audio readable");
      MemoryBlock wav = writeTestWav(2048 * 4);
      MemoryBlock with_chunk = modulith::wav_clm_chunk::insertClmChunk(wav, clm);
      expect(!with_chunk.isEmpty());
      expect(readClmChunk(with_chunk) == clm);

      auto riff_size = modulith::wav_clm_chunk::readUint32(static_cast<const uint8*>(with_chunk.getData()) + 4);
      expectEquals((int64)riff_size, (int64)with_chunk.getSize() - 8);
      expect((with_chunk.getSize() - wav.getSize()) % 2 == 0);

      WavAudioFormat format;
      std::unique_ptr<AudioFormatReader> original(
          format.createReaderFor(new MemoryInputStream(wav, false), true));
      std::unique_ptr<AudioFormatReader> modified(
          format.createReaderFor(new MemoryInputStream(with_chunk, false), true));
      expect(original != nullptr && modified != nullptr);
      if (original && modified) {
        expectEquals(modified->lengthInSamples, original->lengthInSamples);
        AudioBuffer<float> a(1, (int)original->lengthInSamples), b(1, (int)modified->lengthInSamples);
        original->read(&a, 0, a.getNumSamples(), 0, true, true);
        modified->read(&b, 0, b.getNumSamples(), 0, true, true);
        bool equal = true;
        for (int i = 0; i < a.getNumSamples(); ++i)
          equal = equal && a.getSample(0, i) == b.getSample(0, i);
        expect(equal, "audio samples must be unchanged");
      }

      beginTest("Rejects non-WAV data");
      MemoryBlock junk("not a wav file", 14);
      expect(modulith::wav_clm_chunk::insertClmChunk(junk, clm).isEmpty());
    }
};

static WavClmChunkTest wav_clm_chunk_test;
