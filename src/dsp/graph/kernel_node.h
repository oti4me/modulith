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

// Engine v2: a node that hosts upstream DSP kernels (Processors) directly.
//
// A subclass builds a short chain of prototype kernels once, plugging their inputs into
// parameter slots, voice signals and each other. Poly nodes then get one clone of the chain
// per voice pair. Clones share their input and output buffers with the prototype (voice
// pairs are processed one after another), and keep their own DSP state, exactly as the
// upstream voice handler's clones did.

#pragma once

#include "node.h"
#include "voice_allocator.h"

#include <memory>
#include <vector>

namespace modulith::graph {
  class KernelNode : public Node {
    public:
      KernelNode(const NodeType& type, std::string id);
      ~KernelNode() override;

      void prepare(const PrepareInfo& info) override;
      void process(const ProcessContext& context) override;
      void setAudioInput(int index, const Output* source) override;
      Output* audioOutput(int index) override { return audio_outputs_[index]; }
      const Output* modOutput(int index) const override { return mod_outputs_[index]; }

    protected:
      // Called once, at the first prepare(): create the prototype kernels and wire them.
      virtual void build(const PrepareInfo& info) = 0;
      // Hooks around the kernel chain, for values a node derives itself.
      virtual void preProcess(const ProcessContext& context) { }
      virtual void postProcess(const ProcessContext& context) { }

      // Adds a prototype kernel; kernels run in the order added.
      template <typename T>
      T* addKernel(std::unique_ptr<T> kernel) {
        T* raw = kernel.get();
        prototypes_.push_back(std::move(kernel));
        return raw;
      }

      // Routes node audio input `index` to a kernel input (several kernels may share one).
      void bindAudioInput(int index, Processor* kernel, int kernel_input);
      void setAudioOutput(int index, Output* output) { audio_outputs_[index] = output; }
      void setModOutput(int index, const Output* output) { mod_outputs_[index] = output; }

      // The buffer a parameter's final value is written to.
      const Output* paramOut(int index) { return param(index).output(); }
      const Output* paramOut(std::string_view name);
      const VoiceSignals& voice() const { return *prepareInfo().voice; }

      // The clone of prototype `kernel` that runs for this slot (null for a pair another
      // context runs).
      Processor* kernelFor(int slot, int kernel) {
        std::vector<Processor*>& chain = chainFor(slot);
        return chain.empty() ? nullptr : chain[kernel];
      }
      int numKernels() const { return static_cast<int>(prototypes_.size()); }

      // A control-rate output that never triggers or changes (for mono nodes' reset inputs).
      static const Output* noTrigger();
      // A control-rate zero and one.
      static const Output* zero();
      static const Output* one();
      // MIDI note 60, the keytracking reference.
      static const Output* centerNote();

      // Node-owned buffers for values derived in preProcess().
      Output* addControlOutput();
      Output* addAudioBuffer();

    private:
      std::vector<Processor*>& chainFor(int slot) { return poly() ? clones_[slot] : mono_chain_; }

      bool built_ = false;
      std::vector<std::unique_ptr<Processor>> prototypes_;
      std::vector<std::vector<Processor*>> clones_; // [pair][kernel]
      std::vector<std::unique_ptr<Processor>> owned_clones_;
      std::vector<Processor*> mono_chain_;
      struct Binding {
          Processor* kernel;
          int input;
      };
      std::vector<std::vector<Binding>> audio_bindings_;
      std::vector<Output*> audio_outputs_;
      std::vector<const Output*> mod_outputs_;
      std::vector<std::unique_ptr<Output>> derived_;
  };
} // namespace modulith::graph
