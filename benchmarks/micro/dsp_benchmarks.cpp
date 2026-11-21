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

// Micro-benchmarks for modulith_dsp (P0 item 3, docs/06-performance-plan.md). Links only
// the DSP library. Each processor gets a noise buffer on its audio input and constants on
// the rest, then process(kMaxBufferSize) is timed; items/s is samples per second.
//
//   build/<preset>/benchmarks/micro/modulith_dsp_benchmarks [--benchmark_filter=Filter]
//   ... --benchmark_out=micro.json --benchmark_out_format=json   (see scripts/bench.py)

#include <benchmark/benchmark.h>

#include "compressor.h"
#include "comb_filter.h"
#include "delay.h"
#include "digital_svf.h"
#include "diode_filter.h"
#include "dirty_filter.h"
#include "distortion.h"
#include "formant_filter.h"
#include "fourier_transform.h"
#include "futils.h"
#include "ladder_filter.h"
#include "phaser.h"
#include "phaser_filter.h"
#include "reverb.h"
#include "sallen_key_filter.h"
#include "sound_engine.h"
#include "synth_filter.h"
#include "synth_parameters.h"
#include "value.h"

#include <map>
#include <memory>
#include <random>
#include <vector>

using namespace modulith;

namespace {
  constexpr int kSampleRate = 44100;
  constexpr int kWarmUpBlocks = 32;

  // Inputs and the processor they feed must outlive the benchmark loop.
  struct Bench {
      Output audio;
      std::vector<std::unique_ptr<Value>> values;

      void wire(Processor& processor, const std::map<int, float>& settings) {
        audio.ensureBufferSize(kMaxBufferSize);
        std::mt19937 random(1);
        std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
        for (int i = 0; i < kMaxBufferSize; ++i)
          audio.buffer[i] = poly_float(noise(random), noise(random), noise(random), noise(random));

        processor.plug(&audio, 0);
        for (int i = 1; i < processor.numInputs(); ++i) {
          auto found = settings.find(i);
          values.push_back(std::make_unique<Value>(found == settings.end() ? 0.0f : found->second));
          processor.plug(values.back().get(), i);
        }
        processor.setSampleRate(kSampleRate);
        for (int i = 0; i < kWarmUpBlocks; ++i)
          processor.process(kMaxBufferSize);
      }
  };

  void run(benchmark::State& state, Processor& processor, const std::map<int, float>& settings = {}) {
    Bench bench;
    bench.wire(processor, settings);
    for (auto _ : state) {
      processor.process(kMaxBufferSize);
      benchmark::DoNotOptimize(processor.output()->buffer);
      benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * kMaxBufferSize);
  }

  const std::map<int, float> kFilterSettings = {
    { SynthFilter::kMidiCutoff, 60.0f }, { SynthFilter::kResonance, 0.5f }, { SynthFilter::kDriveGain, 1.0f },
    { SynthFilter::kPassBlend, 0.5f },   { SynthFilter::kInterpolateX, 0.5f }, { SynthFilter::kInterpolateY, 0.5f },
  };
} // namespace

// --- Filters ------------------------------------------------------------------------------
static void BM_Filter_DigitalSvf(benchmark::State& state) {
  DigitalSvf filter;
  run(state, filter, kFilterSettings);
}
static void BM_Filter_Ladder(benchmark::State& state) {
  LadderFilter filter;
  run(state, filter, kFilterSettings);
}
static void BM_Filter_Diode(benchmark::State& state) {
  DiodeFilter filter;
  run(state, filter, kFilterSettings);
}
static void BM_Filter_Dirty(benchmark::State& state) {
  DirtyFilter filter;
  run(state, filter, kFilterSettings);
}
static void BM_Filter_SallenKey(benchmark::State& state) {
  SallenKeyFilter filter;
  run(state, filter, kFilterSettings);
}
static void BM_Filter_Formant(benchmark::State& state) {
  FormantFilter filter;
  run(state, filter, kFilterSettings);
}
static void BM_Filter_Comb(benchmark::State& state) {
  CombFilter filter(5000);
  run(state, filter, kFilterSettings);
}
static void BM_Filter_Phaser(benchmark::State& state) {
  PhaserFilter filter(false);
  run(state, filter, kFilterSettings);
}
BENCHMARK(BM_Filter_DigitalSvf);
BENCHMARK(BM_Filter_Ladder);
BENCHMARK(BM_Filter_Diode);
BENCHMARK(BM_Filter_Dirty);
BENCHMARK(BM_Filter_SallenKey);
BENCHMARK(BM_Filter_Formant);
BENCHMARK(BM_Filter_Comb);
BENCHMARK(BM_Filter_Phaser);

// --- Effects ------------------------------------------------------------------------------
static void BM_Effect_Reverb(benchmark::State& state) {
  Reverb reverb;
  run(state, reverb);
}
static void BM_Effect_Compressor(benchmark::State& state) {
  Compressor compressor(1.0f, 10.0f, 1.0f, 10.0f);
  run(state, compressor);
}
static void BM_Effect_MultibandCompressor(benchmark::State& state) {
  MultibandCompressor compressor;
  run(state, compressor);
}
static void BM_Effect_StereoDelay(benchmark::State& state) {
  StereoDelay delay(10000);
  run(state, delay);
}
static void BM_Effect_Distortion(benchmark::State& state) {
  Distortion distortion;
  run(state, distortion);
}
static void BM_Effect_Phaser(benchmark::State& state) {
  Phaser phaser;
  run(state, phaser);
}
BENCHMARK(BM_Effect_Reverb);
BENCHMARK(BM_Effect_Compressor);
BENCHMARK(BM_Effect_MultibandCompressor);
BENCHMARK(BM_Effect_StereoDelay);
BENCHMARK(BM_Effect_Distortion);
BENCHMARK(BM_Effect_Phaser);

// --- FFT ----------------------------------------------------------------------------------
static void BM_FFT_RoundTrip2048(benchmark::State& state) {
  constexpr int kBits = 11;
  FourierTransform transform(kBits);
  std::vector<float> data(2 << kBits, 0.0f);
  std::mt19937 random(1);
  std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
  for (int i = 0; i < (1 << kBits); ++i)
    data[i] = noise(random);
  for (auto _ : state) {
    transform.transformRealForward(data.data());
    transform.transformRealInverse(data.data());
    benchmark::DoNotOptimize(data.data());
  }
  state.SetItemsProcessed(state.iterations() * (1 << kBits));
}
BENCHMARK(BM_FFT_RoundTrip2048);

// --- Math (poly_float, 4 lanes x kMaxBufferSize) ------------------------------------------
template <poly_float (*function)(poly_float)>
static void runMath(benchmark::State& state, float low, float high) {
  std::vector<poly_float> values(kMaxBufferSize);
  std::mt19937 random(1);
  std::uniform_real_distribution<float> distribution(low, high);
  for (poly_float& value : values)
    value = poly_float(distribution(random), distribution(random), distribution(random), distribution(random));
  for (auto _ : state) {
    poly_float sum = 0.0f;
    for (const poly_float& value : values)
      sum += function(value);
    benchmark::DoNotOptimize(sum);
  }
  state.SetItemsProcessed(state.iterations() * kMaxBufferSize * poly_float::kSize);
}
static poly_float sin1(poly_float value) { return futils::sin1(value); }
static poly_float exp2(poly_float value) { return futils::exp2(value); }
static poly_float log2(poly_float value) { return futils::log2(value); }
static poly_float tanh(poly_float value) { return futils::tanh(value); }
static void BM_Math_Sin1(benchmark::State& state) { runMath<sin1>(state, 0.0f, 1.0f); }
static void BM_Math_Exp2(benchmark::State& state) { runMath<exp2>(state, -8.0f, 8.0f); }
static void BM_Math_Log2(benchmark::State& state) { runMath<log2>(state, 0.01f, 100.0f); }
static void BM_Math_Tanh(benchmark::State& state) { runMath<tanh>(state, -4.0f, 4.0f); }
BENCHMARK(BM_Math_Sin1);
BENCHMARK(BM_Math_Exp2);
BENCHMARK(BM_Math_Log2);
BENCHMARK(BM_Math_Tanh);

// --- Whole engine (sampler voice; wavetables need the engine layer) ------------------------
static void BM_Engine_Voices(benchmark::State& state) {
  SoundEngine engine;
  for (auto& control : engine.getControls())
    control.second->set(Parameters::getDetails(control.first).default_value);
  engine.getControls()["sample_on"]->set(1.0f);
  engine.getControls()["polyphony"]->set(32.0f);
  engine.setSampleRate(kSampleRate);
  engine.updateAllModulationSwitches();
  for (int i = 0; i < kWarmUpBlocks; ++i)
    engine.process(kMaxBufferSize);
  for (int voice = 0; voice < state.range(0); ++voice)
    engine.noteOn(48 + voice, 0.8f, 0, 0);

  for (auto _ : state) {
    engine.process(kMaxBufferSize);
    benchmark::DoNotOptimize(engine.output(0)->buffer);
  }
  state.SetItemsProcessed(state.iterations() * kMaxBufferSize);
}
BENCHMARK(BM_Engine_Voices)->Arg(1)->Arg(8)->Arg(32);
