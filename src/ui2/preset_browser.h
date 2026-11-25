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

// The preset browser (E6): folders on the left with the library's tags below them, the
// presets in the middle (search, click to load, arrow keys to step), and the current patch's
// name, author, tags and comments on the right with Save. Scans run on a background thread.

#pragma once

#include "ui_common.h"

#include <atomic>
#include <set>
#include <thread>

namespace modulith::ui2 {
  class PresetBrowser : public juce::Component {
    public:
      explicit PresetBrowser(UiContext& context);
      ~PresetBrowser() override;

      // Rescans the library (in the background) and refreshes the info fields.
      void refresh();
      // The patch changed (loaded or edited elsewhere): refill the info fields.
      void refreshInfo();
      std::function<void()> onClose;

      void resized() override;
      void paint(juce::Graphics& g) override;
      bool keyPressed(const juce::KeyPress& key) override;

    private:
      class FolderModel;
      class TagGrid;
      class PresetModel;

      void scanFinished(std::vector<patch::PresetInfo> presets, std::vector<std::string> folders);
      void applyFilter();
      void loadRow(int row);
      void save(bool as_new);
      void writeInfo();
      void newFolder();
      // Converts a folder of .vital presets into the library's "Imported" folder (background).
      // Converts a folder of another synth's presets into the library: the upstream
      // synth's (.vital) or, with `surge`, Surge XT's (.fxp).
      void importFolder(bool surge);
      void startImport(const juce::File& source, bool replace_all, bool surge);
      std::string selectedFolder() const;
      // ---- Folding the folder list ----
      // Which of `folders_` the list shows: those whose every enclosing folder is open.
      void refreshFolders();
      bool hasSubfolders(const std::string& folder) const;
      bool folded(const std::string& folder) const;
      // Folds or unfolds a folder; the selection moves up to it when it hid the selected one.
      void toggleFold(const std::string& folder);
      // Favourites: preset paths relative to the library, kept in a file beside the presets.
      std::string favouriteKey(const juce::File& file) const;
      void loadFavourites();
      void toggleFavourite(const juce::File& file);
      void sortBy(int column);

      UiContext& context_;
      std::vector<patch::PresetInfo> presets_;
      std::vector<patch::PresetInfo> shown_;
      std::vector<std::string> folders_;
      std::vector<int> visible_; // indices into folders_, in list order
      std::vector<std::pair<std::string, int>> tags_;
      std::set<std::string> selected_tags_; // lower case
      std::string folder_;
      std::set<std::string> favourites_;
      std::vector<juce::String> shown_dates_; // one per shown preset
      int sort_column_ = 1; // 0 star, 1 name, 2 style, 3 author, 4 date
      bool sort_ascending_ = true;
      juce::Rectangle<int> info_box_, find_box_, list_box_;

      juce::TextEditor search_;
      juce::TextButton init_{ "Init Patch" };
      juce::TextButton rescan_{ "Rescan" };
      juce::TextButton new_folder_{ "New Folder" };
      juce::TextButton reveal_{ "Show Folder" };
      juce::TextButton import_{ "Import..." };
      juce::TextButton close_{ "Close" };
      juce::Label count_;
      std::unique_ptr<FolderModel> folder_model_;
      std::unique_ptr<TagGrid> tag_grid_;
      std::unique_ptr<PresetModel> preset_model_;
      juce::ListBox folder_list_;
      juce::ListBox preset_list_;

      juce::Label info_title_;
      juce::Label name_label_{ {}, "Name" };
      juce::Label author_label_{ {}, "Author" };
      juce::Label tags_label_{ {}, "Tags" };
      juce::Label comments_label_{ {}, "Comments" };
      juce::TextEditor name_;
      juce::TextEditor author_;
      juce::TextEditor tags_edit_;
      juce::TextEditor comments_;
      juce::TextButton save_{ "Save" };
      juce::TextButton save_as_{ "Save As..." };
      std::unique_ptr<juce::FileChooser> chooser_;

      std::thread scanner_;
      std::thread importer_;
      std::atomic<bool> importing_{ false };
      std::atomic<bool> scanning_{ false };
      bool rescan_pending_ = false;
      bool selecting_ = false;
      std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
  };
} // namespace modulith::ui2
