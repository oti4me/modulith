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

// A plain-thread VoiceExecutor for DSP tests (no JUCE): the same ticket protocol as the
// engine layer's VoiceWorkerPool, with jobs run inside nonblocking functions so RTSan builds
// check the worker side too.

#pragma once

#include "voice_executor.h"

#include <atomic>
#include <thread>
#include <vector>

namespace modulith::graph::test {
  class ThreadExecutor : public VoiceExecutor {
    public:
      explicit ThreadExecutor(int workers) {
        for (int i = 0; i < workers; ++i)
          threads_.emplace_back([this] { loop(); });
      }

      ~ThreadExecutor() override {
        quit_.store(true);
        wake_.fetch_add(1);
        wake_.notify_all();
        for (std::thread& thread : threads_)
          thread.join();
      }

      int concurrency() const override { return static_cast<int>(threads_.size()) + 1; }

      void run(int count, Job job, void* context) MODULITH_NONBLOCKING override {
        job_.store(job, std::memory_order_relaxed);
        context_.store(context, std::memory_order_relaxed);
        remaining_.store(count, std::memory_order_relaxed);
        uint64_t generation = ++generation_;
        ticket_.store(generation << 16 | static_cast<uint64_t>(count) << 8, std::memory_order_release);
        wake_.fetch_add(1, std::memory_order_release);
        wake_.notify_all();
        drain(generation);
        while (remaining_.load(std::memory_order_acquire) > 0) {
        }
        runs.fetch_add(1, std::memory_order_relaxed);
      }

      // Batches that went through the executor.
      std::atomic<int> runs{ 0 };

    private:
      void drain(uint64_t generation) MODULITH_NONBLOCKING {
        uint64_t ticket = ticket_.load(std::memory_order_acquire);
        while ((ticket >> 16) == generation && (ticket & 0xff) < ((ticket >> 8) & 0xff)) {
          if (!ticket_.compare_exchange_weak(ticket, ticket + 1))
            continue;
          job_.load()(context_.load(), static_cast<int>(ticket & 0xff));
          remaining_.fetch_sub(1, std::memory_order_release);
          ticket = ticket_.load(std::memory_order_acquire);
        }
      }

      void loop() {
        uint32_t seen = wake_.load();
        while (!quit_.load()) {
          wake_.wait(seen);
          seen = wake_.load();
          if (quit_.load())
            break;
          drain(ticket_.load(std::memory_order_acquire) >> 16);
        }
      }

      std::vector<std::thread> threads_;
      std::atomic<uint64_t> ticket_{ 0 };
      std::atomic<uint32_t> wake_{ 0 };
      std::atomic<int> remaining_{ 0 };
      std::atomic<Job> job_{ nullptr };
      std::atomic<void*> context_{ nullptr };
      std::atomic<bool> quit_{ false };
      uint64_t generation_ = 0;
  };
} // namespace modulith::graph::test
