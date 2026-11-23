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

// Engine v2: a node is one module instance (an oscillator, a filter, an LFO, a reverb...).
// Nodes persist across program swaps, so editing the graph never resets other modules.

#pragma once

#include "graph_common.h"
#include "param.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace modulith::graph {
  class Node;
  struct VoiceSignals;

  enum class Polyphony : uint8_t {
    kPoly, // runs once per voice pair, inside the voice pass
    kMono // runs once per block
  };

  enum NodeFlags : uint32_t {
    kNoFlags = 0,
    // An envelope: while one of these modulates anything, a released voice lives until
    // they all report it finished (activeMask).
    kVoiceLifetime = 1u << 0,
  };

  struct NodeType {
      std::string_view id;
      Polyphony polyphony = Polyphony::kPoly;
      std::span<const ParamSpec> params;
      int num_audio_inputs = 0;
      int num_audio_outputs = 0;
      int num_mod_outputs = 0;
      uint32_t flags = kNoFlags;
      std::unique_ptr<Node> (*create)(const NodeType& type, std::string id) = nullptr;
  };

  struct PrepareInfo {
      int sample_rate = kDefaultSampleRate;
      int oversample = 1;
      const VoiceSignals* voice = nullptr;
      // Voice contexts (poly nodes get a twin per extra context) and each one's signals.
      int num_contexts = 1;
      std::array<const VoiceSignals*, kMaxContexts> context_voice = {};
      // Host tempo, for tempo-synced modules (control rate).
      const Output* beats_per_second = nullptr;
      const Output* beats_per_bar = nullptr; // a bar in quarter notes, from the host's time signature
      // Audio coming into the plugin (its sidechain), at the host's rate: lanes 0 and 1 are
      // left and right, 2 and 3 the same again.
      const Output* audio_input = nullptr;
  };

  struct ProcessContext {
      // Samples in this block at the node's rate (voice rate for poly nodes).
      int num_samples = 0;
      // Poly nodes: the voice pair being processed. Mono nodes: kMonoSlot.
      int slot = kMonoSlot;
  };

  class Node {
    public:
      Node(const NodeType& type, std::string id);
      virtual ~Node();
      Node(const Node&) = delete;
      Node& operator=(const Node&) = delete;

      const NodeType& type() const { return type_; }
      const std::string& id() const { return id_; }
      bool poly() const { return type_.polyphony == Polyphony::kPoly; }
      bool hasFlag(NodeFlags flag) const { return (type_.flags & flag) != 0; }

      int numParams() const { return static_cast<int>(type_.params.size()); }
      ParamSlot& param(int index) { return params_[index]; }
      const ParamSlot& param(int index) const { return params_[index]; }
      int findParam(std::string_view name) const;

      int numAudioInputs() const { return type_.num_audio_inputs; }
      int numAudioOutputs() const { return type_.num_audio_outputs; }
      int numModOutputs() const { return type_.num_mod_outputs; }

      // Message thread, before the node is first published (and again after a sample-rate
      // change, with audio stopped). May allocate. Poly nodes also create and prepare their
      // twins (one per extra voice context).
      virtual void prepare(const PrepareInfo& info);
      const PrepareInfo& prepareInfo() const { return info_; }

      // ---- Voice contexts ----
      // The context this object runs (0 for the node itself, 1.. for its twins).
      int context() const { return context_; }
      int numContexts() const { return num_contexts_; }
      // The object that runs context `ctx`: a twin has its own kernels and buffers, shares
      // the node's module data (wavetable, sample, shape) and follows its parameter values.
      Node* twin(int ctx) { return ctx == 0 ? this : twins_[ctx - 1].get(); }
      const Node* twin(int ctx) const { return ctx == 0 ? this : twins_[ctx - 1].get(); }
      // Whether voice pair `pair` runs in this object.
      bool ownsPair(int pair) const { return !poly() || pair % num_contexts_ == context_; }

      // Audio thread.
      virtual void process(const ProcessContext& context) = 0;
      // Audio thread, before each block: the host song position in seconds, for tempo-synced
      // phases (LFO sync mode, chorus, flanger, phaser), as upstream correctToTime().
      virtual void correctToTime(double seconds) { }
      virtual void setAudioInput(int index, const Output* source) { audio_inputs_[index] = source; }
      const Output* audioInput(int index) const { return audio_inputs_[index]; }
      virtual Output* audioOutput(int index) { return owned_outputs_[index].get(); }
      virtual const Output* modOutput(int index) const { return nullptr; }
      // kVoiceLifetime nodes: lanes of this pair whose envelope has not finished yet.
      virtual poly_mask activeMask(int pair) const { return 0; }

      // A zero buffer for unconnected inputs.
      static const Output* silence();

      // ---- Live outputs, for the editor's animation ----
      // What this object can show of the run it just did for `slot`: an envelope's level and
      // phase, an LFO's value and phase, a compressor's band levels. Fills `outputs` (control
      // rate, or read at the first sample) and returns how many.
      static constexpr int kMaxLiveOutputs = 8;
      virtual int liveOutputs(int slot, const Output** outputs) { return 0; }
      // Audio thread, on the node itself: records the newest voice's values from `ran` (the
      // node or the twin that ran). `mask` picks that voice's lanes in a voice pair.
      // `clock` is the engine's block count, so readers can tell a value that is still being
      // written from one left behind by a node that no longer runs.
      void publishLive(Node& ran, int slot, bool voice, poly_mask mask, uint32_t clock);
      uint32_t liveClock() const { return live_clock_.load(std::memory_order_relaxed); }
      // Any thread.
      // Lanes 0 and 1 are left and right; mono nodes also keep lanes 2 and 3.
      float live(int output, int lane) const {
        return live_[static_cast<size_t>(output * 4 + (lane & 3))].load(std::memory_order_relaxed);
      }

      // CPU meter: this node's share of real time (smoothed), written by the engine on the
      // blocks it measures and read by the UI.
      float cpuLoad() const { return cpu_load_.load(std::memory_order_relaxed); }
      void setCpuLoad(float load) { cpu_load_.store(load, std::memory_order_relaxed); }
      // Engine scratch: time spent in this node during the block being measured.
      uint64_t meter_ns = 0;

    protected:
      // Prepares this object only (no twins), for subclasses that build kernels in between.
      void prepareSelf(const PrepareInfo& info);
      // Creates (first time) and prepares the twins; call after this object is built.
      void prepareTwins(const PrepareInfo& info);
      // A twin is about to be built: point it at the node's shared module data.
      virtual void shareStateFrom(Node& primary) { }

    private:
      int context_ = 0;
      int num_contexts_ = 1;
      std::vector<std::unique_ptr<Node>> twins_;
      const NodeType& type_;
      std::string id_;
      std::unique_ptr<ParamSlot[]> params_;
      std::vector<const Output*> audio_inputs_;
      std::vector<std::unique_ptr<Output>> owned_outputs_;
      PrepareInfo info_;
      std::atomic<float> cpu_load_{ 0.0f };
      std::array<std::atomic<float>, kMaxLiveOutputs * 4> live_ = {};
      std::atomic<uint32_t> live_clock_{ 0 };
  };
} // namespace modulith::graph
