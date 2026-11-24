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

// LFO shapes to pick from: ours (the factory set, built here, read-only), the user's own (one
// .modshape file each, in the library's Shapes folder and its subfolders), and any other
// folders of them the user adds. Favourites, the added folders and how the browser was last
// shown are kept in the Shapes folder's .browser.json.
//
// A shape is a LineGenerator's state (its points, curves and name), as an LFO module keeps it.
//
// The same library serves wavetables (LibraryKind::kWavetables): our factory set (built here
// from formulas and lines, nothing taken from elsewhere), the .modtable and .vitaltable files
// in the library's Wavetables folder, and added folders. A wavetable entry's state is built or
// read only when asked for (stateOf), so a long list costs no more than its file names.

#pragma once

#include "juce_engine.h"
#include "json/json.h"

#include <optional>
#include <string>
#include <vector>

namespace modulith::patch {
  using json = nlohmann::json;

  // Shapes for LFOs; wavetables for oscillators; and two kinds of wavetable for effects: the
  // Table Shaper's curves (each frame a transfer curve, input -1 to 1 across it) and the Table
  // Filter's responses (each frame's harmonics a filter's response, the 24th at its cutoff).
  enum class LibraryKind { kShapes, kWavetables, kCurves, kFilters };

  struct ShapeEntry {
      // "factory/<folder>/<name>" for ours; else the file's full path.
      std::string id;
      std::string folder; // the factory folder, or the folder the file is in (relative to its root)
      std::string name;
      std::string note; // with #tags in it, found by the search
      std::string author;
      bool factory = false;
      json line; // the LineGenerator state (shapes; empty for wavetables: see stateOf)
  };

  // The factory set: ours, in folders, in order.
  const std::vector<ShapeEntry>& factoryShapes();
  const std::vector<std::string>& factoryShapeFolders();
  // Our factory wavetables, in folders, in order (each built when asked for).
  const std::vector<ShapeEntry>& factoryWavetables();
  const std::vector<std::string>& factoryWavetableFolders();
  // A factory wavetable's creator state (null for Init: the oscillator's own saw); none if no
  // such id.
  std::optional<json> factoryWavetableState(const std::string& id);
  // Any kind's factory set, folders and (for the wavetable kinds) a table's state.
  const std::vector<ShapeEntry>& factoryEntries(LibraryKind kind);
  const std::vector<std::string>& factoryFoldersOf(LibraryKind kind);
  std::optional<json> factoryTableState(LibraryKind kind, const std::string& id);
  // What a Table Shaper or Table Filter plays before a table is chosen.
  const char* defaultTableId(LibraryKind kind);

  class ShapeLibrary {
    public:
      static constexpr const char* kExtension = ".modshape";
      // `root`: the library's Shapes folder (made when a shape is first saved).
      explicit ShapeLibrary(juce::File root, LibraryKind kind = LibraryKind::kShapes);

      const juce::File& root() const { return root_; }
      LibraryKind kind() const { return kind_; }
      // Ours, for this kind.
      const std::vector<ShapeEntry>& factory() const;
      const std::vector<std::string>& factoryFolders() const;
      // What an entry puts on a module: its line (a shape) or creator state (a wavetable).
      std::optional<json> stateOf(const ShapeEntry& entry) const;
      // The user's own shapes: every .modshape under the Shapes folder.
      std::vector<ShapeEntry> userShapes() const;
      // Folders the user added, and the shapes in one.
      const std::vector<juce::File>& locations() const { return locations_; }
      void addLocation(const juce::File& folder);
      void removeLocation(const juce::File& folder);
      std::vector<ShapeEntry> shapesIn(const juce::File& folder) const;
      // Everything: ours, the user's, the added folders'.
      std::vector<ShapeEntry> all() const;
      std::optional<ShapeEntry> find(const std::string& id) const;
      // The shapes a shape is listed with (its folder, in order): what its arrows step through.
      std::vector<ShapeEntry> siblings(const std::string& id) const;

      bool isFavorite(const std::string& id) const;
      void setFavorite(const std::string& id, bool favorite);
      std::vector<ShapeEntry> favorites() const;

      // Free text over names, notes and authors, words in any order; "#tag" matches a tag in a
      // note, "by:name" the author.
      std::vector<ShapeEntry> search(const std::string& query) const;

      // Saves a shape to the user's folder (or a subfolder of it); the file, or none.
      juce::File save(const std::string& name, const std::string& note, const json& line, const std::string& subfolder = {});
      bool rename(const std::string& id, const std::string& name);
      bool remove(const std::string& id);

      // The browser's last layout: compact (the default) or full.
      bool compact() const { return compact_; }
      void setCompact(bool compact);
      // The entry last picked in the browser (it opens there when the module's own is not in
      // the library).
      const std::string& last() const { return last_; }
      void setLast(const std::string& id);

      // A shape read from a file (none if it is not one).
      static std::optional<ShapeEntry> read(const juce::File& file, const juce::File& base);

    private:
      void load();
      void store() const;
      juce::String patterns() const;
      std::optional<ShapeEntry> entryFor(const juce::File& file, const juce::File& base) const;
      juce::File root_;
      LibraryKind kind_ = LibraryKind::kShapes;
      std::vector<juce::File> locations_;
      std::vector<std::string> favorites_;
      bool compact_ = true;
      std::string last_;
  };
} // namespace modulith::patch
