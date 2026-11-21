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

// Engine v2 runtime (E1): compile, program swap, crossfades, node identity, modulation
// routing, voice allocation and voice lifetime.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "graph_engine.h"
#include "graph_test_nodes.h"
#include "program.h"

#include <cmath>
#include <vector>

using namespace modulith;
using namespace modulith::graph;
using Catch::Matchers::WithinAbs;

namespace {
  constexpr int kSampleRate = 48000;
  constexpr int kBlock = 64;
  // Samples in one edit fade.
  constexpr int kFadeSamples = static_cast<int>(kEditFadeSeconds * kSampleRate);

  struct Rig {
      GraphEngine engine;

      Rig() {
        engine.setSampleRate(kSampleRate);
        engine.voices().setPolyphony(8);
      }

      std::shared_ptr<Node> make(const NodeType& type, std::string id, float first_param = -1.0f) {
        std::shared_ptr<Node> node(type.create(type, std::move(id)));
        node->prepare(engine.prepareInfo());
        if (first_param >= 0.0f)
          node->param(0).set(first_param);
        return node;
      }

      std::string tryPublish(const GraphSpec& spec) {
        CompileResult result = compileProgram(spec, engine.latestProgram(), engine.voiceSignals());
        if (!result.program)
          return result.error;
        engine.publish(std::move(result.program));
        return "";
      }

      void publish(const GraphSpec& spec) {
        std::string error = tryPublish(spec);
        INFO(error);
        REQUIRE(error.empty());
      }

      // Left channel of the next `blocks` blocks.
      std::vector<float> render(int blocks) {
        std::vector<float> left;
        for (int b = 0; b < blocks; ++b) {
          engine.process(kBlock);
          for (int i = 0; i < kBlock; ++i)
            left.push_back(engine.output().buffer[i][0]);
        }
        return left;
      }

      float renderLast(int blocks = 1) { return render(blocks).back(); }
  };

  GraphSpec::NodeEntry entry(std::shared_ptr<Node> node, std::vector<GraphSpec::Source> inputs = {},
                             std::vector<GraphSpec::Send> sends = {}) {
    GraphSpec::NodeEntry e;
    e.node = std::move(node);
    e.inputs = std::move(inputs);
    e.sends = std::move(sends);
    return e;
  }

  GraphSpec::RoutingEntry route(std::shared_ptr<Routing> routing, std::string source, std::string target,
                                std::string param) {
    GraphSpec::RoutingEntry e;
    e.routing = std::move(routing);
    e.source_node = std::move(source);
    e.target_node = std::move(target);
    e.target_param = std::move(param);
    return e;
  }

  std::shared_ptr<Routing> makeRouting(std::string id, float amount) {
    auto routing = std::make_shared<Routing>(std::move(id));
    routing->amount().set(amount);
    return routing;
  }

  float maxStep(const std::vector<float>& samples) {
    float largest = 0.0f;
    for (size_t i = 1; i < samples.size(); ++i)
      largest = std::max(largest, std::abs(samples[i] - samples[i - 1]));
    return largest;
  }
} // namespace

TEST_CASE("graph: a poly source sums its voices into the output bus", "[graph]") {
  Rig rig;
  auto tone = rig.make(test::kTone, "osc1", 0.5f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(tone, {}, { { 0, "out" } }) };
  rig.publish(spec);

  CHECK(rig.renderLast() == 0.0f);

  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK_THAT(rig.renderLast(), WithinAbs(0.5, 1e-6));
  rig.engine.voices().noteOn(64, 1.0f, 0, 0);
  CHECK_THAT(rig.renderLast(), WithinAbs(1.0, 1e-6));
  rig.engine.voices().noteOn(67, 1.0f, 0, 0);
  CHECK_THAT(rig.renderLast(), WithinAbs(1.5, 1e-6));
  CHECK(rig.engine.numActiveVoices() == 3);
}

TEST_CASE("graph: without an envelope a released voice fades out over 5 ms, then ends", "[graph]") {
  Rig rig;
  auto tone = rig.make(test::kTone, "osc1", 0.5f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(tone, {}, { { 0, "out" } }) };
  rig.publish(spec);

  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  rig.render(2);
  rig.engine.voices().noteOff(60, 0.5f, 0, 0);
  std::vector<float> tail = rig.render(10);

  CHECK(tail.back() == 0.0f);
  CHECK(rig.engine.numActiveVoices() == 0);
  // Gone within the fade plus one block of latency (release is noticed after a block).
  int silent_from = static_cast<int>(tail.size());
  while (silent_from > 0 && tail[silent_from - 1] == 0.0f)
    silent_from--;
  CHECK(silent_from <= kFadeSamples + 2 * kBlock);
  CHECK(maxStep(tail) <= 0.5f * kBlock / kFadeSamples + 1e-4f);
}

TEST_CASE("graph: an envelope routed anywhere decides when a released voice ends", "[graph]") {
  Rig rig;
  auto tone = rig.make(test::kTone, "osc1", 0.0f);
  auto envelope = rig.make(test::kTestEnvelope, "env1", 1000.0f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(envelope), entry(tone, {}, { { 0, "out" } }) };
  spec.routings = { route(makeRouting("r1", 1.0f), "env1", "osc1", "level") };
  rig.publish(spec);

  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK_THAT(rig.renderLast(2), WithinAbs(1.0, 1e-6));

  rig.engine.voices().noteOff(60, 0.5f, 0, 0);
  rig.render(1000 / kBlock - 1);
  CHECK(rig.engine.numActiveVoices() == 1);
  CHECK_THAT(rig.renderLast(), WithinAbs(1.0, 1e-6));
  rig.render(4);
  CHECK(rig.engine.numActiveVoices() == 0);
  CHECK(rig.renderLast() == 0.0f);
}

TEST_CASE("graph: routings scale by amount and range, and can modulate another routing", "[graph]") {
  Rig rig;
  auto tone = rig.make(test::kTone, "osc1", 0.0f);
  auto global = rig.make(test::kGlobalValue, "macro1", 0.5f);
  auto velocity = makeRouting("r1", 0.2f);
  auto depth = makeRouting("r2", 0.3f);

  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(global), entry(tone, {}, { { 0, "out" } }) };
  GraphSpec::RoutingEntry r1;
  r1.routing = velocity;
  r1.voice_source = VoiceSource::kVelocity;
  r1.target_node = "osc1";
  r1.target_param = "level";
  GraphSpec::RoutingEntry r2;
  r2.routing = depth;
  r2.source_node = "macro1";
  r2.target_routing = "r1";
  spec.routings = { r1, r2 };
  rig.publish(spec);

  rig.engine.voices().noteOn(60, 0.8f, 0, 0);
  // r1 amount = 0.2 + 0.5 × 0.3 × 2 (amount range) = 0.5; level = 0.8 × 0.5.
  CHECK_THAT(rig.renderLast(2), WithinAbs(0.4, 1e-5));

  depth->setBypass(true);
  CHECK_THAT(rig.renderLast(2), WithinAbs(0.16, 1e-5));
}

TEST_CASE("graph: a poly modulator reaches a mono lane through the newest voice", "[graph]") {
  Rig rig;
  auto tone = rig.make(test::kTone, "osc1", 0.5f);
  auto note = rig.make(test::kNoteValue, "note");
  auto lane_gain = rig.make(test::kMonoGain, "fx1", 0.0f);
  GraphSpec spec;
  spec.buses = { "lane", "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(note), entry(tone, {}, { { 0, "lane" } }),
                 entry(lane_gain, { { "", 0, "lane" } }, { { 0, "out" } }) };
  spec.routings = { route(makeRouting("r1", 1.0f), "note", "fx1", "gain") };
  rig.publish(spec);

  rig.engine.voices().noteOn(32, 1.0f, 0, 0);
  CHECK_THAT(rig.renderLast(), WithinAbs(0.5 * 0.25, 1e-5));
  rig.engine.voices().noteOn(96, 1.0f, 0, 0);
  // Both voices through the lane, at the newest note's gain.
  CHECK_THAT(rig.renderLast(), WithinAbs(1.0 * 0.75, 1e-5));
}

TEST_CASE("graph: modulation cycles compile and read the previous block", "[graph]") {
  Rig rig;
  auto a = rig.make(test::kVoiceValue, "a", 0.2f);
  auto b = rig.make(test::kVoiceValue, "b", 0.1f);
  auto tone = rig.make(test::kTone, "osc1", 0.0f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(a), entry(b), entry(tone, {}, { { 0, "out" } }) };
  spec.routings = { route(makeRouting("ab", 1.0f), "a", "b", "value"),
                    route(makeRouting("ba", 1.0f), "b", "a", "value"),
                    route(makeRouting("bo", 1.0f), "b", "osc1", "level") };
  rig.publish(spec);

  int snapshots = 0;
  for (const RoutingRef& ref : rig.engine.latestProgram()->routing_refs)
    snapshots += ref.mode == SourceMode::kSnapshot;
  CHECK(snapshots == 1);

  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  std::vector<float> out = rig.render(8);
  for (float sample : out)
    CHECK(std::isfinite(sample));
  CHECK(out.back() > 0.0f);
}

TEST_CASE("graph: compile rejects malformed graphs", "[graph]") {
  Rig rig;
  auto g1 = rig.make(test::kPolyGain, "g1");
  auto g2 = rig.make(test::kPolyGain, "g2");
  auto tone = rig.make(test::kTone, "osc1");
  auto lane = rig.make(test::kMonoGain, "fx1");

  auto lane2 = rig.make(test::kMonoGain, "fx2");
  GraphSpec bus_cycle;
  bus_cycle.buses = { "a", "b", "out" };
  bus_cycle.output_bus = "out";
  bus_cycle.nodes = { entry(lane, { { "", 0, "a" } }, { { 0, "b" } }),
                      entry(lane2, { { "", 0, "b" } }, { { 0, "a" }, { 0, "out" } }) };
  CHECK(rig.tryPublish(bus_cycle).find("cycle") != std::string::npos);

  GraphSpec crossing;
  crossing.buses = { "out" };
  crossing.output_bus = "out";
  crossing.nodes = { entry(tone), entry(lane, { { "osc1" } }, { { 0, "out" } }) };
  CHECK(rig.tryPublish(crossing).find("bus") != std::string::npos);

  GraphSpec unknown;
  unknown.buses = { "out" };
  unknown.output_bus = "out";
  unknown.nodes = { entry(tone, {}, { { 0, "nowhere" } }) };
  CHECK(!rig.tryPublish(unknown).empty());
  CHECK(rig.engine.latestProgram() == nullptr);
}

TEST_CASE("graph: a node-to-node cycle becomes a one-block feedback input", "[graph]") {
  Rig rig;
  auto tone = rig.make(test::kTone, "osc1", 0.25f);
  auto mixer = rig.make(test::kPolyGain, "g1", 1.0f);
  auto echo = rig.make(test::kPolyGain, "g2", 0.5f);
  // g1 reads g2, g2 reads g1: the second edge in patch order closes the loop.
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(tone), entry(mixer, { { "g2" } }, { { 0, "out" } }), entry(echo, { { "g1" } }) };
  rig.publish(spec);

  int feedback_inputs = 0;
  for (const InputRef& input : rig.engine.latestProgram()->inputs)
    feedback_inputs += input.feedback != nullptr;
  CHECK(feedback_inputs == 1);

  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  std::vector<float> out = rig.render(4);
  for (float sample : out)
    CHECK(std::isfinite(sample));
}

TEST_CASE("graph: adding a module mid-note fades it in and leaves other modules running", "[graph]") {
  Rig rig;
  auto a = rig.make(test::kTone, "osc1", 0.5f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(a, {}, { { 0, "out" } }) };
  rig.publish(spec);

  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  rig.render(4);
  long long before = test::processedSamples(*a);

  auto b = rig.make(test::kTone, "osc2", 0.25f);
  spec.nodes.push_back(entry(b, {}, { { 0, "out" } }));
  rig.publish(spec);
  std::vector<float> out = rig.render(8);

  CHECK(test::processedSamples(*a) == before + 8 * kBlock);
  CHECK_THAT(out.front(), WithinAbs(0.5, 0.01));
  CHECK_THAT(out.back(), WithinAbs(0.75, 1e-6));
  CHECK(maxStep(out) <= 0.25f * kBlock / kFadeSamples + 1e-4f);
}

TEST_CASE("graph: removing a module fades it out, then a cleanup compile frees it", "[graph]") {
  Rig rig;
  auto a = rig.make(test::kTone, "osc1", 0.5f);
  auto b = rig.make(test::kTone, "osc2", 0.25f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(a, {}, { { 0, "out" } }), entry(b, {}, { { 0, "out" } }) };
  rig.publish(spec);
  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK_THAT(rig.renderLast(2), WithinAbs(0.75, 1e-6));

  std::weak_ptr<Node> watch = b;
  spec.nodes.pop_back();
  b.reset();
  rig.publish(spec);
  std::vector<float> out = rig.render(8);
  CHECK_THAT(out.back(), WithinAbs(0.5, 1e-6));
  CHECK(maxStep(out) <= 0.25f * kBlock / kFadeSamples + 1e-4f);
  CHECK(!watch.expired());

  REQUIRE(rig.engine.needsCleanup());
  rig.publish(spec);
  rig.render(1);
  rig.engine.collectGarbage();
  CHECK(watch.expired());
  CHECK_FALSE(rig.engine.needsCleanup());
}

TEST_CASE("graph: changing a node's input crossfades from the old source", "[graph]") {
  Rig rig;
  auto quiet = rig.make(test::kTone, "osc1", 0.5f);
  auto loud = rig.make(test::kTone, "osc2", 1.0f);
  auto gain = rig.make(test::kPolyGain, "flt1", 0.5f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(quiet), entry(loud), entry(gain, { { "osc1" } }, { { 0, "out" } }) };
  rig.publish(spec);
  rig.engine.voices().noteOn(60, 1.0f, 0, 0);
  CHECK_THAT(rig.renderLast(2), WithinAbs(0.25, 1e-6));

  spec.nodes[2] = entry(gain, { { "osc2" } }, { { 0, "out" } });
  rig.publish(spec);
  std::vector<float> out = rig.render(8);
  CHECK_THAT(out.back(), WithinAbs(0.5, 1e-6));
  CHECK(maxStep(out) <= 0.25f * kBlock / kFadeSamples + 1e-4f);
}

TEST_CASE("graph: voice allocation keeps polyphony, steals and sustains", "[graph]") {
  Rig rig;
  auto tone = rig.make(test::kTone, "osc1", 0.25f);
  GraphSpec spec;
  spec.buses = { "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(tone, {}, { { 0, "out" } }) };
  rig.publish(spec);

  VoiceAllocator& voices = rig.engine.voices();
  voices.setPolyphony(2);
  voices.noteOn(60, 1.0f, 0, 0);
  voices.noteOn(62, 1.0f, 0, 0);
  voices.noteOn(64, 1.0f, 0, 0);
  rig.render(10);
  CHECK(rig.engine.numActiveVoices() == 2);
  CHECK_THAT(rig.renderLast(), WithinAbs(0.5, 1e-6));

  voices.allNotesOff(0);
  rig.render(10);
  CHECK(rig.engine.numActiveVoices() == 0);

  voices.sustainOn(0);
  voices.noteOn(60, 1.0f, 0, 0);
  voices.noteOff(60, 0.5f, 0, 0);
  rig.render(10);
  CHECK(rig.engine.numActiveVoices() == 1);
  voices.sustainOff(0, 0);
  rig.render(10);
  CHECK(rig.engine.numActiveVoices() == 0);
}

TEST_CASE("graph: processing stays real-time safe across program swaps", "[graph][realtime]") {
  Rig rig;
  auto a = rig.make(test::kTone, "osc1", 0.5f);
  auto env = rig.make(test::kTestEnvelope, "env1", 500.0f);
  auto lane = rig.make(test::kMonoGain, "fx1", 0.5f);
  auto note = rig.make(test::kNoteValue, "note");
  GraphSpec spec;
  spec.buses = { "lane", "out" };
  spec.output_bus = "out";
  spec.nodes = { entry(env), entry(note), entry(a, {}, { { 0, "lane" } }),
                 entry(lane, { { "", 0, "lane" } }, { { 0, "out" } }) };
  spec.routings = { route(makeRouting("r1", 1.0f), "env1", "osc1", "level"),
                    route(makeRouting("r2", 0.5f), "note", "fx1", "gain") };
  rig.publish(spec);

  for (int round = 0; round < 4; ++round) {
    rig.engine.voices().noteOn(60 + round, 1.0f, 0, 0);
    rig.render(3);
    auto b = rig.make(test::kTone, "osc2", 0.25f);
    spec.nodes.push_back(entry(b, {}, { { 0, "lane" } }));
    rig.publish(spec);
    rig.render(6);
    spec.nodes.pop_back();
    rig.publish(spec);
    rig.render(6);
    if (rig.engine.needsCleanup())
      rig.publish(spec);
    rig.engine.voices().noteOff(60 + round, 0.5f, 0, 0);
    rig.render(3);
    rig.engine.collectGarbage();
  }
  SUCCEED();
}
