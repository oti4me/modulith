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

// The preset library behind the browser: every format 3 patch under a root folder, with the
// metadata the browser shows and searches (name, author, comments, tags, folder).

#pragma once

#include "juce_engine.h"

#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace modulith::patch {
  struct Patch;

  // A preset we ship, and the folder it goes in under Factory.
  struct FactoryPreset {
      std::string folder; // "Electric Pianos", "Space", ...
      const Patch* patch = nullptr;
  };

  // Writes the factory presets under `root`/Factory. A ledger there (kFactoryLedger) records
  // every one ever written, so a preset the user changed, renamed or deleted is left so, and
  // one added in a later version still arrives. A file already at a preset's place is never
  // overwritten. (A Factory folder from before the ledger counts as holding every preset.)
  // Returns how many were written.
  static constexpr const char* kFactoryLedger = ".factory_installed.json";
  int installFactorySet(const File& root, const std::vector<FactoryPreset>& presets);

  struct PresetInfo {
      File file;
      std::string name;
      std::string author;
      std::string comments;
      std::vector<std::string> tags;
      // The parent folder relative to the library root, "/"-separated ("" = the root).
      std::string folder;
  };

  struct PresetFilter {
      std::string query; // words matched against name, author, comments, tags and folder
      std::set<std::string> tags; // all must be present (case-insensitive)
      std::string folder; // this folder and its subfolders; "" = everything
  };

  class PresetLibrary {
    public:
      static constexpr const char* kExtension = ".modulith";
      // ~/Music/Modulith/Presets
      static File defaultRoot();
      // One library per folder for the whole process (every plugin instance shares it, and what
      // it has read).
      static std::shared_ptr<PresetLibrary> shared(const File& root);

      explicit PresetLibrary(File root = defaultRoot()) : root_(std::move(root)) { }

      const File& root() const { return root_; }

      // Reads every patch under the root (sorted by folder, then name). Unchanged files reuse
      // what an earlier scan read, here or (from the index kept in the root) in an earlier
      // session. Any thread; scans are serialised.
      std::vector<PresetInfo> scan();
      // What the last scan found, without looking at the disk (empty before the first). For a
      // browser to show at once while a scan brings it up to date.
      std::vector<PresetInfo> lastScan() const;
      bool hasScanned() const;
      // The index file in the root: what each patch is called, by path, size and date.
      static constexpr const char* kIndexName = ".preset_index.json";
      // Every folder under the root, relative and sorted ("" first).
      std::vector<std::string> folders() const;

      // Metadata of one file, or false if it is not a format 3 patch.
      static bool readInfo(const File& file, PresetInfo& info);

      static std::vector<PresetInfo> filter(const std::vector<PresetInfo>& presets, const PresetFilter& filter);
      // Every tag used, with how many presets use it (case-insensitive, first spelling kept).
      static std::vector<std::pair<std::string, int>> tagCounts(const std::vector<PresetInfo>& presets);

    private:
      struct Cached {
          Time modified;
          int64 size = 0;
          bool valid = false;
          PresetInfo info;
      };

      void loadIndex();
      void saveIndex() const;
      File root_;
      std::mutex mutex_;
      mutable std::mutex last_mutex_;
      std::map<String, Cached> cache_;
      std::vector<PresetInfo> last_;
      bool scanned_ = false;
      bool index_loaded_ = false;
  };
} // namespace modulith::patch
