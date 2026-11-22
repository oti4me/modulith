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

// Engine v2: turns a Patch into a graph program and keeps the node objects behind it.
//
// Node objects are kept per module id, so a rebuild after an edit reuses every module that
// still exists (its DSP state carries on) and the engine crossfades what changed. Value
// edits go straight to the node's parameter slots without a rebuild.

#pragma once

#include "graph_engine.h"
#include "patch.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class Tuning;
class WavetableCreator;

namespace modulith::patch {
  class PatchBuilder {
    public:
      explicit PatchBuilder(graph::GraphEngine& engine);
      ~PatchBuilder();
      PatchBuilder(const PatchBuilder&) = delete;
      PatchBuilder& operator=(const PatchBuilder&) = delete;

      // Builds and publishes the graph for `patch`. Returns "" or an error, in which case the
      // engine keeps playing the previous graph.
      std::string build(const Patch& patch);

      // Value edits, no rebuild.
      bool setParam(const std::string& module_id, const std::string& param, float value);
      bool updateRouting(const Routing& routing);
      void applyVoiceSettings(const VoiceSettings& voice);
      // Applies a module's state (wavetable, sample, LFO shape) without rebuilding the graph.
      bool applyModuleState(const Module& module);
      // Sends a generator's drive amounts and targets to its running mixer.
      void applyDrives(const Module& module);

      // Message-thread timer: drops departing nodes once their fades finish and frees
      // programs the audio thread has let go of.
      void idle();

      // After a sample-rate or oversampling change, with audio stopped: prepare every node
      // again and rebuild.
      std::string reprepare(const Patch& patch);
      // True when the patch asks for a different oversampling than the engine runs.
      bool needsReprepare(const Patch& patch) const;

      graph::Node* node(const std::string& module_id) const;
      // A strong reference, for holders that may outlive the module (host bindings).
      std::shared_ptr<graph::Node> nodeHandle(const std::string& module_id) const;
      graph::Routing* routing(const std::string& routing_id) const;
      // The wavetable editor's model for an oscillator (null for other modules).
      WavetableCreator* wavetableCreator(const std::string& oscillator_id) const;

    private:
      struct Entry {
          std::shared_ptr<graph::Node> node;
          std::string type;
          json applied_state;
          bool state_applied = false;
          std::unique_ptr<WavetableCreator> wavetable;
      };

      Entry& ensureNode(const Module& module);
      void applyState(const Module& module, Entry& entry);
      void applyParams(const Module& module, graph::Node& node);
      std::shared_ptr<graph::Routing> ensureRouting(const Routing& routing);

      graph::GraphEngine& engine_;
      std::unordered_map<std::string, std::unique_ptr<Entry>> nodes_;
      std::shared_ptr<graph::Node> internalNode(const std::string& id, const graph::NodeType& type);
      std::unordered_map<std::string, std::shared_ptr<graph::Node>> internal_; // chain summing points
      std::unordered_map<std::string, std::shared_ptr<graph::Routing>> routings_;
      // The tuning the voice allocator reads. Replaced tables stay alive a while, because the
      // audio thread may be mid-note-on with the old pointer.
      std::unique_ptr<Tuning> tuning_;
      json tuning_state_;
      struct RetiredTuning {
          std::unique_ptr<Tuning> tuning;
          uint32_t time_ms = 0;
      };
      std::vector<RetiredTuning> retired_tunings_;
      graph::GraphSpec last_spec_;
      bool has_spec_ = false;
  };
} // namespace modulith::patch
