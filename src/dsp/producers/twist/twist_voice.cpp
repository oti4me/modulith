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

#include "twist_voice.h"

#include "plaits/dsp/voice.h"

#include <algorithm>
#include <cstring>

namespace modulith {
  namespace {
    // The library lists its eight later engines first, then the classic sixteen.
    constexpr int kClassic = 16, kLaterEngines = 8;
    // Blocks the trigger is held high for (it is read through a short delay).
    constexpr int kTriggerBlocks = 16;
  } // namespace

  struct TwistVoice::Impl {
      plaits::Voice voice;
      plaits::Patch patch;
      plaits::Modulations modulations;
      char memory[16384];
      int trigger_left = 0;

      void init() {
        std::memset(memory, 0, sizeof(memory));
        stmlib::BufferAllocator allocator(memory, sizeof(memory));
        voice.Init(&allocator);
        std::memset(&patch, 0, sizeof(patch));
        std::memset(&modulations, 0, sizeof(modulations));
        patch.decay = 0.5f;
        patch.lpg_colour = 0.5f;
      }
  };

  TwistVoice::TwistVoice() : impl_(std::make_unique<Impl>()) {
    impl_->init();
  }

  TwistVoice::~TwistVoice() = default;

  void TwistVoice::start() {
    impl_->init();
    impl_->trigger_left = kTriggerBlocks;
  }

  void TwistVoice::render(const Settings& settings, float* out, float* aux) {
    Impl& impl = *impl_;
    int model = std::min(kNumModels - 1, std::max(0, settings.model));
    impl.patch.engine = model < kClassic ? kLaterEngines + model : model - kClassic;
    impl.patch.note = settings.note;
    impl.patch.harmonics = std::min(1.0f, std::max(0.0f, settings.harmonics));
    impl.patch.timbre = std::min(1.0f, std::max(0.0f, settings.timbre));
    impl.patch.morph = std::min(1.0f, std::max(0.0f, settings.morph));
    // Struck models get a trigger; the rest sound for as long as they are rendered.
    impl.modulations.trigger_patched = struck(model) || gated(model);
    impl.modulations.trigger = impl.trigger_left > 0 || (gated(model) && settings.held) ? 1.0f : 0.0f;
    // The struck models make their own envelope, so a patched level is only their accent.
    impl.modulations.level_patched = struck(model) && settings.accent >= 0.0f;
    impl.modulations.level = std::min(1.0f, std::max(0.0f, settings.accent));
    if (impl.trigger_left > 0)
      impl.trigger_left--;
    plaits::Voice::Frame frames[kBlock];
    impl.voice.Render(impl.patch, impl.modulations, frames, kBlock);
    for (int i = 0; i < kBlock; ++i) {
      out[i] = frames[i].out * (1.0f / 32768.0f);
      aux[i] = frames[i].aux * (1.0f / 32768.0f);
    }
  }
} // namespace modulith
