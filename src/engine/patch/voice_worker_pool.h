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

// Real-time worker threads for the engine's voice pass (graph::VoiceExecutor). Workers sleep
// on an atomic wait between blocks (no locks), wake when the audio thread posts a batch, take
// jobs alongside it, and join the host's audio workgroup on Apple platforms so the system
// schedules them with the audio thread.

#pragma once

#include "juce_engine.h"
#include "graph_common.h"
#include "voice_executor.h"

#include <atomic>
#include <memory>
#include <vector>

namespace modulith::patch {
  class VoiceWorkerPool : public graph::VoiceExecutor {
    public:
      // Workers this machine can usefully run besides the audio thread (0 on small machines).
      static int defaultWorkers();

      explicit VoiceWorkerPool(int num_workers);
      ~VoiceWorkerPool() override;

      int concurrency() const override { return static_cast<int>(workers_.size()) + 1; }
      void run(int count, Job job, void* context) MODULITH_NONBLOCKING override;

      // Audio thread (AudioProcessor::audioWorkgroupContextChanged): workers join it on their
      // next wake.
      void setWorkgroup(const AudioWorkgroup& workgroup);

    private:
      class Worker;
      friend class Worker;

      // Takes jobs of batch `generation` until none are left.
      void drain(uint64_t generation) MODULITH_NONBLOCKING;
      void workerLoop(Worker& worker);

      // Batch ticket: generation << 16 | job count << 8 | next job index.
      std::atomic<uint64_t> ticket_{ 0 };
      std::atomic<uint32_t> wake_{ 0 };
      std::atomic<int> remaining_{ 0 };
      std::atomic<Job> job_{ nullptr };
      std::atomic<void*> context_{ nullptr };
      uint64_t generation_ = 0; // audio thread
      std::atomic<bool> quit_{ false };

      SpinLock workgroup_lock_;
      AudioWorkgroup workgroup_;
      std::atomic<int> workgroup_version_{ 0 };

      std::vector<std::unique_ptr<Worker>> workers_;
  };
} // namespace modulith::patch
