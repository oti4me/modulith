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

// The six-operator generator's drawer: opened under its panel by clicking an operator (in the
// wiring, its row, or a tab here). It shows one operator at full size (its envelope to drag,
// frequency, level and touch, keyboard scaling), or the LFO, the pitch envelope or the voice's
// own settings. Also the pieces the panel shares with it: the wiring's layout, the algorithm
// picker and an operator's right-click menu.

#pragma once

#include "fm6_voice.h"
#include "ui_common.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace modulith::ui2 {
  // ---- The voice, as module state ----
  patch::Fm6Voice fm6Voice(UiContext& context, const std::string& module_id);
  void setFm6Voice(UiContext& context, const std::string& module_id, const patch::Fm6Voice& voice);

  // ---- The drawer's state (in the editor layout) ----
  // Tabs: 0..5 operators 1..6, then the LFO, the pitch envelope and the voice.
  enum Fm6Tab { kFm6Lfo = 6, kFm6PitchEnv = 7, kFm6VoiceTab = 8, kFm6Tabs = 9 };
  // The open tab, or -1 when the drawer is closed.
  int fm6DrawerTab(UiContext& context, const std::string& module_id);
  // Opens the drawer on `tab`; the tab already open closes it.
  void toggleFm6Drawer(UiContext& context, const std::string& module_id, int tab);

  // ---- The wiring ----
  struct Fm6Wiring {
      int row[6] = {}; // up from the carriers
      float x[6] = {}; // across, in operator widths
      bool carrier[6] = {};
      std::vector<std::pair<int, int>> edges; // (modulator, modulated), engine indices (0 is operator 6)
      int feedback = -1;
      int columns = 1, rows = 1;
  };
  Fm6Wiring fm6Wiring(int algorithm);
  // Where each operator's box goes in `area` (engine index), and the boxes' size.
  std::array<juce::Rectangle<float>, 6> fm6WiringBoxes(const Fm6Wiring& wiring, juce::Rectangle<float> area,
                                                      float max_box = 30.0f);
  // Draws the wiring; `switches` greys operators that are off, `selected` (engine index) is outlined.
  void drawFm6Wiring(juce::Graphics& g, juce::Rectangle<float> area, int algorithm, const patch::Fm6Voice* voice,
                     juce::Colour colour, juce::Colour background, int selected = -1, bool labels = true,
                     float max_box = 30.0f);

  // ---- Shared menus ----
  // Operator `n`'s (1..6) menu: on or off, solo, copy, paste, swap with another, reset.
  void showFm6OperatorMenu(UiContext& context, const std::string& module_id, int n, juce::Component* target);
  // The 32 algorithms in a call-out next to `anchor`; picking one sets it.
  void showFm6AlgorithmPicker(UiContext& context, const std::string& module_id, juce::Component& anchor);

  class Fm6Drawer : public juce::Component, private juce::Timer {
    public:
      static constexpr int kHeight = 300;

      Fm6Drawer(UiContext& context, std::string module_id);
      ~Fm6Drawer() override;

      void paint(juce::Graphics& g) override;
      void resized() override;
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseDrag(const juce::MouseEvent& event) override;
      void mouseUp(const juce::MouseEvent& event) override;
      void mouseDoubleClick(const juce::MouseEvent& event) override;
      void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
      bool keyPressed(const juce::KeyPress& key) override;

      // Where things are (for tests that drive the drawer with the mouse).
      juce::Rectangle<int> fieldArea(const juce::String& label) const;
      juce::Rectangle<int> tabArea(int tab) const { return tab_areas_[juce::jlimit(0, kFm6Tabs - 1, tab)]; }
      // An envelope point: 0 where it starts, 1 to 3 the ends of the first three stages, 5 the release's.
      juce::Point<int> envelopePoint(int index) const;

    private:
      // A number (or switch) the drawer shows: drag up and down, scroll, or double-click to type.
      struct Field {
          juce::Rectangle<int> area;
          juce::String label;
          std::function<int(const patch::Fm6Voice&)> get;
          std::function<void(patch::Fm6Voice&, int)> set;
          int min = 0, max = 99;
          std::function<juce::String(int)> format; // null: the number
          enum Kind { kNumber, kToggle, kCycle } kind = kNumber;
          bool accent = false; // drawn in the generator colour when on (toggles) or set (numbers)
      };
      enum class Drag { kNone, kField, kEnvelopePoint, kBreakPoint, kLeftDepth, kRightDepth };

      void timerCallback() override;
      void layoutTab();
      void addField(juce::Rectangle<int> area, const juce::String& label, std::function<int(const patch::Fm6Voice&)> get,
                    std::function<void(patch::Fm6Voice&, int)> set, int min, int max,
                    std::function<juce::String(int)> format = nullptr, Field::Kind kind = Field::kNumber,
                    bool accent = false);
      int fieldAt(juce::Point<int> at) const;
      void write(const patch::Fm6Voice& voice);
      void setTab(int tab);
      // The envelope (an operator's, or the pitch envelope) as its five points: where it starts,
      // then the end of each stage (a held stretch is drawn before the release).
      std::array<juce::Point<float>, 6> envelopePoints(const patch::Fm6Voice& voice, juce::Rectangle<float> area) const;
      int envelopeOffset() const; // where the shown envelope's rates are in the voice (levels follow 4 on)
      void paintTabs(juce::Graphics& g, const patch::Fm6Voice& voice);
      void paintEnvelope(juce::Graphics& g, const patch::Fm6Voice& voice);
      void paintOperator(juce::Graphics& g, const patch::Fm6Voice& voice);
      void paintScaling(juce::Graphics& g, const patch::Fm6Voice& voice, juce::Rectangle<float> area);
      void paintLfo(juce::Graphics& g, const patch::Fm6Voice& voice);
      void paintVoice(juce::Graphics& g, const patch::Fm6Voice& voice);
      void paintField(juce::Graphics& g, const Field& field, const patch::Fm6Voice& voice);
      void editField(int index);

      UiContext& context_;
      std::string module_id_;
      int tab_ = 0;
      patch::Fm6Voice shown_ = {}; // what was last painted, to see changes from elsewhere
      std::vector<Field> fields_;
      juce::Rectangle<int> tab_areas_[kFm6Tabs], close_area_, envelope_area_, scaling_area_, wiring_area_,
          picker_area_;
      std::array<juce::Rectangle<int>, 6> wave_areas_;
      Drag drag_ = Drag::kNone;
      int drag_index_ = -1;
      int drag_start_value_ = 0;
      juce::Point<float> last_drag_;
      float drag_accumulator_x_ = 0.0f, drag_accumulator_y_ = 0.0f;
      std::unique_ptr<juce::TextEditor> typing_;
      std::unique_ptr<juce::TextEditor> name_;
  };
} // namespace modulith::ui2
