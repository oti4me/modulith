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

// The LFO shape browser (and, from an oscillator's wave name, the wavetable browser: the same
// browser over the wavetable library), from the LFO's shape name: ours, the user's and any folders added, as a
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
      // `root`: the library's Shapes (or Wavetables) folder. `edit`: opens the shape (or
      // wavetable) editor on the module's.
      ShapeBrowser(UiContext& context, std::string module_id, juce::File root, patch::LibraryKind kind, juce::Colour colour,
                   std::function<void()> edit);
      ~ShapeBrowser() override;

      void paint(juce::Graphics& g) override;
      void paintOverChildren(juce::Graphics& g) override;
      void resized() override;
      void mouseDown(const juce::MouseEvent& event) override;
      void mouseMove(const juce::MouseEvent& event) override;
      void mouseExit(const juce::MouseEvent& event) override;
      bool keyPressed(const juce::KeyPress& key) override;
      void parentHierarchyChanged() override;

      // The id of the entry a module has from the library (its state's "library"), or for a
      // basic one (or none: the default) the factory one of that name; empty if drawn.
      static std::string shapeIdOf(const patch::json& state, const patch::ShapeLibrary& library);
      // The entry `direction` places on from the module's in its folder (wrapping); its state.
      static std::optional<patch::json> stepped(const patch::json& state, const patch::ShapeLibrary& library, int direction);
      // A module's state for a library entry (none if it cannot be read).
      static std::optional<patch::json> stateFor(const patch::ShapeLibrary& library, const patch::ShapeEntry& entry);

    private:
      class Grid;
      struct Place {
          enum Kind { kAll, kFavorites, kUser, kFolder, kLocation, kSearch, kTables } kind = kAll;
          int index = 0;
          std::string folder; // User or an added folder: a subfolder of it ("" for all of it)
          bool operator==(const Place& other) const { return kind == other.kind && index == other.index && folder == other.folder; }
      };
      struct Hit {
          juce::Rectangle<int> area;
          int action; // kBack ... kAddLocation, or a place
          Place place;
      };
      enum Action { kNoAction, kBack, kForward, kSave, kEdit, kLayout, kClose, kKeep, kAddLocation, kGoPlace };

      bool compact() const { return library_.compact(); }
      // Any of the wavetable kinds (an oscillator's, or a table effect's).
      bool tables() const { return library_.kind() != patch::LibraryKind::kShapes; }
      // The one word for what is browsed, singular or plural ("curve", "filters").
      juce::String noun(bool plural) const;
      // What plays it: "the LFO", "the oscillator", "the effect".
      juce::String player() const;
      // A table effect's browser also lists every wavetable ("wavetables:<id>" entries).
      static constexpr const char* kTablePrefix = "wavetables:";
      bool fromTables(const patch::ShapeEntry& entry) const { return entry.id.rfind(kTablePrefix, 0) == 0; }
      std::optional<patch::ShapeEntry> findEntry(const std::string& id) const;
      std::optional<patch::json> stateOfEntry(const patch::ShapeEntry& entry) const;
      // An entry's picture; false while a wavetable's is still to be drawn (a later paint).
      bool drawThumb(juce::Graphics& g, const patch::ShapeEntry& entry, juce::Rectangle<float> area, juce::Colour colour, bool may_render);
      void put(const patch::ShapeEntry& entry);
      void show(Place place, bool remember = true);
      void refresh();
      // The user's files again: their subfolders and counts (a disk scan: not in paint).
      void rescan();
      juce::String placeName(const Place& place) const;
      juce::String placeTitle(const Place& place) const;
      Place placeOf(const patch::ShapeEntry& entry) const;
      // The subfolders listed under User (or an added folder) now.
      std::vector<std::string> shownFolders(const Place& section) const;
      void reveal(int index);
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
      std::unique_ptr<patch::ShapeLibrary> wavetables_; // a table effect's: the wavetable library
      size_t tables_count_ = 0;
      patch::json original_; // the LFO's shape as the browser opened
      bool kept_ = false;
      Place place_, before_search_;
      std::vector<Place> back_, forward_;
      std::vector<patch::ShapeEntry> entries_;
      std::vector<std::string> user_folders_; // every subfolder of the user's files (and its parents)
      std::vector<std::vector<std::string>> location_folders_;
      std::map<std::string, size_t> user_counts_; // by subfolder, with what is under it; "" all
      size_t favorite_count_ = 0;
      int selected_ = -1;
      int hover_action_ = kNoAction;
      Place hover_place_;
      juce::TextEditor search_;
      juce::Viewport view_;
      std::unique_ptr<Grid> grid_;
      std::unique_ptr<juce::FileChooser> chooser_;
  };
} // namespace modulith::ui2
