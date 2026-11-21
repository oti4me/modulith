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

// Engine v2 voice graph (E3): oversampling, FM loops between generators, mixing, and a full
// Phase Plant style topology (chains with inserts → lanes → master).

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "graph_engine.h"
#include "node_library.h"
#include "program.h"
#include "synth_oscillator.h"
#include "wave_frame.h"
#include "wavetable.h"

#include <cmath>
#include <vector>

using namespace modulith;
using namespace modulith::graph;

namespace {
  constexpr int kSampleRate = 48000;
  constexpr int kBlock = 128;

  struct Rig {
      GraphEngine engine;
      explicit Rig(int oversample = 1) {
        engine.setSampleRate(kSampleRate);
        engine.setOversample(oversample);
        engine.voices().setPolyphony(8);
      }
      std::shared_ptr<Node> make(const NodeType& type, std::string id) {
        auto node = createNode(type, std::move(id));
        node->prepare(engine.prepareInfo());
        return node;
      }
      void publish(const GraphSpec& spec) {
        CompileResult result = compileProgram(spec, engine.latestProgram(), engine.voiceSignals());
        INFO(result.error);
        REQUIRE(result.program);
        engine.publish(std::move(result.program));
      }
      std::vector<float> render(int blocks, int channel = 0) {
        std::vector<float> samples;
        for (int b = 0; b < blocks; ++b) {
          engine.process(kBlock);
          for (int i = 0; i < kBlock; ++i)
            samples.push_back(engine.output().buffer[i][channel]);
        }
        return samples;
      }
  };

  void loadSaw(Node& oscillator) {
    WaveFrame frame;
    for (int i = 0; i < WaveFrame::kWaveformSize; ++i)
      frame.time_domain[i] = 2.0f * i / WaveFrame::kWaveformSize - 1.0f;
    frame.toFrequencyDomain();
    nodeWavetable(oscillator)->setNumFrames(1);
    nodeWavetable(oscillator)->loadWaveFrame(&frame);
  }

  void setParam(Node& node, const char* name, float value) {
    int index = node.findParam(name);
    INFO(name);
    REQUIRE(index >= 0);
    node.param(index).set(value);
  }

  GraphSpec::NodeEntry entry(std::shared_ptr<Node> node, std::vector<GraphSpec::Source> inputs = {},
                             std::vector<GraphSpec::Send> sends = {}) {
    GraphSpec::NodeEntry e;
    e.node = std::move(node);
    e.inputs = std::move(inputs);
    e.sends = std::move(sends);
    return e;
  }

  float rms(const std::vector<float>& samples, size_t from = 0) {
    double sum = 0.0;
    for (size_t i = from; i < samples.size(); ++i)
      sum += samples[i] * samples[i];
    return static_cast<float>(std::sqrt(sum / std::max<size_t>(1, samples.size() - from)));
  }

  float frequencyOf(const std::vector<float>& samples, size_t from) {
    int crossings = 0;
    for (size_t i = from + 1; i < samples.size(); ++i)
      crossings += (samples[i - 1] < 0.0f) != (samples[i] < 0.0f);
    return crossings / (2.0f * (samples.size() - from) / kSampleRate);
  }

  std::vector<float> renderSaw(int oversample) {
    Rig rig(oversample);
    auto osc = rig.make(wavetableOscillatorType(), "osc1");
    loadSaw(*osc);
    GraphSpec spec;
    spec.buses = { "out" };
    spec.output_bus = "out";
    spec.nodes = { entry(osc, {}, { { 0, "out" } }) };
    rig.publish(spec);
    rig.engine.voices().noteOn(69, 1.0f, 0, 0);
    return rig.render(kSampleRate / kBlock);
  }
} // namespace

TEST_CASE("voice graph: oversampling keeps pitch and level, and decimates to the host rate", "[voicegraph]") {
  std::vector<float> base = renderSaw(1);
  for (int oversample : { 2, 4, 8 }) {
    INFO(oversample);
    std::vector<float> over = renderSaw(oversample);
    REQUIRE(over.size() == base.size());
    CHECK_THAT(frequencyOf(over, 2000), Catch::Matchers::WithinRel(440.0, 0.02));
    CHECK_THAT(rms(over, 2000), Catch::Matchers::WithinRel(rms(base, 2000), 0.1f));
  }

  // High sample rates halve the oversampling, as upstream did.
  GraphEngine engine;
  engine.setSampleRate(96000);
  engine.setOversample(4);
  CHECK(engine.oversample() == 2);
}

TEST_CASE("voice graph: two oscillators can FM each other through a feedback input", "[voicegraph]") {
  auto render = [](bool fm) {
    Rig rig;
    auto a = rig.make(wavetableOscillatorType(), "osc1");
    auto b = rig.make(wavetableOscillatorType(), "osc2");
    loadSaw(*a);
    loadSaw(*b);
    if (fm) {
      setParam(*a, "distortion_type", SynthOscillator::kFmOscillatorA);
      setParam(*a, "distortion_amount", 0.6f);
      setParam(*b, "distortion_type", SynthOscillator::kFmOscillatorA);
      setParam(*b, "distortion_amount", 0.6f);
    }
    GraphSpec spec;
    spec.buses = { "out" };
    spec.output_bus = "out";
    // osc1 is FMed by osc2 and osc2 by osc1: one of the two inputs becomes feedback.
    spec.nodes = { entry(a, { {}, { "osc2", kGeneratorRaw } }, { { kGeneratorLevelled, "out" } }),
                   entry(b, { {}, { "osc1", kGeneratorRaw } }, { { kGeneratorLevelled, "out" } }) };
    rig.publish(spec);
    rig.engine.voices().noteOn(60, 1.0f, 0, 0);
    return rig.render(60);
  };
  std::vector<float> plain = render(false);
  std::vector<float> fm = render(true);
  float difference = 0.0f;
  for (size_t i = 0; i < fm.size(); ++i) {
    REQUIRE(std::isfinite(fm[i]));
    difference = std::max(difference, std::abs(fm[i] - plain[i]));
  }
  CHECK(difference > 0.05f);
}

TEST_CASE("voice graph: the gain node pans and mutes", "[voicegraph]") {
  Rig rig;
  auto osc = rig.make(wavetableOscillatorType(), "osc1");
  loadSaw(*osc);
  auto gain = rig.make(gainType(Polyphony::kPoly), "out1");
  setParam(*gain, "pan", -1.0f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(osc), entry(gain, { { "osc1" } }, { { 0, "out" } }) };
  rig.publish(spec);
  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  rig.render(4);
  CHECK(rms(rig.render(10, 0)) > 0.1f);
  CHECK(rms(rig.render(10, 1)) == 0.0f);

  setParam(*gain, "mute", 1.0f);
  rig.render(2);
  CHECK(rms(rig.render(10, 0)) == 0.0f);
}

TEST_CASE("voice graph: chains with inserts feed lanes that feed the master", "[voicegraph]") {
  Rig rig(2);
  auto pitch = rig.make(voicePitchType(), "voice");
  auto env = rig.make(envelopeType(), "env1");
  auto osc1 = rig.make(wavetableOscillatorType(), "osc1");
  auto osc2 = rig.make(wavetableOscillatorType(), "osc2");
  loadSaw(*osc1);
  loadSaw(*osc2);
  setParam(*osc2, "transpose", 7.0f);
  auto chain_sum = rig.make(gainType(Polyphony::kPoly), "chain1_in");
  auto filter = rig.make(filterType(FilterModel::kLadder, Polyphony::kPoly), "flt1");
  auto drive = rig.make(distortionType(Polyphony::kPoly), "dist1");
  auto out1 = rig.make(gainType(Polyphony::kPoly), "chain1_out");
  auto osc3 = rig.make(wavetableOscillatorType(), "osc3");
  loadSaw(*osc3);
  setParam(*osc3, "transpose", -12.0f);
  auto reverb = rig.make(reverbType(), "fx1");
  auto delay = rig.make(delayType(), "fx2");
  auto lane_b_gain = rig.make(gainType(Polyphony::kMono), "laneB");
  auto master_eq = rig.make(equalizerType(), "master_eq");
  auto master = rig.make(gainType(Polyphony::kMono), "master");

  GraphSpec spec;
  spec.buses = { "chain1", "laneA", "laneB", "master", "out" };
  spec.output_bus = "out";
  spec.nodes = {
    entry(pitch),
    entry(env),
    // Chain 1: two oscillators summed through a bus-free mixer input, filtered, driven.
    entry(osc1, { { "voice" } }),
    entry(osc2, { { "voice" } }),
    entry(chain_sum, { { "osc1" } }),
    entry(filter, { { "chain1_in" }, { "voice" } }),
    entry(drive, { { "flt1" } }),
    entry(out1, { { "dist1" } }, { { 0, "laneA" } }),
    // osc2 goes straight to lane B; osc3 to both lanes.
    entry(osc3, { { "voice" } }, { { 0, "laneA" }, { 0, "laneB" } }),
    // Lane A: reverb → delay → master. Lane B: fader → master.
    entry(reverb, { { "", 0, "laneA" } }, {}),
    entry(delay, { { "fx1" } }, { { 0, "master" } }),
    entry(lane_b_gain, { { "", 0, "laneB" } }, { { 0, "master" } }),
    entry(master_eq, { { "", 0, "master" } }),
    entry(master, { { "master_eq" } }, { { 0, "out" } }),
  };
  spec.nodes[3].sends = { { 0, "laneB" } };
  GraphSpec::RoutingEntry amp;
  amp.routing = std::make_shared<Routing>("amp");
  amp.routing->amount().set(1.0f);
  amp.source_node = "env1";
  amp.target_node = "chain1_out";
  amp.target_param = "gain";
  spec.routings = { amp };
  setParam(*out1, "gain", 0.0f);
  rig.publish(spec);

  rig.engine.voices().noteOn(48, 0.8f, 0, 0);
  rig.engine.voices().noteOn(55, 0.8f, 0, 0);
  std::vector<float> out = rig.render(100);
  for (float sample : out)
    REQUIRE(std::isfinite(sample));
  CHECK(rms(out, 4000) > 0.05f);
  rig.engine.voices().allNotesOff(0);
  rig.render(200);
  CHECK(rig.engine.numActiveVoices() == 0);
}

TEST_CASE("voice graph: CPU meters report per node and in total while enabled", "[voicegraph]") {
  Rig rig;
  auto osc = rig.make(wavetableOscillatorType(), "osc1");
  loadSaw(*osc);
  setParam(*osc, "unison_voices", 8.0f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(osc, {}, { { 0, "out" } }) };
  rig.publish(spec);
  rig.engine.voices().noteOn(60, 1.0f, 0, 0);

  rig.render(64);
  CHECK(rig.engine.cpuLoad() > 0.0f);
  CHECK(osc->cpuLoad() == 0.0f);

  rig.engine.setMetering(true);
  rig.render(64);
  CHECK(osc->cpuLoad() > 0.0f);
  CHECK(osc->cpuLoad() < 1.0f);
}
