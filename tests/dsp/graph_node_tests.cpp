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

// Engine v2 node library (E2): every registered type renders, and the real kernels behave
// as their upstream modules did.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "graph_engine.h"
#include "node_library.h"
#include "program.h"
#include "wave_frame.h"
#include "wavetable.h"

#include <cmath>
#include <set>
#include <vector>

using namespace modulith;
using namespace modulith::graph;

namespace {
  constexpr int kSampleRate = 48000;
  constexpr int kBlock = 128;

  struct NodeRig {
      GraphEngine engine;

      NodeRig() {
        engine.setSampleRate(kSampleRate);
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
    Wavetable* wavetable = nodeWavetable(oscillator);
    REQUIRE(wavetable);
    wavetable->setNumFrames(1);
    wavetable->loadWaveFrame(&frame);
  }

  float rms(const std::vector<float>& samples, size_t from = 0) {
    double sum = 0.0;
    for (size_t i = from; i < samples.size(); ++i)
      sum += samples[i] * samples[i];
    return static_cast<float>(std::sqrt(sum / std::max<size_t>(1, samples.size() - from)));
  }

  bool allFinite(const std::vector<float>& samples) {
    for (float sample : samples) {
      if (!std::isfinite(sample))
        return false;
    }
    return true;
  }

  int zeroCrossings(const std::vector<float>& samples, size_t from) {
    int count = 0;
    for (size_t i = from + 1; i < samples.size(); ++i)
      count += (samples[i - 1] < 0.0f) != (samples[i] < 0.0f);
    return count;
  }

  GraphSpec::NodeEntry entry(std::shared_ptr<Node> node, std::vector<GraphSpec::Source> inputs = {},
                             std::vector<GraphSpec::Send> sends = {}) {
    GraphSpec::NodeEntry e;
    e.node = std::move(node);
    e.inputs = std::move(inputs);
    e.sends = std::move(sends);
    return e;
  }

  GraphSpec::RoutingEntry route(const char* id, const char* source, const char* target, const char* param,
                                float amount) {
    GraphSpec::RoutingEntry e;
    e.routing = std::make_shared<Routing>(id);
    e.routing->amount().set(amount);
    e.source_node = source;
    e.target_node = target;
    e.target_param = param;
    return e;
  }

  void setParam(Node& node, const char* name, float value) {
    int index = node.findParam(name);
    INFO(name);
    REQUIRE(index >= 0);
    node.param(index).set(value);
  }
} // namespace

TEST_CASE("nodes: every registered type has a sane schema and unique id", "[nodes]") {
  std::set<std::string> ids;
  for (const NodeType* type : allNodeTypes()) {
    INFO(type->id);
    CHECK(ids.insert(std::string(type->id)).second);
    CHECK(findNodeType(type->id) == type);
    std::set<std::string> names;
    for (const ParamSpec& spec : type->params) {
      INFO(spec.name);
      CHECK(names.insert(spec.name).second);
      CHECK(spec.min <= spec.max);
      CHECK(spec.default_value >= spec.min);
      CHECK(spec.default_value <= spec.max);
      CHECK(spec.details != nullptr);
    }
  }
  CHECK(ids.size() >= 30);
}

TEST_CASE("nodes: every type renders in a patch without NaNs", "[nodes]") {
  for (const NodeType* type : allNodeTypes()) {
    INFO(type->id);
    NodeRig rig;
    auto osc = rig.make(wavetableOscillatorType(), "osc1");
    loadSaw(*osc);
    auto node = rig.make(*type, "under_test");

    GraphSpec spec;
    spec.buses = { "lane", "out" };
    spec.output_bus = "out";
    bool is_osc = type == &wavetableOscillatorType();
    if (!is_osc)
      spec.nodes.push_back(entry(osc, {}, { { 0, "lane" } }));

    if (type->polyphony == Polyphony::kMono && type->num_audio_inputs > 0 && type->num_audio_outputs > 0) {
      // A lane effect.
      spec.nodes.push_back(entry(node, { { "", 0, "lane" } }, { { 0, "out" } }));
    }
    else {
      GraphSpec::NodeEntry lane_through;
      if (type->num_audio_outputs > 0 && type->polyphony == Polyphony::kPoly && type->num_audio_inputs > 0 &&
          type != &samplerType() && type != &wavetableOscillatorType())
        spec.nodes.back().sends.clear(), spec.nodes.push_back(entry(node, { { "osc1" } }, { { 0, "lane" } }));
      else if (type->num_audio_outputs > 0 && type->polyphony == Polyphony::kPoly && type != &voicePitchType())
        spec.nodes.push_back(entry(node, {}, { { 0, "lane" } }));
      else
        spec.nodes.push_back(entry(node));
      // A pass-through so the lane reaches the output.
      auto pass = rig.make(filterType(FilterModel::kAnalog, Polyphony::kMono), "pass");
      setParam(*pass, "mix", 0.0f);
      spec.nodes.push_back(entry(pass, { { "", 0, "lane" } }, { { 0, "out" } }));
      if (type->num_mod_outputs > 0)
        spec.routings.push_back(
            route("r1", "under_test", is_osc ? "under_test" : "osc1", is_osc ? "pan" : "pan", 0.3f));
    }
    if (is_osc)
      loadSaw(*node);
    rig.publish(spec);

    rig.engine.voices().noteOn(60, 0.8f, 0, 0);
    rig.engine.voices().noteOn(67, 0.8f, 0, 0);
    std::vector<float> out = rig.render(40);
    rig.engine.voices().allNotesOff(0);
    std::vector<float> tail = rig.render(40);
    CHECK(allFinite(out));
    CHECK(allFinite(tail));
  }
}

TEST_CASE("nodes: a wavetable oscillator plays at the note's pitch", "[nodes]") {
  NodeRig rig;
  auto osc = rig.make(wavetableOscillatorType(), "osc1");
  loadSaw(*osc);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(osc, {}, { { 0, "out" } }) };
  rig.publish(spec);

  rig.engine.voices().noteOn(69, 1.0f, 0, 0); // 440 Hz
  std::vector<float> out = rig.render(kSampleRate / kBlock);
  int crossings = zeroCrossings(out, 1000);
  float seconds = (out.size() - 1000) / static_cast<float>(kSampleRate);
  CHECK_THAT(crossings / (2.0f * seconds), Catch::Matchers::WithinRel(440.0, 0.02));
  CHECK(rms(out, 1000) > 0.1f);
}

TEST_CASE("nodes: the voice pitch node transposes every generator that reads it", "[nodes]") {
  NodeRig rig;
  auto pitch = rig.make(voicePitchType(), "voice");
  setParam(*pitch, "voice_transpose", 12.0f);
  auto osc = rig.make(wavetableOscillatorType(), "osc1");
  loadSaw(*osc);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(pitch), entry(osc, { { "voice" } }, { { 0, "out" } }) };
  rig.publish(spec);

  rig.engine.voices().noteOn(57, 1.0f, 0, 0); // 220 Hz + an octave
  std::vector<float> out = rig.render(kSampleRate / kBlock);
  float seconds = (out.size() - 1000) / static_cast<float>(kSampleRate);
  CHECK_THAT(zeroCrossings(out, 1000) / (2.0f * seconds), Catch::Matchers::WithinRel(440.0, 0.02));
}

TEST_CASE("nodes: a low cutoff on a poly filter insert removes most of a saw", "[nodes]") {
  auto level = [](float cutoff) {
    NodeRig rig;
    auto osc = rig.make(wavetableOscillatorType(), "osc1");
    loadSaw(*osc);
    auto filter = rig.make(filterType(FilterModel::kAnalog, Polyphony::kPoly), "flt1");
    setParam(*filter, "cutoff", cutoff);
    setParam(*filter, "mix", 1.0f);
    setParam(*filter, "keytrack", 0.0f);
    GraphSpec spec;
    spec.buses = { "out" };
    spec.output_bus = "out";
    spec.nodes = { entry(osc), entry(filter, { { "osc1" } }, { { 0, "out" } }) };
    rig.publish(spec);
    rig.engine.voices().noteOn(60, 1.0f, 0, 0);
    return rms(rig.render(100), 2000);
  };
  float open = level(130.0f);
  float closed = level(20.0f);
  CHECK(open > 0.1f);
  CHECK(closed < open * 0.3f);
}

TEST_CASE("nodes: a routed envelope shapes the level and ends the voice after release", "[nodes]") {
  NodeRig rig;
  auto osc = rig.make(wavetableOscillatorType(), "osc1");
  loadSaw(*osc);
  setParam(*osc, "level", 0.0f);
  auto env = rig.make(envelopeType(), "env1");
  setParam(*env, "attack", 0.0f);
  setParam(*env, "release", 0.6f); // quartic curve: 0.13 s
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(env), entry(osc, {}, { { 0, "out" } }) };
  spec.routings = { route("r1", "env1", "osc1", "level", 1.0f) };
  rig.publish(spec);

  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK(rms(rig.render(40)) > 0.05f);
  rig.engine.voices().noteOff(60, 0.5f, 0, 0);
  rig.render(5);
  CHECK(rig.engine.numActiveVoices() == 1);
  rig.render(60);
  CHECK(rig.engine.numActiveVoices() == 0);
  CHECK(rms(rig.render(4)) == 0.0f);
}

TEST_CASE("nodes: control parameters get the upstream value curve after modulation", "[nodes]") {
  const NodeType& lfo = lfoType(Polyphony::kPoly);
  int frequency = -1;
  for (int i = 0; i < static_cast<int>(lfo.params.size()); ++i)
    frequency = lfo.params[i].name == "frequency" ? i : frequency;
  REQUIRE(frequency >= 0);
  CHECK(lfo.params[frequency].scale == ParamScale::kExponential);

  NodeRig rig;
  auto node = rig.make(lfo, "lfo1");
  node->param(frequency).set(3.0f);
  node->param(frequency).beginBlock(kBlock, false);
  CHECK_THAT(node->param(frequency).output()->buffer[0][0], Catch::Matchers::WithinRel(8.0, 1e-5));
}

TEST_CASE("nodes: lane effects change the signal and stay finite", "[nodes]") {
  const NodeType* effects[] = { &chorusType(),    &compressorType(), &delayType(),  &distortionType(),
                                &equalizerType(), &flangerType(),    &phaserType(), &reverbType() };
  for (const NodeType* type : effects) {
    INFO(type->id);
    NodeRig rig;
    auto osc = rig.make(wavetableOscillatorType(), "osc1");
    loadSaw(*osc);
    auto fx = rig.make(*type, "fx1");
    for (const char* wet : { "dry_wet", "mix" }) {
      if (fx->findParam(wet) >= 0)
        setParam(*fx, wet, 1.0f);
    }
    if (type == &equalizerType())
      setParam(*fx, "band_gain", 12.0f);
    if (type == &distortionType())
      setParam(*fx, "drive", 20.0f);
    GraphSpec spec;
    spec.buses = { "lane", "out", "dry" };
    spec.output_bus = "out";
    spec.nodes = { entry(osc, {}, { { 0, "lane" } }), entry(fx, { { "", 0, "lane" } }, { { 0, "out" } }) };
    rig.publish(spec);
    rig.engine.voices().noteOn(60, 1.0f, 0, 0);
    std::vector<float> wet = rig.render(150);
    CHECK(allFinite(wet));
    CHECK(rms(wet, 4000) > 0.0f);

    // The same note dry, for comparison.
    NodeRig dry_rig;
    auto dry_osc = dry_rig.make(wavetableOscillatorType(), "osc1");
    loadSaw(*dry_osc);
    GraphSpec dry;
    dry.buses = { "out" };
    dry.output_bus = "out";
    dry.nodes = { entry(dry_osc, {}, { { 0, "out" } }) };
    dry_rig.publish(dry);
    dry_rig.engine.voices().noteOn(60, 1.0f, 0, 0);
    std::vector<float> plain = dry_rig.render(150);
    float difference = 0.0f;
    for (size_t i = 4000; i < plain.size(); ++i)
      difference = std::max(difference, std::abs(plain[i] - wet[i]));
    CHECK(difference > 1e-3f);
  }
}
