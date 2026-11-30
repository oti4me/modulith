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

#include <optional>

#include "matrix_page.h"
#include "param_control.h"
#include "side_panels.h"
#include "synth_constants.h"
#include "tuning.h"
#include "voice_allocator.h"

namespace modulith::ui2 {
  namespace {
    const Themed kLabel{ 0xff9a9ca0 };
    const Themed kNote{ 0xff6a6c70 };
    const Themed kRule{ 0xff33363a };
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
      // A centred heading in the light face, with a rule under it.
      void heading(juce::Graphics& g, const juce::String& title) {
        g.setFont(fonts::light(15.0f));
        g.setColour(skin::kBodyText);
        g.drawText(title, 0, 6, getWidth(), 24, juce::Justification::centred);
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

  // ---------------------------------------------------------------- oscillators

  // One oscillator's options and unison settings.
  class OscillatorRow : public juce::Component {
    public:
      static constexpr int kHeight = 112;

      OscillatorRow(UiContext& context, const patch::Module& module, juce::String generator) :
          name_(shortModuleName(module.name)), generator_(std::move(generator)) {
        const graph::NodeType* type = graph::findNodeType(module.type);
        juce::Colour colour = skin::theme(module.type).arc;
        heading_ = skin::theme(module.type).heading;
        auto add = [&](const char* param, ParamControl::Style style, const char* label) -> ParamControl* {
          if (!type)
            return nullptr;
          for (const graph::ParamSpec& spec : type->params) {
            if (spec.name != param)
              continue;
            auto control = std::make_unique<ParamControl>(context, module.id, spec, colour);
            control->setStyle(style);
            if (label)
              control->setLabel(label);
            addAndMakeVisible(*control);
            controls_.push_back(std::move(control));
            return controls_.back().get();
          }
          return nullptr;
        };
        track_ = add("midi_track", ParamControl::Style::kTextToggle, "Note Track");
        hires_ = add("smooth_interpolation", ParamControl::Style::kTextToggle, "Hi-Res Wavetable");
        stack_ = add("stack_style", ParamControl::Style::kChoiceText, nullptr);
        range_ = add("detune_range", ParamControl::Style::kValue, nullptr);
        const char* knobs[][2] = { { "unison_blend", "Unison Blend" },
                                   { "stereo_spread", "Stereo Unison" },
                                   { "frame_spread", "Table Spread" },
                                   { "spectral_morph_spread", "Spect Spread" },
                                   { "distortion_spread", "Dist Spread" } };
        for (const auto& knob : knobs)
          knobs_.push_back(add(knob[0], ParamControl::Style::kKnob, knob[1]));
      }

      void refresh() {
        for (auto& control : controls_)
          control->refresh();
      }

      void resized() override {
        if (track_)
          track_->setBounds(40, 32, 138, 24);
        if (hires_)
          hires_->setBounds(40, 64, 138, 24);
        if (stack_)
          stack_->setBounds(196, 10, 130, 26);
        if (range_)
          range_->setBounds(196, 58, 130, 26);
        float each = std::max(70.0f, (getWidth() - 350.0f) / std::max<size_t>(1, knobs_.size()));
        for (size_t i = 0; i < knobs_.size(); ++i)
          if (knobs_[i])
            knobs_[i]->setBounds(juce::roundToInt(350.0f + each * i), 22, juce::roundToInt(each), 68);
      }

      void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();
        g.setColour(themed(0x08bbbbbb));
        g.fillRoundedRectangle(bounds, 3.0f);
        auto strip = bounds.withWidth(30.0f);
        g.fillRect(strip);
        skin::drawVerticalText(g, name_, strip.reduced(0.0f, 6.0f), fonts::light(14.0f), heading_);
        g.setFont(fonts::label(10.0f));
        g.setColour(kNote);
        g.drawText(generator_.toUpperCase(), 44, 8, 136, 14, juce::Justification::centredLeft);
        g.setColour(kRule);
        g.fillRect(184, 12, 1, getHeight() - 24);
        g.fillRect(338, 12, 1, getHeight() - 24);
        g.setFont(fonts::label(11.5f));
        g.setColour(skin::kBodyText);
        g.drawText("STACK", 196, 36, 130, 16, juce::Justification::centred);
        g.drawText("DETUNE RANGE", 196, 84, 130, 16, juce::Justification::centred);
      }

    private:
      juce::String name_, generator_;
      juce::Colour heading_;
      std::vector<std::unique_ptr<ParamControl>> controls_;
      ParamControl* track_ = nullptr;
      ParamControl* hires_ = nullptr;
      ParamControl* stack_ = nullptr;
      ParamControl* range_ = nullptr;
      std::vector<ParamControl*> knobs_;
  };

  // Every oscillator in the patch, one row each, scrolling.
  class AdvancedPage::Oscillators : public juce::Component {
    public:
      explicit Oscillators(UiContext& context) : context_(context) {
        view_.setViewedComponent(&list_, false);
        view_.setScrollBarsShown(true, false);
        view_.setScrollBarThickness(6);
        addAndMakeVisible(view_);
        refresh();
      }

      void refresh() {
        // Rows are rebuilt only when the set of oscillators (or their names) changes.
        std::string signature;
        for (const patch::Chain& chain : context_.patch().chains)
          for (const patch::Module& source : chain.sources)
            if (source.type == "gen.wavetable")
              signature += source.id + ":" + source.name + ":" + chain.name + ";";
        if (signature != signature_) {
          signature_ = signature;
          rows_.clear();
          for (const patch::Chain& chain : context_.patch().chains) {
            for (const patch::Module& source : chain.sources) {
              if (source.type != "gen.wavetable")
                continue;
              rows_.push_back(std::make_unique<OscillatorRow>(context_, source, chain.name));
              list_.addAndMakeVisible(*rows_.back());
            }
          }
          resized();
        }
        for (auto& row : rows_)
          row->refresh();
        repaint();
      }

      void resized() override {
        auto bounds = getLocalBounds().reduced(4, 5);
        view_.setBounds(bounds);
        int height = static_cast<int>(rows_.size()) * (OscillatorRow::kHeight + 2);
        int width = bounds.getWidth() - (height > bounds.getHeight() ? 8 : 0);
        list_.setSize(std::max(1, width), std::max(height, 1));
        for (size_t i = 0; i < rows_.size(); ++i)
          rows_[i]->setBounds(0, static_cast<int>(i) * (OscillatorRow::kHeight + 2), width, OscillatorRow::kHeight);
      }

      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        if (rows_.empty()) {
          g.setFont(fonts::label(13.0f));
          g.setColour(kNote);
          g.drawText("No oscillators in this patch", getLocalBounds(), juce::Justification::centred);
        }
      }

    private:
      UiContext& context_;
      juce::Viewport view_;
      juce::Component list_;
      std::vector<std::unique_ptr<OscillatorRow>> rows_;
      std::string signature_ = "?";
  };

  // ---------------------------------------------------------------- voice

  class AdvancedPage::Voices : public Box {
    public:
      using Box::Box;

      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        hits_.clear();
        heading(g, "VOICE");
        const patch::VoiceSettings& voice = context_.patch().voice;
        float width = static_cast<float>(getWidth());
        // Four values with their names underneath share the height above the toggles.
        float top = 40.0f, bottom = getHeight() - 38.0f;
        float each = (bottom - top) / 4.0f;
        auto item = [&](int index, const juce::String& value, const char* name) {
          juce::Rectangle<float> area(0.0f, top + each * index, width, each);
          g.setFont(fonts::light(16.0f));
          g.setColour(skin::kBodyText);
          g.drawFittedText(value, area.withHeight(22.0f).reduced(26.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
          g.setFont(fonts::label(11.5f));
          g.drawText(name, area.withTrimmedTop(22.0f).withHeight(16.0f), juce::Justification::centred);
          return area.withHeight(40.0f);
        };
        auto polyphony = item(0, juce::String(voice.polyphony), "POLYPHONY");
        auto left = polyphony.withWidth(22.0f).withHeight(22.0f).withX(width * 0.5f - 46.0f);
        auto right = left.withX(width * 0.5f + 24.0f);
        skin::drawChevron(g, left.reduced(4.0f), false, colours::kText, true);
        skin::drawChevron(g, right.reduced(4.0f), true, colours::kText, true);
        hit(left.expanded(6.0f), [this] { step(-1); });
        hit(right.expanded(6.0f), [this] { step(1); });
        int priority = juce::jlimit(0, graph::VoiceAllocator::kNumVoicePriorities - 1, voice.priority);
        hit(item(1, kPriorities[priority], "NOTE PRIORITY"), [this] { priorityMenu(); });
        hit(item(2, voice.override_mode == graph::VoiceAllocator::kSteal ? "Steal" : "Kill", "VOICE OVERRIDE"), [this] {
          set([](patch::VoiceSettings& v) {
            v.override_mode = v.override_mode == graph::VoiceAllocator::kSteal ? graph::VoiceAllocator::kKill
                                                                              : graph::VoiceAllocator::kSteal;
          });
        });
        juce::String tuning = tuningName();
        hit(item(3, tuning.isEmpty() ? juce::String("12-TET") : tuning, "TUNING"), [this] { tuningMenu(); });
        auto toggles = juce::Rectangle<float>(0.0f, getHeight() - 32.0f, width, 22.0f).reduced(16.0f, 0.0f);
        auto toggle = [&](juce::Rectangle<float> area, const char* text, bool on, std::function<void()> action) {
          g.setFont(fonts::label(12.0f));
          g.setColour(on ? colours::kModulation : kNote);
          g.drawText(text, area, juce::Justification::centred);
          hit(area, std::move(action));
        };
        toggle(toggles.removeFromLeft(toggles.getWidth() * 0.5f), "LEGATO", voice.legato,
               [this] { set([](patch::VoiceSettings& v) { v.legato = !v.legato; }); });
        toggle(toggles, "MPE", voice.mpe, [this] { set([](patch::VoiceSettings& v) { v.mpe = !v.mpe; }); });
      }

    private:
      void set(std::function<void(patch::VoiceSettings&)> edit) {
        patch::VoiceSettings changed = context_.patch().voice;
        edit(changed);
        context_.check(context_.editor().setVoice(changed));
      }
      void step(int direction) {
        set([direction](patch::VoiceSettings& v) { v.polyphony = juce::jlimit(1, kMaxActivePolyphony, v.polyphony + direction); });
      }
      void priorityMenu() {
        juce::PopupMenu menu;
        int current = context_.patch().voice.priority;
        juce::Component::SafePointer<Voices> safe(this);
        for (int i = 0; i < graph::VoiceAllocator::kNumVoicePriorities; ++i)
          menu.addItem(kPriorities[i], true, i == current, [safe, i] {
            if (safe != nullptr) {
              safe->set([i](patch::VoiceSettings& v) { v.priority = i; });
              safe->repaint();
            }
          });
        menu.showMenuAsync(juce::PopupMenu::Options());
      }
      void tuningMenu() {
        juce::PopupMenu menu;
        juce::String name = tuningName();
        juce::Component::SafePointer<Voices> safe(this);
        menu.addSectionHeader(name.isEmpty() ? juce::String("12-TET (default)") : name);
        menu.addItem("Load Tuning File...", [safe] {
          if (safe != nullptr)
            safe->loadTuning();
        });
        menu.addItem("Default (12-TET)", !name.isEmpty(), false, [safe] {
          if (safe != nullptr) {
            safe->setTuning(json());
            safe->repaint();
          }
        });
        menu.showMenuAsync(juce::PopupMenu::Options());
      }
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

  // ---------------------------------------------------------------- oversampling

  class AdvancedPage::Oversampling : public Box {
    public:
      using Box::Box;
      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        hits_.clear();
        heading(g, "OVERSAMPLING");
        static const char* kNames[] = { "1x (Draft)", "2x (Recommended)", "4x (High CPU)", "8x (Ultra CPU)" };
        int current = context_.patch().voice.oversampling;
        float top = 40.0f;
        float each = (getHeight() - top - 8.0f) / 4.0f;
        UiContext& context = context_;
        g.setFont(fonts::label(13.0f));
        for (int i = 0; i < 4; ++i) {
          juce::Rectangle<float> area(0.0f, top + each * i, static_cast<float>(getWidth()), each);
          g.setColour((1 << i) == current ? colours::kModulation : kLabel);
          g.drawText(kNames[i], area, juce::Justification::centred);
          hit(area, [&context, i] { context.setOversampling(1 << i); });
        }
      }
  };

  // ---------------------------------------------------------------- analysis

  // The output as a waveform and as a spectrum, read from the host's tap while on screen.
  class AdvancedPage::Analysis : public juce::Component, private juce::Timer {
    public:
      explicit Analysis(UiContext& context) : context_(context) { amplitudes_.fill(1e-6f); }
      ~Analysis() override { context_.host().setScopeEnabled(false); }

      void visibilityChanged() override { watch(); }
      void parentHierarchyChanged() override { watch(); }

      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        g.setFont(fonts::light(15.0f));
        g.setColour(skin::kBodyText);
        g.drawText("ANALYSIS", 0, 6, getWidth(), 24, juce::Justification::centred);
        g.setColour(kRule);
        g.fillRect(14, 34, getWidth() - 28, 1);
        auto area = getLocalBounds().toFloat().withTrimmedTop(44.0f).withTrimmedBottom(20.0f).reduced(14.0f, 0.0f);
        auto scope = area.removeFromTop((area.getHeight() - 6.0f) * 0.5f);
        area.removeFromTop(6.0f);
        auto spectrum = area;
        // The two displays are wells in a two-tone theme (their colours until the ticks below).
        std::optional<ScopedSurface> well;
        if (themeHasSurfaces())
          well.emplace(Surface::kDisplay);
        juce::Colour colour = colours::kAccent;

        // Oscilloscope: from a rising zero crossing, so a steady note stands still.
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(scope, 7.0f);
        g.setColour(themed(0x1ebbbbbb));
        g.fillRect(scope.getX(), scope.getCentreY(), scope.getWidth(), 1.0f);
        int start = 0;
        for (int i = 1; i < kWindow; ++i) {
          if (samples_[static_cast<size_t>(i - 1)] <= 0.0f && samples_[static_cast<size_t>(i)] > 0.0f) {
            start = i;
            break;
          }
        }
        juce::Path wave;
        for (int i = 0; i < kShown; ++i) {
          float value = juce::jlimit(-1.0f, 1.0f, samples_[static_cast<size_t>(start + i)]);
          float x = scope.getX() + scope.getWidth() * i / (kShown - 1);
          float y = scope.getCentreY() - value * scope.getHeight() * 0.46f;
          if (i == 0)
            wave.startNewSubPath(x, y);
          else
            wave.lineTo(x, y);
        }
        g.setColour(colour);
        g.strokePath(wave, juce::PathStrokeType(1.4f));

        // Spectrum: a filled curve on a log scale from 20 Hz to 20 kHz, -50 to 0 dB, tilted
        // up 3 dB an octave so a natural roll-off reads level.
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(spectrum, 7.0f);
        g.setColour(themed(0x1abbbbbb));
        for (float frequency : { 100.0f, 1000.0f, 10000.0f })
          g.fillRect(spectrum.getX() + spectrum.getWidth() * position(frequency), spectrum.getY(), 1.0f, spectrum.getHeight());
        {
          juce::Graphics::ScopedSaveState state(g);
          juce::Path clip;
          clip.addRoundedRectangle(spectrum, 7.0f);
          g.reduceClipRegion(clip);
          const float octaves = std::log2(1000.0f);
          juce::Path curve;
          for (int i = 0; i < kPoints; ++i) {
            float t = static_cast<float>(i) / (kPoints - 1);
            float db = 20.0f * std::log10(std::max(1e-6f, amplitudes_[static_cast<size_t>(i)])) + t * octaves * 3.0f;
            float level = juce::jlimit(-0.05f, 1.0f, (db + 50.0f) / 50.0f);
            float x = spectrum.getX() + spectrum.getWidth() * t;
            float y = spectrum.getBottom() - level * spectrum.getHeight();
            if (i == 0)
              curve.startNewSubPath(x, y);
            else
              curve.lineTo(x, y);
          }
          juce::Path fill(curve);
          fill.lineTo(spectrum.getRight(), spectrum.getBottom() + 4.0f);
          fill.lineTo(spectrum.getX(), spectrum.getBottom() + 4.0f);
          fill.closeSubPath();
          g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.45f), 0.0f, spectrum.getY(), colour.withAlpha(0.08f), 0.0f,
                                                 spectrum.getBottom(), false));
          g.fillPath(fill);
          g.setColour(colour);
          g.strokePath(curve, juce::PathStrokeType(1.4f));
        }
        well.reset();
        g.setFont(fonts::label(9.5f));
        g.setColour(kNote);
        auto ticks = spectrum.withY(spectrum.getBottom() + 2.0f).withHeight(14.0f);
        g.drawText("20 Hz", ticks, juce::Justification::centredLeft);
        g.drawText("20 k", ticks, juce::Justification::centredRight);
        g.drawText("1 k", ticks.withX(spectrum.getX() + spectrum.getWidth() * position(1000.0f) - 20.0f).withWidth(40.0f),
                   juce::Justification::centred);
      }

    private:
      static constexpr int kOrder = 13;
      static constexpr int kFft = 1 << kOrder; // 8192: enough bins to resolve the bass
      static constexpr int kWindow = kFft - 1024; // where the scope looks for its trigger
      static constexpr int kShown = 1024;
      static constexpr int kPoints = 200;

      static float position(float frequency) { return std::log(frequency / 20.0f) / std::log(1000.0f); }

      void watch() {
        bool showing = isShowing();
        context_.host().setScopeEnabled(showing);
        if (showing)
          startTimerHz(30);
        else
          stopTimer();
      }

      void timerCallback() override {
        context_.host().readScope(samples_.data(), static_cast<int>(samples_.size()));
        // The newest 2048 samples, Hann windowed, through an in-place radix-2 FFT.
        std::vector<float>& real = real_;
        std::vector<float>& imaginary = imaginary_;
        const float* newest = samples_.data() + samples_.size() - kFft;
        for (int i = 0; i < kFft; ++i) {
          float window = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * i / (kFft - 1));
          real[static_cast<size_t>(i)] = newest[i] * window;
          imaginary[static_cast<size_t>(i)] = 0.0f;
        }
        for (int i = 1, j = 0; i < kFft; ++i) {
          int bit = kFft >> 1;
          for (; j & bit; bit >>= 1)
            j ^= bit;
          j ^= bit;
          if (i < j) {
            std::swap(real[static_cast<size_t>(i)], real[static_cast<size_t>(j)]);
            std::swap(imaginary[static_cast<size_t>(i)], imaginary[static_cast<size_t>(j)]);
          }
        }
        for (int length = 2; length <= kFft; length <<= 1) {
          float angle = -2.0f * juce::MathConstants<float>::pi / length;
          float step_real = std::cos(angle), step_imaginary = std::sin(angle);
          for (int i = 0; i < kFft; i += length) {
            float w_real = 1.0f, w_imaginary = 0.0f;
            for (int k = 0; k < length / 2; ++k) {
              size_t a = static_cast<size_t>(i + k), b = static_cast<size_t>(i + k + length / 2);
              float t_real = real[b] * w_real - imaginary[b] * w_imaginary;
              float t_imaginary = real[b] * w_imaginary + imaginary[b] * w_real;
              real[b] = real[a] - t_real;
              imaginary[b] = imaginary[a] - t_imaginary;
              real[a] += t_real;
              imaginary[a] += t_imaginary;
              float next = w_real * step_real - w_imaginary * step_imaginary;
              w_imaginary = w_real * step_imaginary + w_imaginary * step_real;
              w_real = next;
            }
          }
        }
        // Each point takes the loudest bin it covers. Loud bins follow at once and quiet
        // ones slowly: the step is 0.008 x dB above -60, between 0.06 and 1, a frame at 60 Hz.
        double rate = std::max(8000.0, context_.host().sampleRate());
        for (int point = 0; point < kPoints; ++point) {
          double low = 20.0 * std::pow(1000.0, static_cast<double>(point) / kPoints);
          double high = 20.0 * std::pow(1000.0, static_cast<double>(point + 1) / kPoints);
          double exact = low * kFft / rate;
          int first = juce::jlimit(1, kFft / 2 - 2, static_cast<int>(exact));
          int last = juce::jlimit(first, kFft / 2 - 2, static_cast<int>(high * kFft / rate));
          auto magnitude = [&](int bin) { return std::hypot(real[static_cast<size_t>(bin)], imaginary[static_cast<size_t>(bin)]); };
          // Between bins (the bass), interpolate; across several, take the loudest.
          float fraction = static_cast<float>(exact - first);
          float peak = last == first ? magnitude(first) + (magnitude(first + 1) - magnitude(first)) * juce::jlimit(0.0f, 1.0f, fraction)
                                     : 0.0f;
          for (int bin = first; bin <= last && last > first; ++bin)
            peak = std::max(peak, magnitude(bin));
          float amplitude = std::max(1e-6f, 4.0f * peak / kFft); // 2/N, doubled for the window
          float& shown = amplitudes_[static_cast<size_t>(point)];
          float octave = static_cast<float>(point) / kPoints * std::log2(1000.0f);
          float db = 20.0f * std::log10(std::max(amplitude, shown) / 0.001f) + octave * 3.0f;
          float step = juce::jlimit(0.06f, 1.0f, 0.008f * db);
          step = 1.0f - (1.0f - step) * (1.0f - step);
          shown = std::max(1e-6f, shown + (amplitude - shown) * step);
        }
        repaint();
      }

      UiContext& context_;
      std::array<float, kFft> samples_{};
      std::array<float, kPoints> amplitudes_{};
      std::vector<float> real_ = std::vector<float>(kFft), imaginary_ = std::vector<float>(kFft);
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
        // Name and author share a line; the comments take what is left above the tags.
        int x = 96, right = getWidth() - 14;
        int half = (right - x - 70) / 2;
        name_.setBounds(x, 43, half, 26);
        author_.setBounds(right - half, 43, half, 26);
        comments_.setBounds(x, 79, right - x, std::max(30, getHeight() - 79 - 110));
      }

      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        begin(g, "PRESET");
        label(g, 46, "Name");
        g.drawText("AUTHOR", author_.getX() - 56, 46, 52, 20, juce::Justification::centredLeft);
        label(g, 82, "Comments");
        int tags_y = comments_.getBottom() + 12;
        label(g, tags_y + 1, "Tags");
        // Chips: the common tags, then any others the patch carries.
        std::vector<std::string> all(std::begin(kCommonTags), std::end(kCommonTags));
        const std::vector<std::string>& tags = context_.patch().tags;
        for (const std::string& tag : tags)
          if (std::find(all.begin(), all.end(), tag) == all.end())
            all.push_back(tag);
        float x = 96.0f, y = static_cast<float>(tags_y), right = getWidth() - 14.0f;
        g.setFont(fonts::label(10.5f));
        auto chip = [&](const juce::String& text, bool on, bool plain, std::function<void()> action) {
          float width = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 18.0f;
          if (x + width > right) {
            x = 96.0f;
            y += 25.0f;
          }
          juce::Rectangle<float> area(x, y, width, 20.0f);
          if (!plain) {
            g.setColour(on ? themed(0xff4a3a1f) : colours::kDisplay);
            g.fillRoundedRectangle(area, 10.0f);
          }
          g.setColour(plain ? kNote : on ? colours::kModulation : kLabel);
          g.drawText(text, area, juce::Justification::centred);
          hit(area, std::move(action));
          x += width + 5.0f;
        };
        for (const std::string& tag : all) {
          bool on = std::find(tags.begin(), tags.end(), tag) != tags.end();
          chip(juce::String(tag).toUpperCase(), on, false, [this, tag] { toggleTag(tag); });
        }
        chip("+ TAG", false, true, [this] { addTag(); });
        int below = getHeight() - 42;
        rule(g, below);
        label(g, below + 12, "File");
        g.setFont(fonts::label(13.0f));
        g.setColour(kNote);
        juce::String file = context_.current_preset == juce::File() ? juce::String("Not saved yet")
                                                                    : context_.current_preset.getFullPathName();
        g.drawFittedText(file, 96, below + 12, getWidth() - 110, 20, juce::Justification::centredLeft, 1, 0.6f);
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
        window->setLookAndFeel(&getLookAndFeel()); // ours, not the default a window would take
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
        hits_.clear();
        const patch::Patch& patch = context_.patch();
        UiContext& context = context_;
        // Two lists side by side: MIDI controllers, then host automation.
        int middle = getWidth() / 2;
        g.setColour(kRule);
        g.fillRect(middle, 12, 1, getHeight() - 24);
        int rows = std::max(1, (getHeight() - 64 - 40) / 26);
        auto column = [&](int x, int width, const char* title, const char* first) {
          g.setFont(fonts::label(11.0f));
          g.setColour(skin::kBodyText);
          g.drawText(title, x + 18, 8, width - 36, 20, juce::Justification::centredLeft);
          g.setColour(kRule);
          g.fillRect(x + 14, 34, width - 28, 1);
          g.setFont(fonts::label(10.0f));
          g.setColour(kLabel);
          g.drawText(first, x + 18, 42, 40, 16, juce::Justification::centredLeft);
          g.drawText("CONTROLS", x + 60, 42, 120, 16, juce::Justification::centredLeft);
        };
        auto row = [&](int x, int width, int y, const juce::String& first, juce::Colour ink, const juce::String& target,
                       std::function<void()> remove) {
          g.setFont(fonts::label(13.0f));
          g.setColour(ink);
          g.drawText(first, x + 18, y, 38, 22, juce::Justification::centredLeft);
          g.setColour(skin::kBodyText);
          g.drawFittedText(target, x + 60, y, width - 60 - 40, 22, juce::Justification::centredLeft, 1, 0.75f);
          g.setColour(kNote);
          g.setFont(fonts::label(15.0f));
          juce::Rectangle<float> cross(x + width - 36.0f, static_cast<float>(y), 20.0f, 22.0f);
          g.drawText(juce::String::fromUTF8("\xc3\x97"), cross, juce::Justification::centred);
          hit(cross, std::move(remove));
        };
        auto footnote = [&](int x, int width, const juce::String& text) {
          g.setFont(fonts::label(10.5f));
          g.setColour(kNote);
          g.drawFittedText(text, x + 18, getHeight() - 36, width - 36, 26, juce::Justification::centredLeft, 2, 0.85f);
        };

        column(0, middle, "MIDI CONTROLLERS", "CC");
        if (!patch.midi_map.empty())
          textButton(g, { middle - 84.0f, 8.0f, 70.0f, 20.0f }, "Clear all", false, juce::Justification::centredRight, [&context] {
            std::vector<patch::MidiMapping> all = context.patch().midi_map;
            context.editor().beginGesture();
            for (const patch::MidiMapping& mapping : all)
              context.editor().clearMidiMapping(mapping.target);
            context.editor().endGesture();
          });
        int y = 62;
        int shown = 0;
        for (const patch::MidiMapping& mapping : patch.midi_map) {
          if (shown == rows)
            break;
          std::string target = mapping.target;
          juce::String name = controllerName(mapping.cc);
          row(0, middle, y, juce::String(mapping.cc), colours::kModulation,
              describeTarget(patch, mapping.target) + (name.isEmpty() ? juce::String() : "   (" + name + ")"),
              [&context, target] { context.check(context.editor().clearMidiMapping(target)); });
          y += 26;
          ++shown;
        }
        int more = static_cast<int>(patch.midi_map.size()) - shown;
        footnote(0, middle, more > 0 ? juce::String(more) + " more not shown"
                                     : juce::String("Right-click any control and choose MIDI Learn to add one"));

        // Host automation: the used slots, then the first free one to fill.
        column(middle, getWidth() - middle, "HOST AUTOMATION", "SLOT");
        int width = getWidth() - middle;
        y = 62;
        int free_slot = -1;
        int used = 0, hidden = 0;
        for (int slot = 0; slot < patch::kNumAutomationSlots; ++slot) {
          const std::string& target = patch.automation_slots[static_cast<size_t>(slot)];
          if (target.empty()) {
            if (free_slot < 0)
              free_slot = slot;
            continue;
          }
          if (used >= rows - 1) {
            ++hidden;
            continue;
          }
          row(middle, width, y, juce::String(slot + 1), kLabel, describeTarget(patch, target),
              [&context, slot] { context.check(context.editor().setAutomationSlot(slot, {})); });
          hit({ middle + 18.0f, static_cast<float>(y), width - 60.0f, 22.0f }, [this, slot] { chooseSlot(slot); });
          y += 26;
          ++used;
        }
        if (free_slot >= 0) {
          g.setFont(fonts::label(13.0f));
          g.setColour(themed(0xff55585e));
          g.drawText(juce::String(free_slot + 1), middle + 18, y, 38, 22, juce::Justification::centredLeft);
          g.setColour(kLabel);
          g.setFont(fonts::label(11.0f));
          g.drawText("+ CHOOSE A CONTROL", middle + 60, y, 200, 22, juce::Justification::centredLeft);
          hit({ middle + 18.0f, static_cast<float>(y), width - 36.0f, 22.0f }, [this, free_slot] { chooseSlot(free_slot); });
        }
        footnote(middle, width, hidden > 0 ? juce::String(hidden) + " more not shown"
                                           : juce::String::fromUTF8("Slots appear in the host as Automation 1, 2, 3\xe2\x80\xa6"));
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
    oscillators_ = std::make_unique<Oscillators>(context);
    voices_ = std::make_unique<Voices>(context);
    oversampling_ = std::make_unique<Oversampling>(context);
    analysis_ = std::make_unique<Analysis>(context);
    info_ = std::make_unique<Info>(context);
    controllers_ = std::make_unique<Controllers>(context);
    for (juce::Component* part : { static_cast<juce::Component*>(oscillators_.get()), static_cast<juce::Component*>(voices_.get()),
                                   static_cast<juce::Component*>(oversampling_.get()),
                                   static_cast<juce::Component*>(analysis_.get()), static_cast<juce::Component*>(info_.get()),
                                   static_cast<juce::Component*>(controllers_.get()) })
      addAndMakeVisible(*part);
  }

  AdvancedPage::~AdvancedPage() = default;

  void AdvancedPage::refresh() {
    oscillators_->refresh();
    voices_->repaint();
    oversampling_->repaint();
    info_->load();
    controllers_->repaint();
  }

  void AdvancedPage::resized() {
    // The design's proportions. Left (60%): oscillators over voice, oversampling and
    // analysis. Right: the preset's details over the controllers.
    auto bounds = getLocalBounds().reduced(3);
    auto left = bounds.removeFromLeft(bounds.getWidth() * 60 / 100);
    bounds.removeFromLeft(3);
    oscillators_->setBounds(left.removeFromTop(left.getHeight() * 455 / 1000));
    left.removeFromTop(3);
    int width = left.getWidth();
    voices_->setBounds(left.removeFromLeft(width * 275 / 1000));
    left.removeFromLeft(3);
    oversampling_->setBounds(left.removeFromLeft(width * 203 / 1000));
    left.removeFromLeft(3);
    analysis_->setBounds(left);
    info_->setBounds(bounds.removeFromTop(bounds.getHeight() * 48 / 100));
    bounds.removeFromTop(3);
    controllers_->setBounds(bounds);
  }

  void AdvancedPage::paint(juce::Graphics&) { }
} // namespace modulith::ui2
