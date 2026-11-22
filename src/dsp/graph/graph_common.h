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

// Engine v2 runtime (docs/07-engine-v2.md): shared constants.

#pragma once

#include "common.h"
#include "synth_constants.h"

namespace modulith::graph {
  // Two stereo voices share one 4-wide poly_float (lanes 0-1 and 2-3).
  constexpr int kVoicesPerPair = poly_float::kSize / 2;
  constexpr int kMaxVoicePairs = (kMaxPolyphony + kVoicesPerPair - 1) / kVoicesPerPair;
  // Slot index used for state that belongs to the mono (non-voice) pass.
  constexpr int kMonoSlot = kMaxVoicePairs;
  constexpr int kNumStateSlots = kMaxVoicePairs + 1;
  constexpr int kMaxBlockSamples = kMaxBufferSize * kMaxOversample;

  // Voice contexts: independent sets of voice buffers, so voice pairs can run on several
  // threads at once. Pair p always runs in context p % (number of contexts).
  constexpr int kMaxContexts = 4;

  // Length of the crossfade applied when a connection, send or routing appears or goes away.
  constexpr mono_float kEditFadeSeconds = 0.005f;
  // Length of the fade applied to a voice that ends without an envelope, or is stolen.
  constexpr mono_float kVoiceEndFadeSeconds = 0.005f;
} // namespace modulith::graph
