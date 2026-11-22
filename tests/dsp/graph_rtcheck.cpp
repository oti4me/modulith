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

// Real-time check for the engine v2 audio path, without Catch2 (whose <random> use does not
// compile with the rtsan toolchain). Built in every preset; registered as a "realtime" test
// in RealtimeSanitizer builds, where GraphEngine::process is nonblocking and any allocation,
// lock or blocking call in it aborts.

#include "graph_engine.h"
#include "graph_test_nodes.h"
#include "graph_test_executor.h"
#include "node_library.h"
#include "wave_frame.h"
#include "wavetable.h"

#include <cstdio>

using namespace modulith;
using namespace modulith::graph;

namespace {
  std::shared_ptr<Node> make(GraphEngine& engine, const NodeType& type, const char* id, float value) {
    std::shared_ptr<Node> node(type.create(type, id));
    node->prepare(engine.prepareInfo());
    if (node->numParams())
      node->param(0).set(value);
    return node;
  }

  bool publish(GraphEngine& engine, const GraphSpec& spec) {
    CompileResult result = compileProgram(spec, engine.latestProgram(), engine.voiceSignals());
    if (!result.program) {
      std::fprintf(stderr, "compile failed: %s\n", result.error.c_str());
      return false;
    }
    engine.publish(std::move(result.program));
    return true;
  }

  void render(GraphEngine& engine, int blocks) {
    for (int i = 0; i < blocks; ++i)
      engine.process(64);
  }
} // namespace

int main() {
  GraphEngine engine;
  engine.setSampleRate(48000);
  engine.voices().setPolyphony(8);

  auto env = make(engine, test::kTestEnvelope, "env1", 500.0f);
  auto note = make(engine, test::kNoteValue, "note", 0.0f);
  auto osc = make(engine, test::kTone, "osc1", 0.5f);
  auto lane = make(engine, test::kMonoGain, "fx1", 0.5f);

  auto r1 = std::make_shared<Routing>("r1");
  r1->amount().set(1.0f);
  auto r2 = std::make_shared<Routing>("r2");
  r2->amount().set(0.5f);

  GraphSpec spec;
  spec.buses = { "lane", "out" };
  spec.output_bus = "out";
  spec.nodes = {
    { env, {}, {} }, { note, {}, {} }, { osc, {}, { { 0, "lane" } } }, { lane, { { "", 0, "lane" } }, { { 0, "out" } } }
  };
  GraphSpec::RoutingEntry env_route;
  env_route.routing = r1;
  env_route.source_node = "env1";
  env_route.target_node = "osc1";
  env_route.target_param = "level";
  GraphSpec::RoutingEntry note_route;
  note_route.routing = r2;
  note_route.source_node = "note";
  note_route.target_node = "fx1";
  note_route.target_param = "gain";
  spec.routings = { env_route, note_route };
  if (!publish(engine, spec))
    return 1;

  for (int round = 0; round < 8; ++round) {
    engine.voices().noteOn(60 + round, 1.0f, 0, 0);
    render(engine, 3);
    auto extra = make(engine, test::kTone, "osc2", 0.25f);
    spec.nodes.push_back({ extra, {}, { { 0, "lane" } } });
    if (!publish(engine, spec))
      return 1;
    render(engine, 6);
    spec.nodes.pop_back();
    if (!publish(engine, spec))
      return 1;
    render(engine, 6);
    if (engine.needsCleanup() && !publish(engine, spec))
      return 1;
    engine.voices().noteOff(60 + round, 0.5f, 0, 0);
    render(engine, 20);
    engine.collectGarbage();
  }

  // Real nodes: every registered type in one patch, edited during playback.
  {
    // Four voice contexts on three worker threads: the voice pass runs in parallel (every
    // block, threshold 0), and the workers' jobs are checked too.
    test::ThreadExecutor executor(3);
    GraphEngine real;
    real.setNumContexts(kMaxContexts);
    real.setExecutor(&executor);
    real.setParallelThreshold(0.0);
    real.setSampleRate(48000);
    real.setOversample(2);
    real.setMetering(true);
    real.setLiveValues(true); // the editor's animation tap
    real.voices().setPolyphony(8);
    auto osc = make(real, wavetableOscillatorType(), "osc1", -1.0f);
    {
      WaveFrame frame;
      for (int i = 0; i < WaveFrame::kWaveformSize; ++i)
        frame.time_domain[i] = 2.0f * i / WaveFrame::kWaveformSize - 1.0f;
      frame.toFrequencyDomain();
      nodeWavetable(*osc)->setNumFrames(1);
      nodeWavetable(*osc)->loadWaveFrame(&frame);
    }
    GraphSpec patch;
    patch.buses = { "lane", "out" };
    patch.output_bus = "out";
    patch.nodes.push_back({ make(real, voicePitchType(), "voice", -1.0f), {}, {} });
    // osc1 and osc2 FM each other: one input becomes a feedback input.
    auto osc2 = make(real, wavetableOscillatorType(), "osc2", -1.0f);
    patch.nodes.push_back({ osc, { { "voice" }, { "osc2", kGeneratorRaw } }, {} });
    patch.nodes.push_back({ osc2, { { "voice" }, { "osc1", kGeneratorRaw } }, { { 0, "lane" } } });
    patch.nodes.push_back({ make(real, envelopeType(), "env1", -1.0f), {}, {} });
    patch.nodes.push_back({ make(real, lfoType(Polyphony::kPoly), "lfo1", -1.0f), {}, {} });
    patch.nodes.push_back({ make(real, randomType(Polyphony::kMono), "rnd1", -1.0f), {}, {} });
    std::string previous = "osc1";
    int index = 0;
    for (const NodeType* type : allNodeTypes()) {
      if (type->polyphony != Polyphony::kPoly || type->num_audio_inputs == 0 || type->num_audio_outputs == 0 ||
          type == &wavetableOscillatorType() || type == &samplerType())
        continue;
      std::string id = "ins" + std::to_string(index++);
      patch.nodes.push_back({ make(real, *type, id.c_str(), -1.0f), { { previous } }, {} });
      previous = id;
    }
    patch.nodes.back().sends.push_back({ 0, "lane" });
    std::string lane_source = "lane";
    std::vector<std::string> lane_buses;
    int fx_index = 0;
    for (const NodeType* type : allNodeTypes()) {
      if (type->polyphony != Polyphony::kMono || type->num_audio_inputs == 0 || type->num_audio_outputs == 0)
        continue;
      std::string id = "fx" + std::to_string(fx_index);
      std::string bus = "b" + std::to_string(fx_index++);
      patch.buses.push_back(bus);
      patch.nodes.push_back({ make(real, *type, id.c_str(), -1.0f), { { "", 0, lane_source } }, { { 0, bus } } });
      lane_source = bus;
    }
    patch.nodes.push_back({ make(real, filterType(FilterModel::kAnalog, Polyphony::kMono), "master", -1.0f),
                            { { "", 0, lane_source } },
                            { { 0, "out" } } });
    GraphSpec::RoutingEntry env_route;
    env_route.routing = std::make_shared<Routing>("re");
    env_route.routing->amount().set(0.5f);
    env_route.source_node = "env1";
    env_route.target_node = "osc1";
    env_route.target_param = "level";
    GraphSpec::RoutingEntry lfo_route = env_route;
    lfo_route.routing = std::make_shared<Routing>("rl");
    lfo_route.source_node = "lfo1";
    lfo_route.target_param = "wave_frame";
    GraphSpec::RoutingEntry rnd_route = env_route;
    rnd_route.routing = std::make_shared<Routing>("rr");
    rnd_route.source_node = "rnd1";
    rnd_route.target_param = "pan";
    patch.routings = { env_route, lfo_route, rnd_route };
    if (!publish(real, patch))
      return 1;
    for (int round = 0; round < 6; ++round) {
      real.voices().noteOn(48 + round * 3, 0.9f, 0, 0);
      real.voices().noteOn(55 + round * 3, 0.9f, 0, 0);
      render(real, 20);
      auto extra = make(real, filterType(FilterModel::kLadder, Polyphony::kPoly), "extra", -1.0f);
      patch.nodes.push_back({ extra, { { "osc1" } }, { { 0, "lane" } } });
      if (!publish(real, patch))
        return 1;
      render(real, 20);
      patch.nodes.pop_back();
      if (!publish(real, patch))
        return 1;
      render(real, 20);
      if (real.needsCleanup() && !publish(real, patch))
        return 1;
      real.voices().allNotesOff(0);
      render(real, 60);
      real.collectGarbage();
    }
    if (executor.runs.load() == 0) {
      std::fprintf(stderr, "the voice pass never ran in parallel\n");
      return 1;
    }
    std::printf("parallel voice batches: %d\n", executor.runs.load());
  }

  std::printf("graph rtcheck: ok\n");
  return 0;
}
