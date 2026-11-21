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

#include <cstdio>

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

  std::printf("graph rtcheck: ok\n");
  return 0;
}
