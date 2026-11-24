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

// The LFO shape browser, from the LFO's shape name: ours, the user's and any folders added, as a
// grid of drawn shapes with hearts for favourites and a search. Compact (folders as chips, the
// default) or full (a folder list beside the grid, back and forward); a button switches, and
// the choice is kept. A click puts a shape on the LFO at once (heard as you look); a
// double-click, Enter or Keep keeps it; Escape or a click outside goes back to the shape it had.

#pragma once

#include "shape_library.h"
#include "ui_common.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace modulith::ui2 {
  class ShapeBrowser : public juce::Component {
    public:
      // `root`: the library's Shapes folder. `edit`: opens the shape editor on the LFO's shape.
      ShapeBrowser(UiContext& context, std::string module_id, juce::File root, juce::Colour colour, std::function<void()> edit);
      ~ShapeBrowser() override;

      void paint(juce::Graphics& g) override;
      void paintOverChildren(juce::Graphics& g) override;
      void resized() override;
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseMove(const juce::MouseEvent& event) override;
      void mouseExit(const juce::MouseEvent& event) override;
      bool keyPressed(const juce::KeyPress& key) override;
      void parentHierarchyChanged() override;

      // The id of the shape an LFO module has from the library (its state's "library"), or for
      // a basic shape (or none: a triangle) the factory one of that name; empty if drawn.
      static std::string shapeIdOf(const patch::json& state);
      // The shape `direction` places on from the LFO's in its folder (wrapping); its state.
      static std::optional<patch::json> stepped(const patch::json& state, const juce::File& root, int direction);
      // An LFO's state for a library shape.
      static patch::json stateFor(const patch::ShapeEntry& entry);

    private:
      class Grid;
      struct Place {
          enum Kind { kAll, kFavorites, kUser, kFolder, kLocation, kSearch } kind = kAll;
          int index = 0;
          bool operator==(const Place& other) const { return kind == other.kind && index == other.index; }
      };
      struct Hit {
          juce::Rectangle<int> area;
          int action; // kBack ... kAddLocation, or a place
          Place place;
      };
      enum Action { kNoAction, kBack, kForward, kSave, kEdit, kLayout, kClose, kKeep, kAddLocation, kGoPlace };

      bool compact() const { return library_.compact(); }
      void show(Place place, bool remember = true);
      void refresh();
      juce::String placeName(const Place& place) const;
      void pick(int index);
      void keep();
      void close();
      void toggleFavorite(int index);
      void tileMenu(int index);
      void placeMenu(const Place& place);
      void saveShape();
      void addLocation();
      std::vector<Hit> hits() const;
      int actionAt(juce::Point<int> at, Place& place) const;

      UiContext& context_;
      std::string module_id_;
      juce::Colour colour_;
      std::function<void()> edit_;
      patch::ShapeLibrary library_;
      patch::json original_; // the LFO's shape as the browser opened
      bool kept_ = false;
      Place place_, before_search_;
      std::vector<Place> back_, forward_;
      std::vector<patch::ShapeEntry> entries_;
      int selected_ = -1;
      int hover_action_ = kNoAction;
      Place hover_place_;
      juce::TextEditor search_;
      juce::Viewport view_;
      std::unique_ptr<Grid> grid_;
      std::unique_ptr<juce::FileChooser> chooser_;
  };
} // namespace modulith::ui2
