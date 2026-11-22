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

#include "voice_worker_pool.h"

#include <thread>

#if defined(__aarch64__) || defined(_M_ARM64)
  #define MODULITH_CPU_PAUSE() __asm__ __volatile__("yield")
#elif defined(__x86_64__) || defined(_M_X64)
  #include <immintrin.h>
  #define MODULITH_CPU_PAUSE() _mm_pause()
#else
  #define MODULITH_CPU_PAUSE() ((void)0)
#endif

namespace modulith::patch {
  namespace {
    constexpr int kWorkerSpins = 2000; // spin briefly after a batch before sleeping
    constexpr uint64_t kIndexMask = 0xff;

    uint64_t ticketGeneration(uint64_t ticket) {
      return ticket >> 16;
    }
    int ticketCount(uint64_t ticket) {
      return static_cast<int>((ticket >> 8) & kIndexMask);
    }
    int ticketIndex(uint64_t ticket) {
      return static_cast<int>(ticket & kIndexMask);
    }
  } // namespace

  class VoiceWorkerPool::Worker : public Thread {
    public:
      Worker(VoiceWorkerPool& pool, int index) : Thread("Modulith voice " + String(index + 1)), pool_(pool) { }
      void run() override { pool_.workerLoop(*this); }

      WorkgroupToken token;
      int joined_version = 0;

    private:
      VoiceWorkerPool& pool_;
  };

  int VoiceWorkerPool::defaultWorkers() {
    // The voice pass has at most kMaxContexts parts; leave cores for the host's other tracks.
    int cores = static_cast<int>(std::thread::hardware_concurrency());
    if (cores >= 8)
      return graph::kMaxContexts - 1;
    if (cores >= 4)
      return 1;
    return 0;
  }

  VoiceWorkerPool::VoiceWorkerPool(int num_workers) {
    for (int i = 0; i < num_workers; ++i) {
      workers_.push_back(std::make_unique<Worker>(*this, i));
      if (!workers_.back()->startRealtimeThread(Thread::RealtimeOptions{}))
        workers_.back()->startThread(Thread::Priority::highest);
    }
  }

  VoiceWorkerPool::~VoiceWorkerPool() {
    quit_.store(true, std::memory_order_release);
    wake_.fetch_add(1, std::memory_order_release);
    wake_.notify_all();
    for (auto& worker : workers_)
      worker->stopThread(2000);
  }

  void VoiceWorkerPool::setWorkgroup(const AudioWorkgroup& workgroup) {
    const SpinLock::ScopedLockType lock(workgroup_lock_);
    workgroup_ = workgroup;
    workgroup_version_.fetch_add(1, std::memory_order_release);
  }

  void VoiceWorkerPool::run(int count, Job job, void* context) MODULITH_NONBLOCKING {
    if (count <= 0)
      return;
    job_.store(job, std::memory_order_relaxed);
    context_.store(context, std::memory_order_relaxed);
    remaining_.store(count, std::memory_order_relaxed);
    uint64_t generation = ++generation_;
    ticket_.store(generation << 16 | static_cast<uint64_t>(count) << 8, std::memory_order_release);
    wake_.fetch_add(1, std::memory_order_release);
    wake_.notify_all();

    drain(generation);
    while (remaining_.load(std::memory_order_acquire) > 0)
      MODULITH_CPU_PAUSE();
  }

  void VoiceWorkerPool::drain(uint64_t generation) MODULITH_NONBLOCKING {
    uint64_t ticket = ticket_.load(std::memory_order_acquire);
    while (ticketGeneration(ticket) == generation && ticketIndex(ticket) < ticketCount(ticket)) {
      if (!ticket_.compare_exchange_weak(ticket, ticket + 1, std::memory_order_acq_rel, std::memory_order_acquire))
        continue;
      job_.load(std::memory_order_relaxed)(context_.load(std::memory_order_relaxed), ticketIndex(ticket));
      remaining_.fetch_sub(1, std::memory_order_release);
      ticket = ticket_.load(std::memory_order_acquire);
    }
  }

  void VoiceWorkerPool::workerLoop(Worker& worker) {
    uint32_t seen = wake_.load(std::memory_order_acquire);
    while (!quit_.load(std::memory_order_acquire) && !worker.threadShouldExit()) {
      for (int i = 0; i < kWorkerSpins && wake_.load(std::memory_order_acquire) == seen; ++i)
        MODULITH_CPU_PAUSE();
      if (wake_.load(std::memory_order_acquire) == seen)
        wake_.wait(seen, std::memory_order_acquire);
      seen = wake_.load(std::memory_order_acquire);
      if (quit_.load(std::memory_order_acquire))
        break;

      int version = workgroup_version_.load(std::memory_order_acquire);
      if (version != worker.joined_version && workgroup_lock_.tryEnter()) {
        worker.token.reset();
        if (workgroup_)
          workgroup_.join(worker.token);
        worker.joined_version = version;
        workgroup_lock_.exit();
      }

      drain(ticketGeneration(ticket_.load(std::memory_order_acquire)));
    }
    worker.token.reset();
  }
} // namespace modulith::patch
