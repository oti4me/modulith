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

// Tests for modulith_dsp that link nothing but the DSP library (no JUCE): they build in
// seconds and prove the engine stays JUCE-free.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "base64.h"
#include "effect_rack.h"
#include "fourier_transform.h"
#include "operators.h"
#include "processor_router.h"
#include "sound_engine.h"
#include "synth_parameters.h"
#include "utils.h"

#include <cmath>
#include <random>
#include <set>
#include <vector>

using namespace modulith;

TEST_CASE("base64 matches RFC 4648 test vectors", "[base64]") {
  const std::pair<std::string, std::string> vectors[] = {
    { "", "" },        { "f", "Zg==" },        { "fo", "Zm8=" }, // codespell:ignore
    { "foo", "Zm9v" }, { "foob", "Zm9vYg==" }, { "fooba", "Zm9vYmE=" }, { "foobar", "Zm9vYmFy" },
  };
  for (const auto& [plain, encoded] : vectors) {
    CHECK(base64::encode(plain.data(), plain.size()) == encoded);
    std::vector<uint8_t> decoded;
    CHECK(base64::decode(encoded, decoded));
    CHECK(std::string(decoded.begin(), decoded.end()) == plain);
  }
}

TEST_CASE("base64 stops at invalid input and keeps what it decoded", "[base64]") {
  std::vector<uint8_t> decoded;
  CHECK_FALSE(base64::decode("Zm9v!!!!", decoded));
  CHECK(std::string(decoded.begin(), decoded.end()) == "foo");
}

TEST_CASE("16-bit PCM survives float conversion exactly", "[utils]") {
  // Saved samples and wavetables go float -> pcm; a pcm -> float -> pcm cycle must be
  // lossless (D-013).
  std::vector<int16_t> pcm;
  for (int value = -32767; value <= 32767; ++value)
    pcm.push_back(static_cast<int16_t>(value));
  std::vector<float> floats(pcm.size());
  std::vector<int16_t> round_trip(pcm.size());
  utils::pcmToFloatData(floats.data(), pcm.data(), static_cast<int>(pcm.size()));
  utils::floatToPcmData(round_trip.data(), floats.data(), static_cast<int>(pcm.size()));
  CHECK(round_trip == pcm);
}

TEST_CASE("FFT forward then inverse reproduces the signal", "[fft]") {
  constexpr int kBits = 11;
  constexpr int kSize = 1 << kBits;
  FourierTransform transform(kBits);

  std::mt19937 random(42);
  std::uniform_real_distribution<float> distribution(-1.0f, 1.0f);
  std::vector<float> original(kSize);
  for (float& sample : original)
    sample = distribution(random);

  std::vector<float> data(2 * kSize, 0.0f);
  std::copy(original.begin(), original.end(), data.begin());
  transform.transformRealForward(data.data());
  transform.transformRealInverse(data.data());

  for (int i = 0; i < kSize; ++i)
    REQUIRE_THAT(data[i], Catch::Matchers::WithinAbs(original[i], 1e-5));
}

TEST_CASE("FFT packing: DC at data[0], Nyquist at data[size], upper half zero", "[fft]") {
  // The layout every backend must produce (vDSP's packed real transform, scaled to a plain
  // DFT): the wavetable code depends on it.
  constexpr int kBits = 8;
  constexpr int kSize = 1 << kBits;
  FourierTransform transform(kBits);

  std::vector<float> data(2 * kSize, 0.0f);
  for (int i = 0; i < kSize; ++i)
    data[i] = 1.0f + ((i % 2) ? -0.5f : 0.5f); // DC 1 plus a Nyquist component of 0.5
  std::vector<float> original(data.begin(), data.begin() + kSize);
  transform.transformRealForward(data.data());

  CHECK_THAT(data[0], Catch::Matchers::WithinAbs(kSize, 1e-3)); // DC
  CHECK_THAT(data[1], Catch::Matchers::WithinAbs(0.0f, 1e-6)); // no DC imaginary
  CHECK_THAT(data[kSize], Catch::Matchers::WithinAbs(0.5f * kSize, 1e-3)); // Nyquist
  CHECK_THAT(data[kSize + 1], Catch::Matchers::WithinAbs(0.0f, 1e-6));
  for (int i = 2; i < kSize; ++i)
    REQUIRE_THAT(data[i], Catch::Matchers::WithinAbs(0.0f, 1e-3));

  transform.transformRealInverse(data.data());
  for (int i = 0; i < kSize; ++i)
    REQUIRE_THAT(data[i], Catch::Matchers::WithinAbs(original[i], 1e-5));
}

TEST_CASE("FFT puts a cosine in its bin", "[fft]") {
  constexpr int kBits = 10;
  constexpr int kSize = 1 << kBits;
  constexpr int kBin = 17;
  FourierTransform transform(kBits);

  std::vector<float> data(2 * kSize, 0.0f);
  for (int i = 0; i < kSize; ++i)
    data[i] = std::cos(2.0f * kPi * kBin * i / kSize);
  transform.transformRealForward(data.data());

  auto magnitude = [&](int bin) { return std::hypot(data[2 * bin], data[2 * bin + 1]); };
  CHECK(magnitude(kBin) > 100.0f * magnitude(kBin + 3));
  CHECK(magnitude(kBin) > 100.0f * magnitude(kBin - 3));
}

TEST_CASE("ParameterRegistry: the engine's registry is the classic set, and Parameters forwards to it",
          "[parameters]") {
  SoundEngine engine;
  const ParameterRegistry& registry = engine.parameters();
  CHECK(&registry == &ParameterRegistry::classic());
  CHECK(registry.getNumParameters() == Parameters::getNumParameters());
  CHECK(registry.getNumParameters() > 700);

  // Every engine control is a registered parameter, and the index order is stable.
  for (auto& control : engine.getControls())
    CHECK(registry.isParameter(control.first));
  for (int i = 0; i < registry.getNumParameters(); ++i)
    CHECK(registry.getDetails(i) == Parameters::getDetails(i));
  CHECK(registry.getDetails("filter_1_cutoff").max == 136.0f);
}

TEST_CASE("ProcessorRouter takes ownership through the unique_ptr overloads", "[router]") {
  ProcessorRouter router(0, 1);
  cr::Add* added = router.addProcessor(std::make_unique<cr::Add>());
  REQUIRE(added != nullptr);
  CHECK(added->router() == &router);
  Processor* idle = router.addIdleProcessor(std::make_unique<cr::Add>());
  CHECK(idle != nullptr);
  // The router deletes both when it goes out of scope (debug builds report leaks).
}

TEST_CASE("EffectRack starts with the classic nine, one of each type", "[effects]") {
  Value bps(2.0f), keytrack(0.0f), order(0.0f);
  EffectRack rack(bps.output(), keytrack.output());
  REQUIRE(rack.instances().size() == constants::kNumEffects);
  CHECK(rack.usesLegacyOrder());

  std::set<std::string> ids;
  for (int i = 0; i < constants::kNumEffects; ++i) {
    const EffectInstance& instance = rack.instances()[i];
    constants::Effect kind = static_cast<constants::Effect>(i);
    CHECK(instance.kind == kind);
    CHECK(instance.type == EffectRack::typeName(kind));
    CHECK(ids.insert(instance.id).second);
    CHECK(rack.getEffect(kind) == instance.module);
    CHECK(rack.order()[i] == i);

    constants::Effect parsed = constants::kNumEffects == 0 ? kind : constants::kChorus;
    REQUIRE(EffectRack::kindFromTypeName(instance.type, parsed));
    CHECK(parsed == kind);
  }
  constants::Effect unused;
  CHECK_FALSE(EffectRack::kindFromTypeName("fx.unknown", unused));
}

TEST_CASE("EffectRack: the legacy order parameter reorders processing", "[effects]") {
  Value bps(2.0f), keytrack(0.0f);
  int reversed[constants::kNumEffects];
  for (int i = 0; i < constants::kNumEffects; ++i)
    reversed[i] = constants::kNumEffects - 1 - i;
  Value order(utils::encodeOrderToFloat(reversed, constants::kNumEffects));

  EffectRack rack(bps.output(), keytrack.output());
  Output audio;
  audio.ensureBufferSize(kMaxBufferSize);
  rack.plug(&audio, EffectRack::kAudio);
  rack.plug(&order, EffectRack::kOrder);
  rack.init(); // modules create and wire their controls here (SoundEngine does this)
  rack.setSampleRate(kDefaultSampleRate);
  rack.process(kMaxBufferSize);

  for (int i = 0; i < constants::kNumEffects; ++i)
    CHECK(rack.order()[i] == reversed[i]);
}

TEST_CASE("EffectRack passes audio through when every effect is off", "[effects]") {
  Value bps(2.0f), keytrack(0.0f), order(0.0f);
  EffectRack rack(bps.output(), keytrack.output());
  Output audio;
  audio.ensureBufferSize(kMaxBufferSize);
  for (int i = 0; i < kMaxBufferSize; ++i)
    audio.buffer[i] = poly_float(0.1f * (i % 7), -0.05f * (i % 5), 0.0f, 0.0f);
  rack.plug(&audio, EffectRack::kAudio);
  rack.plug(&order, EffectRack::kOrder);
  rack.init(); // modules create and wire their controls here (SoundEngine does this)
  rack.setSampleRate(kDefaultSampleRate);
  for (const EffectInstance& instance : rack.instances())
    CHECK(instance.on->value() == 0.0f);

  rack.process(kMaxBufferSize);
  for (int i = 0; i < kMaxBufferSize; ++i)
    REQUIRE(utils::equal(rack.output()->buffer[i], audio.buffer[i]));
}

TEST_CASE("SoundEngine renders a note without JUCE", "[engine]") {
  SoundEngine engine;
  for (auto& control : engine.getControls())
    control.second->set(Parameters::getDetails(control.first).default_value);
  // Wavetables are filled by the engine layer (WavetableCreator); the sampler builds its
  // default noise sample itself, so it is the sound source that needs no setup.
  engine.getControls()["sample_on"]->set(1.0f);
  engine.setSampleRate(kDefaultSampleRate);
  engine.updateAllModulationSwitches();

  for (int i = 0; i < 64; ++i)
    engine.process(kMaxBufferSize); // let parameter smoothing settle
  engine.noteOn(48, 0.8f, 0, 0);

  const auto* output = reinterpret_cast<const mono_float*>(engine.output(0)->buffer);
  double energy = 0.0;
  bool finite = true;
  for (int block = 0; block < 64; ++block) {
    engine.process(kMaxBufferSize);
    for (int i = 0; i < kMaxBufferSize * poly_float::kSize; ++i) {
      finite = finite && std::isfinite(output[i]);
      energy += static_cast<double>(output[i]) * output[i];
    }
  }
  CHECK(finite);
  CHECK(energy > 1.0);
}
