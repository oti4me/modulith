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

// The editor's side pieces (design: docs/07-engine-v2.md, E6):
//   - MacroCell: one macro in the left column: its knob and name, and a handle cell to drag
//     from, whose ring shows how many controls the macro drives; right-click lists them.
//   - VoiceBar: voice settings as a scrolling, collapsible bar at the right of the
//     modulator strip.
//   - CollapsedModulator: a modulator reduced to its name strip.

#pragma once

#include "param_control.h"

#include <memory>
#include <vector>

namespace modulith::ui2 {
  // Small drawn icons used as buttons.
  class IconButton : public juce::Button {
    public:
      enum class Kind {
        kCollapse, // arrows pointing together
        kExpand, // arrows pointing apart
        kPanel, // a panel with a side bar
        kDots, // three dots
        kPlus,
        kFold, // chevron up: hide what is below
        kUnfold, // chevron down: show it
        kSave, // an arrow into a tray
        kMenu, // three lines
        kUndo,
        kRedo,
        kEnvelope, // an attack, decay, sustain, release outline
        kRemove // an x: grey at rest, red on a red pad under the mouse
      };
      explicit IconButton(Kind kind) : juce::Button({}), kind_(kind) { }
      void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
      // Drawn in this colour when set (a state: on, off), over a tinted pad when `padded`.
      juce::Colour colour;
      bool padded = false;

    private:
      Kind kind_;
  };

  // A box outline for a section sitting on the board.
  void drawSectionBox(juce::Graphics& g, juce::Rectangle<float> bounds);

  class MacroCell : public juce::Component, public juce::SettableTooltipClient {
    public:
      MacroCell(UiContext& context, int index);
      ~MacroCell() override;
      void refresh();
      // Without its box: in the macro column, whose lines between the cells are drawn for it.
      bool framed = true;
      // The animation tick: the knob shows where modulation has taken the macro.
      void animate() {
        if (knob_)
          knob_->animate();
      }
      void resized() override;
      void paint(juce::Graphics& g) override;
      void paintOverChildren(juce::Graphics& g) override;
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseDrag(const juce::MouseEvent& event) override;
      void mouseDoubleClick(const juce::MouseEvent& event) override;

    private:
      int count() const;
      juce::Rectangle<int> handleCell() const;
      void showMenu();
      void rename();

      UiContext& context_;
      int index_;
      std::string id_;
      std::unique_ptr<ParamControl> knob_;
  };

  class VoiceBar : public juce::Component {
    public:
      static constexpr int kWidth = 86;
      static constexpr int kCollapsedWidth = 24;

      explicit VoiceBar(UiContext& context);
      ~VoiceBar() override;
      void refresh();
      bool collapsed() const { return collapsed_; }
      std::function<void()> onCollapseChanged;
      // The row (in its own coordinates) of the line under the modulation header beside it,
      // carried on across the bar to the section's end; none when negative.
      void setHeaderLine(int y) {
        if (y != header_line_) {
          header_line_ = y;
          repaint();
        }
      }
      void resized() override;
      void paint(juce::Graphics& g) override;
      void paintOverChildren(juce::Graphics& g) override;

    private:
      class Content;
      UiContext& context_;
      bool& collapsed_ = context_.layout().voice_collapsed;
      int header_line_ = -1;
      juce::Viewport view_;
      std::unique_ptr<Content> content_;
      IconButton toggle_{ IconButton::Kind::kPanel };
  };

  // A module folded to its side strip: a modulator (in the modulator strip) or an insert (in
  // its generator's insert row).
  class CollapsedPanel : public juce::Component, public juce::SettableTooltipClient, public juce::DragAndDropTarget {
    public:
      static constexpr int kWidth = 40; // an insert's: about an expanded panel's side strip
      // A modulator's is its open panel's strip at this height, so folding it changes nothing there.
      int preferredWidth(int height) const;
      CollapsedPanel(UiContext& context, const patch::Module& module);
      std::function<void()> onExpand;
      // Without its box: in a row whose lines between the items are drawn for it.
      bool framed = true;
      void resized() override;
      void paint(juce::Graphics& g) override;
      void paintOverChildren(juce::Graphics& g) override;
      // A modulator: drags its modulation out. An insert: moves it along the row.
      void mouseDrag(const juce::MouseEvent& event) override;
      // Right-click: a menu to expand it. Double-click: expands it.
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseDoubleClick(const juce::MouseEvent& event) override;
      // An insert dropped on a folded one takes its place, as on an open panel.
      bool isInterestedInDragSource(const SourceDetails& details) override;
      void itemDragEnter(const SourceDetails& details) override;
      void itemDragExit(const SourceDetails& details) override;
      void itemDropped(const SourceDetails& details) override;

    private:
      UiContext& context_;
      std::string id_;
      std::string type_;
      bool modulates_ = false; // a modulation source (else an insert)
      bool drop_hover_ = false;
      PowerDot power_; // on/off, as on the expanded panel
      IconButton remove_{ IconButton::Kind::kRemove };
  };

  // The narrow bar at the end of a row of panels: a "+" to add one. A right-click on the bar
  // (or the "+") offers expand all, collapse all and remove all.
  class StripTools : public juce::Component {
    public:
      StripTools(const juce::String& what);
      std::function<void(juce::Component* anchor)> onAdd;
      std::function<void()> onExpandAll, onCollapseAll, onRemoveAll;
      // What can be done now: some folded, some open, any at all.
      void setState(bool any_collapsed, bool any_open, bool any);
      void resized() override;
      void mouseDown(const juce::MouseEvent& event) override;

    private:
      // The "+": a right-click on it opens the bar's menu instead of adding.
      class AddButton : public IconButton {
        public:
          AddButton() : IconButton(Kind::kPlus) { }
          bool right_clicked = false;
          std::function<void()> onContext;
          void clicked(const juce::ModifierKeys& modifiers) override {
            right_clicked = modifiers.isPopupMenu();
            if (right_clicked && onContext)
              onContext();
          }
      };
      void showMenu();
      juce::String what_;
      AddButton add_;
      bool any_collapsed_ = false, any_open_ = false, any_ = false;
  };

  // "Osc 1" style names for strips.
  juce::String shortModuleName(const juce::String& name);
  // The modulation handle: a ring, with a wedge when the source drives something.
  void drawModulationPie(juce::Graphics& g, juce::Rectangle<float> area, bool connected);
  // Starts dragging the modulation source `id` from `from`: what follows the mouse is the
  // handle alone (not a picture of the whole component it was dragged from).
  void startModulationDrag(juce::Component& from, const std::string& id);
  // Menu items for a modulation source's destinations as a whole: bypass all, remove all
  // (none when it modulates nothing).
  std::vector<std::pair<juce::String, std::function<void()>>> sourceMenuItems(UiContext& context, const std::string& source);
} // namespace modulith::ui2
