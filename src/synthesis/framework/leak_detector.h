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

// MODULITH_LEAK_DETECTOR(Class): counts live instances of Class in debug builds and
// reports leaks at exit; expands to nothing in release builds, so object layout and
// performance are unchanged. Replaces MODULITH_LEAK_DETECTOR in the JUCE-free DSP code.

#include <atomic>
#include <cstdio>

#if DEBUG

#ifndef MODULITH_LEAK_DETECTOR_FAILED
#include <cassert>
#define MODULITH_LEAK_DETECTOR_FAILED() assert(false)
#endif

namespace modulith::detail {
  template <class Owner>
  class LeakCounter {
    public:
      LeakCounter() noexcept { ++counter().live; }
      LeakCounter(const LeakCounter&) noexcept { ++counter().live; }
      LeakCounter& operator=(const LeakCounter&) noexcept = default;

      ~LeakCounter() {
        if (--counter().live < 0) {
          std::fprintf(stderr, "*** Deleted a dangling pointer to %s\n", Owner::getLeakedObjectClassName());
          MODULITH_LEAK_DETECTOR_FAILED();
        }
      }

    private:
      struct Counter {
          std::atomic<int> live{ 0 };

          ~Counter() {
            if (live.load() > 0) {
              std::fprintf(stderr, "*** Leaked objects detected: %d instance(s) of class %s\n", live.load(),
                           Owner::getLeakedObjectClassName());
              MODULITH_LEAK_DETECTOR_FAILED();
            }
          }
      };

      static Counter& counter() noexcept {
        static Counter instance;
        return instance;
      }
  };
} // namespace modulith::detail

#define MODULITH_LEAK_DETECTOR(Class) \
  friend class modulith::detail::LeakCounter<Class>; \
  static const char* getLeakedObjectClassName() noexcept { \
    return #Class; \
  } \
  modulith::detail::LeakCounter<Class> modulith_leak_counter_;

#else

#define MODULITH_LEAK_DETECTOR(Class)

#endif

#define MODULITH_DECLARE_NON_COPYABLE(Class) \
  Class(const Class&) = delete; \
  Class& operator=(const Class&) = delete;

#define MODULITH_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Class) \
  MODULITH_DECLARE_NON_COPYABLE(Class) \
  MODULITH_LEAK_DETECTOR(Class)
