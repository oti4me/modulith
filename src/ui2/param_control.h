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
  // The editor's slider: the left button moves it (alt-drag sets a modulation depth where
  // there is one, as does a drag that starts on a routing's handle); the right button never
  // does, so a menu can open without a change.
  class KnobSlider : public juce::Slider {
    public:
      // Whether a press at `position` (slider coordinates; `alt`: Option held) edits a
      // modulation depth rather than the value.
      std::function<bool(juce::Point<float> position, bool alt)> canEditDepth;
      std::function<void()> depthStart;
      std::function<void(float delta)> depthDrag;
      std::function<void()> depthEnd;

      void mouseDown(const juce::MouseEvent& event) override;
      void mouseDrag(const juce::MouseEvent& event) override;
      void mouseUp(const juce::MouseEvent& event) override;
      // Bars thicken while the mouse is over them.
      void mouseEnter(const juce::MouseEvent& event) override {
        juce::Slider::mouseEnter(event);
        repaint();
      }
      void mouseExit(const juce::MouseEvent& event) override {
        juce::Slider::mouseExit(event);
        repaint();
      }

    private:
      bool editing_depth_ = false;
      bool menu_click_ = false;
      float last_y_ = 0.0f;
  };

  class ParamControl : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient {
    public:
      static constexpr int kWidth = 64;
      static constexpr int kHeight = 74;
      // The right-click menu (also for the snapshot tool).
      void openMenu() { showMenu(); }
      std::string paramName() const { return std::string(spec_.name); }

      // How the control looks (module faces pick one per parameter).
      enum class Style {
        kKnob, // knob with its label below
        kBigKnob, // larger knob, white pointer, no label (the face labels it)
        kValue, // draggable value text ("16v", "180", "100%")
        kSelector, // "<  TEXT  >" for named choices
        kChoiceText, // the choice's name only; click for the list
        kHSlider, // horizontal bar
        kVSlider, // vertical bar
        kTextToggle, // a word lit in the section colour when on ("SYNC", "STEREO")
        kIconToggle // an icon lit when on (keytrack, random phase, loop, bounce)
      };
      enum class Icon {
        kNone,
        kKeyboard,
        kShuffle,
        kLoop,
        kBounce
      };

      // `target` is the routing address prefix ("<module id>"); `param` the parameter.
      ParamControl(UiContext& context, std::string module_id, const graph::ParamSpec& spec, juce::Colour colour);
      ~ParamControl() override;

      // Pulls the value from the patch (unless the user is dragging).
      void refresh();
      // The animation tick: shows where modulation has taken the value.
      void animate();
      const std::string& moduleId() const { return module_id_; }
      const graph::ParamSpec& spec() const { return spec_; }

      void setStyle(Style style);
      Style style() const { return style_; }
      // Label text (shown under knobs); empty hides it.
      void setLabel(const juce::String& text);
      // Value text for kValue (and the popup while dragging).
      void setFormatter(std::function<juce::String(float)> formatter);
      void setIcon(Icon icon);
      // Bars: a thin grey tick instead of the coloured marker.
      void setTickMarker(bool tick) {
        slider_.getProperties().set("tick", tick ? "1" : "");
        repaint();
      }
      // Bars: how thick the bar is drawn at rest, in pixels, when its bounds are wider than
      // that so it is easier to grab. Under the mouse it fills (nearly) the whole bounds.
      void setRestThickness(float pixels) { slider_.getProperties().set("rest", pixels); }
      // Horizontal bars: drawn as a level fader (a thin filled track and a slim bright line).
      void setFaderLook() {
        slider_.getProperties().set("fader", "1");
        repaint();
      }
      // Bars: the faint track alone (something else draws what it shows).
      void setBare() {
        slider_.getProperties().set("tick", "bare");
        repaint();
      }
      // Grid cells this control takes (menus and toggles are wider).
      int span() const { return kind_ == Kind::kKnob ? 1 : 2; }

      void resized() override;
      void paintOverChildren(juce::Graphics& g) override;
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseMove(const juce::MouseEvent& event) override;
      void mouseExit(const juce::MouseEvent& event) override;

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

      class Selector;
      class Toggle;
      class HandleLabel;

      std::string address() const { return module_id_ + "." + spec_.name; }
      juce::Colour colour_;
      void setValue(float value);
      void showMenu();
      // Typing a value: a field over the control, Return to set, Escape to leave it.
      void showValueEntry();
      void commitValueEntry();

      UiContext& context_;
      std::string module_id_;
      const graph::ParamSpec& spec_;
      Kind kind_ = Kind::kKnob;
      KnobSlider slider_;
      std::string depth_routing_;
      float depth_start_ = 0.0f;
      bool depth_dragging_ = false;
      // Knobs: the routing whose handle (a dot at the end of its arc, shown while the mouse
      // is over the knob) is under the mouse; dragging it sets that routing's amount.
      std::string handle_hover_;
      std::string handleAt(juce::Point<float> in_slider) const;
      // Over the editor, above the knob: which routing the hovered or dragged handle is, and
      // its amount. Hidden with an empty id.
      std::unique_ptr<HandleLabel> handle_label_;
      void showHandleLabel(const std::string& routing_id);
      std::unique_ptr<Selector> selector_;
      std::unique_ptr<Toggle> toggle_;
      Style style_ = Style::kKnob;
      bool white_pointer_ = false;
      std::function<juce::String(float)> formatter_;
      juce::Label label_;
      juce::TextEditor entry_;
      bool drag_hover_ = false;
      bool dragging_ = false;
      // Where modulation has taken the value (raw units), while its node is sounding.
      bool live_valid_ = false;
      float live_shown_ = 0.0f;
      float live_right_ = 0.0f;
      float hover_ = 0.0f;
  };
  // The menu of something that is modulated (`address` is a control's "<module>.<param>") or
  // that modulates (`by_source`: `address` is the source's id): a row per routing with a knob
  // for its amount and bipolar, bypass and remove buttons, then `items`. With no routings it
  // is a plain menu of the items. Under `anchor`; an item runs only while `anchor` lives.
  void showRoutingMenu(UiContext& context, juce::Component& anchor, const std::string& address, bool by_source,
                       std::vector<std::pair<juce::String, std::function<void()>>> items);
  // Closes any such menu open on `top` (the editor); returns whether there was one.
  bool closeRoutingMenus(juce::Component& top);
} // namespace modulith::ui2
