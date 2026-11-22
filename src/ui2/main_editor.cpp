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

#include "main_editor.h"

#include "tuning.h"

namespace modulith::ui2 {
  namespace {
    constexpr int kTopBarHeight = 44;

    const std::vector<std::pair<std::string, juce::String>> kSourceTypes = { { "gen.wavetable", "Wavetable" },
                                                                             { "gen.sampler", "Sampler" } };
    const std::vector<std::pair<std::string, juce::String>> kInsertTypes = {
      { "filter.analog", "Analog Filter" },   { "filter.ladder", "Ladder Filter" },
      { "filter.digital", "Digital Filter" }, { "filter.diode", "Diode Filter" },
      { "filter.dirty", "Dirty Filter" },     { "filter.formant", "Formant Filter" },
      { "filter.comb", "Comb Filter" },       { "filter.phaser", "Phaser Filter" },
      { "insert.distortion", "Distortion" },  { "insert.eq", "EQ" },
    };
    const std::vector<std::pair<std::string, juce::String>> kEffectTypes = {
      { "fx.reverb", "Reverb" },
      { "fx.delay", "Delay" },
      { "fx.chorus", "Chorus" },
      { "fx.flanger", "Flanger" },
      { "fx.phaser", "Phaser" },
      { "fx.distortion", "Distortion" },
      { "fx.compressor", "Compressor" },
      { "fx.eq", "EQ" },
      { "fx.filter.analog", "Analog Filter" },
      { "fx.filter.ladder", "Ladder Filter" },
      { "fx.filter.digital", "Digital Filter" },
      { "fx.filter.comb", "Comb Filter" },
      { "fx.filter.formant", "Formant Filter" },
    };
    const std::vector<std::pair<std::string, juce::String>> kModulatorTypes = {
      { "mod.envelope", "Envelope" },           { "mod.lfo", "LFO" },
      { "mod.lfo.global", "Global LFO" },       { "mod.random", "Random" },
      { "mod.random.global", "Global Random" },
    };
  } // namespace

  // ---------------------------------------------------------------- stacks

  // A vertical stack laid out to a width: full-width panels, rows of panels side by side,
  // and fixed-height rows (headers, buttons).
  class MainEditor::Column : public juce::Component {
    public:
      Column() = default;

      ModulePanel& addPanel(std::unique_ptr<ModulePanel> panel) {
        ModulePanel& result = *panel;
        addAndMakeVisible(*panel);
        items_.push_back({ { panel.get() }, 0 });
        panels_.push_back(std::move(panel));
        return result;
      }

      // Panels side by side, `per_row` to a row.
      void addPanelRow(std::vector<std::unique_ptr<ModulePanel>> panels, int per_row) {
        Item item;
        item.per_row = per_row;
        for (auto& panel : panels) {
          addAndMakeVisible(*panel);
          item.row.push_back(panel.get());
          panels_.push_back(std::move(panel));
        }
        if (!item.row.empty())
          items_.push_back(item);
      }

      template <typename T>
      T& addFixed(std::unique_ptr<T> component, int height) {
        T& result = *component;
        addAndMakeVisible(*component);
        items_.push_back({ { component.get() }, height });
        owned_.push_back(std::move(component));
        return result;
      }

      juce::TextButton& addButton(const juce::String& text) {
        auto button = std::make_unique<juce::TextButton>(text);
        return addFixed(std::move(button), 28);
      }

      int layout(int width) {
        constexpr int kPad = 3; // the reference skin's padding
        int y = 0;
        fillers_.clear();
        for (Item& item : items_) {
          if (item.fixed > 0) {
            item.row[0]->setBounds(0, y, width, item.fixed);
            y += item.fixed + kPad;
            continue;
          }
          int per_row = std::max(1, item.per_row > 0 ? item.per_row : 1);
          int cell = (width - (per_row - 1) * kPad) / per_row;
          for (size_t start = 0; start < item.row.size(); start += per_row) {
            int row_height = 0;
            for (size_t i = start; i < std::min(item.row.size(), start + per_row); ++i) {
              auto* panel = static_cast<ModulePanel*>(item.row[i]);
              int height = panel->preferredHeight(per_row == 1 ? width : cell);
              int x = static_cast<int>(i - start) * (cell + kPad);
              panel->setBounds(x, y, per_row == 1 ? width : cell, height);
              row_height = std::max(row_height, height);
            }
            // An unfilled cell in the row is plain body, not a hole.
            size_t in_row = std::min(item.row.size() - start, static_cast<size_t>(per_row));
            if (per_row > 1 && in_row < static_cast<size_t>(per_row)) {
              int x = static_cast<int>(in_row) * (cell + kPad);
              fillers_.push_back({ x, y, width - x, row_height });
            }
            y += row_height + kPad;
          }
        }
        return y;
      }

      void paint(juce::Graphics& g) override {
        g.setColour(skin::kBody);
        for (const auto& filler : fillers_)
          g.fillRect(filler);
      }

      void refresh() {
        for (auto& panel : panels_)
          panel->refresh();
      }

      void updateMeters() {
        for (auto& panel : panels_)
          panel->updateMeter();
      }

    private:
      struct Item {
          std::vector<juce::Component*> row;
          int fixed = 0;
          int per_row = 1;
      };
      std::vector<Item> items_;
      std::vector<juce::Rectangle<int>> fillers_;
      std::vector<std::unique_ptr<ModulePanel>> panels_;
      std::vector<std::unique_ptr<juce::Component>> owned_;
  };

  namespace {
    // A flat text button (section headers, tabs' "+").
    class FlatButton : public juce::TextButton {
      public:
        explicit FlatButton(const juce::String& text) : juce::TextButton(text) { }
        void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
          auto bounds = getLocalBounds().toFloat();
          if (highlighted || down) {
            g.setColour(colours::kInset);
            g.fillRoundedRectangle(bounds, 3.0f);
          }
          g.setColour(!isEnabled() ? colours::kDisabled : highlighted ? colours::kBrightText : colours::kText);
          if (getButtonText() == "<" || getButtonText() == ">") {
            skin::drawChevron(g, bounds, getButtonText() == ">",
                              highlighted ? colours::kBrightText : colours::kText);
            return;
          }
          g.setFont(fonts::label(juce::jlimit(10.0f, 13.0f, bounds.getHeight() * 0.5f)));
          g.drawFittedText(getButtonText().toUpperCase(), getLocalBounds(), juce::Justification::centred, 1, 0.7f);
        }
    };

    // A chain's header: name and where it goes, then its buttons and output fader.
    class ChainHeader : public juce::Component {
      public:
        ChainHeader(juce::String name, juce::String route) : name_(std::move(name)), route_(std::move(route)) { }
        void paint(juce::Graphics& g) override {
          auto bounds = getLocalBounds().toFloat();
          g.setColour(skin::kBody);
          g.fillRect(bounds);
          auto text = bounds.reduced(10.0f, 0.0f).withWidth(text_width_);
          g.setColour(accent);
          g.setFont(fonts::light(16.0f));
          g.drawFittedText(name_.toUpperCase(), text.removeFromTop(bounds.getHeight() * 0.55f).toNearestInt(),
                           juce::Justification::bottomLeft, 1, 0.8f);
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(12.0f));
          g.drawFittedText(route_, text.toNearestInt(), juce::Justification::topLeft, 1, 0.8f);
        }
        void resized() override {
          auto bounds = getLocalBounds().reduced(4, 2);
          text_width_ = std::min(200.0f, bounds.getWidth() * 0.3f);
          bounds.removeFromLeft(static_cast<int>(text_width_) + 10);
          if (fader)
            fader->setBounds(bounds.removeFromRight(std::min(bounds.getWidth() / 2, fader->preferredWidth(bounds.getHeight()))));
          int each = std::min(100, bounds.getWidth() / std::max<int>(1, static_cast<int>(buttons.size())));
          for (juce::Button* button : buttons)
            button->setBounds(bounds.removeFromLeft(each).reduced(2, 10));
        }
        std::vector<juce::Button*> buttons;
        ModulePanel* fader = nullptr;
        juce::Colour accent = colours::kAccent;

      private:
        juce::String name_;
        juce::String route_;
        float text_width_ = 200.0f;
    };

    // Effect lane tabs: one per lane, then MASTER, then "+".
    class LaneTabs : public juce::Component {
      public:
        std::vector<std::pair<std::string, juce::String>> tabs; // id, name
        std::string selected;
        std::function<void(const std::string&)> onSelect;
        std::function<void(const std::string&)> onMenu;
        std::function<void()> onAdd;
        bool can_add = true;

        void paint(juce::Graphics& g) override {
          auto bounds = getLocalBounds().toFloat();
          g.setColour(skin::kBody);
          g.fillRect(bounds);
          g.setColour(juce::Colour(0xff19191b));
          g.fillRect(bounds.removeFromBottom(1.0f));
          for (size_t i = 0; i < tabs.size(); ++i) {
            auto tab = tabArea(static_cast<int>(i));
            bool on = tabs[i].first == selected;
            g.setColour(on ? juce::Colour(skin::kModulationSelected).overlaidWith(juce::Colours::transparentBlack) : skin::kBody);
            if (on)
              g.fillRect(tab);
            g.setColour(on ? colours::kEffect : colours::kDimText);
            g.setFont(fonts::label(13.0f));
            g.drawFittedText(tabs[i].second.toUpperCase(), tab.toNearestInt(), juce::Justification::centred, 1, 0.7f);
            if (on) {
              g.setColour(colours::kEffect);
              g.fillRect(tab.removeFromBottom(2.0f).reduced(6.0f, 0.0f));
            }
          }
          auto add = addArea();
          g.setColour(can_add ? colours::kText : colours::kDisabled);
          g.setFont(fonts::light(20.0f));
          g.drawText("+", add, juce::Justification::centred);
        }

        void mouseDown(const juce::MouseEvent& event) override {
          for (size_t i = 0; i < tabs.size(); ++i) {
            if (tabArea(static_cast<int>(i)).contains(event.position)) {
              if (event.mods.isPopupMenu()) {
                if (onMenu)
                  onMenu(tabs[i].first);
              } else if (onSelect)
                onSelect(tabs[i].first);
              return;
            }
          }
          if (addArea().contains(event.position) && can_add && onAdd)
            onAdd();
        }

      private:
        float tabWidth() const {
          float available = getWidth() - 40.0f;
          return std::min(130.0f, available / std::max<size_t>(1, tabs.size()));
        }
        juce::Rectangle<float> tabArea(int index) const {
          return { 4.0f + index * tabWidth(), 2.0f, tabWidth() - 4.0f, getHeight() - 2.0f };
        }
        juce::Rectangle<float> addArea() const {
          return { 4.0f + tabs.size() * tabWidth(), 2.0f, 32.0f, getHeight() - 2.0f };
        }
    };

    // The bar along the top of the modulator strip: drag it to resize the strip.
    class StripResizer : public juce::Component {
      public:
        std::function<void(int delta)> onDrag;
        StripResizer() { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); }
        void paint(juce::Graphics& g) override {
          g.fillAll(juce::Colour(0xff19191b));
          g.setColour(colours::kGrid);
          auto grip = getLocalBounds().toFloat().withSizeKeepingCentre(40.0f, 2.0f);
          g.fillRoundedRectangle(grip, 1.0f);
        }
        void mouseDown(const juce::MouseEvent& event) override { last_y_ = event.getScreenY(); }
        void mouseDrag(const juce::MouseEvent& event) override {
          int delta = last_y_ - event.getScreenY();
          last_y_ = event.getScreenY();
          if (onDrag && delta != 0)
            onDrag(delta);
        }

      private:
        int last_y_ = 0;
    };
  } // namespace

  // ---------------------------------------------------------------- top bar

  class MainEditor::TopBar : public juce::Component {
    public:
      explicit TopBar(UiContext& context) : context_(context) {
        title_.setText("MODULITH", juce::dontSendNotification);
        title_.setFont(fonts::light(19.0f));
        title_.setColour(juce::Label::textColourId, colours::kAccent);
        addAndMakeVisible(title_);
        name_.setFont(fonts::light(21.0f));
        name_.setJustificationType(juce::Justification::centred);
        name_.setEditable(false, true);
        name_.onTextChange = [this] {
          const patch::Patch& patch = context_.patch();
          context_.check(
              context_.editor().setInfo(name_.getText().toStdString(), patch.author, patch.comments, patch.tags));
        };
        addAndMakeVisible(name_);
        status_.setFont(fonts::label(11.0f));
        status_.setJustificationType(juce::Justification::centred);
        status_.setColour(juce::Label::textColourId, colours::kModulation);
        addAndMakeVisible(status_);
        meter_.setFont(juce::Font(juce::FontOptions(12.0f)));
        meter_.setColour(juce::Label::textColourId, colours::kDimText);
        meter_.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(meter_);

        browse_.setTooltip("Preset browser: folders, tags and search");
        browse_.onClick = [this] {
          if (onBrowse)
            onBrowse();
        };
        for (auto* button : { &browse_, &init_, &load_, &save_, &undo_, &redo_, &voice_, &previous_, &next_ })
          addAndMakeVisible(*button);
        previous_.setTooltip("Previous preset in the folder");
        next_.setTooltip("Next preset in the folder");
        previous_.onClick = [this] { stepPreset(-1); };
        next_.onClick = [this] { stepPreset(1); };
        init_.onClick = [this] { context_.check(context_.editor().reset()); };
        undo_.onClick = [this] { context_.editor().undo(); };
        redo_.onClick = [this] { context_.editor().redo(); };
        load_.onClick = [this] { loadPatch(); };
        save_.onClick = [this] { savePatch(); };
        voice_.onClick = [this] { showVoicePanel(); };

        polyphony_.setSliderStyle(juce::Slider::IncDecButtons);
        polyphony_.setRange(1, kMaxActivePolyphony, 1);
        polyphony_.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 36, 24);
        polyphony_.setTooltip("Polyphony");
        polyphony_.onValueChange = [this] {
          patch::VoiceSettings voice = context_.patch().voice;
          if (voice.polyphony == static_cast<int>(polyphony_.getValue()))
            return;
          voice.polyphony = static_cast<int>(polyphony_.getValue());
          context_.check(context_.editor().setVoice(voice));
        };
        addAndMakeVisible(polyphony_);

        for (int oversample : { 1, 2, 4, 8 })
          oversampling_.addItem(juce::String(oversample) + "x", oversample);
        oversampling_.setTooltip("Oversampling");
        oversampling_.onChange = [this] {
          int value = oversampling_.getSelectedId();
          if (value > 0 && value != context_.patch().voice.oversampling)
            context_.setOversampling(value);
        };
        addAndMakeVisible(oversampling_);

        legato_.setButtonText("Legato");
        legato_.onClick = [this] {
          patch::VoiceSettings voice = context_.patch().voice;
          voice.legato = legato_.getToggleState();
          context_.check(context_.editor().setVoice(voice));
        };
        addAndMakeVisible(legato_);

        mpe_.setButtonText("MPE");
        mpe_.setTooltip("MIDI Polyphonic Expression: channel 1 is the master, 2-16 carry one note each");
        mpe_.onClick = [this] {
          patch::VoiceSettings voice = context_.patch().voice;
          voice.mpe = mpe_.getToggleState();
          context_.check(context_.editor().setVoice(voice));
        };
        addAndMakeVisible(mpe_);

        tuning_.setTooltip("Microtuning: load a Scala (.scl), keyboard map (.kbm) or .tun file");
        tuning_.onClick = [this] { showTuningMenu(); };
        addAndMakeVisible(tuning_);
        refresh();
      }

      void setStatus(const juce::String& text) { status_.setText(text, juce::dontSendNotification); }
      std::function<void()> onBrowse;
      void setBrowsing(bool browsing) { browse_.setToggleState(browsing, juce::dontSendNotification); }

      void updateMeter() {
        graph::GraphEngine& engine = context_.host().engine();
        meter_.setText("CPU " + juce::String(engine.cpuLoad() * 100.0f, 1) + "%   Voices " +
                           juce::String(engine.numActiveVoices()),
                       juce::dontSendNotification);
      }

      void refresh() {
        const patch::Patch& patch = context_.patch();
        name_.setText(patch.name, juce::dontSendNotification);
        polyphony_.setValue(patch.voice.polyphony, juce::dontSendNotification);
        oversampling_.setSelectedId(patch.voice.oversampling, juce::dontSendNotification);
        legato_.setToggleState(patch.voice.legato, juce::dontSendNotification);
        mpe_.setToggleState(patch.voice.mpe, juce::dontSendNotification);
        tuning_.setButtonText(tuningName().isEmpty() ? juce::String("12-TET") : tuningName());
        undo_.setEnabled(context_.editor().canUndo());
        redo_.setEnabled(context_.editor().canRedo());
      }

      void resized() override {
        // Left: wordmark and file buttons. Centre: the preset name between < and >.
        // Right: voice settings and the meter. The status line sits under the name.
        auto bounds = getLocalBounds().reduced(8, 6);
        title_.setBounds(bounds.removeFromLeft(108));
        for (auto* button : { &browse_, &init_, &load_, &save_, &undo_, &redo_ })
          button->setBounds(bounds.removeFromLeft(54).reduced(1, 4));
        meter_.setBounds(bounds.removeFromRight(128));
        oversampling_.setBounds(bounds.removeFromRight(64).reduced(2, 4));
        polyphony_.setBounds(bounds.removeFromRight(100).reduced(0, 4));
        tuning_.setBounds(bounds.removeFromRight(84).reduced(2, 4));
        mpe_.setBounds(bounds.removeFromRight(56));
        legato_.setBounds(bounds.removeFromRight(70));
        voice_.setBounds(bounds.removeFromRight(56).reduced(1, 4));
        auto centre = bounds.reduced(8, 0);
        auto name_row = centre.removeFromTop(centre.getHeight() * 2 / 3);
        previous_.setBounds(name_row.removeFromLeft(24).reduced(0, 4));
        next_.setBounds(name_row.removeFromRight(24).reduced(0, 4));
        name_.setBounds(name_row);
        status_.setBounds(centre);
      }

      void paint(juce::Graphics& g) override {
        g.setColour(skin::kBody);
        g.fillRect(getLocalBounds());
      }

    private:
      // Steps through the browser's list (or the whole library, sorted), loading each.
      void stepPreset(int direction) {
        std::vector<juce::File> files = context_.preset_order;
        if (files.empty()) {
          for (const patch::PresetInfo& preset : context_.library().scan())
            files.push_back(preset.file);
        }
        if (files.empty()) {
          setStatus("No presets in " + context_.library().root().getFullPathName());
          return;
        }
        int count = static_cast<int>(files.size());
        auto found = std::find(files.begin(), files.end(), context_.current_preset);
        int index = found == files.end() ? (direction > 0 ? 0 : count - 1)
                                         : (static_cast<int>(found - files.begin()) + direction + count) % count;
        context_.loadPreset(files[index]);
      }

      void loadPatch() {
        juce::File root = context_.library().root();
        root.createDirectory();
        chooser_ = std::make_unique<juce::FileChooser>("Load a patch", root, "*.modulith");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& chooser) {
                                juce::File file = chooser.getResult();
                                if (file != juce::File())
                                  context_.loadPreset(file);
                              });
      }

      void savePatch() {
        juce::File root = context_.library().root();
        root.createDirectory();
        juce::File initial = context_.current_preset.existsAsFile()
            ? context_.current_preset
            : root.getChildFile(juce::File::createLegalFileName(context_.patch().name) + ".modulith");
        chooser_ = std::make_unique<juce::FileChooser>("Save the patch", initial, "*.modulith");
        chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                  juce::FileBrowserComponent::warnAboutOverwriting,
                              [this](const juce::FileChooser& chooser) {
                                juce::File file = chooser.getResult();
                                if (file != juce::File())
                                  context_.savePreset(file.withFileExtension(".modulith"));
                              });
      }

      juce::String tuningName() const {
        const json& tuning = context_.patch().voice.tuning;
        if (tuning.is_null())
          return {};
        Tuning table;
        try {
          table.jsonToState(tuning);
        } catch (const std::exception&) {
          return {};
        }
        return table.isDefault() ? juce::String() : juce::String(table.getName());
      }

      void setTuning(json state) {
        patch::VoiceSettings voice = context_.patch().voice;
        voice.tuning = std::move(state);
        context_.check(context_.editor().setVoice(voice));
      }

      void showTuningMenu() {
        juce::PopupMenu menu;
        juce::String name = tuningName();
        menu.addSectionHeader(name.isEmpty() ? juce::String("12-TET (default)") : name);
        menu.addItem("Load Tuning File...", [this] {
          chooser_ = std::make_unique<juce::FileChooser>("Load a tuning file", juce::File(),
                                                         Tuning::allFileExtensions());
          chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                [this](const juce::FileChooser& chooser) {
                                  juce::File file = chooser.getResult();
                                  if (file == juce::File())
                                    return;
                                  // A keyboard map applies to the current scale.
                                  Tuning tuning;
                                  const json& current = context_.patch().voice.tuning;
                                  if (file.hasFileExtension("kbm") && !current.is_null())
                                    tuning.jsonToState(current);
                                  tuning.loadFile(file);
                                  if (tuning.isDefault())
                                    setStatus("Not a tuning file: " + file.getFileName());
                                  else
                                    setTuning(tuning.stateToJson());
                                });
        });
        menu.addItem("Default (12-TET)", !name.isEmpty(), false, [this] { setTuning(json()); });
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tuning_));
      }

      void showVoicePanel() {
        auto panel = std::make_unique<ModulePanel>(context_, context_.patch().voice.pitch, PanelRole::kVoice);
        panel->setSize(330, panel->preferredHeight(330));
        if (context_.callOut)
          context_.callOut(std::move(panel), voice_);
      }

      UiContext& context_;
      juce::Label title_;
      juce::Label name_;
      juce::Label status_;
      juce::Label meter_;
      FlatButton browse_{ "Browse" };
      FlatButton init_{ "Init" };
      FlatButton load_{ "Load" };
      FlatButton save_{ "Save" };
      FlatButton undo_{ "Undo" };
      FlatButton redo_{ "Redo" };
      FlatButton voice_{ "Voice" };
      FlatButton previous_{ "<" };
      FlatButton next_{ ">" };
      juce::ToggleButton legato_;
      juce::ToggleButton mpe_;
      FlatButton tuning_{ "12-TET" };
      juce::Slider polyphony_;
      juce::ComboBox oversampling_;
      std::unique_ptr<juce::FileChooser> chooser_;
  };

  // ---------------------------------------------------------------- editor

  MainEditor::MainEditor(UiContext& context) : context_(context) {
    setLookAndFeel(&look_);
    top_bar_ = std::make_unique<TopBar>(context);
    top_bar_->onBrowse = [this] { showBrowser(browser_ == nullptr || !browser_->isVisible()); };
    addAndMakeVisible(*top_bar_);
    main_view_.setViewedComponent(&canvas_, false);
    main_view_.setScrollBarsShown(true, false);
    addAndMakeVisible(main_view_);
    effects_view_.setViewedComponent(&effects_canvas_, false);
    effects_view_.setScrollBarsShown(true, false);
    addAndMakeVisible(effects_view_);
    for (juce::Viewport* view : { &main_view_, &effects_view_, &modulator_view_ })
      view->setScrollBarThickness(6);
    strip_resizer_ = std::make_unique<StripResizer>();
    static_cast<StripResizer*>(strip_resizer_.get())->onDrag = [this](int delta) {
      modulator_height_ += delta;
      resized();
    };
    addAndMakeVisible(*strip_resizer_);
    modulator_view_.setViewedComponent(&modulator_canvas_, false);
    modulator_view_.setScrollBarsShown(false, true);
    addAndMakeVisible(modulator_view_);

    context_.report = [this](const std::string& message) { top_bar_->setStatus(message); };
    context_.openWavetableEditor = [this](const std::string& id) {
      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainEditor>(this), id] {
        if (safe != nullptr)
          safe->showWavetableEditor(id);
      });
    };
    context_.callOut = [](std::unique_ptr<juce::Component> content, juce::Component& anchor) {
      juce::CallOutBox::launchAsynchronously(std::move(content), anchor.getScreenBounds(), nullptr);
    };

    setWantsKeyboardFocus(true);
    context_.host().engine().setMetering(true);
    setSize(kDefaultWidth, kDefaultHeight);
    rebuild();
    startTimerHz(30);
  }

  void MainEditor::showBrowser(bool show) {
    if (show && wavetable_editor_)
      showWavetableEditor("");
    if (show) {
      if (!browser_) {
        browser_ = std::make_unique<PresetBrowser>(context_);
        browser_->onClose = [this] { showBrowser(false); };
        addChildComponent(*browser_);
      } else {
        browser_->refresh();
      }
      browser_->setVisible(true);
      resized();
      browser_->grabKeyboardFocus();
    } else if (browser_) {
      browser_->setVisible(false);
      grabKeyboardFocus();
    }
    top_bar_->setBrowsing(show);
  }

  void MainEditor::showWavetableEditor(const std::string& oscillator_id) {
    wavetable_editor_ = nullptr;
    if (oscillator_id.empty()) {
      grabKeyboardFocus();
      return;
    }
    if (browser_ && browser_->isVisible())
      showBrowser(false);
    wavetable_editor_ = std::make_unique<WavetableEditor>(context_, oscillator_id);
    wavetable_editor_->onClose = [this] {
      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainEditor>(this)] {
        if (safe != nullptr)
          safe->showWavetableEditor("");
      });
    };
    addAndMakeVisible(*wavetable_editor_);
    resized();
    wavetable_editor_->grabKeyboardFocus();
  }

  MainEditor::~MainEditor() {
    wavetable_editor_ = nullptr;
    context_.openWavetableEditor = nullptr;
    browser_ = nullptr;
    context_.host().engine().setMetering(false);
    context_.report = nullptr;
    context_.callOut = nullptr;
    setLookAndFeel(nullptr);
  }

  std::string MainEditor::structureSignature() const {
    const patch::Patch& patch = context_.patch();
    std::string signature;
    for (const patch::Module* module : patch.allModules()) {
      signature += module->id + ":" + module->type + ":" + module->name + (module->enabled ? "+" : "-") + module->fm_a +
          "," + module->fm_b + ";";
    }
    for (const patch::Chain& chain : patch.chains) {
      signature += chain.id + chain.name + ">";
      for (const std::string& lane : chain.lanes)
        signature += lane + ",";
      signature += "<";
      for (const std::string& input : chain.inputs)
        signature += input + ",";
    }
    for (const patch::Lane& lane : patch.lanes)
      signature += lane.id + lane.name + ">" + lane.output + ";";
    return signature;
  }

  void MainEditor::showAddMenu(juce::Component& anchor, const std::vector<std::pair<std::string, juce::String>>& types,
                               std::function<void(const std::string&)> add) {
    juce::PopupMenu menu;
    for (size_t i = 0; i < types.size(); ++i)
      menu.addItem(static_cast<int>(i) + 1, types[i].second);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor), [types, add](int result) {
      if (result > 0)
        add(types[result - 1].first);
    });
  }

  void MainEditor::rebuild() {
    columns_.clear();
    header_owned_.clear();
    header_faders_.clear();
    modulator_panels_.clear();
    macro_panels_.clear();
    macro_group_ = nullptr;
    macro_group_owned_ = nullptr;
    lane_tabs_ = nullptr;
    const patch::Patch& patch = context_.patch();

    // ---- Generators (left) ----
    auto generators = std::make_unique<Column>();
    for (const patch::Chain& chain : patch.chains) {
      juce::String lanes;
      for (const std::string& lane_id : chain.lanes) {
        const patch::Lane* lane = patch.findLane(lane_id);
        lanes += (lanes.isEmpty() ? "" : ", ") + juce::String(lane ? lane->name : std::string("Master"));
      }
      juce::String route = "TO " + (lanes.isEmpty() ? juce::String("NOTHING") : lanes.toUpperCase());
      for (const std::string& input : chain.inputs) {
        if (const patch::Chain* other = patch.findChain(input))
          route += "  +" + juce::String(other->name).toUpperCase();
      }
      std::string chain_id = chain.id;
      auto header = std::make_unique<ChainHeader>(chain.name, route);
      auto* header_raw = header.get();
      auto add_source = std::make_unique<FlatButton>("+ Source");
      auto add_insert = std::make_unique<FlatButton>("+ Insert");
      auto options = std::make_unique<FlatButton>("Options");
      auto* add_source_raw = add_source.get();
      auto* add_insert_raw = add_insert.get();
      auto* options_raw = options.get();
      add_source->onClick = [this, chain_id, add_source_raw] {
        showAddMenu(*add_source_raw, kSourceTypes, [this, chain_id](const std::string& type) {
          context_.check(!context_.editor().addSource(chain_id, type).empty());
        });
      };
      add_insert->onClick = [this, chain_id, add_insert_raw] {
        showAddMenu(*add_insert_raw, kInsertTypes, [this, chain_id](const std::string& type) {
          context_.check(!context_.editor().addInsert(chain_id, type).empty());
        });
      };
      options->onClick = [this, chain_id, options_raw] {
        juce::PopupMenu menu;
        const patch::Patch& current = context_.patch();
        const patch::Chain* target = current.findChain(chain_id);
        if (!target)
          return;
        auto sendsTo = [target](const std::string& id) {
          return std::find(target->lanes.begin(), target->lanes.end(), id) != target->lanes.end();
        };
        juce::PopupMenu outputs;
        outputs.addItem(1, "Master", true, sendsTo(patch::kMasterId));
        for (size_t i = 0; i < current.lanes.size(); ++i)
          outputs.addItem(10 + static_cast<int>(i), current.lanes[i].name, true, sendsTo(current.lanes[i].id));
        menu.addSubMenu("Send To", outputs);
        juce::PopupMenu inputs;
        for (size_t i = 0; i < current.chains.size(); ++i) {
          const patch::Chain& other = current.chains[i];
          if (other.id == chain_id)
            continue;
          bool taken = std::find(target->inputs.begin(), target->inputs.end(), other.id) != target->inputs.end();
          inputs.addItem(100 + static_cast<int>(i), other.name, true, taken);
        }
        menu.addSubMenu("Input From", inputs, inputs.getNumItems() > 0);
        menu.addItem(2, "Remove Generator");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(options_raw), [this, chain_id](int result) {
          const patch::Patch& now = context_.patch();
          const patch::Chain* chain = now.findChain(chain_id);
          if (!chain || result == 0)
            return;
          if (result == 2) {
            context_.check(context_.editor().removeChain(chain_id));
            return;
          }
          if (result >= 100) {
            size_t index = static_cast<size_t>(result - 100);
            if (index >= now.chains.size())
              return;
            std::vector<std::string> inputs = chain->inputs;
            auto found = std::find(inputs.begin(), inputs.end(), now.chains[index].id);
            if (found == inputs.end())
              inputs.push_back(now.chains[index].id);
            else
              inputs.erase(found);
            context_.check(context_.editor().setChainInputs(chain_id, inputs));
            return;
          }
          std::string lane = result == 1 ? std::string(patch::kMasterId) : now.lanes[result - 10].id;
          std::vector<std::string> lanes = chain->lanes;
          auto found = std::find(lanes.begin(), lanes.end(), lane);
          if (found == lanes.end())
            lanes.push_back(lane);
          else
            lanes.erase(found);
          context_.check(context_.editor().setChainLanes(chain_id, lanes));
        });
      };
      auto fader = std::make_unique<ModulePanel>(context_, chain.output, PanelRole::kFader);
      header_raw->fader = fader.get();
      header_raw->addAndMakeVisible(*fader);
      for (juce::Button* button : { static_cast<juce::Button*>(add_source.get()), static_cast<juce::Button*>(add_insert.get()),
                                    static_cast<juce::Button*>(options.get()) }) {
        header_raw->buttons.push_back(button);
        header_raw->addAndMakeVisible(*button);
      }
      header_owned_.push_back(std::move(add_source));
      header_owned_.push_back(std::move(add_insert));
      header_owned_.push_back(std::move(options));
      header_faders_.push_back(std::move(fader));
      generators->addFixed(std::move(header), 50);

      for (const patch::Module& source : chain.sources)
        generators->addPanel(std::make_unique<ModulePanel>(context_, source, PanelRole::kSource));
      // Filters two to a row, other inserts full width.
      std::vector<std::unique_ptr<ModulePanel>> filters;
      auto flushFilters = [&] {
        if (!filters.empty())
          generators->addPanelRow(std::move(filters), 2);
        filters.clear();
      };
      for (const patch::Module& insert : chain.inserts) {
        auto panel = std::make_unique<ModulePanel>(context_, insert, PanelRole::kInsert);
        if (insert.type.rfind("filter.", 0) == 0)
          filters.push_back(std::move(panel));
        else {
          flushFilters();
          generators->addPanel(std::move(panel));
        }
      }
      flushFilters();
    }
    auto& add_chain = generators->addButton("+ Generator");
    add_chain.onClick = [this, &add_chain] {
      showAddMenu(add_chain, kSourceTypes,
                  [this](const std::string& type) { context_.check(!context_.editor().addChain(type).empty()); });
    };
    canvas_.addAndMakeVisible(*generators);
    columns_.push_back(std::move(generators));

    // ---- Effects (right): one tab per lane, then the master ----
    if (selected_lane_ != patch::kMasterId && !patch.findLane(selected_lane_))
      selected_lane_ = patch.lanes.empty() ? std::string(patch::kMasterId) : patch.lanes[0].id;
    lane_tabs_ = std::make_unique<LaneTabs>();
    auto* tabs = static_cast<LaneTabs*>(lane_tabs_.get());
    for (const patch::Lane& lane : patch.lanes)
      tabs->tabs.push_back({ lane.id, lane.name });
    tabs->tabs.push_back({ patch::kMasterId, "Master" });
    tabs->selected = selected_lane_;
    tabs->can_add = static_cast<int>(patch.lanes.size()) < patch::kMaxLanes;
    tabs->onSelect = [this](const std::string& id) {
      selected_lane_ = id;
      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainEditor>(this)] {
        if (safe)
          safe->rebuild();
      });
    };
    tabs->onAdd = [this] {
      std::string id = context_.editor().addLane();
      if (context_.check(!id.empty()))
        selected_lane_ = id;
    };
    tabs->onMenu = [this](const std::string& id) { showLaneMenu(id); };
    addAndMakeVisible(*lane_tabs_);

    auto effects = std::make_unique<Column>();
    const std::vector<patch::Module>* list = &patch.master.effects;
    const patch::Module* fader = &patch.master.fader;
    if (const patch::Lane* lane = patch.findLane(selected_lane_)) {
      list = &lane->effects;
      fader = &lane->fader;
    }
    std::string lane_id = selected_lane_;
    {
      // Footer first in the stack's order below the effects: name, output, buttons, fader.
      const patch::Lane* lane = patch.findLane(lane_id);
      const patch::Lane* output = lane ? patch.findLane(lane->output) : nullptr;
      juce::String route = lane ? "TO " + juce::String(output ? output->name : std::string("Master")).toUpperCase()
                                : juce::String("TO OUTPUT");
      auto footer = std::make_unique<ChainHeader>(lane ? juce::String(lane->name) : juce::String("Master"), route);
      footer->accent = colours::kEffect;
      auto add_effect = std::make_unique<FlatButton>("+ Effect");
      auto* add_raw = add_effect.get();
      add_effect->onClick = [this, lane_id, add_raw] {
        showAddMenu(*add_raw, kEffectTypes, [this, lane_id](const std::string& type) {
          context_.check(!context_.editor().addEffect(lane_id, type).empty());
        });
      };
      footer->buttons.push_back(add_effect.get());
      footer->addAndMakeVisible(*add_effect);
      header_owned_.push_back(std::move(add_effect));
      if (lane) {
        auto options = std::make_unique<FlatButton>("Options");
        options->onClick = [this, lane_id] { showLaneMenu(lane_id); };
        footer->buttons.push_back(options.get());
        footer->addAndMakeVisible(*options);
        header_owned_.push_back(std::move(options));
      }
      auto fader_panel = std::make_unique<ModulePanel>(context_, *fader, PanelRole::kFader);
      footer->fader = fader_panel.get();
      footer->addAndMakeVisible(*fader_panel);
      header_faders_.push_back(std::move(fader_panel));
      for (const patch::Module& effect : *list)
        effects->addPanel(std::make_unique<ModulePanel>(context_, effect, PanelRole::kEffect));
      effects->addFixed(std::move(footer), 50);
    }
    effects_canvas_.addAndMakeVisible(*effects);
    columns_.push_back(std::move(effects));

    // ---- Modulators (bottom): macros, then modulators, one height ----
    auto group = std::make_unique<juce::Component>();
    macro_group_ = group.get();
    for (const patch::Module& macro : patch.macros) {
      auto panel = std::make_unique<ModulePanel>(context_, macro, PanelRole::kMacro);
      group->addAndMakeVisible(*panel);
      macro_panels_.push_back(std::move(panel));
    }
    modulator_canvas_.addAndMakeVisible(*group);
    macro_group_owned_ = std::move(group);
    for (const patch::Module& modulator : patch.modulators) {
      auto panel = std::make_unique<ModulePanel>(context_, modulator, PanelRole::kModulator);
      modulator_canvas_.addAndMakeVisible(*panel);
      modulator_panels_.push_back(std::move(panel));
    }
    add_modulator_ = std::make_unique<FlatButton>("+ Modulator");
    add_modulator_->onClick = [this] {
      showAddMenu(*add_modulator_, kModulatorTypes,
                  [this](const std::string& type) { context_.check(!context_.editor().addModulator(type).empty()); });
    };
    modulator_canvas_.addAndMakeVisible(*add_modulator_);

    signature_ = structureSignature();
    revision_ = context_.editor().revision();
    top_bar_->refresh();
    resized();
  }

  void MainEditor::showLaneMenu(const std::string& lane_id) {
    const patch::Patch& current = context_.patch();
    const patch::Lane* lane = current.findLane(lane_id);
    if (!lane)
      return;
    juce::PopupMenu outputs;
    outputs.addItem(1, "Master", true, lane->output == patch::kMasterId);
    for (size_t i = 0; i < current.lanes.size(); ++i) {
      if (current.lanes[i].id != lane_id)
        outputs.addItem(10 + static_cast<int>(i), current.lanes[i].name, true, lane->output == current.lanes[i].id);
    }
    juce::PopupMenu menu;
    menu.addSubMenu("Output To", outputs);
    menu.addItem(3, "Rename Lane...");
    menu.addItem(2, "Remove Lane");
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [this, lane_id](int result) {
      if (result == 0)
        return;
      if (result == 2) {
        context_.check(context_.editor().removeLane(lane_id));
        return;
      }
      if (result == 3) {
        const patch::Lane* lane = context_.patch().findLane(lane_id);
        auto* window = new juce::AlertWindow("Rename Lane", "", juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("name", lane ? juce::String(lane->name) : juce::String());
        window->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MainEditor> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, lane_id](int ok) {
                                  juce::String name = window->getTextEditorContents("name").trim();
                                  if (safe && ok == 1 && name.isNotEmpty())
                                    safe->context_.check(safe->context_.editor().rename(lane_id, name.toStdString()));
                                }),
                                true);
        return;
      }
      const patch::Patch& now = context_.patch();
      std::string output = result == 1 ? std::string(patch::kMasterId) : now.lanes[result - 10].id;
      context_.check(context_.editor().setLaneOutput(lane_id, output));
    });
  }

  void MainEditor::layoutCanvas() {
    if (columns_.size() < 2)
      return;
    int generator_width = main_view_.getMaximumVisibleWidth();
    int height = columns_[0]->layout(generator_width);
    columns_[0]->setBounds(0, 0, generator_width, height);
    canvas_.setSize(generator_width, height);
    canvas_.extent = { 0, 0, generator_width, height };

    int effects_width = effects_view_.getMaximumVisibleWidth();
    int effects_height = columns_[1]->layout(effects_width);
    columns_[1]->setBounds(0, 0, effects_width, effects_height);
    effects_canvas_.setSize(effects_width, effects_height);
    effects_canvas_.extent = { 0, 0, effects_width, effects_height };

    // Modulator strip: every panel the strip's height.
    int panel_height = std::max(80, modulator_view_.getMaximumVisibleHeight() - 3);
    int x = 3;
    if (macro_group_) {
      // Sixteen macros, four by four.
      int cell_height = (panel_height - 6) / 4;
      int cell_width = macro_panels_.empty() ? 80 : std::max(60, macro_panels_[0]->preferredWidth(cell_height));
      for (size_t i = 0; i < macro_panels_.size(); ++i) {
        int column = static_cast<int>(i) % 4;
        int row = static_cast<int>(i) / 4;
        macro_panels_[i]->setBounds(column * (cell_width + 2), row * (cell_height + 2), cell_width, cell_height);
      }
      macro_group_->setBounds(x, 0, 4 * (cell_width + 2), panel_height);
      x += macro_group_->getWidth() + 1;
    }
    for (auto& panel : modulator_panels_) {
      int width = panel->preferredWidth(panel_height);
      panel->setBounds(x, 0, width, panel_height);
      x += width + 3;
    }
    if (add_modulator_) {
      add_modulator_->setBounds(x, 0, 120, 32);
      x += 126;
    }
    int sections_end = add_modulator_ ? add_modulator_->getX() : x;
    modulator_canvas_.extent = { 0, 0, sections_end, panel_height };
    modulator_canvas_.setSize(std::max(x, modulator_view_.getWidth()), panel_height);
  }

  void MainEditor::resized() {
    auto bounds = getLocalBounds();
    top_bar_->setBounds(bounds.removeFromTop(kTopBarHeight));
    if (browser_)
      browser_->setBounds(bounds);
    if (wavetable_editor_)
      wavetable_editor_->setBounds(bounds);
    modulator_height_ = juce::jlimit(160, std::max(160, bounds.getHeight() - 240), modulator_height_);
    modulator_view_.setBounds(bounds.removeFromBottom(modulator_height_));
    strip_resizer_->setBounds(bounds.removeFromBottom(6));
    auto generators = bounds.removeFromLeft(bounds.getWidth() * 52 / 100);
    main_view_.setBounds(generators.withTrimmedLeft(3).withTrimmedTop(3));
    auto effects = bounds.withTrimmedLeft(3).withTrimmedTop(3).withTrimmedRight(3);
    if (lane_tabs_)
      lane_tabs_->setBounds(effects.removeFromTop(30));
    effects.removeFromTop(3);
    effects_view_.setBounds(effects);
    layoutCanvas();
  }

  void MainEditor::paint(juce::Graphics& g) {
    // One body colour from top to bottom; dark lines only where sections meet.
    g.fillAll(skin::kBody);
    g.setColour(juce::Colour(0xff19191b));
    auto top = top_bar_->getBounds();
    g.fillRect(0, top.getBottom(), getWidth(), 3);
    g.fillRect(0, top.getBottom(), 3, main_view_.getHeight() + 3);
    g.fillRect(main_view_.getRight(), top.getBottom(), effects_view_.getX() - main_view_.getRight(),
               main_view_.getHeight() + 3);
    g.fillRect(effects_view_.getRight(), top.getBottom(), getWidth() - effects_view_.getRight(),
               main_view_.getHeight() + 3);
  }

  bool MainEditor::keyPressed(const juce::KeyPress& key) {
    bool command = key.getModifiers().isCommandDown();
    if (command && key.getKeyCode() == 'Z') {
      if (key.getModifiers().isShiftDown())
        context_.editor().redo();
      else
        context_.editor().undo();
      return true;
    }
    return false;
  }

  void MainEditor::timerCallback() {
    bool learning = context_.host().midiLearning();
    if (was_learning_ && !learning)
      top_bar_->setStatus({});
    was_learning_ = learning;
    if (++meter_ticks_ >= 10) {
      meter_ticks_ = 0;
      top_bar_->updateMeter();
      for (auto& column : columns_)
        column->updateMeters();
      for (auto& panel : modulator_panels_)
        panel->updateMeter();
      for (auto& panel : header_faders_)
        panel->updateMeter();
    }
    int revision = context_.editor().revision();
    if (revision == revision_) {
      return;
    }
    revision_ = revision;
    if (browser_ && browser_->isVisible())
      browser_->refreshInfo();
    if (wavetable_editor_ && !wavetable_editor_->patchChanged())
      showWavetableEditor("");
    std::string signature = structureSignature();
    if (signature != signature_) {
      juce::Point<int> scroll = main_view_.getViewPosition();
      rebuild();
      main_view_.setViewPosition(scroll);
      return;
    }
    for (auto& column : columns_) {
      column->refresh();
      column->repaint();
    }
    for (auto& panel : modulator_panels_)
      panel->refresh();
    for (auto& panel : macro_panels_)
      panel->refresh();
    for (auto& panel : header_faders_)
      panel->refresh();
    top_bar_->refresh();
  }
} // namespace modulith::ui2
