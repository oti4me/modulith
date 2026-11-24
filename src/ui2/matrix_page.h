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

// The modulation matrix page (design: docs/07-engine-v2.md, E6): every routing as a row
// (bypass, source, bipolar, stereo, curve, amount, destination), and the selected routing's
// remap curve beside it.

#pragma once

#include "ui_common.h"

#include <memory>
#include <vector>
#include <string>

namespace modulith::ui2 {
  // "Filter 1 > Cutoff" for "<module id>.<param>" (or a routing's amount).
  juce::String describeTarget(const patch::Patch& patch, const std::string& target);
  // Every module's parameters as sub-menus; `choose` gets "<module id>.<param>".
  void addParameterMenu(juce::PopupMenu& menu, const patch::Patch& patch, const std::string& current,
                        std::function<void(const std::string&)> choose);

  class MatrixPage : public juce::Component {
    public:
      explicit MatrixPage(UiContext& context);
      ~MatrixPage() override;
      // The patch changed: rows and the curve are read again.
      void refresh();
      // The animation tick: live ticks on the amount bars.
      void animate();
      void resized() override;
      void paint(juce::Graphics& g) override;

    private:
      class Table;
      class Remap;
      UiContext& context_;
      juce::Viewport view_;
      std::unique_ptr<Table> table_;
      std::unique_ptr<Remap> remap_;
      juce::Rectangle<int> table_box_, remap_box_;
      std::vector<float> live_shown_; // each routing's source as its live tick last showed it
  };
} // namespace modulith::ui2
