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

#include "vital_import.h"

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

    void styleEditor(juce::TextEditor& editor) {
      editor.setColour(juce::TextEditor::backgroundColourId, colours::kPanel);
      editor.setColour(juce::TextEditor::outlineColourId, colours::kOutline);
      editor.setColour(juce::TextEditor::focusedOutlineColourId, colours::kAccent);
      editor.setColour(juce::TextEditor::textColourId, colours::kText);
      editor.setFont(juce::Font(juce::FontOptions(14.0f)));
    }

    void styleList(juce::ListBox& list) {
      list.setColour(juce::ListBox::backgroundColourId, colours::kPanel);
      list.setColour(juce::ListBox::outlineColourId, colours::kOutline);
      list.setOutlineThickness(1);
      list.setRowHeight(kRowHeight);
    }
  } // namespace

  // ---------------------------------------------------------------- list models

  // Column titles over the preset list (same proportions as PresetModel's rows).
  class PresetHeader : public juce::Component {
    public:
      void paint(juce::Graphics& g) override {
        int width = getWidth();
        int name_width = width * 36 / 100;
        int tags_width = width * 30 / 100;
        int author_width = width * 14 / 100;
        g.fillAll(colours::kHeader);
        g.setColour(colours::kDimText);
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        int height = getHeight();
        g.drawText("NAME", 10, 0, name_width - 14, height, juce::Justification::centredLeft);
        g.drawText("TAGS", name_width, 0, tags_width, height, juce::Justification::centredLeft);
        g.drawText("AUTHOR", name_width + tags_width, 0, author_width, height, juce::Justification::centredLeft);
        g.drawText("FOLDER", name_width + tags_width + author_width, 0, width - name_width - tags_width - author_width,
                   height, juce::Justification::centredLeft);
      }
  };

  class PresetBrowser::FolderModel : public juce::ListBoxModel {
    public:
      explicit FolderModel(PresetBrowser& browser) : browser_(browser) { }

      int getNumRows() override { return static_cast<int>(browser_.folders_.size()); }

      void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        if (row < 0 || row >= getNumRows())
          return;
        if (selected) {
          g.setColour(colours::kHeader);
          g.fillRect(0, 0, width, height);
        }
        const std::string& folder = browser_.folders_[row];
        juce::String text = folder.empty() ? juce::String("All Presets")
                                           : juce::String(folder).fromLastOccurrenceOf("/", false, false);
        int depth = folder.empty() ? 0 : juce::String(folder).retainCharacters("/").length() + 1;
        g.setColour(selected ? colours::kAccent : colours::kText);
        g.setFont(juce::Font(juce::FontOptions(14.0f)));
        g.drawText(text, 8 + depth * 12, 0, width - 12 - depth * 12, height, juce::Justification::centredLeft);
      }

      void selectedRowsChanged(int row) override {
        if (row < 0 || row >= getNumRows())
          return;
        browser_.folder_ = browser_.folders_[row];
        browser_.applyFilter();
      }

    private:
      PresetBrowser& browser_;
  };

  class PresetBrowser::TagModel : public juce::ListBoxModel {
    public:
      explicit TagModel(PresetBrowser& browser) : browser_(browser) { }

      int getNumRows() override { return static_cast<int>(browser_.tags_.size()); }

      void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool) override {
        if (row < 0 || row >= getNumRows())
          return;
        const auto& [tag, count] = browser_.tags_[row];
        bool on = browser_.selected_tags_.count(lower(tag)) > 0;
        auto box = juce::Rectangle<float>(8.0f, (height - 12) / 2.0f, 12.0f, 12.0f);
        g.setColour(on ? colours::kModulation : colours::kOutline);
        if (on)
          g.fillRoundedRectangle(box, 2.0f);
        else
          g.drawRoundedRectangle(box, 2.0f, 1.0f);
        g.setColour(on ? colours::kText : colours::kDimText);
        g.setFont(juce::Font(juce::FontOptions(13.0f)));
        g.drawText(juce::String(tag) + "  (" + juce::String(count) + ")", 28, 0, width - 32, height,
                   juce::Justification::centredLeft);
      }

      void listBoxItemClicked(int row, const juce::MouseEvent&) override {
        if (row < 0 || row >= getNumRows())
          return;
        std::string key = lower(browser_.tags_[row].first);
        if (!browser_.selected_tags_.erase(key))
          browser_.selected_tags_.insert(key);
        browser_.tag_list_.repaint();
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
        if (selected) {
          g.setColour(colours::kHeader);
          g.fillRect(0, 0, width, height);
        }
        bool current = preset.file == browser_.context_.current_preset;
        int name_width = width * 36 / 100;
        int tags_width = width * 30 / 100;
        int author_width = width * 14 / 100;
        g.setFont(juce::Font(juce::FontOptions(14.0f, current ? juce::Font::bold : juce::Font::plain)));
        g.setColour(current ? colours::kAccent : colours::kText);
        g.drawText(preset.name, 10, 0, name_width - 14, height, juce::Justification::centredLeft, true);
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        g.setColour(colours::kModulation.withAlpha(0.85f));
        g.drawText(joinTags(preset.tags), name_width, 0, tags_width - 8, height, juce::Justification::centredLeft,
                   true);
        g.setColour(colours::kDimText);
        g.drawText(preset.author, name_width + tags_width, 0, author_width - 8, height,
                   juce::Justification::centredLeft, true);
        g.drawText(preset.folder, name_width + tags_width + author_width, 0,
                   width - name_width - tags_width - author_width - 8, height, juce::Justification::centredLeft, true);
      }

      void selectedRowsChanged(int row) override {
        if (!browser_.selecting_ && row >= 0)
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
    tag_model_ = std::make_unique<TagModel>(*this);
    preset_model_ = std::make_unique<PresetModel>(*this);
    folder_list_.setModel(folder_model_.get());
    tag_list_.setModel(tag_model_.get());
    preset_list_.setModel(preset_model_.get());
    auto header = std::make_unique<PresetHeader>();
    header->setSize(100, 22);
    preset_list_.setHeaderComponent(std::move(header));
    for (auto* list : { &folder_list_, &tag_list_, &preset_list_ }) {
      styleList(*list);
      addAndMakeVisible(*list);
    }

    styleEditor(search_);
    search_.setTextToShowWhenEmpty("Search name, author, tags, comments", colours::kDimText);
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
      if (context_.check(context_.editor().reset())) {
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
    import_.setTooltip("Convert presets you have for the upstream synth (.vital files) into Modulith patches, "
                       "in the library's Imported folder. Your original files are not changed.");
    import_.onClick = [this] { importVital(); };
    for (auto* button : { &init_, &rescan_, &new_folder_, &reveal_, &import_, &close_ })
      addAndMakeVisible(*button);
    count_.setColour(juce::Label::textColourId, colours::kDimText);
    count_.setFont(juce::Font(juce::FontOptions(12.0f)));
    addAndMakeVisible(count_);

    info_title_.setText("THIS PATCH", juce::dontSendNotification);
    info_title_.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    info_title_.setColour(juce::Label::textColourId, colours::kAccent);
    addAndMakeVisible(info_title_);
    for (auto* label : { &name_label_, &author_label_, &tags_label_, &comments_label_ }) {
      label->setColour(juce::Label::textColourId, colours::kDimText);
      label->setFont(juce::Font(juce::FontOptions(12.0f)));
      addAndMakeVisible(*label);
    }
    for (auto* editor : { &name_, &author_, &tags_edit_, &comments_ }) {
      styleEditor(*editor);
      editor->onFocusLost = [this] { writeInfo(); };
      editor->onReturnKey = [this] { writeInfo(); };
      addAndMakeVisible(*editor);
    }
    tags_edit_.setTextToShowWhenEmpty("bass, dark, mono", colours::kDimText);
    comments_.setMultiLine(true, true);
    comments_.setReturnKeyStartsNewLine(true);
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

  void PresetBrowser::importVital() {
    if (importing_)
      return;
    juce::File start = patch::defaultVitalFolder();
    chooser_ = std::make_unique<juce::FileChooser>("Choose a folder of .vital presets to convert",
                                                   start.isDirectory() ? start : juce::File());
    juce::Component::SafePointer<PresetBrowser> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe](const juce::FileChooser& chooser) {
                            juce::File folder = chooser.getResult();
                            if (safe == nullptr || !folder.isDirectory())
                              return;
                            juce::File imported = safe->context_.library().root().getChildFile("Imported");
                            if (imported.findChildFiles(juce::File::findFiles, true, "*.modulith").isEmpty()) {
                              safe->startImport(folder, false);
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
                            juce::AlertWindow::showAsync(options, [safe, folder](int result) {
                              if (safe != nullptr && result > 0)
                                safe->startImport(folder, result == 2);
                            });
                          });
  }

  void PresetBrowser::startImport(const juce::File& source, bool replace_all) {
    if (importing_.exchange(true))
      return;
    if (importer_.joinable())
      importer_.join();
    juce::File destination = context_.library().root().getChildFile("Imported");
    import_.setEnabled(false);
    count_.setText("Converting presets...", juce::dontSendNotification);
    juce::Component::SafePointer<PresetBrowser> safe(this);
    std::shared_ptr<std::atomic<bool>> alive = alive_;
    importer_ = std::thread([safe, alive, source, destination, replace_all] {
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
          patch::importVitalFolder(source, destination, progress, replace_all));
      if (!alive->load())
        return;
      juce::MessageManager::callAsync([safe, summary] {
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
        safe->folder_ = "Imported";
        safe->refresh();
      });
    });
  }

  void PresetBrowser::refresh() {
    refreshInfo();
    if (scanning_.exchange(true)) {
      rescan_pending_ = true;
      return;
    }
    if (scanner_.joinable())
      scanner_.join();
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

    folder_list_.updateContent();
    tag_list_.updateContent();
    selecting_ = true;
    auto folder = std::find(folders_.begin(), folders_.end(), folder_);
    folder_list_.selectRow(static_cast<int>(folder - folders_.begin()), true, true);
    selecting_ = false;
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
    filter.folder = folder_;
    shown_ = patch::PresetLibrary::filter(presets_, filter);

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
    juce::String count = juce::String(shown_.size()) + " of " + juce::String(presets_.size()) + " presets";
    if (presets_.empty())
      count = "No presets yet in " + context_.library().root().getFullPathName();
    count_.setText(count, juce::dontSendNotification);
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

  std::string PresetBrowser::selectedFolder() const {
    return folder_;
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
    g.fillAll(colours::kBackground);
    g.setColour(colours::kColumn);
    g.fillRect(getLocalBounds().removeFromRight(280));
  }

  void PresetBrowser::resized() {
    auto bounds = getLocalBounds();
    auto info = bounds.removeFromRight(280).reduced(12, 10);
    bounds = bounds.reduced(10);

    auto top = bounds.removeFromTop(30);
    close_.setBounds(top.removeFromRight(70).reduced(2, 0));
    reveal_.setBounds(top.removeFromRight(100).reduced(2, 0));
    import_.setBounds(top.removeFromRight(120).reduced(2, 0));
    new_folder_.setBounds(top.removeFromRight(96).reduced(2, 0));
    rescan_.setBounds(top.removeFromRight(76).reduced(2, 0));
    init_.setBounds(top.removeFromRight(92).reduced(2, 0));
    top.removeFromRight(8);
    search_.setBounds(top.removeFromLeft(std::min(top.getWidth(), 420)));
    count_.setBounds(top.reduced(8, 0));
    bounds.removeFromTop(8);

    auto side = bounds.removeFromLeft(210);
    bounds.removeFromLeft(8);
    folder_list_.setBounds(side.removeFromTop(side.getHeight() / 2));
    side.removeFromTop(8);
    tag_list_.setBounds(side);
    preset_list_.setBounds(bounds);

    info_title_.setBounds(info.removeFromTop(24));
    auto field = [&](juce::Label& label, juce::Component& editor, int height) {
      label.setBounds(info.removeFromTop(18));
      editor.setBounds(info.removeFromTop(height));
      info.removeFromTop(8);
    };
    field(name_label_, name_, 28);
    field(author_label_, author_, 28);
    field(tags_label_, tags_edit_, 28);
    auto buttons = info.removeFromBottom(30);
    save_.setBounds(buttons.removeFromLeft(buttons.getWidth() / 2).reduced(2, 0));
    save_as_.setBounds(buttons.reduced(2, 0));
    info.removeFromBottom(8);
    comments_label_.setBounds(info.removeFromTop(18));
    comments_.setBounds(info);
  }
} // namespace modulith::ui2
