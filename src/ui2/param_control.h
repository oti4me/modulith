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

// One parameter of one module: a knob (continuous), a menu (named choices) or a toggle.
// Drop a modulator on it to add a routing; right-click for routings, automation slots and
// reset. Routings show as orange arcs outside the knob.

#pragma once

#include "ui_common.h"

namespace modulith::ui2 {
  // A rotary slider whose Option-drag edits modulation depth instead of the value.
  class KnobSlider : public juce::Slider {
    public:
      std::function<bool()> canEditDepth;
      std::function<void()> depthStart;
      std::function<void(float delta)> depthDrag;
      std::function<void()> depthEnd;

      void mouseDown(const juce::MouseEvent& event) override;
      void mouseDrag(const juce::MouseEvent& event) override;
      void mouseUp(const juce::MouseEvent& event) override;

    private:
      bool editing_depth_ = false;
      float last_y_ = 0.0f;
  };

  class ParamControl : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient {
    public:
      static constexpr int kWidth = 64;
      static constexpr int kHeight = 74;

      // `target` is the routing address prefix ("<module id>"); `param` the parameter.
      ParamControl(UiContext& context, std::string module_id, const graph::ParamSpec& spec, juce::Colour colour);

      // Pulls the value from the patch (unless the user is dragging).
      void refresh();
      const std::string& moduleId() const { return module_id_; }
      // Grid cells this control takes (menus and toggles are wider).
      int span() const { return kind_ == Kind::kKnob ? 1 : 2; }

      void resized() override;
      void paintOverChildren(juce::Graphics& g) override;
      void mouseDown(const juce::MouseEvent& event) override;

      bool isInterestedInDragSource(const SourceDetails& details) override;
      void itemDragEnter(const SourceDetails& details) override;
      void itemDragExit(const SourceDetails& details) override;
      void itemDropped(const SourceDetails& details) override;

    private:
      enum class Kind {
        kKnob,
        kChoice,
        kToggle
      };

      std::string address() const { return module_id_ + "." + spec_.name; }
      void setValue(float value);
      void showMenu();
      void editAmount(const std::string& routing_id);

      UiContext& context_;
      std::string module_id_;
      const graph::ParamSpec& spec_;
      Kind kind_ = Kind::kKnob;
      KnobSlider slider_;
      std::string depth_routing_;
      float depth_start_ = 0.0f;
      juce::ComboBox choice_;
      juce::ToggleButton toggle_;
      juce::Label label_;
      bool drag_hover_ = false;
      bool dragging_ = false;
  };
} // namespace modulith::ui2
