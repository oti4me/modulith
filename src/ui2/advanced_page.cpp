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

#include "advanced_page.h"

#include "matrix_page.h"
#include "side_panels.h"
#include "synth_constants.h"
#include "tuning.h"
#include "voice_allocator.h"

namespace modulith::ui2 {
  namespace {
    const juce::Colour kLabel(0xff9a9ca0);
    const juce::Colour kNote(0xff6a6c70);
    const juce::Colour kRule(0xff33363a);
    const char* const kPriorities[] = { "Newest", "Oldest", "Highest", "Lowest", "Round Robin" };
    const char* const kCommonTags[] = { "bass", "lead", "pad", "pluck", "keys", "fx", "drum", "sequence" };
  } // namespace

  // A box that paints itself and remembers where its clickable things are.
  class AdvancedPage::Box : public juce::Component {
    public:
      explicit Box(UiContext& context) : context_(context) { }

      void mouseDown(const juce::MouseEvent& event) override {
        // Copy first: an action may repaint and rebuild the list.
        auto hits = hits_;
        for (const auto& hit : hits) {
          if (hit.first.contains(event.position)) {
            hit.second();
            repaint();
            return;
          }
        }
      }

    protected:
      void begin(juce::Graphics& g, const juce::String& title) {
        hits_.clear();
        g.setFont(fonts::label(11.0f));
        g.setColour(skin::kBodyText);
        g.drawText(title, 18, 8, getWidth() - 36, 20, juce::Justification::centredLeft);
        rule(g, 34);
      }
      void rule(juce::Graphics& g, int y) {
        g.setColour(kRule);
        g.fillRect(14, y, getWidth() - 28, 1);
      }
      void label(juce::Graphics& g, int y, const juce::String& text) {
        g.setFont(fonts::label(11.0f));
        g.setColour(kLabel);
        g.drawText(text.toUpperCase(), 18, y, 190, 20, juce::Justification::centredLeft);
      }
      void note(juce::Graphics& g, int y, const juce::String& text) {
        g.setFont(fonts::label(10.5f));
        g.setColour(kNote);
        g.drawFittedText(text, 18, y, getWidth() - 36, 14, juce::Justification::centredLeft, 1, 0.8f);
      }
      void hit(juce::Rectangle<float> area, std::function<void()> action) { hits_.push_back({ area, std::move(action) }); }
      // "<  value  >" ending at the box's right edge.
      void stepper(juce::Graphics& g, int y, int width, const juce::String& text, std::function<void(int)> step) {
        auto area = juce::Rectangle<float>(getWidth() - 18.0f - width - 44.0f, static_cast<float>(y), width + 44.0f, 20.0f);
        auto left = area.removeFromLeft(22.0f);
        auto right = area.removeFromRight(22.0f);
        skin::drawChevron(g, left.reduced(4.0f), false, colours::kText, true);
        skin::drawChevron(g, right.reduced(4.0f), true, colours::kText, true);
        g.setFont(fonts::label(13.0f));
        g.setColour(skin::kBodyText);
        g.drawText(text, area, juce::Justification::centred);
        hit(left.expanded(4.0f), [step] { step(-1); });
        hit(right.expanded(4.0f), [step] { step(1); });
      }
      // Choices side by side, the current one in the accent colour with a line under it.
      void segments(juce::Graphics& g, int y, const juce::StringArray& items, int current, std::function<void(int)> choose) {
        float each = 58.0f;
        float x = getWidth() - 18.0f - each * items.size();
        g.setFont(fonts::label(12.5f));
        for (int i = 0; i < items.size(); ++i) {
          auto area = juce::Rectangle<float>(x + each * i, static_cast<float>(y), each, 20.0f);
          g.setColour(i == current ? colours::kModulation : kLabel);
          g.drawText(items[i], area, juce::Justification::centred);
          if (i == current) {
            g.setColour(colours::kAccent);
            g.fillRoundedRectangle(area.getX() + 10.0f, area.getBottom(), each - 20.0f, 2.0f, 1.0f);
          }
          hit(area, [choose, i] { choose(i); });
        }
      }
      void textButton(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text, bool bright,
                      juce::Justification where, std::function<void()> action) {
        g.setFont(fonts::label(11.0f));
        g.setColour(bright ? skin::kBodyText : kLabel);
        g.drawText(text.toUpperCase(), area, where);
        hit(area, std::move(action));
      }

      UiContext& context_;
      std::vector<std::pair<juce::Rectangle<float>, std::function<void()>>> hits_;
  };

  // ---------------------------------------------------------------- voices

  class AdvancedPage::Voices : public Box {
    public:
      using Box::Box;

      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        begin(g, "VOICES");
        const patch::VoiceSettings& voice = context_.patch().voice;
        UiContext& context = context_;
        auto set = [&context](std::function<void(patch::VoiceSettings&)> edit) {
          patch::VoiceSettings changed = context.patch().voice;
          edit(changed);
          context.check(context.editor().setVoice(changed));
        };
        label(g, 48, "Polyphony");
        stepper(g, 48, 60, juce::String(voice.polyphony), [set](int direction) {
          set([direction](patch::VoiceSettings& v) { v.polyphony = juce::jlimit(1, kMaxActivePolyphony, v.polyphony + direction); });
        });
        label(g, 88, "Voice priority");
        int priority = juce::jlimit(0, graph::VoiceAllocator::kNumVoicePriorities - 1, voice.priority);
        stepper(g, 88, 120, kPriorities[priority], [set](int direction) {
          set([direction](patch::VoiceSettings& v) {
            int count = graph::VoiceAllocator::kNumVoicePriorities;
            v.priority = (v.priority + direction + count) % count;
          });
        });
        note(g, 108, "Which note gives way when every voice is in use");
        label(g, 142, "When voices run out");
        segments(g, 142, { "Kill", "Steal" }, voice.override_mode,
                 [set](int choice) { set([choice](patch::VoiceSettings& v) { v.override_mode = choice; }); });
        rule(g, 180);
        label(g, 194, "Legato");
        segments(g, 194, { "Off", "On" }, voice.legato ? 1 : 0,
                 [set](int choice) { set([choice](patch::VoiceSettings& v) { v.legato = choice == 1; }); });
        label(g, 234, "MPE");
        segments(g, 234, { "Off", "On" }, voice.mpe ? 1 : 0,
                 [set](int choice) { set([choice](patch::VoiceSettings& v) { v.mpe = choice == 1; }); });
        note(g, 254, juce::String::fromUTF8("Channel 1 is the master, 2\xe2\x80\x93" "16 carry one note each"));
        rule(g, 288);
        label(g, 302, "Oversampling");
        int oversample = voice.oversampling >= 8 ? 3 : voice.oversampling >= 4 ? 2 : voice.oversampling >= 2 ? 1 : 0;
        segments(g, 302, { "1x", "2x", "4x", "8x" }, oversample, [&context](int choice) { context.setOversampling(1 << choice); });
        note(g, 322, "Higher is cleaner and costs more CPU");
        rule(g, 356);
        label(g, 370, "Tuning");
        juce::String tuning = tuningName();
        g.setFont(fonts::label(13.0f));
        g.setColour(skin::kBodyText);
        g.drawFittedText(tuning.isEmpty() ? juce::String("12-TET (default)") : tuning, 110, 370, getWidth() - 128, 20,
                         juce::Justification::centredRight, 1, 0.75f);
        textButton(g, { 18.0f, 400.0f, 220.0f, 20.0f }, juce::String::fromUTF8("Load .scl / .kbm / .tun\xe2\x80\xa6"), true,
                   juce::Justification::centredLeft, [this] { loadTuning(); });
        if (!tuning.isEmpty())
          textButton(g, { getWidth() - 98.0f, 400.0f, 80.0f, 20.0f }, "Default", false, juce::Justification::centredRight,
                     [this] { setTuning(json()); });
      }

    private:
      juce::String tuningName() const {
        const json& state = context_.patch().voice.tuning;
        if (state.is_null())
          return {};
        Tuning table;
        try {
          table.jsonToState(state);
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
      void loadTuning() {
        chooser_ = std::make_unique<juce::FileChooser>("Load a tuning file", juce::File(), Tuning::allFileExtensions());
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
                                if (!tuning.isDefault())
                                  setTuning(tuning.stateToJson());
                                else if (context_.report)
                                  context_.report("Not a tuning file: " + file.getFileName().toStdString());
                                repaint();
                              });
      }
      std::unique_ptr<juce::FileChooser> chooser_;
  };

  // ---------------------------------------------------------------- preset details

  class AdvancedPage::Info : public Box {
    public:
      explicit Info(UiContext& context) : Box(context) {
        for (juce::TextEditor* editor : { &name_, &author_, &comments_ }) {
          editor->setFont(fonts::label(13.0f));
          editor->setColour(juce::TextEditor::backgroundColourId, colours::kDisplay);
          editor->setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
          editor->setColour(juce::TextEditor::focusedOutlineColourId, colours::kAccent.withAlpha(0.6f));
          editor->setColour(juce::TextEditor::textColourId, skin::kBodyText);
          editor->setIndents(8, 6);
          editor->onFocusLost = [this] { commit(); };
          editor->onReturnKey = [this] { commit(); };
          addAndMakeVisible(*editor);
        }
        author_.setTextToShowWhenEmpty("Your name", kNote);
        comments_.setMultiLine(true);
        comments_.setReturnKeyStartsNewLine(true);
        comments_.onReturnKey = nullptr;
        comments_.setTextToShowWhenEmpty("What the macros do, how to play it...", kNote);
        load();
      }

      // The patch changed underneath: show its text, unless the user is typing.
      void load() {
        const patch::Patch& patch = context_.patch();
        auto show = [](juce::TextEditor& editor, const std::string& text) {
          if (!editor.hasKeyboardFocus(true) && editor.getText() != juce::String(text))
            editor.setText(text, juce::dontSendNotification);
        };
        show(name_, patch.name);
        show(author_, patch.author);
        show(comments_, patch.comments);
        repaint();
      }

      void resized() override {
        int x = 110, w = getWidth() - x - 18;
        name_.setBounds(x, 44, w, 28);
        author_.setBounds(x, 84, w, 28);
        comments_.setBounds(x, 124, w, 150);
      }

      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        begin(g, "PRESET");
        label(g, 48, "Name");
        label(g, 88, "Author");
        label(g, 128, "Comments");
        label(g, 290, "Tags");
        // Chips: the common tags, then any others the patch carries.
        std::vector<std::string> all(std::begin(kCommonTags), std::end(kCommonTags));
        const std::vector<std::string>& tags = context_.patch().tags;
        for (const std::string& tag : tags)
          if (std::find(all.begin(), all.end(), tag) == all.end())
            all.push_back(tag);
        float x = 110.0f, y = 288.0f, right = getWidth() - 18.0f;
        g.setFont(fonts::label(11.0f));
        auto chip = [&](const juce::String& text, bool on, bool plain, std::function<void()> action) {
          float width = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 20.0f;
          if (x + width > right) {
            x = 110.0f;
            y += 28.0f;
          }
          juce::Rectangle<float> area(x, y, width, 22.0f);
          if (!plain) {
            g.setColour(on ? juce::Colour(0xff4a3a1f) : colours::kDisplay);
            g.fillRoundedRectangle(area, 11.0f);
          }
          g.setColour(plain ? kNote : on ? colours::kModulation : kLabel);
          g.drawText(text, area, juce::Justification::centred);
          hit(area, std::move(action));
          x += width + 6.0f;
        };
        for (const std::string& tag : all) {
          bool on = std::find(tags.begin(), tags.end(), tag) != tags.end();
          chip(juce::String(tag).toUpperCase(), on, false, [this, tag] { toggleTag(tag); });
        }
        chip("+ TAG", false, true, [this] { addTag(); });
        int below = juce::roundToInt(y) + 40;
        rule(g, below);
        label(g, below + 14, "File");
        g.setFont(fonts::label(13.0f));
        g.setColour(kNote);
        juce::String file = context_.current_preset == juce::File() ? juce::String("Not saved yet")
                                                                    : context_.current_preset.getFullPathName();
        g.drawFittedText(file, 110, below + 14, getWidth() - 128, 20, juce::Justification::centredLeft, 1, 0.6f);
      }

    private:
      void commit() {
        const patch::Patch& patch = context_.patch();
        std::string name = name_.getText().trim().toStdString();
        if (name.empty())
          name = patch.name;
        std::string author = author_.getText().trim().toStdString();
        std::string comments = comments_.getText().toStdString();
        if (name == patch.name && author == patch.author && comments == patch.comments)
          return;
        context_.check(context_.editor().setInfo(name, author, comments, patch.tags));
      }
      void toggleTag(const std::string& tag) {
        const patch::Patch& patch = context_.patch();
        std::vector<std::string> tags = patch.tags;
        auto found = std::find(tags.begin(), tags.end(), tag);
        if (found == tags.end())
          tags.push_back(tag);
        else
          tags.erase(found);
        context_.check(context_.editor().setInfo(patch.name, patch.author, patch.comments, tags));
      }
      void addTag() {
        auto* window = new juce::AlertWindow("Add a Tag", "", juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("tag", "");
        window->addButton("Add", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<Info> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int ok) {
                                  std::string tag = window->getTextEditorContents("tag").trim().toLowerCase().toStdString();
                                  if (safe == nullptr || ok != 1 || tag.empty())
                                    return;
                                  const std::vector<std::string>& tags = safe->context_.patch().tags;
                                  if (std::find(tags.begin(), tags.end(), tag) == tags.end())
                                    safe->toggleTag(tag);
                                  safe->repaint();
                                }),
                                true);
      }

      juce::TextEditor name_, author_, comments_;
  };

  // ---------------------------------------------------------------- controllers

  class AdvancedPage::Controllers : public Box {
    public:
      using Box::Box;

      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        begin(g, "MIDI CONTROLLERS");
        const patch::Patch& patch = context_.patch();
        UiContext& context = context_;
        float right = getWidth() - 18.0f;
        if (!patch.midi_map.empty())
          textButton(g, { right - 80.0f, 8.0f, 80.0f, 20.0f }, "Clear all", false, juce::Justification::centredRight, [&context] {
            std::vector<patch::MidiMapping> all = context.patch().midi_map;
            context.editor().beginGesture();
            for (const patch::MidiMapping& mapping : all)
              context.editor().clearMidiMapping(mapping.target);
            context.editor().endGesture();
          });
        auto heading = [&](int y, const char* first) {
          g.setFont(fonts::label(10.0f));
          g.setColour(kLabel);
          g.drawText(first, 18, y, 60, 16, juce::Justification::centredLeft);
          g.drawText("CONTROLS", 150, y, 120, 16, juce::Justification::centredLeft);
        };
        auto row = [&](int y, const juce::String& first, juce::Colour ink, const juce::String& second,
                       const juce::String& target, std::function<void()> remove) {
          g.setFont(fonts::label(13.0f));
          g.setColour(ink);
          g.drawText(first, 18, y, 34, 22, juce::Justification::centredLeft);
          g.setColour(kNote);
          g.drawText(second, 52, y, 94, 22, juce::Justification::centredLeft);
          g.setColour(skin::kBodyText);
          g.drawFittedText(target, 150, y, getWidth() - 200, 22, juce::Justification::centredLeft, 1, 0.75f);
          g.setColour(kNote);
          g.setFont(fonts::label(15.0f));
          juce::Rectangle<float> cross(right - 20.0f, static_cast<float>(y), 20.0f, 22.0f);
          g.drawText(juce::String::fromUTF8("\xc3\x97"), cross, juce::Justification::centred);
          hit(cross, std::move(remove));
        };

        // MIDI learn assignments, at most six shown before the list says how many more.
        heading(42, "CC");
        int y = 62;
        int shown = 0;
        for (const patch::MidiMapping& mapping : patch.midi_map) {
          if (shown == 6)
            break;
          std::string target = mapping.target;
          row(y, juce::String(mapping.cc), colours::kModulation, controllerName(mapping.cc),
              describeTarget(patch, mapping.target), [&context, target] { context.check(context.editor().clearMidiMapping(target)); });
          y += 26;
          ++shown;
        }
        int more = static_cast<int>(patch.midi_map.size()) - shown;
        note(g, y + 4, more > 0 ? juce::String(more) + " more not shown"
                                : juce::String("Right-click any control and choose MIDI Learn to add one"));
        y += 34;
        rule(g, y);

        // Host automation: the used slots, then the first free one to fill.
        g.setFont(fonts::label(11.0f));
        g.setColour(skin::kBodyText);
        g.drawText("HOST AUTOMATION", 18, y + 10, 200, 20, juce::Justification::centredLeft);
        heading(y + 40, "SLOT");
        y += 60;
        int free_slot = -1;
        int rows = 0;
        int limit = std::max(1, (getHeight() - y - 50) / 26);
        for (int slot = 0; slot < patch::kNumAutomationSlots; ++slot) {
          const std::string& target = patch.automation_slots[static_cast<size_t>(slot)];
          if (target.empty()) {
            if (free_slot < 0)
              free_slot = slot;
            continue;
          }
          if (rows >= limit - 1)
            continue;
          juce::Rectangle<float> line(18.0f, static_cast<float>(y), right - 44.0f, 22.0f);
          row(y, juce::String(slot + 1), kLabel, {}, describeTarget(patch, target),
              [&context, slot] { context.check(context.editor().setAutomationSlot(slot, {})); });
          hit(line, [this, slot] { chooseSlot(slot); });
          y += 26;
          ++rows;
        }
        if (free_slot >= 0) {
          g.setFont(fonts::label(13.0f));
          g.setColour(juce::Colour(0xff55585e));
          g.drawText(juce::String(free_slot + 1), 18, y, 34, 22, juce::Justification::centredLeft);
          g.setColour(kLabel);
          g.setFont(fonts::label(11.0f));
          g.drawText("+ CHOOSE A CONTROL", 150, y, 200, 22, juce::Justification::centredLeft);
          hit({ 18.0f, static_cast<float>(y), right - 18.0f, 22.0f }, [this, free_slot] { chooseSlot(free_slot); });
          y += 26;
        }
        note(g, y + 6, juce::String::fromUTF8("Slots appear in the host as Automation 1, 2, 3\xe2\x80\xa6 Click a slot to choose what it controls"));
      }

    private:
      static juce::String controllerName(int cc) {
        switch (cc) {
          case 1: return "Mod Wheel";
          case 2: return "Breath";
          case 7: return "Volume";
          case 10: return "Pan";
          case 11: return "Expression";
          case 64: return "Sustain";
          default: return {};
        }
      }
      void chooseSlot(int slot) {
        juce::PopupMenu menu;
        menu.addSectionHeader("Automation " + juce::String(slot + 1));
        UiContext& context = context_;
        addParameterMenu(menu, context_.patch(), context_.patch().automation_slots[static_cast<size_t>(slot)],
                         [&context, slot](const std::string& target) {
                           context.check(context.editor().setAutomationSlot(slot, target));
                         });
        menu.showMenuAsync(juce::PopupMenu::Options());
      }
  };

  // ---------------------------------------------------------------- page

  AdvancedPage::AdvancedPage(UiContext& context) : context_(context) {
    voices_ = std::make_unique<Voices>(context);
    info_ = std::make_unique<Info>(context);
    controllers_ = std::make_unique<Controllers>(context);
    addAndMakeVisible(*voices_);
    addAndMakeVisible(*info_);
    addAndMakeVisible(*controllers_);
  }

  AdvancedPage::~AdvancedPage() = default;

  void AdvancedPage::refresh() {
    voices_->repaint();
    info_->load();
    controllers_->repaint();
  }

  void AdvancedPage::resized() {
    // The design's proportions: 420 / 440 / the rest, of 1393.
    auto bounds = getLocalBounds().reduced(3);
    int total = bounds.getWidth();
    voices_->setBounds(bounds.removeFromLeft(total * 30 / 100));
    bounds.removeFromLeft(3);
    info_->setBounds(bounds.removeFromLeft(total * 32 / 100));
    bounds.removeFromLeft(3);
    controllers_->setBounds(bounds);
  }

  void AdvancedPage::paint(juce::Graphics&) { }
} // namespace modulith::ui2
