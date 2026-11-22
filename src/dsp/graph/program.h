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

// Engine v2: the compiled, immutable form of a patch graph, and the compiler that builds it.
//
// A program is built on the message thread from a GraphSpec and the previous program, then
// handed to the audio thread. Node and routing objects are shared with the previous
// program, so their state carries over. What changed between the two programs is
// crossfaded: a node input whose source changed mixes old → new, a new send or routing
// fades in, and one that went away fades out (its node stays scheduled until then).

#pragma once

#include "node.h"
#include "routing.h"
#include "voice_allocator.h"

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace modulith::graph {
  // What the patch layer asks for. Ids name nodes and buses; nodes and routings are the
  // persistent objects (create and prepare new ones before compiling).
  struct GraphSpec {
      struct Source {
          std::string node; // a node's audio output...
          int output = 0;
          std::string bus; // ...or a bus
      };
      struct Send {
          int output = 0;
          std::string bus;
      };
      struct NodeEntry {
          std::shared_ptr<Node> node;
          std::vector<Source> inputs; // by input index; missing entries are silent
          std::vector<Send> sends;
      };
      struct RoutingEntry {
          std::shared_ptr<Routing> routing;
          // Source: a node's mod output, or a voice source.
          std::string source_node;
          int source_output = 0;
          VoiceSource voice_source = VoiceSource::kNone;
          // Target: a node parameter, or another routing's amount.
          std::string target_node;
          std::string target_param;
          std::string target_routing;
      };

      std::vector<NodeEntry> nodes;
      std::vector<std::string> buses;
      std::vector<RoutingEntry> routings;
      std::string output_bus;
  };

  enum class Phase : uint8_t {
    kGlobal, // mono nodes with no bus input (global modulators, macros), before the voices
    kVoice, // poly nodes, once per voice pair
    kPost, // mono nodes fed by buses (lanes, master), after the voices
    kNumPhases
  };

  struct Fade {
      mono_float gain = 1.0f; // current, advanced by the engine every block
      mono_float target = 1.0f; // 1 = present, 0 = going away
      mono_float start = 1.0f; // this block's ramp, set by the engine
      mono_float end = 1.0f;
      bool active() const { return gain != target || start != end; }
  };

  // A persistent summing point (a lane input, the master input...). Shared across programs
  // so a node reading it keeps the same pointer.
  struct Bus {
      explicit Bus(std::string bus_id);
      std::string id;
      Output buffer;
      // Poly sends accumulate per voice pair (pairs may run on different threads), then are
      // summed here in voice order, so the result does not depend on the thread count; the
      // two voice halves are folded into `buffer` after the voice pass.
      Output voice_accumulator;
      std::array<std::unique_ptr<Output>, kMaxVoicePairs> pair_accumulators;
  };

  // The previous block of a node output, per voice pair, for a feedback input. Shared across
  // programs so the loop keeps its state through edits.
  struct FeedbackStore {
      explicit FeedbackStore(bool poly) {
        int slots = poly ? kNumStateSlots : 1;
        for (int i = 0; i < slots; ++i)
          buffers.push_back(std::make_unique<Output>(kMaxBufferSize, kMaxOversample));
      }
      Output* buffer(int slot) { return buffers.size() == 1 ? buffers[0].get() : buffers[slot].get(); }
      std::vector<std::unique_ptr<Output>> buffers;
  };

  struct FeedbackWrite {
      const Output* source = nullptr;
      FeedbackStore* store = nullptr;
      std::array<const Output*, kMaxContexts> sources = {}; // per voice context
  };

  struct InputRef {
      int index = 0;
      const Output* source = nullptr;
      // While fading: the source this input is moving away from.
      const Output* previous_source = nullptr;
      Fade fade;
      int previous = -1; // same input in the previous program
      // Per voice context: the source, the source being faded from, crossfade scratch.
      std::array<const Output*, kMaxContexts> sources = {};
      std::array<const Output*, kMaxContexts> previous_sources = {};
      std::array<std::unique_ptr<Output>, kMaxContexts> mixes;
      // Set when this input closes a cycle: read the source's previous block from here.
      std::shared_ptr<FeedbackStore> feedback;
  };

  struct SendRef {
      int output = 0;
      int bus = 0;
      Fade fade;
      int previous = -1;
  };

  enum class SourceMode : uint8_t {
    kDirect, // read the source's output live
    kSnapshot // read a value captured earlier (cycle, or crossing passes)
  };

  struct RoutingRef {
      Routing* routing = nullptr;
      const Output* source = nullptr;
      std::array<const Output*, kMaxContexts> sources = {}; // per voice context
      SourceMode mode = SourceMode::kDirect;
      bool snapshot_mono = false; // snapshot lives in kMonoSlot rather than the pair's slot
      Fade fade;
      int previous = -1;
  };

  // Every routing into one parameter slot, evaluated just before the slot is read.
  struct ParamMod {
      ParamSlot* slot = nullptr;
      std::array<ParamSlot*, kMaxContexts> slots = {}; // per voice context (twins' slots)
      int first_routing = 0;
      int num_routings = 0;
  };

  struct CaptureRef {
      int routing = 0; // RoutingRef index
      bool newest_voice = false; // poly source read by a mono target: capture the newest voice
  };

  struct Step {
      Node* node = nullptr;
      bool departing = false;
      // False for nodes nothing listens to (no send, no live consumer, no live routing): the
      // step stays for identity and fades, but the engine skips it.
      bool active = true;
      int first_input = 0, num_inputs = 0;
      int first_mod = 0, num_mods = 0;
      int first_send = 0, num_sends = 0;
      int first_capture = 0, num_captures = 0;
      int first_feedback = 0, num_feedback = 0;
  };

  struct ParamEntry {
      ParamSlot* slot = nullptr;
      bool modulated = false;
  };

  class Program {
    public:
      Program() = default;
      Program(const Program&) = delete;
      Program& operator=(const Program&) = delete;

      std::vector<Step>& phase(Phase phase) { return phases_[static_cast<int>(phase)]; }
      const std::vector<Step>& phase(Phase phase) const { return phases_[static_cast<int>(phase)]; }

      // Kept alive by the program.
      std::vector<std::shared_ptr<Node>> nodes;
      std::vector<std::shared_ptr<Routing>> routings;
      std::vector<std::shared_ptr<Bus>> buses;
      std::vector<bool> bus_voice_sends; // per bus: some poly node sends to it
      int output_bus = -1;

      std::vector<InputRef> inputs;
      std::vector<SendRef> sends;
      std::vector<RoutingRef> routing_refs;
      std::vector<ParamMod> mods;
      std::vector<CaptureRef> captures;
      std::vector<CaptureRef> voice_captures; // voice sources read by mono targets
      std::vector<FeedbackWrite> feedback_writes;
      std::unordered_map<std::string, std::shared_ptr<FeedbackStore>> feedback_stores;
      std::vector<ParamEntry> params;
      // Twins' slots per voice context (index 0 unused), begun when that context runs.
      std::array<std::vector<ParamEntry>, kMaxContexts> context_params;
      std::vector<Node*> lifetime_nodes;
      // Something is fading out (a node, send or routing) or crossfading (an input): once
      // settled, a cleanup compile drops it.
      bool has_departing = false;
      // Voice contexts the program was compiled for, and whether its voice pass may run them
      // on several threads (false when a voice-pass routing writes shared state, such as a
      // routing amount).
      int num_contexts = 1;
      bool parallel_ok = true;

      // Identity for fade transfer: a program carries fade state over from the program it
      // was diffed against, and only if that is the one the audio thread is leaving.
      uint64_t serial = 0;
      uint64_t diffed_against = 0;

      // Set by the audio thread once every fade has reached its target. The patch layer then
      // recompiles to drop the departing nodes.
      std::atomic<bool> settled{ false };
      // Audio-thread copy of `settled`.
      bool settled_on_audio = false;

      // For diffing against the next compile. Keys use object addresses, so a node that is
      // removed and re-added under the same id counts as a new node.
      std::unordered_map<std::string, int> input_keys;
      std::unordered_map<std::string, int> send_keys;
      std::unordered_map<const Routing*, int> routing_keys;
      // Routing records for carrying departing routings into the next program.
      struct RoutingRecord {
          std::shared_ptr<Routing> routing;
          Node* source_node = nullptr;
          int source_output = 0;
          VoiceSource voice_source = VoiceSource::kNone;
          Node* target_node = nullptr;
          int target_param = -1;
          Routing* target_routing = nullptr;
          bool departing = false;
      };
      std::vector<RoutingRecord> routing_records;
      // Departing nodes' steps, by node, for carrying into the next program.
      std::unordered_map<const Node*, int> node_steps; // node -> index into nodes
      std::vector<Phase> node_phases;
      std::vector<int> node_step_index;
      std::vector<bool> node_departing;

    private:
      std::vector<Step> phases_[static_cast<int>(Phase::kNumPhases)];
  };

  struct CompileResult {
      std::unique_ptr<Program> program;
      std::string error;
  };

  // Message thread. `previous` is the program currently published (may be null).
  CompileResult compileProgram(const GraphSpec& spec, const Program* previous, const ContextSignals& voices);
} // namespace modulith::graph
