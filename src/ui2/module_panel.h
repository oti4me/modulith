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

#include "module_face.h"
#include "param_control.h"
#include "side_panels.h"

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
    kVoice,
    kAmp // a generator's amp envelope drawer: on/off, no menu, not movable
  };

  class ModulePanel : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget {
    public:
      // Off: no box and no body colour of its own; it sits on its generator's plate, a line
      // between it and the next (drawn by the column).
      void setFramed(bool framed);
      bool framed() const { return framed_; }
      // `generic` shows every parameter in a grid (no face), for "All Parameters...".
      ModulePanel(UiContext& context, const patch::Module& module, PanelRole role, bool generic = false);
      ~ModulePanel() override;

      int preferredHeight(int width) const;
      // Width at a height (faces keep their proportions).
      int preferredWidth(int height) const;
      bool hasFace() const { return face_ != nullptr; }
      // Inserts: the side strip as wide as the generator's sources' strips.
      void setStripWidth(float pixels);
      // Modulators: asks the editor to collapse this panel to its name strip. Sources: to
      // collapse their generator to its caption. Also on the menu, and a double-click on
      // the panel's side bar.
      std::function<void()> onCollapse;
      void refresh();
      // Updates the CPU readout in the header.
      void updateMeter();
      // The animation tick (30 Hz): displays and knobs follow the engine's live values.
      void animate();
      const std::string& moduleId() const { return module_id_; }

      void resized() override;
      void paint(juce::Graphics& g) override;
      void paintOverChildren(juce::Graphics& g) override;
      // Outlined as the effect picked (Modulith FX).
      void setHighlighted(bool highlighted) {
        if (highlighted != highlighted_) {
          highlighted_ = highlighted;
          repaint();
        }
      }
      void mouseDrag(const juce::MouseEvent& event) override;
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseDoubleClick(const juce::MouseEvent& event) override;

      // Dragging a panel by its header onto another moves it there.
      bool isInterestedInDragSource(const SourceDetails& details) override;
      void itemDragEnter(const SourceDetails& details) override;
      void itemDragExit(const SourceDetails& details) override;
      void itemDropped(const SourceDetails& details) override;

      // Files dragged in from outside: audio or a wavetable onto a wavetable generator, audio
      // onto a sampler, granular or spectral generator, an .sfz onto the multisample player.
      bool isInterestedInFileDrag(const juce::StringArray& files) override;
      void fileDragEnter(const juce::StringArray& files, int x, int y) override;
      void fileDragExit(const juce::StringArray& files) override;
      void filesDropped(const juce::StringArray& files, int x, int y) override;

    private:
      class DragHandle;
      class Waveform;
      class DriveRow;
      int driveRowsHeight() const;

      juce::Colour roleColour() const;
      int columnsFor(int width) const;
      void showModuleMenu();
      void showWaveMenu();
      void showShapeMenu();
      void showShapeBrowser(juce::Component& anchor);
      void showTableMenu();
      void editShape();
      void loadSample();
      // ---- Libraries beside the presets: Wavetables and Samples ----
      juce::File libraryFolder(const juce::String& name) const;
      juce::Array<juce::File> libraryFiles(const juce::String& name, const juce::String& patterns) const;
      void loadWavetableFile(const juce::File& file);
      void saveWavetable();
      void importWavetables();
      // Plays the whole patch on a low note, offline, and turns the result into this
      // oscillator's wavetable.
      void resynthesize();
      void stepWavetable(int direction);
      void stepWavetableList(int direction);
      json wavetableState() const;
      void loadSampleFile(const juce::File& file);
      void stepSample(int direction);
      void showSampleMenu();
      void loadWavetableAudio(int style);
      void loadWavetableAudioFile(const juce::File& file, int style);
      void loadSfzFile(const juce::File& file);
      // The first of `files` this module takes, or none.
      juce::File droppable(const juce::StringArray& files) const;
      void setFm(int slot, juce::ComboBox& box);
      void stepBasicShape(int direction);
      int currentShape() const;
      void stepFilterModel(int direction);
      void showFilterModels(juce::Component& anchor, bool styles);
      void showAllParameters();

      UiContext& context_;
      std::string module_id_;
      std::string type_;
      PanelRole role_;
      juce::Label name_;
      juce::Label meter_;
      PowerDot power_;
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
      bool framed_ = true;
      bool highlighted_ = false;
      std::unique_ptr<Face> face_;
      // Sources: a row for each other generator driving this one, under the face.
      std::vector<std::unique_ptr<DriveRow>> drive_rows_;
      // An x at the foot of the side strip: removes the module.
      std::unique_ptr<IconButton> remove_;
      juce::String meter_text_;
      int sample_slot_ = 0; // the granular generator's slot being shown and loaded into
      // Puts a sample (or none, for null) in the current slot, keeping the others.
      void setSlotSample(const json& sample);
  };
} // namespace modulith::ui2
