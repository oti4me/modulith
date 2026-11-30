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

// The engine v2 editor: a Phase Plant style page. Generator chains run down the left, effect
// lanes and the master sit to the right, modulators and macros along the bottom. Every
// panel is built from the patch, and rebuilt when its structure changes.

#pragma once

#include "advanced_page.h"
#include "matrix_page.h"
#include "sequencer_page.h"
#include "module_panel.h"
#include "preset_browser.h"
#include "wavetable_editor.h"

#include <memory>
#include <set>
#include <vector>

namespace modulith::ui2 {
  // Paints the dark boundary colour behind a stack of sections, over `extent` only (the
  // rest of the area keeps the body colour).
  class Backdrop : public juce::Component {
    public:
      juce::Rectangle<int> extent;
      // Lines down its height between unboxed items, at these x positions.
      std::vector<int> dividers;
      juce::Colour divider_colour;
      void paint(juce::Graphics& g) override { // the board shows through between sections
        g.setColour(divider_colour);
        for (int x : dividers)
          g.fillRect(x, 0, 1, getHeight());
      }
  };

  class MainEditor : public juce::Component, public juce::DragAndDropContainer, private juce::Timer {
    public:
      // The keyboard's interface preferences (see keyboardMenu()).
      static constexpr const char* kKeyboardShown = "keyboard_shown";
      static constexpr const char* kKeyboardBelow = "keyboard_below_modulators";
      static constexpr int kDefaultWidth = 1400; // the reference synth's default window
      static constexpr int kDefaultHeight = 820;
      static constexpr int kDefaultFxHeight = 900; // Modulith FX: room for the overview and a chain

      explicit MainEditor(UiContext& context);
      ~MainEditor() override;

      void resized() override;
      void paint(juce::Graphics& g) override;
      bool keyPressed(const juce::KeyPress& key) override;
      // Right-click on a section's empty space offers what can be added there.
      void mouseDown(const juce::MouseEvent& event) override;
      // A double-click on the modulation section's strip minimises it; on its bar, brings it back.
      void mouseDoubleClick(const juce::MouseEvent& event) override;
      void showBrowser(bool show);
      // Opens the wavetable editor for an oscillator ("" closes it).
      void showWavetableEditor(const std::string& oscillator_id);

    private:
      class Column;
      class TopBar;
      class Footer;

      void timerCallback() override;
      std::string structureSignature() const;
      void rebuild();
      void layoutCanvas();
      void showLaneMenu(const std::string& lane_id);
      void showEffectMenu(juce::Component* anchor, const juce::String& heading, const std::string& lane_id);
      void showAddMenu(juce::Component* anchor, const juce::String& heading, const std::vector<std::pair<std::string, juce::String>>& types,
                       std::function<void(const std::string&)> add);

      UiContext& context_;
      juce::SharedResourcePointer<SharedLook> shared_look_; // the default look, for ownerless pop-ups
      LookAndFeel look_;
      juce::TooltipWindow tooltips_{ this, 600 };
      std::unique_ptr<TopBar> top_bar_;
      std::unique_ptr<Footer> footer_;
      std::unique_ptr<PresetBrowser> browser_;
      // Call-outs open from this editor (desktop windows): closed with it, while what they use is here.
      std::vector<juce::Component::SafePointer<juce::CallOutBox>> call_outs_;
      std::unique_ptr<WavetableEditor> wavetable_editor_;
      std::pair<int, int> wavetable_slot_{ -1, -1 }; // its oscillator's generator and position
      juce::Viewport main_view_;
      Backdrop canvas_;
      juce::Viewport effects_view_;
      Backdrop effects_canvas_;
      std::unique_ptr<juce::Component> lane_tabs_;
      std::string& selected_lane_ = context_.layout().selected_lane;
      std::unique_ptr<juce::Component> strip_resizer_;
      int& modulator_height_ = context_.layout().modulator_height;
      int layout_revision_ = context_.layout().revision;
      juce::Viewport modulator_view_;
      Backdrop modulator_canvas_;
      juce::Component* macro_group_ = nullptr;
      std::unique_ptr<juce::Component> macro_group_owned_;
      std::vector<std::unique_ptr<juce::Component>> header_owned_;
      std::vector<std::unique_ptr<ModulePanel>> header_faders_;
      std::vector<std::unique_ptr<Column>> columns_;
      std::vector<std::unique_ptr<ModulePanel>> modulator_panels_;
      std::vector<std::unique_ptr<ModulePanel>> macro_panels_;
      std::unique_ptr<StripTools> add_modulator_; // the bar at the strip's right: add, expand, collapse, remove all
      // Left column: the first eight macros.
      std::vector<std::unique_ptr<MacroCell>> macro_cells_;
      // Modulator strip, in order: expanded panels and collapsed strips.
      std::vector<juce::Component*> modulator_items_;
      std::vector<std::unique_ptr<CollapsedPanel>> collapsed_panels_;
      std::set<std::string>& collapsed_ = context_.layout().collapsed_modulators;
      // Generators whose insert row is hidden.
      std::set<std::string>& inserts_folded_ = context_.layout().folded_inserts;
      // Inserts folded to their side strip in their row.
      std::set<std::string>& inserts_collapsed_ = context_.layout().collapsed_inserts;
      // Sets each insert row's side-strip width (to the sources' strip width).
      std::vector<std::function<void(float)>> insert_strips_;
      // Generators reduced to their caption: sources and inserts hidden.
      std::set<std::string>& generators_collapsed_ = context_.layout().collapsed_generators;
      // Generators showing their amp envelope drawer, under the caption.
      std::set<std::string>& envelopes_open_ = context_.layout().open_envelopes;
      juce::Rectangle<int> lane_header_; // the band behind the lane tabs
      juce::Rectangle<int> macro_header_; // the band behind "MACROS" and its button
      std::vector<juce::Rectangle<int>> macro_dividers_; // the lines between the macros
      std::unique_ptr<VoiceBar> voice_bar_;
      std::unique_ptr<juce::Component> column_resizer_;
      std::unique_ptr<juce::Component> macro_resizer_;
      int& macro_width_ = context_.layout().macro_width;
      bool& macro_collapsed_ = context_.layout().macro_collapsed;
      std::unique_ptr<IconButton> macro_toggle_;
      bool& modulators_collapsed_ = context_.layout().modulators_collapsed;
      std::unique_ptr<IconButton> modulator_expand_; // on the thin bar: bring it back
      std::unique_ptr<juce::Button> voice_show_; // on the header while the voice bar is folded away
      OnSurface<PowerDot> modulation_power_; // every modulator on or off (on the header band)
      juce::Rectangle<int> modulation_strip_;
      void refreshModulationPower();
      // The column's heading: switches between macros 1 to 8 and 9 to 16.
      std::unique_ptr<juce::TextButton> macro_page_;
      void showModulatorMenu(juce::Component* anchor);
      // The keyboard's place: shown or hidden, above or below the modulators (kept for every
      // project, in the interface preferences).
      juce::PopupMenu keyboardMenu();

      void addInsert(const std::string& chain_id, const std::string& type);
      std::string new_insert_; // scrolled into view by the next rebuild
      bool isEmptySpace(juce::Component* component) const;
      float& split_ = context_.layout().split;
      // Lane row: where the selected lane goes, its level, its options.
      OnSurface<juce::Label> lane_route_; // on the lanes' header band
      std::unique_ptr<ParamControl> lane_level_;
      std::unique_ptr<juce::Button> lane_options_;
      juce::Rectangle<int> macro_frame_, generator_frame_, lane_frame_, modulator_frame_, matrix_frame_;
      // Modulith FX: the overview row (the input, the lanes, the master) over the chosen lane.
      std::unique_ptr<juce::Component> fx_overview_;
      std::unique_ptr<ParamControl> fx_mix_; // the overall Mix, in the top bar
      juce::Label fx_mix_label_;
      juce::Rectangle<int> overview_frame_;
      std::string reveal_effect_; // scrolled into view by the next layout
      std::vector<ModulePanel*> fx_chain_panels_; // the chosen lane's panels, to outline the one picked
      std::vector<std::unique_ptr<juce::MouseListener>> fx_pickers_;
      void pickEffect(const std::string& effect_id);
      std::unique_ptr<MatrixPage> matrix_;
      std::unique_ptr<AdvancedPage> advanced_;
      std::unique_ptr<SequencerPage> sequencer_;
      std::unique_ptr<KeyStrip> keys_;
      void rebuildSoon();
      std::unique_ptr<juce::TextButton> add_chain_;
      std::unique_ptr<juce::TextButton> add_effect_;
      std::unique_ptr<juce::TextButton> add_lane_;
      std::string signature_;
      int revision_ = -1;
      int theme_revision_ = 0;
      int meter_ticks_ = 0;
      bool was_learning_ = false;
  };
} // namespace modulith::ui2
