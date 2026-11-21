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

#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace modulith {

  // Bounded single-producer / single-consumer queue for handing messages between the audio
  // thread and another thread without locks or allocation (S7). Exactly one thread may push
  // and exactly one may pop. push() fails (returns false) when full instead of blocking.
  template <typename T, size_t kCapacity>
  class SpscQueue {
      static_assert(kCapacity > 1 && (kCapacity & (kCapacity - 1)) == 0, "capacity must be a power of two");

    public:
      bool push(const T& item) {
        size_t write = write_.load(std::memory_order_relaxed);
        if (write - read_.load(std::memory_order_acquire) == kCapacity)
          return false;
        items_[write & (kCapacity - 1)] = item;
        write_.store(write + 1, std::memory_order_release);
        return true;
      }

      // Producer side: whether push() would succeed.
      bool canPush() const {
        return write_.load(std::memory_order_relaxed) - read_.load(std::memory_order_acquire) < kCapacity;
      }

      bool pop(T& item) {
        size_t read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire))
          return false;
        item = items_[read & (kCapacity - 1)];
        read_.store(read + 1, std::memory_order_release);
        return true;
      }

      static constexpr size_t capacity() { return kCapacity; }

    private:
      std::array<T, kCapacity> items_{};
      alignas(64) std::atomic<size_t> write_{ 0 };
      alignas(64) std::atomic<size_t> read_{ 0 };
  };

} // namespace modulith
