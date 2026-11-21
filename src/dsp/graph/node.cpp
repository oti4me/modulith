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
    info_ = info;
    // Outputs match the kernels' (one block at the current oversampling); inputs such as
    // parameter buffers and silence are sized for the largest block.
    for (auto& output : owned_outputs_)
      output->ensureBufferSize(kMaxBufferSize * info.oversample);
    for (int i = 0; i < numParams(); ++i)
      params_[i].setSampleRate(info.sample_rate * info.oversample);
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
} // namespace modulith::graph
