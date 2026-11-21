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

// Minimal node types for testing the engine v2 runtime without real DSP.

#pragma once

#include "node.h"

namespace modulith::graph::test {
  // Poly source: outputs its "level" parameter (audio rate) as DC.
  extern const NodeType kTone;
  // Gain, poly or mono: out = in × "gain".
  extern const NodeType kPolyGain;
  extern const NodeType kMonoGain;
  // Modulators whose mod output is their "value" parameter (control rate).
  extern const NodeType kGlobalValue; // mono
  extern const NodeType kVoiceValue; // poly
  // Poly modulator: note / 128.
  extern const NodeType kNoteValue;
  // Poly envelope: 1 while held; after release stays 1 for "release" samples, then 0.
  // Has kVoiceLifetime.
  extern const NodeType kTestEnvelope;

  // Samples processed by a node since creation (for state-preservation checks).
  long long processedSamples(const Node& node);
} // namespace modulith::graph::test
