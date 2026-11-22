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

#include "node.h"

#include <algorithm>

namespace modulith::graph {
  namespace {
    // Namespace scope, so reading it on the audio thread never hits a static-init guard.
    const Output kSilence(kMaxBufferSize, kMaxOversample);
  } // namespace

  Node::Node(const NodeType& type, std::string id) : type_(type), id_(std::move(id)) {
    int num_params = numParams();
    params_ = std::make_unique<ParamSlot[]>(num_params);
    for (int i = 0; i < num_params; ++i)
      params_[i].init(type.params[i]);

    audio_inputs_.assign(type.num_audio_inputs, silence());
    for (int i = 0; i < type.num_audio_outputs; ++i)
      owned_outputs_.push_back(std::make_unique<Output>(kMaxBufferSize));
  }

  Node::~Node() = default;

  void Node::prepare(const PrepareInfo& info) {
    prepareSelf(info);
    prepareTwins(info);
  }

  void Node::prepareSelf(const PrepareInfo& info) {
    info_ = info;
    num_contexts_ = poly() ? std::clamp(info.num_contexts, 1, kMaxContexts) : 1;
    if (context_ > 0)
      info_.voice = info.context_voice[context_];
    // Outputs match the kernels' (one block at the current oversampling); inputs such as
    // parameter buffers and silence are sized for the largest block.
    for (auto& output : owned_outputs_)
      output->ensureBufferSize(kMaxBufferSize * info.oversample);
    for (int i = 0; i < numParams(); ++i)
      params_[i].setSampleRate(info.sample_rate * info.oversample);
  }

  void Node::prepareTwins(const PrepareInfo& info) {
    if (!poly() || context_ != 0)
      return;
    // The number of contexts is fixed for an engine's lifetime.
    MODULITH_ASSERT(twins_.empty() || static_cast<int>(twins_.size()) == num_contexts_ - 1);
    while (static_cast<int>(twins_.size()) < num_contexts_ - 1) {
      std::unique_ptr<Node> twin = type_.create(type_, id_);
      twin->context_ = static_cast<int>(twins_.size()) + 1;
      twin->num_contexts_ = num_contexts_;
      for (int i = 0; i < numParams(); ++i)
        twin->params_[i].follow(&params_[i]);
      twin->shareStateFrom(*this);
      twins_.push_back(std::move(twin));
    }
    for (auto& twin : twins_)
      twin->prepare(info);
  }

  int Node::findParam(std::string_view name) const {
    for (int i = 0; i < numParams(); ++i) {
      if (type_.params[i].name == name)
        return i;
    }
    return -1;
  }

  const Output* Node::silence() {
    return &kSilence;
  }
  void Node::publishLive(Node& ran, int slot, bool voice, poly_mask mask, uint32_t clock) {
    live_clock_.store(clock, std::memory_order_relaxed);
    const Output* outputs[kMaxLiveOutputs];
    int count = std::min(ran.liveOutputs(slot, outputs), kMaxLiveOutputs);
    for (int i = 0; i < count; ++i) {
      poly_float value = outputs[i]->buffer[0];
      if (voice) {
        // The newest voice's two lanes, wherever they sit in the pair.
        poly_float masked = value & mask;
        value = masked + utils::swapVoices(masked);
      }
      for (int lane = 0; lane < 4; ++lane)
        live_[static_cast<size_t>(i * 4 + lane)].store(value[lane], std::memory_order_relaxed);
    }
  }
} // namespace modulith::graph
