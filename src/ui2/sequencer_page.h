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

// The sequencer page, laid out as the synth page is, in sections. Along the top: on and off,
// the mode (Sequencer, Arpeggiator, Chords), where the host is, the patterns and tools. Down
// the left: the note sequencer's settings (playback, trigger and keys, the scale, generate,
// export; the arpeggio's or the chords' own). At the right, its rows: a pattern of notes (in
// a scale, with velocity, octave, gate, repeat and chance for each step) that the transport
// or a held key plays. Under them, the modulation lanes: each a step modulator (mod.steps), a
// row of values stepped through in time with the host, with its own rate and number of
// steps, and a handle to drag onto any control like any other modulation source. Along the
// foot of the editor (every page), a KeyStrip: the keys held, the notes being played, the scale.

#pragma once

#include "ui_common.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace modulith::ui2 {
  // The colour of a sequencer lane (a mod.steps modulator), by its place among them.
  juce::Colour sequencerLaneColour(const patch::Patch& patch, const std::string& id);

  // The keys from C1 to C6, along the foot of every page: those held lit, the notes the
  // sequencer is playing (or `chosen` gives) lit softer, and the notes of its scale marked.
  class KeyStrip : public juce::Component {
    public:
      static constexpr int kLow = 36, kHigh = 96;
      explicit KeyStrip(UiContext& context);
      std::function<std::vector<int>()> chosen;
      // Over the rest of the editor (the sequencer large): a body of its own behind the keys.
      bool backed = false;
      // The animation tick: repaints when what is lit changes.
      void animate();
      void paint(juce::Graphics& g) override;
      ~KeyStrip() override;
      // Right-click: where the keyboard goes, or hiding it.
      std::function<void()> onMenu;
      // Click a key to play it, lower on the key for louder; drag to slide across keys.
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseDrag(const juce::MouseEvent& event) override;
      void mouseUp(const juce::MouseEvent& event) override;

    private:
      // The key under a point (-1: none), and how hard a click there plays it (0 to 1).
      int noteAt(juce::Point<float> point, float* velocity = nullptr) const;
      void press(int note, float velocity);
      void release();

      UiContext& context_;
      int playing_ = -1; // the key the mouse holds down
      std::array<juce::uint32, 8> shown_ = {};
      std::vector<int> chosen_;
  };

  class SequencerPage : public juce::Component {
    public:
      static constexpr int kMaxLanes = 8;

      // Large: the page takes the whole editor and everything on it is drawn bigger. The
      // page's own button toggles it; `onExpand` tells the editor to place it.
      void setExpanded(bool expanded);
      bool expanded() const { return expanded_; }
      // One pass of the note sequencer's pattern as a MIDI file in `folder` (what its MIDI
      // handle drags out); the file written, or none.
      juce::File writePatternMidi(const juce::File& folder);
      // Closes a chord's panel if one is open; whether one was.
      bool closePopups();
      // Opens the panel of the chord starting at `start` (Chords mode).
      void openChordPanel(int start);
      // The advanced roll with these chords' notes picked, its lane on velocity or chance (snapshots).
      void pickRollChords(const std::vector<int>& chords, bool chance_lane);
      // The notes to light on the keyboard: the chord chosen (Chords mode) or the keys the
      // arpeggiator goes by.
      std::vector<int> chosenNotes() const;
      // Scrolls the settings (left) and the rows (centre) by so many pixels (for the snapshots).
      void scrollSections(float left, float centre);
      std::function<void()> onExpand;

      explicit SequencerPage(UiContext& context);
      ~SequencerPage() override;
      // The patch changed: the lanes are read again.
      void refresh();
      // The animation tick: each lane's step in play.
      void animate();
      void resized() override;
      void paint(juce::Graphics& g) override;
      void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

      class Notes;

    private:
      class Lane;
      class LanesFrame;
      void placeLanes();
      UiContext& context_;
      std::unique_ptr<Notes> notes_;
      juce::Component lanes_box_; // over the rows' section: the lanes, scrolled with the rows
      juce::Component drawer_host_; // over everything: the chord drawer
      std::unique_ptr<LanesFrame> frame_;
      std::vector<std::unique_ptr<Lane>> lanes_;
      std::unique_ptr<juce::TextButton> add_;
      bool expanded_ = false;
      std::string signature_; // the lanes shown, to rebuild only when they change
  };
} // namespace modulith::ui2
