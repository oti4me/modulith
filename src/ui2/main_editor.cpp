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
    constexpr int kTopBarHeight = 40;
    constexpr int kGeneratorWidth = 420;
    constexpr int kLaneWidth = 300;
    constexpr int kModulatorWidth = 400;
    constexpr int kModulatorHeight = 300;
    constexpr int kMacroWidth = 76;
    constexpr int kGap = 8;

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

  // ---------------------------------------------------------------- columns

  // A vertical stack: a header, panels with "+" buttons between sections.
  class MainEditor::Column : public juce::Component {
    public:
      Column(juce::String title, juce::Colour colour) : title_(std::move(title)), colour_(colour) {
        header_.setText(title_, juce::dontSendNotification);
        header_.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        header_.setColour(juce::Label::textColourId, colours::kText);
        addAndMakeVisible(header_);
      }

      void addHeaderButton(std::unique_ptr<juce::Button> button) {
        addAndMakeVisible(*button);
        header_buttons_.push_back(std::move(button));
      }

      void addPanel(std::unique_ptr<ModulePanel> panel) {
        addAndMakeVisible(*panel);
        items_.push_back({ panel.get(), nullptr });
        panels_.push_back(std::move(panel));
      }

      juce::TextButton& addButton(const juce::String& text) {
        auto button = std::make_unique<juce::TextButton>(text);
        addAndMakeVisible(*button);
        items_.push_back({ nullptr, button.get() });
        juce::TextButton& result = *button;
        buttons_.push_back(std::move(button));
        return result;
      }

      void addLabel(const juce::String& text) {
        auto label = std::make_unique<juce::Label>();
        label->setText(text, juce::dontSendNotification);
        label->setFont(juce::Font(juce::FontOptions(11.0f)));
        label->setColour(juce::Label::textColourId, colours::kDimText);
        addAndMakeVisible(*label);
        items_.push_back({ nullptr, nullptr, label.get() });
        labels_.push_back(std::move(label));
      }

      int layout(int width) {
        int y = 34;
        for (Item& item : items_) {
          if (item.panel) {
            int height = item.panel->preferredHeight(width - 12);
            item.panel->setBounds(6, y, width - 12, height);
            y += height + 6;
          }
          else if (item.button) {
            item.button->setBounds(6, y, width - 12, 24);
            y += 30;
          }
          else if (item.label) {
            item.label->setBounds(6, y, width - 12, 18);
            y += 18;
          }
        }
        return y + 6;
      }

      void resized() override {
        auto header = getLocalBounds().removeFromTop(30).reduced(8, 4);
        for (auto it = header_buttons_.rbegin(); it != header_buttons_.rend(); ++it)
          (*it)->setBounds(header.removeFromRight(28).reduced(1, 0));
        header_.setBounds(header);
      }

      void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();
        g.setColour(colours::kColumn);
        g.fillRoundedRectangle(bounds, 8.0f);
        g.setColour(colour_.withAlpha(0.7f));
        g.fillRoundedRectangle(bounds.withHeight(3.0f).reduced(8.0f, 0.0f), 1.5f);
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
          ModulePanel* panel = nullptr;
          juce::TextButton* button = nullptr;
          juce::Label* label = nullptr;
      };

      juce::String title_;
      juce::Colour colour_;
      juce::Label header_;
      std::vector<std::unique_ptr<juce::Button>> header_buttons_;
      std::vector<Item> items_;
      std::vector<std::unique_ptr<ModulePanel>> panels_;
      std::vector<std::unique_ptr<juce::TextButton>> buttons_;
      std::vector<std::unique_ptr<juce::Label>> labels_;
  };

  // ---------------------------------------------------------------- top bar

  class MainEditor::TopBar : public juce::Component {
    public:
      explicit TopBar(UiContext& context) : context_(context) {
        title_.setText("MODULITH", juce::dontSendNotification);
        title_.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
        title_.setColour(juce::Label::textColourId, colours::kAccent);
        addAndMakeVisible(title_);
        name_.setFont(juce::Font(juce::FontOptions(14.0f)));
        name_.setEditable(false, true);
        name_.onTextChange = [this] {
          const patch::Patch& patch = context_.patch();
          context_.check(
              context_.editor().setInfo(name_.getText().toStdString(), patch.author, patch.comments, patch.tags));
        };
        addAndMakeVisible(name_);
        status_.setFont(juce::Font(juce::FontOptions(12.0f)));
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
        auto bounds = getLocalBounds().reduced(8, 6);
        title_.setBounds(bounds.removeFromLeft(110));
        previous_.setBounds(bounds.removeFromLeft(26).reduced(1, 0));
        next_.setBounds(bounds.removeFromLeft(26).reduced(1, 0));
        name_.setBounds(bounds.removeFromLeft(190));
        for (auto* button : { &browse_, &init_, &load_, &save_, &undo_, &redo_ }) {
          button->setBounds(bounds.removeFromLeft(58).reduced(2, 0));
        }
        bounds.removeFromLeft(10);
        voice_.setBounds(bounds.removeFromLeft(64).reduced(2, 0));
        legato_.setBounds(bounds.removeFromLeft(72));
        mpe_.setBounds(bounds.removeFromLeft(58));
        tuning_.setBounds(bounds.removeFromLeft(90).reduced(2, 0));
        polyphony_.setBounds(bounds.removeFromLeft(110));
        oversampling_.setBounds(bounds.removeFromLeft(70).reduced(2, 0));
        meter_.setBounds(bounds.removeFromRight(150));
        status_.setBounds(bounds.reduced(8, 0));
      }

      void paint(juce::Graphics& g) override {
        g.setColour(colours::kColumn);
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
      juce::TextButton browse_{ "Browse" };
      juce::TextButton init_{ "Init" };
      juce::TextButton load_{ "Load" };
      juce::TextButton save_{ "Save" };
      juce::TextButton undo_{ "Undo" };
      juce::TextButton redo_{ "Redo" };
      juce::TextButton voice_{ "Voice" };
      juce::TextButton previous_{ "<" };
      juce::TextButton next_{ ">" };
      juce::ToggleButton legato_;
      juce::ToggleButton mpe_;
      juce::TextButton tuning_{ "12-TET" };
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
    main_view_.setScrollBarsShown(true, true);
    addAndMakeVisible(main_view_);
    modulator_view_.setViewedComponent(&modulator_canvas_, false);
    modulator_view_.setScrollBarsShown(true, true);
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
    modulator_panels_.clear();
    macro_panels_.clear();
    const patch::Patch& patch = context_.patch();

    // Generators: one column holding every chain.
    auto generators = std::make_unique<Column>("GENERATORS", colours::kAccent);
    for (const patch::Chain& chain : patch.chains) {
      juce::String lanes;
      for (const std::string& lane_id : chain.lanes) {
        const patch::Lane* lane = patch.findLane(lane_id);
        lanes += (lanes.isEmpty() ? "" : ", ") + juce::String(lane ? lane->name : std::string("Master"));
      }
      juce::String label = juce::String(chain.name) + arrow() + (lanes.isEmpty() ? juce::String("nowhere") : lanes);
      for (const std::string& input : chain.inputs) {
        if (const patch::Chain* other = patch.findChain(input))
          label += "  (+ " + juce::String(other->name) + ")";
      }
      generators->addLabel(label);
      for (const patch::Module& source : chain.sources)
        generators->addPanel(std::make_unique<ModulePanel>(context_, source, PanelRole::kSource));
      std::string chain_id = chain.id;
      auto& add_source = generators->addButton("+ Source");
      add_source.onClick = [this, chain_id, &add_source] {
        showAddMenu(add_source, kSourceTypes, [this, chain_id](const std::string& type) {
          context_.check(!context_.editor().addSource(chain_id, type).empty());
        });
      };
      for (const patch::Module& insert : chain.inserts)
        generators->addPanel(std::make_unique<ModulePanel>(context_, insert, PanelRole::kInsert));
      auto& add_insert = generators->addButton("+ Insert");
      add_insert.onClick = [this, chain_id, &add_insert] {
        showAddMenu(add_insert, kInsertTypes, [this, chain_id](const std::string& type) {
          context_.check(!context_.editor().addInsert(chain_id, type).empty());
        });
      };
      generators->addPanel(std::make_unique<ModulePanel>(context_, chain.output, PanelRole::kFader));
      auto& chain_menu = generators->addButton("Generator Options...");
      chain_menu.onClick = [this, chain_id, &chain_menu] {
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
        // Other generators' sources added before this one's inserts.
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
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&chain_menu), [this, chain_id](int result) {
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
    }
    add_chain_ = std::make_unique<juce::TextButton>("+ Generator");
    auto& add_chain = generators->addButton("+ Generator");
    add_chain.onClick = [this, &add_chain] {
      showAddMenu(add_chain, kSourceTypes,
                  [this](const std::string& type) { context_.check(!context_.editor().addChain(type).empty()); });
    };
    columns_.push_back(std::move(generators));

    // Lanes.
    for (const patch::Lane& lane : patch.lanes) {
      auto column = std::make_unique<Column>(juce::String(lane.name).toUpperCase(), colours::kEffect);
      std::string lane_id = lane.id;
      const patch::Lane* output = patch.findLane(lane.output);
      column->addLabel("Output" + arrow() + juce::String(output ? output->name : std::string("Master")));
      for (const patch::Module& effect : lane.effects)
        column->addPanel(std::make_unique<ModulePanel>(context_, effect, PanelRole::kEffect));
      auto& add_effect = column->addButton("+ Effect");
      add_effect.onClick = [this, lane_id, &add_effect] {
        showAddMenu(add_effect, kEffectTypes, [this, lane_id](const std::string& type) {
          context_.check(!context_.editor().addEffect(lane_id, type).empty());
        });
      };
      column->addPanel(std::make_unique<ModulePanel>(context_, lane.fader, PanelRole::kFader));
      auto& lane_menu = column->addButton("Lane Options...");
      lane_menu.onClick = [this, lane_id, &lane_menu] {
        const patch::Patch& current = context_.patch();
        juce::PopupMenu outputs;
        outputs.addItem(1, "Master");
        for (size_t i = 0; i < current.lanes.size(); ++i) {
          if (current.lanes[i].id != lane_id)
            outputs.addItem(10 + static_cast<int>(i), current.lanes[i].name);
        }
        juce::PopupMenu menu;
        menu.addSubMenu("Output To", outputs);
        menu.addItem(2, "Remove Lane");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&lane_menu), [this, lane_id](int result) {
          if (result == 0)
            return;
          if (result == 2) {
            context_.check(context_.editor().removeLane(lane_id));
            return;
          }
          const patch::Patch& now = context_.patch();
          std::string output = result == 1 ? std::string(patch::kMasterId) : now.lanes[result - 10].id;
          context_.check(context_.editor().setLaneOutput(lane_id, output));
        });
      };
      columns_.push_back(std::move(column));
    }

    // Master.
    auto master = std::make_unique<Column>("MASTER", colours::kEffect);
    for (const patch::Module& effect : patch.master.effects)
      master->addPanel(std::make_unique<ModulePanel>(context_, effect, PanelRole::kEffect));
    auto& add_master = master->addButton("+ Effect");
    add_master.onClick = [this, &add_master] {
      showAddMenu(add_master, kEffectTypes, [this](const std::string& type) {
        context_.check(!context_.editor().addEffect(patch::kMasterId, type).empty());
      });
    };
    master->addPanel(std::make_unique<ModulePanel>(context_, patch.master.fader, PanelRole::kFader));
    auto& add_lane = master->addButton("+ Lane");
    add_lane.onClick = [this] { context_.check(!context_.editor().addLane().empty()); };
    columns_.push_back(std::move(master));

    for (auto& column : columns_)
      canvas_.addAndMakeVisible(*column);

    // Modulators and macros along the bottom.
    for (const patch::Module& modulator : patch.modulators) {
      auto panel = std::make_unique<ModulePanel>(context_, modulator, PanelRole::kModulator);
      modulator_canvas_.addAndMakeVisible(*panel);
      modulator_panels_.push_back(std::move(panel));
    }
    add_modulator_ = std::make_unique<juce::TextButton>("+ Modulator");
    add_modulator_->onClick = [this] {
      showAddMenu(*add_modulator_, kModulatorTypes,
                  [this](const std::string& type) { context_.check(!context_.editor().addModulator(type).empty()); });
    };
    modulator_canvas_.addAndMakeVisible(*add_modulator_);
    for (const patch::Module& macro : patch.macros) {
      auto panel = std::make_unique<ModulePanel>(context_, macro, PanelRole::kMacro);
      modulator_canvas_.addAndMakeVisible(*panel);
      macro_panels_.push_back(std::move(panel));
    }

    signature_ = structureSignature();
    revision_ = context_.editor().revision();
    top_bar_->refresh();
    layoutCanvas();
  }

  void MainEditor::layoutCanvas() {
    int x = kGap;
    int height = 0;
    for (size_t i = 0; i < columns_.size(); ++i) {
      int width = i == 0 ? kGeneratorWidth : kLaneWidth;
      int column_height = columns_[i]->layout(width);
      columns_[i]->setBounds(x, kGap, width, column_height);
      height = std::max(height, column_height);
      x += width + kGap;
    }
    canvas_.setSize(std::max(x, main_view_.getWidth()), height + 2 * kGap);

    // Bottom strip: modulators, then macros in two rows of eight.
    int mx = kGap;
    int strip_height = kModulatorHeight - 14;
    for (auto& panel : modulator_panels_) {
      int panel_height = panel->preferredHeight(kModulatorWidth);
      panel->setBounds(mx, kGap, kModulatorWidth, panel_height);
      strip_height = std::max(strip_height, panel_height + 2 * kGap);
      mx += kModulatorWidth + kGap;
    }
    if (add_modulator_) {
      add_modulator_->setBounds(mx, kGap, 110, 28);
      mx += 110 + kGap;
    }
    int macro_x = mx;
    for (size_t i = 0; i < macro_panels_.size(); ++i) {
      int column = static_cast<int>(i) % 8;
      int row = static_cast<int>(i) / 8;
      macro_panels_[i]->setBounds(macro_x + column * (kMacroWidth + 4), kGap + row * 130, kMacroWidth, 126);
    }
    mx = macro_x + 8 * (kMacroWidth + 4) + kGap;
    modulator_canvas_.setSize(std::max(mx, modulator_view_.getWidth()), strip_height);
  }

  void MainEditor::resized() {
    auto bounds = getLocalBounds();
    top_bar_->setBounds(bounds.removeFromTop(kTopBarHeight));
    if (browser_)
      browser_->setBounds(bounds);
    if (wavetable_editor_)
      wavetable_editor_->setBounds(bounds);
    modulator_view_.setBounds(bounds.removeFromBottom(kModulatorHeight));
    main_view_.setBounds(bounds);
    layoutCanvas();
  }

  void MainEditor::paint(juce::Graphics& g) {
    g.fillAll(colours::kBackground);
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
    top_bar_->refresh();
  }
} // namespace modulith::ui2
