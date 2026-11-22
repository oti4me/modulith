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

#include "kernel_node.h"

namespace modulith::graph {
  namespace {
    // Namespace scope (initialized before main), so audio-thread reads never hit a
    // static-init guard.
    struct Constant {
        explicit Constant(mono_float value) { output.buffer[0] = value; }
        cr::Output output;
    };
    const Constant kNoTrigger(0.0f);
    const Constant kZero(0.0f);
    const Constant kOne(1.0f);
    const Constant kCenterNote(kMidiTrackCenter);
  } // namespace

  KernelNode::KernelNode(const NodeType& type, std::string id) : Node(type, std::move(id)) {
    audio_bindings_.resize(type.num_audio_inputs);
    audio_outputs_.assign(type.num_audio_outputs, nullptr);
    mod_outputs_.assign(type.num_mod_outputs, nullptr);
    for (int i = 0; i < type.num_audio_outputs; ++i)
      audio_outputs_[i] = Node::audioOutput(i);
  }

  KernelNode::~KernelNode() = default;

  const Output* KernelNode::paramOut(std::string_view name) {
    int index = findParam(name);
    MODULITH_ASSERT(index >= 0);
    return param(index).output();
  }

  const Output* KernelNode::noTrigger() {
    return &kNoTrigger.output;
  }
  const Output* KernelNode::zero() {
    return &kZero.output;
  }
  const Output* KernelNode::one() {
    return &kOne.output;
  }
  const Output* KernelNode::centerNote() {
    return &kCenterNote.output;
  }

  Output* KernelNode::addControlOutput() {
    derived_.push_back(std::make_unique<cr::Output>());
    return derived_.back().get();
  }

  Output* KernelNode::addAudioBuffer() {
    derived_.push_back(std::make_unique<Output>(kMaxBufferSize, kMaxOversample));
    return derived_.back().get();
  }

  void KernelNode::bindAudioInput(int index, Processor* kernel, int kernel_input) {
    audio_bindings_[index].push_back({ kernel, kernel_input });
    kernel->plug(Node::silence(), kernel_input);
  }

  void KernelNode::prepare(const PrepareInfo& info) {
    prepareSelf(info);
    if (!built_) {
      build(info);
      built_ = true;
      for (auto& kernel : prototypes_) {
        kernel->setOversampleAmount(info.oversample);
        if (!kernel->initialized())
          kernel->init();
      }

      if (poly()) {
        clones_.resize(kMaxVoicePairs);
        for (int pair = 0; pair < kMaxVoicePairs; ++pair) {
          if (!ownsPair(pair))
            continue; // runs in another context's twin
          for (auto& kernel : prototypes_) {
            owned_clones_.emplace_back(kernel->clone());
            clones_[pair].push_back(owned_clones_.back().get());
          }
        }
      }
      else {
        for (auto& kernel : prototypes_)
          mono_chain_.push_back(kernel.get());
      }
    }

    for (auto& kernel : prototypes_) {
      kernel->setOversampleAmount(info.oversample);
      kernel->setSampleRate(info.sample_rate);
    }
    for (auto& kernel : owned_clones_) {
      kernel->setOversampleAmount(info.oversample);
      kernel->setSampleRate(info.sample_rate);
    }
    prepareTwins(info);
  }

  void KernelNode::setAudioInput(int index, const Output* source) {
    Node::setAudioInput(index, source);
    // Inputs are shared between a prototype and its clones.
    for (const Binding& binding : audio_bindings_[index])
      binding.kernel->input(binding.input)->source = source;
  }

  void KernelNode::process(const ProcessContext& context) {
    preProcess(context);
    for (Processor* kernel : chainFor(context.slot))
      kernel->process(context.num_samples);
    postProcess(context);
  }
} // namespace modulith::graph
