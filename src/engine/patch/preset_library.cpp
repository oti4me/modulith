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

#include "preset_library.h"

#include "patch.h"

#include <algorithm>

namespace modulith::patch {
  namespace {
    std::string lower(const std::string& text) {
      return String(text).toLowerCase().toStdString();
    }

    std::string relativeFolder(const File& file, const File& root) {
      File parent = file.getParentDirectory();
      if (parent == root)
        return {};
      return parent.getRelativePathFrom(root).replaceCharacter('\\', '/').toStdString();
    }

    bool inFolder(const std::string& folder, const std::string& wanted) {
      if (wanted.empty() || folder == wanted)
        return true;
      return folder.size() > wanted.size() && folder.compare(0, wanted.size(), wanted) == 0 &&
             folder[wanted.size()] == '/';
    }
  } // namespace

  File PresetLibrary::defaultRoot() {
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("Modulith").getChildFile("Presets");
  }

  bool PresetLibrary::readInfo(const File& file, PresetInfo& info) {
    try {
      json data = json::parse(file.loadFileAsString().toStdString());
      if (!data.is_object() || data.value("format", 0) != kFormatVersion)
        return false;
      info.file = file;
      info.name = data.value("name", file.getFileNameWithoutExtension().toStdString());
      info.author = data.value("author", "");
      info.comments = data.value("comments", "");
      info.tags.clear();
      if (data.count("tags") && data["tags"].is_array()) {
        for (const json& tag : data["tags"]) {
          if (tag.is_string())
            info.tags.push_back(tag.get<std::string>());
        }
      }
      return true;
    } catch (const std::exception&) {
      return false;
    }
  }

  std::vector<PresetInfo> PresetLibrary::scan() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<PresetInfo> presets;
    std::map<String, Cached> next;
    if (root_.isDirectory()) {
      for (const RangedDirectoryIterator::value_type& entry :
           RangedDirectoryIterator(root_, true, String("*") + kExtension, File::findFiles)) {
        const File& file = entry.getFile();
        String key = file.getFullPathName();
        Cached cached;
        auto found = cache_.find(key);
        if (found != cache_.end() && found->second.modified == entry.getModificationTime() &&
            found->second.size == entry.getFileSize()) {
          cached = found->second;
        } else {
          cached.modified = entry.getModificationTime();
          cached.size = entry.getFileSize();
          cached.valid = readInfo(file, cached.info);
        }
        cached.info.file = file;
        cached.info.folder = relativeFolder(file, root_);
        if (cached.valid)
          presets.push_back(cached.info);
        next[key] = std::move(cached);
      }
    }
    cache_ = std::move(next);
    std::sort(presets.begin(), presets.end(), [](const PresetInfo& a, const PresetInfo& b) {
      if (a.folder != b.folder)
        return lower(a.folder) < lower(b.folder);
      return lower(a.name) < lower(b.name);
    });
    return presets;
  }

  std::vector<std::string> PresetLibrary::folders() const {
    std::vector<std::string> result = { "" };
    if (root_.isDirectory()) {
      for (const RangedDirectoryIterator::value_type& entry :
           RangedDirectoryIterator(root_, true, "*", File::findDirectories))
        result.push_back(entry.getFile().getRelativePathFrom(root_).replaceCharacter('\\', '/').toStdString());
    }
    std::sort(result.begin() + 1, result.end(),
              [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    return result;
  }

  std::vector<PresetInfo> PresetLibrary::filter(const std::vector<PresetInfo>& presets, const PresetFilter& filter) {
    StringArray words = StringArray::fromTokens(String(filter.query).toLowerCase(), true);
    words.removeEmptyStrings();
    std::set<std::string> wanted_tags;
    for (const std::string& tag : filter.tags)
      wanted_tags.insert(lower(tag));

    std::vector<PresetInfo> result;
    for (const PresetInfo& preset : presets) {
      if (!inFolder(preset.folder, filter.folder))
        continue;
      std::set<std::string> tags;
      for (const std::string& tag : preset.tags)
        tags.insert(lower(tag));
      bool tags_ok = std::all_of(wanted_tags.begin(), wanted_tags.end(),
                                 [&](const std::string& tag) { return tags.count(tag) > 0; });
      if (!tags_ok)
        continue;
      String haystack = String(preset.name + "\n" + preset.author + "\n" + preset.comments + "\n" + preset.folder)
                            .toLowerCase();
      for (const std::string& tag : tags)
        haystack << "\n" << tag;
      bool words_ok = true;
      for (const String& word : words)
        words_ok = words_ok && haystack.contains(word);
      if (words_ok)
        result.push_back(preset);
    }
    return result;
  }

  std::vector<std::pair<std::string, int>> PresetLibrary::tagCounts(const std::vector<PresetInfo>& presets) {
    std::map<std::string, std::pair<std::string, int>> counts; // lower -> (spelling, count)
    for (const PresetInfo& preset : presets) {
      std::set<std::string> seen;
      for (const std::string& tag : preset.tags) {
        std::string key = lower(tag);
        if (key.empty() || !seen.insert(key).second)
          continue;
        auto& entry = counts[key];
        if (entry.first.empty())
          entry.first = tag;
        entry.second++;
      }
    }
    std::vector<std::pair<std::string, int>> result;
    for (auto& [key, entry] : counts)
      result.push_back(entry);
    return result;
  }
} // namespace modulith::patch
