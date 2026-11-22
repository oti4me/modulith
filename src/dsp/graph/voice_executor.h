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

// Engine v2: what runs the voice pass's contexts in parallel. The DSP layer stays free of
// threading policy; the engine layer supplies real-time worker threads (see
// src/engine/patch/voice_worker_pool.h), tests may supply plain threads.

#pragma once

#include "common.h"

namespace modulith::graph {
  class VoiceExecutor {
    public:
      using Job = void (*)(void* context, int index);

      virtual ~VoiceExecutor() = default;
      // Threads that can run jobs at once, the calling thread included.
      virtual int concurrency() const = 0;
      // Audio thread: runs job(context, 0..count-1), the calling thread taking part, and
      // returns when every job has finished. Must not allocate, lock or block on anything
      // but the jobs themselves.
      virtual void run(int count, Job job, void* context) MODULITH_NONBLOCKING = 0;
  };
} // namespace modulith::graph
