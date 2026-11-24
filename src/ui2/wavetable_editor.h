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

// The wavetable editor (E6): edits an oscillator's WavetableCreator (groups of sources and
// modifiers, each with keyframes across the table's 257 frames).
//   - left: the groups and their components (+ Source, + Modifier, right-click to move or
//     remove);
//   - top: the selected component's keyframes (click to select, drag to move, double-click
//     to add, right-click to remove) and the frame cursor;
//   - middle: the selected keyframe's editor (draw a wave, move line points, place an audio
//     window) over the rendered frame, with the component's controls below;
//   - bottom: the rendered table, frame by frame.
// Edits render locally at once and reach the oscillator about 15 times a second; a drag is
// one undo step.

#pragma once

#include "side_panels.h"
#include "ui_common.h"

#include "wavetable.h"
#include "wavetable_creator.h"

#include <memory>
#include <vector>

class WavetableComponent;
class WavetableKeyframe;

namespace modulith::ui2 {
  class WavetableEditor : public juce::Component, private juce::Timer {
    public:
      WavetableEditor(UiContext& context, std::string oscillator_id);
      ~WavetableEditor() override;

      const std::string& oscillatorId() const { return oscillator_id_; }
      // The patch changed: reload if the oscillator's wavetable changed elsewhere (undo).
      // Returns false when the oscillator is gone.
      bool patchChanged();
      std::function<void()> onClose;

      void resized() override;
      void paint(juce::Graphics& g) override;
      bool keyPressed(const juce::KeyPress& key) override;
      void mouseDown(const juce::MouseEvent& event) override;

      // ---- Used by the editor's parts ----
      WavetableCreator& creator() { return creator_; }
      modulith::Wavetable& wavetable() { return wavetable_; }
      WavetableComponent* selectedComponent() const;
      WavetableKeyframe* selectedKeyframe() const;
      int selectedKeyframeIndex() const { return keyframe_; }
      int frame() const { return frame_; }
      void setFrame(int frame);
      void selectKeyframe(int index);
      void select(int group, int component);
      // Something changed the creator: render, and commit now (final) or soon (mid-drag).
      void edited(bool final);
      // The selection or the components changed: rebuild the controls and lists.
      void structureChanged();

      void addSource(int type);
      void addModifier(int type);
      void removeComponent(int group, int component);
      void moveComponent(int group, int component, int direction);
      void removeGroup(int group);
      void moveGroup(int group, int direction);

    private:
      class Tracks;
      class WaveView;
      class LineView;
      class AudioView;
      class Spectrum;
      struct ControlSpec;

      void timerCallback() override;
      void loadFromPatch();
      void commit();
      void buildControls();
      void addControl(const ControlSpec& spec);
      void loadAudioIntoFileSource();
      void showAddMenu(bool modifier);
      juce::Rectangle<int> headerZone(int which) const;

      UiContext& context_;
      std::string oscillator_id_;
      modulith::Wavetable wavetable_;
      WavetableCreator creator_;
      json committed_;
      int group_ = 0;
      int component_ = 0;
      int keyframe_ = 0;
      // The keyframe the controls were built for: a keyframe removed or added before the
      // selected one leaves the index alone but changes what is there.
      const WavetableKeyframe* controls_keyframe_ = nullptr;
      int frame_ = 0;
      bool pending_ = false;
      bool in_gesture_ = false;

      juce::Label title_; // holds the oscillator's name (painted in the header)
      IconButton menu_{ IconButton::Kind::kMenu };
      std::unique_ptr<Tracks> tracks_;
      juce::Viewport tracks_view_;
      std::unique_ptr<WaveView> wave_view_;
      std::unique_ptr<LineView> line_view_;
      std::unique_ptr<AudioView> audio_view_;
      std::unique_ptr<Spectrum> spectrum_;
      juce::Rectangle<int> upper_, lower_;
      int displayBottom_ = 0;
      LookAndFeel knob_look_; // the theme's knob, whoever hosts the editor
      juce::Component controls_;
      std::vector<std::unique_ptr<juce::Component>> control_items_;
      std::unique_ptr<juce::FileChooser> chooser_;
  };
} // namespace modulith::ui2
