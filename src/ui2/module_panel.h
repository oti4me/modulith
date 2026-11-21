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

// One module: a header (name, power, menu) over controls generated from the type's
// parameters, plus type-specific extras (waveform and FM sources for oscillators, sample
// loading, LFO shapes, a drag handle for modulation sources).

#pragma once

#include "param_control.h"

#include <memory>
#include <vector>

namespace modulith::ui2 {
  enum class PanelRole {
    kSource,
    kInsert,
    kEffect,
    kFader,
    kModulator,
    kMacro,
    kVoice
  };

  class ModulePanel : public juce::Component, public juce::DragAndDropTarget {
    public:
      ModulePanel(UiContext& context, const patch::Module& module, PanelRole role);
      ~ModulePanel() override;

      int preferredHeight(int width) const;
      void refresh();
      // Updates the CPU readout in the header.
      void updateMeter();
      const std::string& moduleId() const { return module_id_; }

      void resized() override;
      void paint(juce::Graphics& g) override;
      void paintOverChildren(juce::Graphics& g) override;
      void mouseDrag(const juce::MouseEvent& event) override;

      // Dragging a panel by its header onto another moves it there.
      bool isInterestedInDragSource(const SourceDetails& details) override;
      void itemDragEnter(const SourceDetails& details) override;
      void itemDragExit(const SourceDetails& details) override;
      void itemDropped(const SourceDetails& details) override;

    private:
      class DragHandle;
      class Waveform;

      juce::Colour roleColour() const;
      int columnsFor(int width) const;
      void showModuleMenu();
      void showWaveMenu();
      void showShapeMenu();
      void loadSample();
      void loadWavetableAudio(int style);
      void setFm(int slot, juce::ComboBox& box);

      UiContext& context_;
      std::string module_id_;
      std::string type_;
      PanelRole role_;
      juce::Label name_;
      juce::Label meter_;
      juce::ToggleButton power_;
      juce::TextButton menu_{ "..." };
      std::unique_ptr<DragHandle> handle_;
      std::unique_ptr<Waveform> waveform_;
      juce::TextButton extra_button_;
      juce::ComboBox fm_a_;
      juce::ComboBox fm_b_;
      std::vector<std::string> fm_choices_;
      std::vector<std::unique_ptr<ParamControl>> controls_;
      std::unique_ptr<juce::FileChooser> chooser_;
      bool drop_hover_ = false;
  };
} // namespace modulith::ui2
