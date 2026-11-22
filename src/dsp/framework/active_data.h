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

// The data the audio threads are reading, for Wavetable and Sample. Upstream had one audio
// thread and kept a single "in use" pointer: markUsed() set it, markUnused() cleared it, and
// the message thread waited for it to clear before freeing replaced data. With voice threads
// several readers overlap, so this packs a reader count with the pointer in one atomic word:
// the first reader pins the current data, later readers share it, the last one clears it.
// load() returns the pinned data (null when nobody reads), so the upstream accessors and the
// writer's "wait until unused" loop keep working unchanged.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace modulith {
  template <typename T>
  class ActiveData {
    public:
      ActiveData(std::nullptr_t = nullptr) { }

      // Audio threads. `current` is the writer's latest data (read atomically by the caller).
      void markUsed(T* current) {
        uint64_t state = state_.load(std::memory_order_seq_cst);
        for (;;) {
          uint64_t count = state >> kCountShift;
          uint64_t pointer = count > 0 ? (state & kPointerMask) : reinterpret_cast<uint64_t>(current);
          uint64_t next = ((count + 1) << kCountShift) | pointer;
          if (state_.compare_exchange_weak(state, next, std::memory_order_seq_cst))
            return;
        }
      }

      void markUnused() {
        uint64_t state = state_.load(std::memory_order_seq_cst);
        for (;;) {
          uint64_t count = state >> kCountShift;
          uint64_t next = count <= 1 ? 0 : ((count - 1) << kCountShift) | (state & kPointerMask);
          if (state_.compare_exchange_weak(state, next, std::memory_order_seq_cst))
            return;
        }
      }

      // The data being read, or null when no reader is active.
      T* load() const { return reinterpret_cast<T*>(state_.load(std::memory_order_seq_cst) & kPointerMask); }
      bool is_lock_free() const { return state_.is_lock_free(); }

    private:
      static constexpr int kCountShift = 48;
      static constexpr uint64_t kPointerMask = (uint64_t(1) << kCountShift) - 1;

      std::atomic<uint64_t> state_{ 0 };
  };
} // namespace modulith
