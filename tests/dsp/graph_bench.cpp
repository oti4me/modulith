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

// Engine v2 CPU benchmark: the stress_classic patch (benchmarks/patches/stress_classic.json)
// rebuilt as a v2 graph. Compare with:
//   modulith-headless --spec benchmarks/patches/stress_classic.json --bench 5

#include "graph_engine.h"
#include "node_library.h"
#include "program.h"
#include "wave_frame.h"
#include "wavetable.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace modulith;
using namespace modulith::graph;

namespace {
  constexpr int kSampleRate = 48000;
  constexpr int kBlock = 128;

  void loadSaw(Node& oscillator) {
    WaveFrame frame;
    for (int i = 0; i < WaveFrame::kWaveformSize; ++i)
      frame.time_domain[i] = 2.0f * i / WaveFrame::kWaveformSize - 1.0f;
    frame.toFrequencyDomain();
    nodeWavetable(oscillator)->setNumFrames(1);
    nodeWavetable(oscillator)->loadWaveFrame(&frame);
  }

  void set(Node& node, const char* name, float value) {
    node.param(node.findParam(name)).set(value);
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

  double runOnce() {
    GraphEngine engine;
    engine.setSampleRate(kSampleRate);
    engine.setOversample(2);
    engine.voices().setPolyphony(16);
    auto make = [&](const NodeType& type, const char* id) {
      auto node = createNode(type, id);
      node->prepare(engine.prepareInfo());
      return node;
    };

    auto voice = make(voicePitchType(), "voice");
    auto env1 = make(envelopeType(), "env1");
    auto env2 = make(envelopeType(), "env2");
    auto lfo1 = make(lfoType(Polyphony::kPoly), "lfo1");
    auto random1 = make(randomType(Polyphony::kPoly), "random1");
    std::shared_ptr<Node> osc[3];
    const char* ids[3] = { "osc1", "osc2", "osc3" };
    float transpose[3] = { 0.0f, 7.0f, -12.0f };
    for (int i = 0; i < 3; ++i) {
      osc[i] = make(wavetableOscillatorType(), ids[i]);
      loadSaw(*osc[i]);
      set(*osc[i], "unison_voices", 8.0f);
      set(*osc[i], "transpose", transpose[i]);
      set(*osc[i], "level", 0.0f);
    }
    set(*osc[0], "spectral_morph_type", 5.0f);
    auto sampler = make(samplerType(), "sample");
    auto filter1 = make(filterType(FilterModel::kAnalog, Polyphony::kPoly), "flt1");
    auto filter2 = make(filterType(FilterModel::kLadder, Polyphony::kPoly), "flt2");

    GraphSpec spec;
    spec.buses = { "fx_in", "out" };
    spec.output_bus = "out";
    spec.nodes = { { voice, {}, {} },
                   { env1, {}, {} },
                   { env2, {}, {} },
                   { lfo1, {}, {} },
                   { random1, {}, {} },
                   { osc[0], { { "voice" } }, {} },
                   { osc[1], { { "voice" } }, {} },
                   { osc[2], { { "voice" } }, { { 0, "fx_in" } } },
                   { sampler, { { "voice" } }, { { 0, "fx_in" } } },
                   { filter1, { { "osc1" }, { "voice" } }, { { 0, "fx_in" } } },
                   { filter2, { { "osc2" }, { "voice" } }, { { 0, "fx_in" } } } };
    // Upstream's effect order: chorus, compressor, delay, distortion, eq, filter, flanger,
    // phaser, reverb.
    const NodeType* chain[] = { &chorusType(),    &compressorType(),
                                &delayType(),     &distortionType(),
                                &equalizerType(), &filterType(FilterModel::kAnalog, Polyphony::kMono),
                                &flangerType(),   &phaserType(),
                                &reverbType() };
    std::string previous;
    for (int i = 0; i < 9; ++i) {
      std::string id = "fx" + std::to_string(i);
      auto fx = make(*chain[i], id.c_str());
      GraphSpec::NodeEntry e;
      e.node = fx;
      if (i == 0)
        e.inputs = { { "", 0, "fx_in" } };
      else
        e.inputs = { { previous } };
      if (i == 8)
        e.sends = { { 0, "out" } };
      spec.nodes.push_back(e);
      previous = id;
    }
    spec.routings = { route("amp1", "env1", "osc1", "level", 0.7f), route("amp2", "env1", "osc2", "level", 0.7f),
                      route("amp3", "env1", "osc3", "level", 0.7f), route("amps", "env1", "sample", "level", 0.7f),
                      route("m1", "lfo1", "flt1", "cutoff", 0.3f),  route("m2", "random1", "osc2", "pan", 0.5f),
                      route("m3", "env2", "flt2", "cutoff", 0.4f) };
    CompileResult result = compileProgram(spec, nullptr, engine.voiceSignals());
    if (!result.program) {
      std::fprintf(stderr, "compile failed: %s\n", result.error.c_str());
      std::exit(1);
    }
    engine.publish(std::move(result.program));

    for (int i = 0; i < 16; ++i)
      engine.voices().noteOn(36 + i * 2, 0.7f, 0, 0);
    int total_blocks = 2 * kSampleRate / kBlock;
    int off_block = static_cast<int>(1.6 * kSampleRate / kBlock);
    auto start = std::chrono::steady_clock::now();
    for (int b = 0; b < total_blocks; ++b) {
      if (b == off_block)
        engine.voices().allNotesOff(0);
      engine.process(kBlock);
    }
    auto elapsed = std::chrono::steady_clock::now() - start;
    return std::chrono::duration<double, std::micro>(elapsed).count() / total_blocks;
  }
} // namespace

int main(int argc, char** argv) {
  int runs = argc > 1 ? std::atoi(argv[1]) : 5;
  double best = 1e30;
  double total = 0.0;
  for (int i = 0; i < runs; ++i) {
    double us = runOnce();
    best = std::min(best, us);
    total += us;
  }
  double realtime_us = 1e6 * kBlock / kSampleRate;
  std::printf("engine v2 stress_classic: mean %.1f us/block, best %.1f us/block (%.1f%% of real time)\n", total / runs,
              best, 100.0 * best / realtime_us);
  return 0;
}
