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

#include "program.h"

#include <algorithm>
#include <functional>
#include <queue>
#include <set>

namespace modulith::graph {
  Bus::Bus(std::string bus_id) :
      id(std::move(bus_id)), buffer(kMaxBufferSize, kMaxOversample), voice_accumulator(kMaxBufferSize, kMaxOversample) {
  }

  namespace {
    std::string addressKey(const void* pointer) {
      return std::to_string(reinterpret_cast<uintptr_t>(pointer));
    }

    std::string inputKey(const Node* node, int index) {
      return addressKey(node) + "#" + std::to_string(index);
    }

    std::string sendKey(const Node* node, int output, const std::string& bus) {
      return addressKey(node) + ">" + std::to_string(output) + ">" + bus;
    }

    Fade presentFade() {
      return Fade{ 1.0f, 1.0f, 1.0f, 1.0f };
    }
    Fade appearingFade() {
      return Fade{ 0.0f, 1.0f, 0.0f, 0.0f };
    }
    Fade departingFade() {
      return Fade{ 1.0f, 0.0f, 1.0f, 1.0f };
    }

    struct InputDraft {
        const Output* source = nullptr;
        const Output* previous_source = nullptr;
        Fade fade;
        int previous = -1;
        bool feedback = false;
        int feedback_source_info = -1;
    };

    struct SendDraft {
        int output = 0;
        int bus = 0;
        Fade fade;
        int previous = -1;
        std::string key;
    };

    struct NodeInfo {
        std::shared_ptr<Node> node;
        int order = 0; // spec index, or after every spec node for departing nodes
        bool departing = false;
        Phase phase = Phase::kVoice;
        std::vector<InputDraft> inputs;
        std::vector<SendDraft> sends;
        std::vector<int> input_buses; // bus index per input, or -1
    };

    struct RoutingDraft {
        std::shared_ptr<Routing> routing;
        int source_info = -1; // -1 for a voice source
        int source_output = 0;
        VoiceSource voice_source = VoiceSource::kNone;
        const Output* source = nullptr;
        int target_info = -1; // node owning the target parameter (or the ultimate one)
        int target_param = -1; // -1 when targeting a routing
        int target_routing = -1; // RoutingDraft index
        bool departing = false;
        Fade fade;
        int previous = -1;
        SourceMode mode = SourceMode::kDirect;
        bool snapshot_mono = false;
        bool capture = false;
        bool capture_newest = false;
        int ref_index = -1; // final index in program->routing_refs
        ParamSlot* targetSlot(std::vector<RoutingDraft>& drafts, std::vector<NodeInfo>& infos) const {
          if (target_routing >= 0)
            return &drafts[target_routing].routing->amount();
          return &infos[target_info].node->param(target_param);
        }
    };

    Phase sourcePhase(const RoutingDraft& draft, const std::vector<NodeInfo>& infos) {
      if (draft.source_info < 0)
        return Phase::kVoice;
      return infos[draft.source_info].phase;
    }

    // Reachability inside one phase's dependency graph.
    bool reaches(const std::vector<std::set<int>>& edges, int from, int to) {
      if (from == to)
        return true;
      std::vector<int> stack = { from };
      std::set<int> visited = { from };
      while (!stack.empty()) {
        int current = stack.back();
        stack.pop_back();
        for (int next : edges[current]) {
          if (next == to)
            return true;
          if (visited.insert(next).second)
            stack.push_back(next);
        }
      }
      return false;
    }
  } // namespace

  CompileResult compileProgram(const GraphSpec& spec, const Program* previous, const ContextSignals& voices) {
    const VoiceSignals& voice = *voices.voice[0];
    CompileResult result;
    auto fail = [&result](std::string message) {
      result.program.reset();
      result.error = std::move(message);
      return std::move(result);
    };

    static std::atomic<uint64_t> next_serial{ 1 };
    auto program = std::make_unique<Program>();
    program->serial = next_serial.fetch_add(1);
    program->diffed_against = previous ? previous->serial : 0;
    bool previous_settled = previous && previous->settled.load(std::memory_order_acquire);

    // ---- Nodes ----
    std::vector<NodeInfo> infos;
    std::unordered_map<const Node*, int> info_of;
    std::unordered_map<std::string, int> spec_id;
    for (const auto& entry : spec.nodes) {
      if (!entry.node)
        return fail("null node");
      if (spec_id.count(entry.node->id()))
        return fail("duplicate node id " + entry.node->id());
      if (info_of.count(entry.node.get()))
        return fail("node listed twice: " + entry.node->id());
      NodeInfo info;
      info.node = entry.node;
      info.order = static_cast<int>(infos.size());
      spec_id[entry.node->id()] = static_cast<int>(infos.size());
      info_of[entry.node.get()] = static_cast<int>(infos.size());
      infos.push_back(std::move(info));
    }

    int num_spec_nodes = static_cast<int>(infos.size());
    if (previous) {
      for (size_t i = 0; i < previous->nodes.size(); ++i) {
        const auto& node = previous->nodes[i];
        if (info_of.count(node.get()))
          continue;
        if (previous->node_departing[i] && previous_settled)
          continue;
        NodeInfo info;
        info.node = node;
        info.departing = true;
        info.order = num_spec_nodes + static_cast<int>(i);
        info_of[node.get()] = static_cast<int>(infos.size());
        infos.push_back(std::move(info));
      }
    }

    // ---- Buses ----
    std::unordered_map<std::string, int> bus_index;
    std::unordered_map<std::string, std::shared_ptr<Bus>> previous_buses;
    if (previous) {
      for (const auto& bus : previous->buses)
        previous_buses[bus->id] = bus;
    }
    for (const std::string& id : spec.buses) {
      if (bus_index.count(id))
        return fail("duplicate bus " + id);
      auto found = previous_buses.find(id);
      std::shared_ptr<Bus> bus = found != previous_buses.end() ? found->second : std::make_shared<Bus>(id);
      bus_index[id] = static_cast<int>(program->buses.size());
      program->buses.push_back(std::move(bus));
    }
    std::unordered_map<const Output*, int> bus_of_buffer;
    for (size_t i = 0; i < program->buses.size(); ++i)
      bus_of_buffer[&program->buses[i]->buffer] = static_cast<int>(i);

    if (!spec.output_bus.empty()) {
      auto found = bus_index.find(spec.output_bus);
      if (found == bus_index.end())
        return fail("unknown output bus " + spec.output_bus);
      program->output_bus = found->second;
    }

    // Which node owns an audio output.
    std::unordered_map<const Output*, int> owner_of;
    for (size_t i = 0; i < infos.size(); ++i) {
      Node* node = infos[i].node.get();
      for (int o = 0; o < node->numAudioOutputs(); ++o)
        owner_of[node->audioOutput(o)] = static_cast<int>(i);
    }

    // Outputs of previous buses that no longer exist read as silence.
    auto keepPointer = [&](const Output* source) -> const Output* {
      if (source == nullptr || source == Node::silence())
        return source;
      if (owner_of.count(source) || bus_of_buffer.count(source))
        return source;
      return Node::silence();
    };

    // ---- Inputs ----
    for (int i = 0; i < num_spec_nodes; ++i) {
      NodeInfo& info = infos[i];
      const GraphSpec::NodeEntry& entry = spec.nodes[i];
      Node* node = info.node.get();
      if (static_cast<int>(entry.inputs.size()) > node->numAudioInputs())
        return fail("too many inputs for " + node->id());

      for (int index = 0; index < node->numAudioInputs(); ++index) {
        const Output* source = Node::silence();
        int input_bus = -1;
        if (index < static_cast<int>(entry.inputs.size())) {
          const GraphSpec::Source& s = entry.inputs[index];
          if (!s.bus.empty()) {
            auto found = bus_index.find(s.bus);
            if (found == bus_index.end())
              return fail("unknown bus " + s.bus + " for " + node->id());
            input_bus = found->second;
            source = &program->buses[input_bus]->buffer;
          }
          else if (!s.node.empty()) {
            auto found = spec_id.find(s.node);
            if (found == spec_id.end())
              return fail("unknown input node " + s.node + " for " + node->id());
            Node* source_node = infos[found->second].node.get();
            if (s.output < 0 || s.output >= source_node->numAudioOutputs())
              return fail("bad output index from " + s.node);
            source = source_node->audioOutput(s.output);
          }
        }

        InputDraft draft;
        draft.source = source;
        draft.fade = presentFade();
        if (previous) {
          auto found = previous->input_keys.find(inputKey(node, index));
          if (found != previous->input_keys.end()) {
            const InputRef& old = previous->inputs[found->second];
            if (old.source == source) {
              draft.previous = found->second;
              if (old.previous_source && !previous_settled)
                draft.previous_source = keepPointer(old.previous_source);
            }
            else {
              draft.previous_source = keepPointer(old.source);
              draft.fade = appearingFade();
            }
          }
        }
        info.inputs.push_back(draft);
        info.input_buses.push_back(input_bus);
      }
    }

    // Departing nodes keep their previous wiring.
    for (size_t i = num_spec_nodes; i < infos.size(); ++i) {
      NodeInfo& info = infos[i];
      Node* node = info.node.get();
      for (int index = 0; index < node->numAudioInputs(); ++index) {
        InputDraft draft;
        draft.source = Node::silence();
        draft.fade = presentFade();
        auto found = previous->input_keys.find(inputKey(node, index));
        if (found != previous->input_keys.end()) {
          const InputRef& old = previous->inputs[found->second];
          draft.source = keepPointer(old.source);
          draft.previous = found->second;
          if (old.previous_source && !previous_settled)
            draft.previous_source = keepPointer(old.previous_source);
        }
        int input_bus = -1;
        auto bus = bus_of_buffer.find(draft.source);
        if (bus != bus_of_buffer.end())
          input_bus = bus->second;
        info.inputs.push_back(draft);
        info.input_buses.push_back(input_bus);
      }
    }

    // ---- Sends ----
    std::set<std::string> new_send_keys;
    for (int i = 0; i < num_spec_nodes; ++i) {
      NodeInfo& info = infos[i];
      Node* node = info.node.get();
      for (const auto& send : spec.nodes[i].sends) {
        auto found = bus_index.find(send.bus);
        if (found == bus_index.end())
          return fail("unknown send bus " + send.bus + " for " + node->id());
        if (send.output < 0 || send.output >= node->numAudioOutputs())
          return fail("bad send output for " + node->id());
        SendDraft draft;
        draft.output = send.output;
        draft.bus = found->second;
        draft.key = sendKey(node, send.output, send.bus);
        if (!new_send_keys.insert(draft.key).second)
          return fail("duplicate send from " + node->id() + " to " + send.bus);
        draft.fade = previous ? appearingFade() : presentFade();
        if (previous) {
          auto old = previous->send_keys.find(draft.key);
          if (old != previous->send_keys.end()) {
            draft.previous = old->second;
            draft.fade = presentFade();
          }
        }
        info.sends.push_back(draft);
      }
    }

    // Sends that went away fade out from wherever they were.
    if (previous) {
      for (size_t i = 0; i < infos.size(); ++i) {
        NodeInfo& info = infos[i];
        auto step_of = previous->node_steps.find(info.node.get());
        if (step_of == previous->node_steps.end())
          continue;
        int node_index = step_of->second;
        const Step& old_step =
            previous->phase(previous->node_phases[node_index])[previous->node_step_index[node_index]];
        for (int s = 0; s < old_step.num_sends; ++s) {
          int old_index = old_step.first_send + s;
          const SendRef& old = previous->sends[old_index];
          const std::string& bus_id = previous->buses[old.bus]->id;
          std::string key = sendKey(info.node.get(), old.output, bus_id);
          if (new_send_keys.count(key))
            continue;
          if (old.fade.target == 0.0f && previous_settled)
            continue;
          auto bus = bus_index.find(bus_id);
          if (bus == bus_index.end())
            continue;
          SendDraft draft;
          draft.output = old.output;
          draft.bus = bus->second;
          draft.key = key;
          draft.fade = departingFade();
          draft.previous = old_index;
          program->has_departing = true;
          new_send_keys.insert(key);
          info.sends.push_back(draft);
        }
      }
    }

    // ---- Phases ----
    for (NodeInfo& info : infos)
      info.phase = info.node->poly() ? Phase::kVoice : Phase::kGlobal;

    for (size_t i = 0; i < infos.size(); ++i) {
      NodeInfo& info = infos[i];
      for (size_t index = 0; index < info.inputs.size(); ++index) {
        for (const Output* source : { info.inputs[index].source, info.inputs[index].previous_source }) {
          if (source == nullptr || source == Node::silence())
            continue;
          bool from_bus = bus_of_buffer.count(source) > 0;
          auto owner = owner_of.find(source);
          bool from_poly = owner != owner_of.end() && infos[owner->second].node->poly();
          if (info.node->poly() && (from_bus || (owner != owner_of.end() && !from_poly)))
            return fail("poly node " + info.node->id() + " cannot read a bus or mono node");
          if (!info.node->poly() && from_poly)
            return fail("mono node " + info.node->id() + " cannot read a poly node directly (use a bus)");
        }
      }
    }

    // A mono node fed by a bus, or by a post node, runs after the voices.
    for (bool changed = true; changed;) {
      changed = false;
      for (NodeInfo& info : infos) {
        if (info.phase != Phase::kGlobal)
          continue;
        for (const InputDraft& input : info.inputs) {
          for (const Output* source : { input.source, input.previous_source }) {
            if (source == nullptr || source == Node::silence())
              continue;
            auto owner = owner_of.find(source);
            bool post_source =
                bus_of_buffer.count(source) || (owner != owner_of.end() && infos[owner->second].phase == Phase::kPost);
            if (post_source && info.phase != Phase::kPost) {
              info.phase = Phase::kPost;
              changed = true;
            }
          }
        }
      }
    }

    // ---- Audio dependencies ----
    std::vector<std::set<int>> edges(infos.size());
    // Bus producers feed bus readers in the post phase.
    std::vector<std::vector<int>> bus_producers(program->buses.size());
    for (size_t i = 0; i < infos.size(); ++i) {
      for (const SendDraft& send : infos[i].sends)
        bus_producers[send.bus].push_back(static_cast<int>(i));
    }
    // Bus readers depend on the bus's producers in the same phase.
    for (size_t i = 0; i < infos.size(); ++i) {
      NodeInfo& info = infos[i];
      for (const InputDraft& input : info.inputs) {
        for (const Output* source : { input.source, input.previous_source }) {
          auto bus = bus_of_buffer.find(source);
          if (bus == bus_of_buffer.end())
            continue;
          for (int producer : bus_producers[bus->second]) {
            if (infos[producer].phase == info.phase && producer != static_cast<int>(i))
              edges[producer].insert(static_cast<int>(i));
          }
        }
      }
    }
    for (size_t i = 0; i < infos.size(); ++i) {
      for (int next : edges[i]) {
        if (reaches(edges, next, static_cast<int>(i)))
          return fail("bus cycle through " + infos[i].node->id());
      }
    }

    // Node-to-node inputs, in patch order. One that would close a cycle becomes a feedback
    // input: it reads the source's previous block (e.g. two oscillators FMing each other).
    for (size_t i = 0; i < infos.size(); ++i) {
      int index = static_cast<int>(i);
      NodeInfo& info = infos[i];
      for (InputDraft& input : info.inputs) {
        if (input.previous_source) {
          auto owner = owner_of.find(input.previous_source);
          if (owner != owner_of.end()) {
            if (owner->second == index || reaches(edges, index, owner->second)) {
              input.previous_source = nullptr;
              input.fade = presentFade();
            }
            else
              edges[owner->second].insert(index);
          }
        }
        auto owner = owner_of.find(input.source);
        if (owner == owner_of.end())
          continue;
        if (owner->second == index || reaches(edges, index, owner->second)) {
          input.feedback = true;
          input.feedback_source_info = owner->second;
        }
        else
          edges[owner->second].insert(index);
      }
    }

    // ---- Routings ----
    std::vector<RoutingDraft> routings;
    std::unordered_map<const Routing*, int> routing_index;
    std::unordered_map<std::string, int> routing_id;
    for (const auto& entry : spec.routings) {
      if (!entry.routing)
        return fail("null routing");
      if (routing_index.count(entry.routing.get()) || routing_id.count(entry.routing->id()))
        return fail("duplicate routing " + entry.routing->id());
      routing_index[entry.routing.get()] = static_cast<int>(routings.size());
      routing_id[entry.routing->id()] = static_cast<int>(routings.size());
      RoutingDraft draft;
      draft.routing = entry.routing;
      routings.push_back(draft);
    }

    for (size_t r = 0; r < spec.routings.size(); ++r) {
      const auto& entry = spec.routings[r];
      RoutingDraft& draft = routings[r];
      const std::string& name = entry.routing->id();

      if (entry.voice_source != VoiceSource::kNone) {
        draft.voice_source = entry.voice_source;
        draft.source = voiceSourceOutput(voice, entry.voice_source);
        if (draft.source == nullptr)
          return fail("bad voice source for " + name);
      }
      else {
        auto found = spec_id.find(entry.source_node);
        if (found == spec_id.end())
          return fail("unknown source " + entry.source_node + " for " + name);
        Node* source_node = infos[found->second].node.get();
        if (entry.source_output < 0 || entry.source_output >= source_node->numModOutputs())
          return fail("bad mod output for " + name);
        draft.source_info = found->second;
        draft.source_output = entry.source_output;
        draft.source = source_node->modOutput(entry.source_output);
        if (draft.source == nullptr)
          return fail("source has no mod output for " + name);
      }

      if (!entry.target_routing.empty()) {
        auto found = routing_id.find(entry.target_routing);
        if (found == routing_id.end())
          return fail("unknown target routing " + entry.target_routing);
        if (found->second == static_cast<int>(r))
          return fail("routing targets itself: " + name);
        draft.target_routing = found->second;
      }
      else {
        auto found = spec_id.find(entry.target_node);
        if (found == spec_id.end())
          return fail("unknown target " + entry.target_node + " for " + name);
        int param = infos[found->second].node->findParam(entry.target_param);
        if (param < 0)
          return fail("unknown parameter " + entry.target_node + "." + entry.target_param);
        draft.target_info = found->second;
        draft.target_param = param;
      }

      draft.fade = previous ? appearingFade() : presentFade();
      if (previous) {
        auto old = previous->routing_keys.find(entry.routing.get());
        if (old != previous->routing_keys.end()) {
          draft.previous = old->second;
          draft.fade = presentFade();
        }
      }
    }

    // Routings that went away fade out, if their ends still exist.
    if (previous) {
      for (const auto& record : previous->routing_records) {
        if (routing_index.count(record.routing.get()))
          continue;
        if (record.departing && previous_settled)
          continue;
        RoutingDraft draft;
        draft.routing = record.routing;
        draft.departing = true;
        draft.fade = departingFade();
        program->has_departing = true;
        auto old = previous->routing_keys.find(record.routing.get());
        if (old != previous->routing_keys.end())
          draft.previous = old->second;

        if (record.voice_source != VoiceSource::kNone) {
          draft.voice_source = record.voice_source;
          draft.source = voiceSourceOutput(voice, record.voice_source);
        }
        else {
          auto source = info_of.find(record.source_node);
          if (source == info_of.end())
            continue;
          draft.source_info = source->second;
          draft.source_output = record.source_output;
          draft.source = record.source_node->modOutput(record.source_output);
        }

        if (record.target_routing) {
          auto target = routing_index.find(record.target_routing);
          if (target == routing_index.end())
            continue;
          draft.target_routing = target->second;
        }
        else {
          auto target = info_of.find(record.target_node);
          if (target == info_of.end())
            continue;
          draft.target_info = target->second;
          draft.target_param = record.target_param;
        }
        routing_index[record.routing.get()] = static_cast<int>(routings.size());
        routings.push_back(draft);
      }
    }

    // Resolve the node each routing ultimately modulates (following routing → routing).
    for (size_t r = 0; r < routings.size(); ++r) {
      int current = static_cast<int>(r);
      std::set<int> seen;
      while (routings[current].target_routing >= 0) {
        if (!seen.insert(current).second)
          return fail("routing cycle through " + routings[r].routing->id());
        current = routings[current].target_routing;
      }
      if (routings[r].target_routing >= 0)
        routings[r].target_info = routings[current].target_info;
    }

    // Source modes and modulation dependencies.
    for (RoutingDraft& draft : routings) {
      Phase source_phase = sourcePhase(draft, infos);
      Phase target_phase = infos[draft.target_info].phase;
      bool voice_source = draft.source_info < 0;

      if (source_phase == target_phase) {
        if (voice_source)
          continue; // voice sources are ready before any voice node runs
        if (draft.source_info == draft.target_info || reaches(edges, draft.target_info, draft.source_info)) {
          // A cycle: read last block's value.
          draft.mode = SourceMode::kSnapshot;
          draft.capture = true;
          draft.snapshot_mono = source_phase != Phase::kVoice;
        }
        else
          edges[draft.source_info].insert(draft.target_info);
      }
      else if (source_phase == Phase::kGlobal) {
        // Global sources are computed before everything else: read live.
      }
      else if (source_phase == Phase::kVoice) {
        // A voice value read by a mono node: the newest voice's value.
        draft.mode = SourceMode::kSnapshot;
        draft.capture = true;
        draft.capture_newest = true;
        draft.snapshot_mono = true;
      }
      else {
        // A post-phase source read earlier in the block: last block's value.
        draft.mode = SourceMode::kSnapshot;
        draft.capture = true;
        draft.snapshot_mono = true;
      }
    }

    // ---- Liveness ----
    // Roots: the output bus, departing nodes (fading out), and voice-lifetime envelopes that
    // are routed (they decide when voices end). Then: a bus a live node reads is live; a node
    // sending to a live bus is live; so is everything a live node reads (inputs, a source
    // being faded from, feedback) and every routing source whose target is live.
    std::vector<bool> live(infos.size(), false);
    {
      std::vector<bool> live_bus(program->buses.size(), false);
      if (program->output_bus >= 0)
        live_bus[program->output_bus] = true;
      for (size_t i = 0; i < infos.size(); ++i)
        live[i] = infos[i].departing;
      for (const RoutingDraft& draft : routings) {
        if (draft.source_info < 0 || draft.departing)
          continue;
        Node* source = infos[draft.source_info].node.get();
        if (source->poly() && source->hasFlag(kVoiceLifetime))
          live[draft.source_info] = true;
      }
      auto mark = [&](const Output* output, bool& changed) {
        auto found = owner_of.find(output);
        if (found != owner_of.end() && !live[found->second]) {
          live[found->second] = true;
          changed = true;
        }
      };
      for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < infos.size(); ++i) {
          if (!live[i]) {
            for (const SendDraft& send : infos[i].sends) {
              if (live_bus[send.bus]) {
                live[i] = true;
                changed = true;
              }
            }
          }
          if (!live[i])
            continue;
          for (int bus : infos[i].input_buses) {
            if (bus >= 0 && !live_bus[bus]) {
              live_bus[bus] = true;
              changed = true;
            }
          }
          for (const InputDraft& input : infos[i].inputs) {
            mark(input.source, changed);
            mark(input.previous_source, changed);
            if (input.feedback && input.feedback_source_info >= 0 && !live[input.feedback_source_info]) {
              live[input.feedback_source_info] = true;
              changed = true;
            }
          }
        }
        for (const RoutingDraft& draft : routings) {
          if (draft.source_info >= 0 && draft.target_info >= 0 && live[draft.target_info] &&
              !live[draft.source_info]) {
            live[draft.source_info] = true;
            changed = true;
          }
        }
      }
    }

    // ---- Order ----
    std::vector<int> order;
    {
      std::vector<int> indegree(infos.size(), 0);
      for (size_t i = 0; i < infos.size(); ++i) {
        for (int next : edges[i])
          indegree[next]++;
      }
      auto later = [&infos](int a, int b) { return infos[a].order > infos[b].order; };
      std::priority_queue<int, std::vector<int>, decltype(later)> ready(later);
      for (size_t i = 0; i < infos.size(); ++i) {
        if (indegree[i] == 0)
          ready.push(static_cast<int>(i));
      }
      while (!ready.empty()) {
        int current = ready.top();
        ready.pop();
        order.push_back(current);
        for (int next : edges[current]) {
          if (--indegree[next] == 0)
            ready.push(next);
        }
      }
      if (order.size() != infos.size())
        return fail("dependency cycle");
    }

    // ---- Emit ----
    // Routings grouped by the slot they modulate.
    std::unordered_map<const ParamSlot*, std::vector<int>> routings_into;
    for (size_t r = 0; r < routings.size(); ++r)
      routings_into[routings[r].targetSlot(routings, infos)].push_back(static_cast<int>(r));

    std::set<const ParamSlot*> modulated;
    std::function<void(ParamSlot*)> emitMod = [&](ParamSlot* slot) {
      auto found = routings_into.find(slot);
      if (found == routings_into.end() || modulated.count(slot))
        return;
      modulated.insert(slot);
      // Routings whose own amount is modulated are evaluated first.
      for (int r : found->second)
        emitMod(&routings[r].routing->amount());

      ParamMod mod;
      mod.slot = slot;
      mod.first_routing = static_cast<int>(program->routing_refs.size());
      for (int r : found->second) {
        RoutingDraft& draft = routings[r];
        RoutingRef ref;
        ref.routing = draft.routing.get();
        ref.source = draft.source;
        ref.mode = draft.mode;
        ref.snapshot_mono = draft.snapshot_mono;
        ref.fade = draft.fade;
        ref.previous = draft.previous;
        draft.ref_index = static_cast<int>(program->routing_refs.size());
        program->routing_refs.push_back(ref);
      }
      mod.num_routings = static_cast<int>(found->second.size());
      program->mods.push_back(mod);
    };

    program->bus_voice_sends.assign(program->buses.size(), false);
    program->node_departing.assign(infos.size(), false);
    program->node_phases.assign(infos.size(), Phase::kVoice);
    program->node_step_index.assign(infos.size(), 0);
    std::vector<int> step_of_info(infos.size(), -1);
    std::vector<std::vector<FeedbackWrite>> feedback_writes_of(infos.size());
    program->inputs.reserve(16);

    for (int info_index : order) {
      NodeInfo& info = infos[info_index];
      Step step;
      step.node = info.node.get();
      step.departing = info.departing;
      step.active = live[info_index];

      step.first_input = static_cast<int>(program->inputs.size());
      for (size_t index = 0; index < info.inputs.size(); ++index) {
        const InputDraft& draft = info.inputs[index];
        InputRef ref;
        ref.index = static_cast<int>(index);
        ref.source = draft.source;
        ref.previous_source = draft.previous_source;
        ref.fade = draft.fade;
        ref.previous = draft.previous;
        if (ref.previous_source) {
          for (int c = 0; c < std::max(1, voices.count); ++c)
            ref.mixes[c] = std::make_unique<Output>(kMaxBufferSize, kMaxOversample);
          program->has_departing = true;
        }
        std::string key = inputKey(step.node, static_cast<int>(index));
        if (draft.feedback) {
          std::shared_ptr<FeedbackStore> store;
          if (previous) {
            auto found = previous->feedback_stores.find(key);
            if (found != previous->feedback_stores.end())
              store = found->second;
          }
          if (!store)
            store = std::make_shared<FeedbackStore>(infos[draft.feedback_source_info].node->poly());
          ref.feedback = store;
          program->feedback_stores[key] = store;
          feedback_writes_of[draft.feedback_source_info].push_back({ draft.source, store.get() });
        }
        program->input_keys[key] = static_cast<int>(program->inputs.size());
        program->inputs.push_back(std::move(ref));
      }
      step.num_inputs = static_cast<int>(info.inputs.size());

      step.first_mod = static_cast<int>(program->mods.size());
      for (int p = 0; p < step.node->numParams(); ++p)
        emitMod(&step.node->param(p));
      step.num_mods = static_cast<int>(program->mods.size()) - step.first_mod;

      step.first_send = static_cast<int>(program->sends.size());
      for (const SendDraft& draft : info.sends) {
        SendRef ref;
        ref.output = draft.output;
        ref.bus = draft.bus;
        ref.fade = draft.fade;
        ref.previous = draft.previous;
        program->send_keys[draft.key] = static_cast<int>(program->sends.size());
        program->sends.push_back(ref);
        if (step.node->poly())
          program->bus_voice_sends[draft.bus] = true;
      }
      step.num_sends = static_cast<int>(info.sends.size());

      std::vector<Step>& steps = program->phase(info.phase);
      int node_index = static_cast<int>(program->nodes.size());
      program->nodes.push_back(info.node);
      program->node_steps[info.node.get()] = node_index;
      program->node_phases[node_index] = info.phase;
      program->node_step_index[node_index] = static_cast<int>(steps.size());
      program->node_departing[node_index] = info.departing;
      program->has_departing = program->has_departing || info.departing;
      step_of_info[info_index] = node_index;
      steps.push_back(step);
    }

    // Captures, grouped by the step of the node they read.
    std::vector<std::vector<CaptureRef>> captures_of(infos.size());
    for (RoutingDraft& draft : routings) {
      if (!draft.capture)
        continue;
      CaptureRef capture{ draft.ref_index, draft.capture_newest };
      if (draft.source_info < 0)
        program->voice_captures.push_back(capture);
      else
        captures_of[draft.source_info].push_back(capture);
    }
    for (size_t info_index = 0; info_index < infos.size(); ++info_index) {
      int node_index = step_of_info[info_index];
      Step& step = program->phase(program->node_phases[node_index])[program->node_step_index[node_index]];
      step.first_capture = static_cast<int>(program->captures.size());
      step.num_captures = static_cast<int>(captures_of[info_index].size());
      for (const CaptureRef& capture : captures_of[info_index])
        program->captures.push_back(capture);
    }

    // Feedback writes, grouped by the step of the node whose output is stored.
    for (size_t info_index = 0; info_index < infos.size(); ++info_index) {
      int node_index = step_of_info[info_index];
      Step& step = program->phase(program->node_phases[node_index])[program->node_step_index[node_index]];
      step.first_feedback = static_cast<int>(program->feedback_writes.size());
      step.num_feedback = static_cast<int>(feedback_writes_of[info_index].size());
      for (const FeedbackWrite& write : feedback_writes_of[info_index])
        program->feedback_writes.push_back(write);
    }

    // ---- Parameters, lifetime, records ----
    for (NodeInfo& info : infos) {
      Node* node = info.node.get();
      for (int p = 0; p < node->numParams(); ++p)
        program->params.push_back({ &node->param(p), modulated.count(&node->param(p)) > 0 });
    }

    for (RoutingDraft& draft : routings) {
      program->routings.push_back(draft.routing);
      program->routing_keys[draft.routing.get()] = draft.ref_index;
      for (int p = 0; p < Routing::kNumParams; ++p) {
        ParamSlot* slot = &draft.routing->param(p);
        program->params.push_back({ slot, modulated.count(slot) > 0 });
      }

      Program::RoutingRecord record;
      record.routing = draft.routing;
      record.source_node = draft.source_info >= 0 ? infos[draft.source_info].node.get() : nullptr;
      record.source_output = draft.source_output;
      record.voice_source = draft.voice_source;
      if (draft.target_routing >= 0)
        record.target_routing = routings[draft.target_routing].routing.get();
      else {
        record.target_node = infos[draft.target_info].node.get();
        record.target_param = draft.target_param;
      }
      record.departing = draft.departing;
      program->routing_records.push_back(record);

      if (!draft.departing && draft.source_info >= 0) {
        Node* source = infos[draft.source_info].node.get();
        if (source->poly() && source->hasFlag(kVoiceLifetime) && !infos[draft.source_info].departing &&
            std::find(program->lifetime_nodes.begin(), program->lifetime_nodes.end(), source) ==
                program->lifetime_nodes.end())
          program->lifetime_nodes.push_back(source);
      }
    }
    // An envelope in the signal path (a generator's amp envelope) decides it too, routed or
    // not, while it is being processed.
    for (size_t i = 0; i < infos.size(); ++i) {
      Node* node = infos[i].node.get();
      if (live[i] && !infos[i].departing && node->poly() && node->hasFlag(kVoiceLifetime) &&
          node->type().num_audio_inputs > 0 &&
          std::find(program->lifetime_nodes.begin(), program->lifetime_nodes.end(), node) == program->lifetime_nodes.end())
        program->lifetime_nodes.push_back(node);
    }

    // ---- Voice contexts ----
    // Poly nodes have a twin per extra context; every pointer the voice pass follows gets
    // its twin's version, and twins' parameter slots are begun every block like the node's.
    program->num_contexts = std::clamp(voices.count, 1, kMaxContexts);
    {
      int count = program->num_contexts;
      std::unordered_map<const Output*, std::array<const Output*, kMaxContexts>> twin_outputs;
      std::unordered_map<const ParamSlot*, std::pair<Node*, int>> slot_owner;
      for (NodeInfo& info : infos) {
        Node* node = info.node.get();
        if (!node->poly())
          continue;
        if (node->numContexts() != count)
          return fail(node->id() + " was prepared for another number of voice contexts");
        for (int o = 0; o < node->numAudioOutputs(); ++o) {
          auto& outputs = twin_outputs[node->audioOutput(o)];
          for (int c = 0; c < count; ++c)
            outputs[c] = node->twin(c)->audioOutput(o);
        }
        for (int o = 0; o < node->numModOutputs(); ++o) {
          auto& outputs = twin_outputs[node->modOutput(o)];
          for (int c = 0; c < count; ++c)
            outputs[c] = node->twin(c)->modOutput(o);
        }
        for (int p = 0; p < node->numParams(); ++p)
          slot_owner[&node->param(p)] = { node, p };
        for (int c = 1; c < count; ++c) {
          for (int p = 0; p < node->numParams(); ++p)
            program->context_params[c].push_back({ &node->twin(c)->param(p), modulated.count(&node->param(p)) > 0 });
        }
      }
      for (int v = static_cast<int>(VoiceSource::kNone) + 1; v < static_cast<int>(VoiceSource::kNumSources); ++v) {
        const Output* primary = voiceSourceOutput(voice, static_cast<VoiceSource>(v));
        if (!primary)
          continue;
        auto& outputs = twin_outputs[primary];
        for (int c = 0; c < count; ++c)
          outputs[c] = voiceSourceOutput(*voices.voice[c], static_cast<VoiceSource>(v));
      }
      auto at = [&](const Output* output, int c) -> const Output* {
        if (c == 0 || output == nullptr)
          return output;
        auto found = twin_outputs.find(output);
        return found == twin_outputs.end() ? output : found->second[c];
      };

      for (InputRef& input : program->inputs) {
        for (int c = 0; c < count; ++c) {
          input.sources[c] = at(input.source, c);
          input.previous_sources[c] = at(input.previous_source, c);
        }
      }
      for (RoutingRef& ref : program->routing_refs) {
        for (int c = 0; c < count; ++c)
          ref.sources[c] = at(ref.source, c);
      }
      for (FeedbackWrite& write : program->feedback_writes) {
        for (int c = 0; c < count; ++c)
          write.sources[c] = at(write.source, c);
      }
      for (ParamMod& mod : program->mods) {
        auto owner = slot_owner.find(mod.slot);
        for (int c = 0; c < count; ++c)
          mod.slots[c] = owner == slot_owner.end() ? mod.slot : &owner->second.first->twin(c)->param(owner->second.second);
      }
      // A voice-pass modulation of a slot no twin owns (a routing's amount) is written by every
      // pair: those programs run their voice pass on one thread.
      for (const Step& step : program->phase(Phase::kVoice)) {
        for (int m = 0; m < step.num_mods; ++m) {
          if (!slot_owner.count(program->mods[step.first_mod + m].slot))
            program->parallel_ok = false;
        }
      }
      for (size_t b = 0; b < program->buses.size(); ++b) {
        if (!program->bus_voice_sends[b])
          continue;
        for (auto& accumulator : program->buses[b]->pair_accumulators) {
          if (!accumulator)
            accumulator = std::make_unique<Output>(kMaxBufferSize, kMaxOversample);
        }
      }
    }

    // The engine decides when the program is settled, once it is running.
    program->settled.store(false, std::memory_order_release);
    program->settled_on_audio = false;

    result.program = std::move(program);
    return result;
  }
} // namespace modulith::graph
