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
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace modulith::patch {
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

      explicit PresetLibrary(File root = defaultRoot()) : root_(std::move(root)) { }

      const File& root() const { return root_; }

      // Reads every patch under the root (sorted by folder, then name). Unchanged files reuse
      // what an earlier scan read. Any thread; scans are serialised.
      std::vector<PresetInfo> scan();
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

      File root_;
      std::mutex mutex_;
      std::map<String, Cached> cache_;
  };
} // namespace modulith::patch
