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

#include "preset_browser.h"

#include "side_panels.h"

#include "vital_import.h"
#include "surge_import.h"

namespace modulith::ui2 {
  namespace {
    constexpr int kRowHeight = 24;

    std::string lower(const std::string& text) {
      return juce::String(text).toLowerCase().toStdString();
    }

    juce::String joinTags(const std::vector<std::string>& tags) {
      juce::StringArray parts;
      for (const std::string& tag : tags)
        parts.add(tag);
      return parts.joinIntoString(", ");
    }

    std::vector<std::string> splitTags(const juce::String& text) {
      std::vector<std::string> tags;
      std::set<std::string> seen;
      for (juce::String tag : juce::StringArray::fromTokens(text, ",", "")) {
        tag = tag.trim();
        if (tag.isNotEmpty() && seen.insert(lower(tag.toStdString())).second)
          tags.push_back(tag.toStdString());
      }
      return tags;
    }

    // The pseudo-folder that lists the starred presets.
    const std::string kFavourites = "\x01" "favourites";

    void styleEditor(juce::TextEditor& editor) {
      editor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
      editor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
      editor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
      editor.setColour(juce::TextEditor::textColourId, skin::kBodyText);
      editor.setColour(juce::TextEditor::highlightColourId, colours::kAccent.withAlpha(0.35f));
      editor.setColour(juce::CaretComponent::caretColourId, skin::kBodyText);
      editor.setFont(fonts::label(14.0f));
    }

    void styleList(juce::ListBox& list) {
      list.setColour(juce::ListBox::backgroundColourId, colours::kDisplay);
      list.setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
      list.setOutlineThickness(0);
      list.setRowHeight(kRowHeight);
    }

    // A flat text button for the browser's quiet actions.
    void styleQuiet(juce::TextButton& button) {
      button.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
      button.setColour(juce::TextButton::buttonOnColourId, juce::Colours::transparentBlack);
      button.setColour(juce::TextButton::textColourOffId, themed(0xff9a9ca0));
      button.setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    }

    void drawStar(juce::Graphics& g, juce::Rectangle<float> area, bool filled, juce::Colour colour) {
      float outer = std::min(area.getWidth(), area.getHeight()) * 0.5f;
      juce::Path star;
      star.addStar(area.getCentre(), 5, outer * 0.45f, outer);
      g.setColour(colour);
      if (filled)
        g.fillPath(star);
      else
        g.strokePath(star, juce::PathStrokeType(1.0f));
    }

    // Column edges of the preset list, shared by its heading and its rows.
    struct Columns {
        int star, name, style, author, date, end;
        explicit Columns(int width) {
          star = 0;
          name = 36;
          int rest = width - name;
          style = name + rest * 38 / 100;
          author = style + rest * 19 / 100;
          date = author + rest * 26 / 100;
          end = width - 12;
        }
    };
  } // namespace

  // ---------------------------------------------------------------- list models

  // Column titles over the preset list; a click sorts by that column.
  class PresetHeader : public juce::Component {
    public:
      std::function<void(int)> onSort;
      int sorted = 1;
      bool ascending = true;
      void paint(juce::Graphics& g) override {
        Columns columns(getWidth());
        int height = getHeight();
        g.fillAll(skin::kBody);
        drawStar(g, juce::Rectangle<float>(columns.star + 8.0f, 0.0f, 20.0f, static_cast<float>(height)).reduced(0.0f, 5.0f),
                 true, skin::kBodyText);
        g.setFont(fonts::label(14.5f));
        auto title = [&](int column, const char* text, int from, int to, juce::Justification where) {
          g.setColour(column == sorted ? colours::kBrightText : skin::kBodyText);
          g.drawText(juce::String(text) + (column == sorted ? (ascending ? "  ^" : "  v") : ""), from, 0, to - from - 8,
                     height, where);
        };
        title(1, "Name", columns.name, columns.style, juce::Justification::centredLeft);
        title(2, "Style", columns.style, columns.author, juce::Justification::centredLeft);
        title(3, "Author", columns.author, columns.date, juce::Justification::centredLeft);
        title(4, "Date", columns.date, columns.end + 8, juce::Justification::centredRight);
        g.setColour(themed(0xff1c1e22));
        for (int x : { columns.style, columns.author, columns.date })
          g.fillRect(x - 10, 0, 1, height);
      }
      void mouseDown(const juce::MouseEvent& event) override {
        Columns columns(getWidth());
        int column = event.x < columns.name ? 0 : event.x < columns.style - 10 ? 1 : event.x < columns.author - 10 ? 2
                                                                           : event.x < columns.date - 10    ? 3
                                                                                                            : 4;
        if (onSort)
          onSort(column);
      }
  };

  class PresetBrowser::FolderModel : public juce::ListBoxModel {
    public:
      explicit FolderModel(PresetBrowser& browser) : browser_(browser) { }

      int getNumRows() override { return static_cast<int>(browser_.visible_.size()); }

      // The folder on a row (empty past the end).
      const std::string* folderAt(int row) const {
        if (row < 0 || row >= static_cast<int>(browser_.visible_.size()))
          return nullptr;
        return &browser_.folders_[static_cast<size_t>(browser_.visible_[static_cast<size_t>(row)])];
      }
      static int depthOf(const std::string& folder) {
        return folder.empty() || folder == kFavourites ? 0 : juce::String(folder).retainCharacters("/").length();
      }
      // The fold arrow's place on a row of this folder.
      static juce::Rectangle<int> arrowArea(const std::string& folder, int height) {
        return { 4 + depthOf(folder) * 12, 0, 16, height };
      }

      void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        const std::string* found = folderAt(row);
        if (!found)
          return;
        const std::string& folder = *found;
        if (selected) {
          g.setColour(colours::kAccent.withAlpha(0.45f));
          g.fillRect(0, 0, width - 8, height);
        }
        bool favourites = folder == kFavourites;
        juce::String text = folder.empty() ? juce::String("All")
                            : favourites   ? juce::String("Favorites")
                                           : juce::String(folder).fromLastOccurrenceOf("/", false, false);
        int depth = depthOf(folder);
        juce::Colour ink = selected ? colours::kBrightText : skin::kBodyText;
        // A folder with folders inside: an arrow, pointing down while they show.
        if (!folder.empty() && !favourites && browser_.hasSubfolders(folder)) {
          auto arrow = arrowArea(folder, height).toFloat().withSizeKeepingCentre(9.0f, 9.0f);
          juce::Path path;
          if (browser_.folded(folder))
            path.addTriangle(arrow.getX() + 1.5f, arrow.getY(), arrow.getX() + 1.5f, arrow.getBottom(), arrow.getRight() - 0.5f,
                             arrow.getCentreY());
          else
            path.addTriangle(arrow.getX(), arrow.getY() + 1.5f, arrow.getRight(), arrow.getY() + 1.5f, arrow.getCentreX(),
                             arrow.getBottom() - 0.5f);
          g.setColour(selected ? colours::kBrightText : themed(0xff8a8c90));
          g.fillPath(path);
        }
        auto icon = juce::Rectangle<float>(22.0f + depth * 12.0f, 0.0f, 14.0f, static_cast<float>(height)).reduced(0.0f, 6.0f);
        if (favourites) {
          drawStar(g, icon, false, themed(0xff6a6c70));
        } else if (!folder.empty()) {
          // A folder: a tab over a box.
          g.setColour(themed(0xff6a6c70));
          juce::Path shape;
          shape.addRoundedRectangle(icon.getX(), icon.getY() + 2.0f, icon.getWidth(), icon.getHeight() - 2.0f, 1.5f);
          shape.addRectangle(icon.getX(), icon.getY(), icon.getWidth() * 0.45f, 2.5f);
          g.strokePath(shape, juce::PathStrokeType(1.0f));
        }
        g.setColour(ink);
        g.setFont(fonts::label(14.0f));
        g.drawText(text, 44 + depth * 12, 0, width - 56 - depth * 12, height, juce::Justification::centredLeft);
      }

      void selectedRowsChanged(int row) override {
        const std::string* folder = folderAt(row);
        if (!folder)
          return;
        browser_.folder_ = *folder;
        browser_.applyFilter();
      }

      // A click on the arrow folds or unfolds; so does a double-click anywhere on the row.
      void listBoxItemClicked(int row, const juce::MouseEvent& event) override {
        const std::string* folder = folderAt(row);
        if (folder && browser_.hasSubfolders(*folder) && arrowArea(*folder, browser_.folder_list_.getRowHeight()).contains(event.getPosition().x, 1))
          browser_.toggleFold(*folder);
      }
      void listBoxItemDoubleClicked(int row, const juce::MouseEvent& event) override {
        const std::string* folder = folderAt(row);
        if (!folder || !browser_.hasSubfolders(*folder))
          return;
        // (The click that began it already folded it from the arrow.)
        if (!arrowArea(*folder, browser_.folder_list_.getRowHeight()).contains(event.getPosition().x, 1))
          browser_.toggleFold(*folder);
      }

    private:
      PresetBrowser& browser_;
  };

  // The styles as a grid of words, three across; a click filters by one (or several).
  class PresetBrowser::TagGrid : public juce::Component {
    public:
      explicit TagGrid(PresetBrowser& browser) : browser_(browser) { }

      // The usual styles first, then any others the library uses.
      std::vector<std::string> tags() const {
        std::vector<std::string> all = { "Bass", "Lead", "Keys", "Pad", "Percussion", "Sequence", "Experiment", "SFX", "Template" };
        for (const auto& entry : browser_.tags_) {
          bool known = false;
          for (const std::string& tag : all)
            known = known || lower(tag) == lower(entry.first);
          if (!known && all.size() < 18)
            all.push_back(entry.first);
        }
        return all;
      }
      int rows() const { return (static_cast<int>(tags().size()) + 2) / 3; }
      static constexpr int kCell = 24;

      void paint(juce::Graphics& g) override {
        std::vector<std::string> all = tags();
        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 14.0f, juce::Font::plain)));
        for (size_t i = 0; i < all.size(); ++i) {
          auto cell = juce::Rectangle<int>(static_cast<int>(i % 3) * getWidth() / 3, static_cast<int>(i / 3) * kCell,
                                           getWidth() / 3, kCell);
          bool on = browser_.selected_tags_.count(lower(all[i])) > 0;
          g.setColour(on ? colours::kModulation : themed(0xff6a6c70));
          g.drawText(all[i], cell, juce::Justification::centred);
        }
      }

      void mouseDown(const juce::MouseEvent& event) override {
        std::vector<std::string> all = tags();
        int index = (event.y / kCell) * 3 + juce::jlimit(0, 2, event.x * 3 / std::max(1, getWidth()));
        if (index < 0 || index >= static_cast<int>(all.size()))
          return;
        std::string key = lower(all[static_cast<size_t>(index)]);
        if (!browser_.selected_tags_.erase(key))
          browser_.selected_tags_.insert(key);
        repaint();
        browser_.applyFilter();
      }

    private:
      PresetBrowser& browser_;
  };

  class PresetBrowser::PresetModel : public juce::ListBoxModel {
    public:
      explicit PresetModel(PresetBrowser& browser) : browser_(browser) { }

      int getNumRows() override { return static_cast<int>(browser_.shown_.size()); }

      void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        if (row < 0 || row >= getNumRows())
          return;
        const patch::PresetInfo& preset = browser_.shown_[row];
        bool current = preset.file == browser_.context_.current_preset;
        if (selected || current) {
          g.setColour(colours::kAccent.withAlpha(current ? 0.3f : 0.14f));
          g.fillRect(0, 0, width, height);
        }
        Columns columns(width);
        bool favourite = browser_.favourites_.count(browser_.favouriteKey(preset.file)) > 0;
        drawStar(g, juce::Rectangle<float>(columns.star + 8.0f, 0.0f, 20.0f, static_cast<float>(height)).reduced(0.0f, 4.0f),
                 favourite, favourite ? colours::kModulation : themed(0xff55585e));
        g.setFont(fonts::label(14.5f));
        g.setColour(current ? colours::kBrightText : skin::kBodyText);
        g.drawText(preset.name, columns.name, 0, columns.style - columns.name - 14, height, juce::Justification::centredLeft, true);
        g.setColour(skin::kBodyText);
        g.drawText(joinTags(preset.tags), columns.style, 0, columns.author - columns.style - 14, height,
                   juce::Justification::centredLeft, true);
        g.drawText(preset.author, columns.author, 0, columns.date - columns.author - 14, height,
                   juce::Justification::centredLeft, true);
        if (row < static_cast<int>(browser_.shown_dates_.size()))
          g.drawText(browser_.shown_dates_[static_cast<size_t>(row)], columns.date, 0, columns.end - columns.date, height,
                     juce::Justification::centredRight, true);
      }

      // The star toggles the favourite; anywhere else loads the preset.
      void listBoxItemClicked(int row, const juce::MouseEvent& event) override {
        if (row < 0 || row >= getNumRows())
          return;
        if (event.x < 36)
          browser_.toggleFavourite(browser_.shown_[row].file);
      }

      void selectedRowsChanged(int row) override {
        // A click on the star column selects the row too, but must not load it.
        bool on_star = browser_.preset_list_.getMouseXYRelative().x < 36 && juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();
        if (!browser_.selecting_ && row >= 0 && !on_star)
          browser_.loadRow(row);
      }

      void returnKeyPressed(int row) override { browser_.loadRow(row); }

      juce::String getTooltipForRow(int row) override {
        if (row < 0 || row >= getNumRows())
          return {};
        return browser_.shown_[row].comments;
      }

    private:
      PresetBrowser& browser_;
  };

  // ---------------------------------------------------------------- browser

  PresetBrowser::PresetBrowser(UiContext& context) : context_(context) {
    folder_model_ = std::make_unique<FolderModel>(*this);
    tag_grid_ = std::make_unique<TagGrid>(*this);
    addAndMakeVisible(*tag_grid_);
    preset_model_ = std::make_unique<PresetModel>(*this);
    folder_list_.setModel(folder_model_.get());
    preset_list_.setModel(preset_model_.get());
    auto header = std::make_unique<PresetHeader>();
    header->setSize(100, 34);
    header->onSort = [this](int column) { sortBy(column); };
    preset_list_.setHeaderComponent(std::move(header));
    preset_list_.setRowHeight(26);
    for (auto* list : { &folder_list_, &preset_list_ }) {
      styleList(*list);
      addAndMakeVisible(*list);
    }

    styleEditor(search_);
    search_.setFont(fonts::light(19.0f));
    search_.setTextToShowWhenEmpty("Search", themed(0xff55585e));
    search_.onTextChange = [this] { applyFilter(); };
    search_.onEscapeKey = [this] {
      if (search_.isEmpty() && onClose)
        onClose();
      search_.clear();
      applyFilter();
    };
    addAndMakeVisible(search_);

    init_.setTooltip("Start again from the empty patch");
    init_.onClick = [this] {
      if (context_.check(context_.editor().resetSound())) {
        context_.current_preset = juce::File();
        refresh();
      }
    };
    rescan_.onClick = [this] { refresh(); };
    new_folder_.onClick = [this] { newFolder(); };
    reveal_.onClick = [this] {
      juce::File folder = context_.library().root().getChildFile(selectedFolder());
      folder.createDirectory();
      folder.revealToUser();
    };
    close_.onClick = [this] {
      if (onClose)
        onClose();
    };
    import_.setTooltip("Convert presets you have for another synth into Modulith patches, in the library's "
                       "Imported folder. Your original files are not changed.");
    import_.onClick = [this] {
      juce::PopupMenu menu;
      menu.addItem("Presets Of The Upstream Synth (.vital)...", [this] { importFolder(false); });
      menu.addItem("Surge XT Patches (.fxp)...", [this] { importFolder(true); });
      menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&import_));
    };
    for (auto* button : { &init_, &rescan_, &new_folder_, &reveal_, &import_, &save_, &save_as_ }) {
      styleQuiet(*button);
      addAndMakeVisible(*button);
    }
    addChildComponent(close_); // the top bar's X closes the browser
    count_.setColour(juce::Label::textColourId, colours::kDimText);
    count_.setFont(juce::Font(juce::FontOptions(12.0f)));
    addAndMakeVisible(count_);

    for (auto* editor : { &name_, &author_, &tags_edit_, &comments_ }) {
      styleEditor(*editor);
      editor->onFocusLost = [this] { writeInfo(); };
      editor->onReturnKey = [this] { writeInfo(); };
      addAndMakeVisible(*editor);
    }
    juce::Colour hint = themed(0xff55585e);
    name_.setFont(fonts::light(22.0f));
    name_.setTextToShowWhenEmpty("Preset name", hint);
    author_.setFont(fonts::light(16.0f));
    author_.setTextToShowWhenEmpty("Author", hint);
    tags_edit_.setFont(fonts::light(16.0f));
    tags_edit_.setTextToShowWhenEmpty("Style (bass, pad, lead...)", hint);
    comments_.setMultiLine(true, true);
    comments_.setReturnKeyStartsNewLine(true);
    comments_.setTextToShowWhenEmpty("Comments", hint);
    comments_.setIndents(8, 8);
    save_.setTooltip("Save into the selected folder under the patch name");
    save_.onClick = [this] { save(false); };
    save_as_.onClick = [this] { save(true); };
    addAndMakeVisible(save_);
    addAndMakeVisible(save_as_);

    setWantsKeyboardFocus(true);
    refreshInfo();
    refresh();
  }

  PresetBrowser::~PresetBrowser() {
    alive_->store(false);
    if (scanner_.joinable())
      scanner_.join();
    if (importer_.joinable())
      importer_.join();
  }

  void PresetBrowser::importFolder(bool surge) {
    if (importing_)
      return;
    juce::File start = surge ? patch::defaultSurgeFolder() : patch::defaultVitalFolder();
    chooser_ = std::make_unique<juce::FileChooser>(surge ? "Choose a folder of Surge XT patches (.fxp) to convert"
                                                         : "Choose a folder of .vital presets to convert",
                                                   start.isDirectory() ? start : juce::File());
    juce::Component::SafePointer<PresetBrowser> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe, surge](const juce::FileChooser& chooser) {
                            juce::File folder = chooser.getResult();
                            if (safe == nullptr || !folder.isDirectory())
                              return;
                            juce::File imported = safe->context_.library().root().getChildFile("Imported");
                            if (surge)
                              imported = imported.getChildFile("Surge XT");
                            if (imported.findChildFiles(juce::File::findFiles, true, "*.modulith").isEmpty()) {
                              safe->startImport(folder, false, surge);
                              return;
                            }
                            auto options =
                                juce::MessageBoxOptions()
                                    .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle("Presets imported before")
                                    .withMessage("The Imported folder already has presets. Replace them all with fresh "
                                                 "conversions? Changes you saved to imported presets are lost. "
                                                 "Update keeps presets you have saved since importing.")
                                    .withButton("Update", 1)
                                    .withButton("Replace All", 2)
                                    .withButton("Cancel", 0)
                                    .withAssociatedComponent(safe.getComponent());
                            juce::AlertWindow::showAsync(options, [safe, folder, surge](int result) {
                              if (safe != nullptr && result > 0)
                                safe->startImport(folder, result == 2, surge);
                            });
                          });
  }

  void PresetBrowser::startImport(const juce::File& source, bool replace_all, bool surge) {
    if (importing_.exchange(true))
      return;
    if (importer_.joinable())
      importer_.join();
    juce::File destination = context_.library().root().getChildFile("Imported");
    // Surge XT's patches keep to their own folder, with its factory and author folders inside.
    if (surge)
      destination = destination.getChildFile("Surge XT");
    import_.setEnabled(false);
    count_.setText("Converting presets...", juce::dontSendNotification);
    juce::Component::SafePointer<PresetBrowser> safe(this);
    std::shared_ptr<std::atomic<bool>> alive = alive_;
    importer_ = std::thread([safe, alive, source, destination, replace_all, surge] {
      auto progress = [safe, alive](int done, int total) {
        if (!alive->load())
          return false;
        if (done % 10 == 0 || done == total) {
          juce::MessageManager::callAsync([safe, done, total] {
            if (safe != nullptr)
              safe->count_.setText("Converting presets: " + juce::String(done) + " of " + juce::String(total),
                                   juce::dontSendNotification);
          });
        }
        return true;
      };
      auto summary = std::make_shared<patch::VitalImportSummary>(
          surge ? patch::importSurgeFolder(source, destination, progress, replace_all)
                : patch::importVitalFolder(source, destination, progress, replace_all));
      if (!alive->load())
        return;
      juce::MessageManager::callAsync([safe, summary, surge] {
        if (safe == nullptr)
          return;
        safe->importing_ = false;
        safe->import_.setEnabled(true);
        std::string message = "Imported " + std::to_string(summary->converted) + " presets";
        if (summary->skipped)
          message += ", " + std::to_string(summary->skipped) + " already up to date";
        if (!summary->failures.empty())
          message += ", " + std::to_string(summary->failures.size()) + " failed (first: " + summary->failures[0] + ")";
        if (safe->context_.report)
          safe->context_.report(message);
        safe->folder_ = surge ? "Imported/Surge XT" : "Imported";
        safe->refresh();
      });
    });
  }

  void PresetBrowser::refresh() {
    refreshInfo();
    // What the library already knows (it reads its presets when the plugin loads) is shown at
    // once; a scan then brings it up to date.
    if (presets_.empty() && !scanning_ && context_.library().hasScanned())
      scanFinished(context_.library().lastScan(), context_.library().folders());
    if (scanning_.exchange(true)) {
      rescan_pending_ = true;
      return;
    }
    if (scanner_.joinable())
      scanner_.join();
    if (presets_.empty())
      count_.setText("Scanning...", juce::dontSendNotification);
    juce::Component::SafePointer<PresetBrowser> safe(this);
    patch::PresetLibrary* library = &context_.library();
    std::shared_ptr<std::atomic<bool>> alive = alive_;
    scanner_ = std::thread([safe, library, alive] {
      auto presets = std::make_shared<std::vector<patch::PresetInfo>>(library->scan());
      auto folders = std::make_shared<std::vector<std::string>>(library->folders());
      if (!alive->load())
        return;
      juce::MessageManager::callAsync([safe, presets, folders] {
        if (safe != nullptr)
          safe->scanFinished(std::move(*presets), std::move(*folders));
      });
    });
  }

  void PresetBrowser::scanFinished(std::vector<patch::PresetInfo> presets, std::vector<std::string> folders) {
    scanning_ = false;
    presets_ = std::move(presets);
    folders_ = std::move(folders);
    // "All" comes first; the favourites sit straight after it.
    folders_.insert(folders_.begin() + (folders_.empty() ? 0 : 1), kFavourites);
    loadFavourites();
    tags_ = patch::PresetLibrary::tagCounts(presets_);
    std::sort(tags_.begin(), tags_.end(), [](const auto& a, const auto& b) { return lower(a.first) < lower(b.first); });
    // Drop selections that no longer exist.
    std::set<std::string> known;
    for (const auto& tag : tags_)
      known.insert(lower(tag.first));
    for (auto it = selected_tags_.begin(); it != selected_tags_.end();)
      it = known.count(*it) ? std::next(it) : selected_tags_.erase(it);
    if (std::find(folders_.begin(), folders_.end(), folder_) == folders_.end())
      folder_.clear();

    refreshFolders();
    tag_grid_->repaint();
    resized();
    applyFilter();
    if (rescan_pending_) {
      rescan_pending_ = false;
      refresh();
    }
  }

  void PresetBrowser::applyFilter() {
    patch::PresetFilter filter;
    filter.query = search_.getText().toStdString();
    filter.tags = selected_tags_;
    bool only_favourites = folder_ == kFavourites;
    filter.folder = only_favourites ? std::string() : folder_;
    shown_ = patch::PresetLibrary::filter(presets_, filter);
    if (only_favourites)
      shown_.erase(std::remove_if(shown_.begin(), shown_.end(),
                                  [this](const patch::PresetInfo& preset) { return favourites_.count(favouriteKey(preset.file)) == 0; }),
                   shown_.end());

    // Sort by the chosen column (names break ties), reading each file's date once.
    std::vector<std::pair<patch::PresetInfo, juce::Time>> rows;
    for (patch::PresetInfo& preset : shown_)
      rows.push_back({ preset, preset.file.getLastModificationTime() });
    auto text = [this](const std::pair<patch::PresetInfo, juce::Time>& row) {
      const patch::PresetInfo& preset = row.first;
      switch (sort_column_) {
        case 0: return std::string(favourites_.count(favouriteKey(preset.file)) ? "0" : "1");
        case 2: return lower(joinTags(preset.tags).toStdString());
        case 3: return lower(preset.author);
        default: return lower(preset.name);
      }
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
      if (sort_column_ == 4 && a.second != b.second)
        return sort_ascending_ ? a.second < b.second : b.second < a.second;
      std::string left = text(a), right = text(b);
      if (left != right)
        return sort_ascending_ ? left < right : right < left;
      return lower(a.first.name) < lower(b.first.name);
    });
    shown_.clear();
    shown_dates_.clear();
    for (auto& row : rows) {
      shown_.push_back(row.first);
      shown_dates_.push_back(row.second.formatted("%d %b %Y"));
    }

    context_.preset_order.clear();
    int current = -1;
    for (size_t i = 0; i < shown_.size(); ++i) {
      context_.preset_order.push_back(shown_[i].file);
      if (shown_[i].file == context_.current_preset)
        current = static_cast<int>(i);
    }
    preset_list_.updateContent();
    selecting_ = true;
    if (current >= 0) {
      preset_list_.selectRow(current, false, true);
    } else {
      preset_list_.deselectAllRows();
    }
    selecting_ = false;
    preset_list_.repaint();
    juce::String count = juce::String(shown_.size()) + " of " + juce::String(presets_.size());
    if (presets_.empty())
      count = "No presets yet";
    count_.setText(count, juce::dontSendNotification);
    repaint();
  }

  void PresetBrowser::loadRow(int row) {
    if (row < 0 || row >= static_cast<int>(shown_.size()))
      return;
    if (context_.loadPreset(shown_[row].file)) {
      refreshInfo();
      preset_list_.repaint();
    }
  }

  void PresetBrowser::refreshInfo() {
    const patch::Patch& patch = context_.patch();
    auto set = [](juce::TextEditor& editor, const juce::String& text) {
      if (!editor.hasKeyboardFocus(true) && editor.getText() != text)
        editor.setText(text, false);
    };
    set(name_, patch.name);
    set(author_, patch.author);
    set(tags_edit_, joinTags(patch.tags));
    set(comments_, patch.comments);
  }

  void PresetBrowser::writeInfo() {
    std::string name = name_.getText().trim().toStdString();
    context_.check(context_.editor().setInfo(name.empty() ? context_.patch().name : name,
                                             author_.getText().trim().toStdString(),
                                             comments_.getText().toStdString(), splitTags(tags_edit_.getText())));
  }

  bool PresetBrowser::hasSubfolders(const std::string& folder) const {
    if (folder.empty() || folder == kFavourites)
      return false;
    std::string prefix = folder + "/";
    for (const std::string& other : folders_)
      if (other.rfind(prefix, 0) == 0)
        return true;
    return false;
  }

  bool PresetBrowser::folded(const std::string& folder) const { return context_.layout().folded_preset_folders.count(folder) > 0; }

  void PresetBrowser::refreshFolders() {
    // A folder shows when none of the folders it is inside is folded.
    visible_.clear();
    const auto& folds = context_.layout().folded_preset_folders;
    for (size_t i = 0; i < folders_.size(); ++i) {
      const std::string& folder = folders_[i];
      bool hidden = false;
      for (const std::string& fold : folds)
        hidden = hidden || (folder.size() > fold.size() && folder.rfind(fold + "/", 0) == 0);
      if (!hidden)
        visible_.push_back(static_cast<int>(i));
    }
    // The selected folder, hidden inside a fold: the fold itself is selected instead.
    auto shown = [this](const std::string& folder) {
      for (int index : visible_)
        if (folders_[static_cast<size_t>(index)] == folder)
          return true;
      return false;
    };
    while (!folder_.empty() && folder_ != kFavourites && !shown(folder_))
      folder_ = folder_.find('/') == std::string::npos ? std::string() : folder_.substr(0, folder_.rfind('/'));
    folder_list_.updateContent();
    selecting_ = true;
    for (size_t row = 0; row < visible_.size(); ++row)
      if (folders_[static_cast<size_t>(visible_[row])] == folder_)
        folder_list_.selectRow(static_cast<int>(row), true, true);
    selecting_ = false;
    folder_list_.repaint();
  }

  void PresetBrowser::toggleFold(const std::string& folder) {
    auto& folds = context_.layout().folded_preset_folders;
    if (!folds.erase(folder))
      folds.insert(folder);
    std::string before = folder_;
    refreshFolders();
    if (folder_ != before)
      applyFilter();
  }

  std::string PresetBrowser::selectedFolder() const {
    return folder_ == kFavourites ? std::string() : folder_;
  }

  std::string PresetBrowser::favouriteKey(const juce::File& file) const {
    return file.getRelativePathFrom(context_.library().root()).replaceCharacter('\\', '/').toStdString();
  }

  void PresetBrowser::loadFavourites() {
    favourites_.clear();
    juce::File list = context_.library().root().getChildFile(".favourites");
    juce::StringArray lines;
    list.readLines(lines);
    for (const juce::String& line : lines)
      if (line.trim().isNotEmpty())
        favourites_.insert(line.trim().toStdString());
  }

  void PresetBrowser::toggleFavourite(const juce::File& file) {
    std::string key = favouriteKey(file);
    if (!favourites_.erase(key))
      favourites_.insert(key);
    juce::StringArray lines;
    for (const std::string& favourite : favourites_)
      lines.add(favourite);
    context_.library().root().createDirectory();
    context_.library().root().getChildFile(".favourites").replaceWithText(lines.joinIntoString("\n"));
    if (folder_ == kFavourites)
      applyFilter();
    else
      preset_list_.repaint();
  }

  void PresetBrowser::sortBy(int column) {
    sort_ascending_ = column == sort_column_ ? !sort_ascending_ : true;
    sort_column_ = column;
    if (auto* header = dynamic_cast<PresetHeader*>(preset_list_.getHeaderComponent())) {
      header->sorted = column;
      header->ascending = sort_ascending_;
      header->repaint();
    }
    applyFilter();
  }

  void PresetBrowser::save(bool as_new) {
    writeInfo();
    const patch::PresetLibrary& library = context_.library();
    juce::String file_name = juce::File::createLegalFileName(context_.patch().name) + patch::PresetLibrary::kExtension;

    if (as_new) {
      juce::File initial = library.root().getChildFile(selectedFolder()).getChildFile(file_name);
      library.root().getChildFile(selectedFolder()).createDirectory();
      chooser_ = std::make_unique<juce::FileChooser>("Save the patch", initial, "*.modulith");
      juce::Component::SafePointer<PresetBrowser> safe(this);
      chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                juce::FileBrowserComponent::warnAboutOverwriting,
                            [safe](const juce::FileChooser& chooser) {
                              juce::File file = chooser.getResult();
                              if (safe == nullptr || file == juce::File())
                                return;
                              if (safe->context_.savePreset(file.withFileExtension(".modulith")))
                                safe->refresh();
                            });
      return;
    }

    // Save: over the current file when the name still matches it, else into the selected
    // folder (asking before replacing a different preset).
    juce::File current = context_.current_preset;
    juce::File target = library.root().getChildFile(selectedFolder()).getChildFile(file_name);
    if (current.existsAsFile() && current.isAChildOf(library.root()) && current.getFileName() == file_name)
      target = current;
    if (target.existsAsFile() && target != current) {
      juce::Component::SafePointer<PresetBrowser> safe(this);
      auto options = juce::MessageBoxOptions()
                         .withIconType(juce::MessageBoxIconType::QuestionIcon)
                         .withTitle("Replace preset?")
                         .withMessage(target.getFileName() + " already exists in this folder. Replace it?")
                         .withButton("Replace", 1)
                         .withButton("Cancel", 0)
                         .withAssociatedComponent(this);
      juce::AlertWindow::showAsync(options, [safe, target](int result) {
        if (safe != nullptr && result == 1 && safe->context_.savePreset(target))
          safe->refresh();
      });
      return;
    }
    if (context_.savePreset(target))
      refresh();
  }

  void PresetBrowser::newFolder() {
    auto* window = new juce::AlertWindow("New Folder", "A folder inside " + juce::String(folder_.empty() ? "the library" : folder_),
                                         juce::MessageBoxIconType::NoIcon, this);
    window->setLookAndFeel(&getLookAndFeel()); // ours, not the default a window would take
    window->addTextEditor("name", "", "Name");
    window->addButton("Create", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<PresetBrowser> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int result) {
                              juce::String name = juce::File::createLegalFileName(
                                  window->getTextEditorContents("name").trim());
                              if (safe == nullptr || result != 1 || name.isEmpty())
                                return;
                              juce::File parent = safe->context_.library().root().getChildFile(safe->folder_);
                              if (!parent.getChildFile(name).createDirectory().wasOk())
                                return;
                              safe->folder_ = (safe->folder_.empty() ? std::string() : safe->folder_ + "/") +
                                  name.toStdString();
                              safe->refresh();
                            }),
                            true);
  }

  bool PresetBrowser::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey && onClose) {
      onClose();
      return true;
    }
    return false;
  }

  void PresetBrowser::paint(juce::Graphics& g) {
    g.fillAll(skin::kBody);
    for (const auto& box : { info_box_, find_box_, list_box_ })
      drawSectionBox(g, box.toFloat());
    // Hairlines under the name and the author, and wells for the comments, the search and
    // the folders.
    g.setColour(themed(0xff33363a));
    g.fillRect(name_.getX(), name_.getBottom() + 2, name_.getWidth(), 1);
    g.fillRect(author_.getX(), author_.getBottom() + 2, author_.getWidth(), 1);
    g.setColour(themed(0xff33363a));
    g.drawRoundedRectangle(comments_.getBounds().toFloat().expanded(0.5f), 5.0f, 1.0f);
    g.drawRoundedRectangle(search_.getBounds().toFloat().expanded(0.5f), 5.0f, 1.0f);
    g.setFont(fonts::label(11.0f));
    g.setColour(themed(0xff6a6c70));
    // How many presets the filters leave, at the right of the search field.
    g.drawText(count_.getText().toUpperCase(), search_.getBounds().reduced(10, 0), juce::Justification::centredRight);
  }

  void PresetBrowser::resized() {
    // Left: this patch's details over search, styles and folders. Right: the presets.
    auto bounds = getLocalBounds().reduced(2);
    auto left = bounds.removeFromLeft(juce::jlimit(280, 520, bounds.getWidth() * 32 / 100));
    bounds.removeFromLeft(3);
    list_box_ = bounds;
    preset_list_.setBounds(list_box_.reduced(3));

    info_box_ = left.removeFromTop(left.getHeight() * 40 / 100);
    left.removeFromTop(3);
    find_box_ = left;

    auto info = info_box_.reduced(18, 14);
    name_.setBounds(info.removeFromTop(34));
    info.removeFromTop(8);
    auto line = info.removeFromTop(28);
    author_.setBounds(line.removeFromLeft(line.getWidth() / 2 - 6));
    line.removeFromLeft(12);
    tags_edit_.setBounds(line);
    info.removeFromTop(12);
    auto actions = info.removeFromBottom(24);
    save_as_.setBounds(actions.removeFromRight(84));
    save_.setBounds(actions.removeFromRight(60));
    info.removeFromBottom(6);
    comments_.setBounds(info);

    auto find = find_box_.reduced(18, 14);
    search_.setBounds(find.removeFromTop(32));
    find.removeFromTop(14);
    tag_grid_->setBounds(find.removeFromTop(tag_grid_->rows() * 24));
    find.removeFromTop(12);
    // Quiet actions along the bottom, the count at their right.
    auto quiet = find.removeFromBottom(22).translated(0, 8);
    // The five share the row in proportion to their words.
    int total = quiet.getWidth();
    for (auto [button, share] : { std::pair<juce::TextButton*, int>{ &init_, 18 }, { &new_folder_, 21 }, { &reveal_, 22 },
                                  { &import_, 25 }, { &rescan_, 14 } })
      button->setBounds(quiet.removeFromLeft(total * share / 100));
    find.removeFromBottom(4);
    folder_list_.setBounds(find);
    count_.setBounds(0, 0, 0, 0); // painted inside the search field
  }
} // namespace modulith::ui2
