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
      // Only the top-level name, author, comments, tags and format are kept: the rest of the
      // patch (wavetables and all) is passed over without being built.
      json::parser_callback_t keep = [](int depth, json::parse_event_t event, json& parsed) {
        if (depth == 1 && event == json::parse_event_t::key) {
          const std::string& key = parsed.get_ref<const std::string&>();
          return key == "name" || key == "author" || key == "comments" || key == "tags" || key == "format";
        }
        return true;
      };
      json data = json::parse(file.loadFileAsString().toStdString(), keep);
      if (!data.is_object() || data.value("format", 0) != kFormatVersion)
        return false;
      info = PresetInfo();
      info.file = file;
      info.name = data.value("name", file.getFileNameWithoutExtension().toStdString());
      info.author = data.value("author", "");
      info.comments = data.value("comments", "");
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

  void PresetLibrary::loadIndex() {
    // (Under mutex_.) What earlier sessions read, kept while the file's size and date agree.
    index_loaded_ = true;
    File index = root_.getChildFile(kIndexName);
    if (!index.existsAsFile())
      return;
    try {
      json data = json::parse(index.loadFileAsString().toStdString());
      if (!data.is_object() || data.value("version", 0) != 1 || !data.count("presets") || !data["presets"].is_array())
        return;
      for (const json& item : data["presets"]) {
        Cached cached;
        String path(item.value("path", std::string()));
        if (path.isEmpty())
          continue;
        cached.modified = Time(item.value("modified", static_cast<int64>(0)));
        cached.size = item.value("size", static_cast<int64>(0));
        cached.valid = item.value("valid", false);
        cached.info.name = item.value("name", std::string());
        cached.info.author = item.value("author", std::string());
        cached.info.comments = item.value("comments", std::string());
        if (item.count("tags") && item["tags"].is_array())
          for (const json& tag : item["tags"])
            if (tag.is_string())
              cached.info.tags.push_back(tag.get<std::string>());
        cache_[root_.getChildFile(path).getFullPathName()] = std::move(cached);
      }
    } catch (const std::exception&) {
      // A damaged index is read again from the patches.
    }
  }

  void PresetLibrary::saveIndex() const {
    json presets = json::array();
    for (const auto& [path, cached] : cache_) {
      json item = { { "path", File(path).getRelativePathFrom(root_).replaceCharacter('\\', '/').toStdString() },
                    { "modified", cached.modified.toMilliseconds() },
                    { "size", cached.size },
                    { "valid", cached.valid } };
      if (cached.valid) {
        item["name"] = cached.info.name;
        item["author"] = cached.info.author;
        item["comments"] = cached.info.comments;
        item["tags"] = cached.info.tags;
      }
      presets.push_back(std::move(item));
    }
    json data = { { "version", 1 }, { "presets", presets } };
    root_.getChildFile(kIndexName).replaceWithText(data.dump());
  }

  std::shared_ptr<PresetLibrary> PresetLibrary::shared(const File& root) {
    static std::mutex lock;
    static std::map<String, std::weak_ptr<PresetLibrary>> libraries;
    std::lock_guard<std::mutex> guard(lock);
    std::weak_ptr<PresetLibrary>& slot = libraries[root.getFullPathName()];
    std::shared_ptr<PresetLibrary> library = slot.lock();
    if (!library) {
      library = std::make_shared<PresetLibrary>(root);
      slot = library;
    }
    return library;
  }

  std::vector<PresetInfo> PresetLibrary::lastScan() const {
    std::lock_guard<std::mutex> lock(last_mutex_);
    return last_;
  }

  bool PresetLibrary::hasScanned() const {
    std::lock_guard<std::mutex> lock(last_mutex_);
    return scanned_;
  }

  std::vector<PresetInfo> PresetLibrary::scan() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!index_loaded_)
      loadIndex();
    std::vector<PresetInfo> presets;
    std::map<String, Cached> next;
    bool changed = false;
    if (root_.isDirectory()) {
      for (const RangedDirectoryIterator::value_type& entry :
           RangedDirectoryIterator(root_, true, String("*") + kExtension, File::findFiles)) {
        const File& file = entry.getFile();
        String key = file.getFullPathName();
        Cached cached;
        auto found = cache_.find(key);
        // (Dates compared to the millisecond, as the index keeps them.)
        if (found != cache_.end() && found->second.modified.toMilliseconds() == entry.getModificationTime().toMilliseconds() &&
            found->second.size == entry.getFileSize()) {
          cached = found->second;
        } else {
          cached.modified = entry.getModificationTime();
          cached.size = entry.getFileSize();
          cached.valid = readInfo(file, cached.info);
          changed = true;
        }
        cached.info.file = file;
        cached.info.folder = relativeFolder(file, root_);
        if (cached.valid)
          presets.push_back(cached.info);
        next[key] = std::move(cached);
      }
    }
    changed = changed || next.size() != cache_.size();
    cache_ = std::move(next);
    if (changed && root_.isDirectory())
      saveIndex();
    std::sort(presets.begin(), presets.end(), [](const PresetInfo& a, const PresetInfo& b) {
      if (a.folder != b.folder)
        return lower(a.folder) < lower(b.folder);
      return lower(a.name) < lower(b.name);
    });
    {
      std::lock_guard<std::mutex> last(last_mutex_);
      last_ = presets;
      scanned_ = true;
    }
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

  int installFactorySet(const File& root, const std::vector<FactoryPreset>& presets) {
    File factory = root.getChildFile("Factory");
    File ledger_file = factory.getChildFile(kFactoryLedger);
    auto placeOf = [](const FactoryPreset& preset) {
      return preset.folder + "/" + File::createLegalFileName(preset.patch->name).toStdString() +
          PresetLibrary::kExtension;
    };
    std::set<std::string> installed;
    if (ledger_file.existsAsFile()) {
      json ledger = json::parse(ledger_file.loadFileAsString().toStdString(), nullptr, false);
      if (ledger.is_object() && ledger.count("installed") > 0 && ledger["installed"].is_array())
        for (const json& entry : ledger["installed"])
          if (entry.is_string())
            installed.insert(entry.get<std::string>());
    }
    else if (factory.isDirectory()) {
      // Written before the ledger: everything that version had is taken as installed.
      for (const FactoryPreset& preset : presets)
        if (preset.patch)
          installed.insert(placeOf(preset));
    }
    int written = 0;
    bool changed = !ledger_file.existsAsFile();
    for (const FactoryPreset& preset : presets) {
      if (!preset.patch || preset.patch->name.empty())
        continue;
      std::string place = placeOf(preset);
      if (installed.count(place) > 0)
        continue;
      installed.insert(place);
      changed = true;
      File file = factory.getChildFile(place);
      if (file.exists() || !file.getParentDirectory().createDirectory())
        continue;
      if (file.replaceWithText(toJson(*preset.patch).dump(2)))
        written++;
    }
    if (changed && factory.createDirectory()) {
      json ledger = json::object();
      ledger["installed"] = json::array();
      for (const std::string& place : installed)
        ledger["installed"].push_back(place);
      ledger_file.replaceWithText(ledger.dump(2));
    }
    return written;
  }
} // namespace modulith::patch
