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

// The advanced page (design: docs/07-engine-v2.md, E6): what is set once per patch.
// Left: a row per oscillator (note tracking, interpolation, unison stack and spreads), then
// voices, oversampling and analysis (oscilloscope and spectrum of the output).
// Right: the preset's details, and controllers (MIDI learn and host automation slots).

#pragma once

#include "ui_common.h"

#include <memory>

namespace modulith::ui2 {
  class AdvancedPage : public juce::Component {
    public:
      explicit AdvancedPage(UiContext& context);
      ~AdvancedPage() override;
      void refresh();
      void resized() override;
      void paint(juce::Graphics& g) override;

    private:
      class Box;
      class Oscillators;
      class Voices;
      class Oversampling;
      class Analysis;
      class Info;
      class Controllers;
      UiContext& context_;
      std::unique_ptr<Oscillators> oscillators_;
      std::unique_ptr<Oversampling> oversampling_;
      std::unique_ptr<Analysis> analysis_;
      std::unique_ptr<Voices> voices_;
      std::unique_ptr<Info> info_;
      std::unique_ptr<Controllers> controllers_;
  };
} // namespace modulith::ui2
