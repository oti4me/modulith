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

#include "fm6_drawer.h"

#include "tuning.h"

namespace modulith::ui2 {
  namespace {
    constexpr int kTopBarHeight = 44;

    const std::vector<std::pair<std::string, juce::String>> kSourceTypes = { { "gen.wavetable", "Wavetable" },
                                                                             { "gen.analog", "Analog" },
                                                                             { "gen.sampler", "Sampler" },
                                                                             { "gen.noise", "Noise" },
                                                                             { "gen.sine", "Sine" },
                                                                             { "gen.fm", "FM" },
                                                                             { "gen.fm6", "6-Op FM" },
                                                                             { "gen.string", "String" },
                                                                             { "gen.modal", "Modal" },
                                                                             { "gen.alias", "Alias" },
                                                                             { "gen.grain", "Granular" },
                                                                             { "gen.twist", "Twist" },
                                                                             { "gen.input", "Audio Input" },
                                                                             { "gen.multi", "Multisample" },
                                                                             { "gen.spectral", "Spectral" },
                                                                             { "gen.harmonic", "Harmonic" } };
    const std::vector<std::pair<std::string, juce::String>> kInsertTypes = {
      // One filter: its model (analog, ladder, comb...) is chosen on its panel.
      { "filter.analog", "Filter" },
      { "insert.distortion", "Distortion" },  { "insert.eq", "EQ" },
      { "insert.filters", "Filter Block" },
      { "insert.tableshaper", "Table Shaper" }, { "insert.tablefilter", "Table Filter" },
    };
    const std::vector<std::pair<std::string, juce::String>> kEffectTypes = {
      { "fx.reverb", "Reverb" },
      { "fx.delay", "Delay" },
      { "fx.chorus", "Chorus" },
      { "fx.flanger", "Flanger" },
      { "fx.phaser", "Phaser" },
      { "fx.distortion", "Distortion" },
      { "fx.compressor", "Compressor" },
      { "fx.limiter", "Limiter" },
      { "fx.eq", "EQ" },
      { "fx.filter.analog", "Filter" },
      { "fx.tableshaper", "Table Shaper" },
      { "fx.tablefilter", "Table Filter" },
    };
    // The less-used effects, under "More".
    const std::vector<std::pair<std::string, juce::String>> kMoreEffectTypes = {
      { "fx.parametric", "Parametric EQ" },
      { "fx.graphic", "Graphic EQ" },
      { "fx.conditioner", "Conditioner" },
      { "fx.shifter", "Frequency Shifter" },
      { "fx.rotary", "Rotary Speaker" },
      { "fx.ringmod", "Ring Modulator" },
      { "fx.midside", "Mid/Side" },
      { "fx.combs", "Comb Bank" },
      { "fx.resonator", "Resonator" },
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
        items_.push_back({ { panel.get() }, 0, 1, group_ });
        panels_.push_back(std::move(panel));
        return result;
      }

      // Flush: panels without gaps, a line after each (they meet the frame around the column).
      void setFlush(bool flush) { flush_ = flush; }

      // What is added from here on belongs together (a generator: its caption, sources and
      // inserts): the column frames it and leaves a gap before the next group.
      void beginGroup() { ++group_; }

      // Panels side by side, `per_row` to a row.
      void addPanelRow(std::vector<std::unique_ptr<ModulePanel>> panels, int per_row) {
        Item item;
        item.per_row = per_row;
        item.group = group_;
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
        items_.push_back({ { component.get() }, height, 1, group_ });
        owned_.push_back(std::move(component));
        return result;
      }

      juce::TextButton& addButton(const juce::String& text) {
        auto button = std::make_unique<juce::TextButton>(text);
        return addFixed(std::move(button), 28);
      }

      int layout(int full_width) {
        constexpr int kPad = 3; // the reference skin's padding
        constexpr int kInset = 4; // a group's frame to its contents
        constexpr int kGroupGap = 12; // between one group and the next
        int y = 0;
        fillers_.clear();
        groups_.clear();
        dividers_.clear();
        headers_.clear();
        int group = -1;
        int group_top = 0;
        int parts = 0; // placed so far in the group
        auto closeGroup = [&] {
          if (group < 0)
            return;
          y += kInset - kPad;
          groups_.push_back({ 0, group_top, full_width, y - group_top });
          // A generator shown as its caption alone: the band is the whole plate.
          if (parts == 1)
            headers_.push_back({ { 1, group_top + 1, full_width - 2, y - group_top - 2 }, true });
          y += kGroupGap;
        };
        for (Item& item : items_) {
          bool continues = item.group == group && group >= 0;
          if (item.group != group) {
            closeGroup();
            group = item.group;
            group_top = y;
            parts = 0;
            if (group >= 0)
              y += kInset;
          }
          // Inside a generator: its caption is a header band with a line across under it (as
          // the lanes' header beside it); a fainter, shorter line between one part and the next.
          if (continues && parts == 1) {
            headers_.push_back({ { 1, group_top + 1, full_width - 2, y - 2 - group_top - 1 }, false });
            dividers_.push_back({ 1, y - 2, full_width - 2, 1 });
          }
          else if (continues)
            dividers_.push_back({ kInset + 6, y - 2, full_width - 2 * kInset - 12, 1 });
          parts++;
          int left = group >= 0 ? kInset : 0;
          int width = full_width - 2 * left;
          if (item.fixed > 0) {
            item.row[0]->setBounds(left, y, width, item.fixed);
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
              int x = left + static_cast<int>(i - start) * (cell + kPad);
              panel->setBounds(x, y, per_row == 1 ? width : cell, height);
              row_height = std::max(row_height, height);
            }
            // An unfilled cell in the row is plain body, not a hole.
            size_t in_row = std::min(item.row.size() - start, static_cast<size_t>(per_row));
            if (per_row > 1 && in_row < static_cast<size_t>(per_row)) {
              int x = left + static_cast<int>(in_row) * (cell + kPad);
              fillers_.push_back({ x, y, left + width - x, row_height });
            }
            if (flush_) {
              dividers_.push_back({ left, y + row_height, width, 1 });
              y += row_height + 1;
            }
            else
              y += row_height + kPad;
          }
        }
        closeGroup();
        return group >= 0 ? y - kGroupGap : y;
      }

      void paint(juce::Graphics& g) override {
        // Each group sits on its own slightly raised plate with a firm edge, so one sound
        // source and what belongs to it reads apart from the next.
        for (const auto& group : groups_) {
          auto plate = group.toFloat().reduced(0.5f);
          g.setColour(themed(0xff2a2c31));
          g.fillRoundedRectangle(plate, 6.0f);
          g.setColour(themed(0xff121315));
          g.drawRoundedRectangle(plate, 6.0f, 1.0f);
          g.setColour(themed(0x14d07f14));
          g.drawRoundedRectangle(plate.reduced(1.0f), 5.0f, 1.0f);
        }
        g.setColour(skin::kBody);
        for (const auto& filler : fillers_)
          g.fillRect(filler);
        // A two-tone theme's caption bands are its caps.
        bool two_tone = themeHasSurfaces();
        juce::Colour band_colour;
        {
          ScopedSurface caps(Surface::kCap);
          band_colour = two_tone ? juce::Colour(skin::kBody) : themed(0x0ebbbbbb);
        }
        g.setColour(band_colour);
        for (const auto& header : headers_) {
          auto band = header.area.toFloat();
          juce::Path shape;
          shape.addRoundedRectangle(band.getX(), band.getY(), band.getWidth(), band.getHeight(), 5.5f, 5.5f, true, true, header.whole,
                                    header.whole);
          g.fillPath(shape);
        }
        g.setColour(themed(0xff1c1d20));
        for (const auto& divider : dividers_)
          g.fillRect(divider);
      }

      void track(ParamControl* control) { tracked_.push_back(control); }
      // Panels living inside a fixed row (a generator's inserts): refreshed and metered too.
      void trackPanel(ModulePanel* panel) { row_panels_.push_back(panel); }

      void refresh() {
        for (auto& panel : panels_)
          panel->refresh();
        for (ParamControl* control : tracked_)
          control->refresh();
        for (ModulePanel* panel : row_panels_)
          panel->refresh();
      }

      void updateMeters() {
        for (ModulePanel* panel : row_panels_)
          panel->updateMeter();
        for (auto& panel : panels_)
          panel->updateMeter();
      }
      void animate() {
        for (ModulePanel* panel : row_panels_)
          panel->animate();
        for (auto& panel : panels_)
          panel->animate();
      }

    private:
      struct Item {
          std::vector<juce::Component*> row;
          int fixed = 0;
          int per_row = 1;
          int group = -1; // -1: on its own
      };
      int group_ = -1;
      bool flush_ = false;
      std::vector<juce::Rectangle<int>> groups_;
      std::vector<juce::Rectangle<int>> dividers_;
      struct Header {
          juce::Rectangle<int> area;
          bool whole; // the caption is all there is of the generator
      };
      std::vector<Header> headers_;
      std::vector<Item> items_;
      std::vector<juce::Rectangle<int>> fillers_;
      std::vector<ParamControl*> tracked_;
      std::vector<ModulePanel*> row_panels_;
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
            // The arrow stays the same size however large its clickable area is.
            bounds = bounds.withSizeKeepingCentre(std::min(bounds.getWidth(), 24.0f), std::min(bounds.getHeight(), 22.0f));
            skin::drawChevron(g, bounds, getButtonText() == ">",
                              highlighted ? colours::kBrightText : colours::kText);
            return;
          }
          g.setFont(fonts::label(juce::jlimit(10.0f, 13.0f, bounds.getHeight() * 0.5f)));
          g.drawFittedText(getButtonText().toUpperCase(), getLocalBounds(), juce::Justification::centred, 1, 0.7f);
        }
    };

    // A generator's caption line: its name, where it goes, its level, and the tucked-away
    // "+" (add a source or an insert) and options.
    class Caption : public juce::Component {
      public:
        Caption(UiContext& context, juce::String name, juce::String route, const patch::Module& fader) :
            name_(std::move(name)), route_(std::move(route)) {
          if (const graph::NodeType* type = graph::findNodeType(fader.type)) {
            for (const graph::ParamSpec& spec : type->params) {
              if (spec.name == "gain") {
                level = std::make_unique<ParamControl>(context, fader.id, spec, skin::theme(fader.type).arc);
                level->setStyle(ParamControl::Style::kHSlider);
                level->setFaderLook();
                addAndMakeVisible(*level);
              }
            }
          }
          add.setTooltip("Add a source or an insert");
          options.setTooltip("Routing and options");
          addAndMakeVisible(add);
          addAndMakeVisible(options);
        }
        // On its header band: the caps' colours, for it and what is in it.
        void paintOverChildren(juce::Graphics&) override { setSurface(previous_surface_); }
        Surface previous_surface_ = Surface::kDeck;
        void paint(juce::Graphics& g) override {
          previous_surface_ = currentSurface();
          setSurface(Surface::kCap);
          auto bounds = getLocalBounds().reduced(10, 0);
          g.setFont(fonts::label(11.0f));
          g.setColour(themed(0xffa66c1a));
          juce::String name = name_.toUpperCase();
          int name_width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), name)) + 12;
          g.drawText(name, bounds.removeFromLeft(name_width), juce::Justification::centredLeft);
          g.setColour(themed(0xff9a9ca0));
          int route_end = level ? level->getX() - 50 : add.getX() - 8;
          g.drawText(route_, bounds.withRight(std::max(bounds.getX(), route_end)), juce::Justification::centredLeft);
          if (level)
            g.drawText("LEVEL", level->getX() - 44, 0, 38, getHeight(), juce::Justification::centredRight);
        }
        void resized() override {
          auto bounds = getLocalBounds().reduced(8, 0);
          options.setBounds(bounds.removeFromRight(18).withSizeKeepingCentre(14, 14));
          bounds.removeFromRight(8);
          add.setBounds(bounds.removeFromRight(18).withSizeKeepingCentre(12, 12));
          bounds.removeFromRight(8);
          if (collapse) {
            collapse->setBounds(bounds.removeFromRight(18).withSizeKeepingCentre(14, 14));
            bounds.removeFromRight(8);
          }
          if (fold)
            fold->setBounds(bounds.removeFromRight(18).withSizeKeepingCentre(12, 12));
          if (envelope) {
            bounds.removeFromRight(8);
            envelope->setBounds(bounds.removeFromRight(24).withSizeKeepingCentre(24, 16));
          }
          bounds.removeFromRight(14);
          if (level)
            level->setBounds(bounds.removeFromRight(90).withSizeKeepingCentre(90, 12));
        }
        // Right-click on the caption: collapse or expand, and what "+" adds.
        void mouseDown(const juce::MouseEvent& event) override {
          if (event.mods.isPopupMenu() && onContext)
            onContext();
        }
        // Double-click collapses the generator to this caption, or opens it again.
        void mouseDoubleClick(const juce::MouseEvent& event) override {
          if (!event.mods.isPopupMenu() && onToggle)
            onToggle();
        }
        std::function<void()> onContext;
        std::function<void()> onToggle;
        std::unique_ptr<IconButton> collapse;
        // Shows or hides the amp envelope drawer; amber while the envelope is on.
        std::unique_ptr<IconButton> envelope;
        std::unique_ptr<ParamControl> level;
        // Shows or hides the generator's inserts (only when it has some).
        std::unique_ptr<IconButton> fold;
        IconButton add{ IconButton::Kind::kPlus };
        IconButton options{ IconButton::Kind::kDots };

      private:
        juce::String name_;
        juce::String route_;
    };


    // ---------------------------------------------------------------- Modulith FX overview
    // The colour each lane is shown in (A, B, C), and the master's.
    constexpr int kFxOverviewHeight = 184; // the overview row's height: the lists scroll within it

    juce::Colour laneColour(int index) {
      static const juce::uint32 kColours[] = { 0xff4fb6c4, 0xff9b7be0, 0xffd9a441 };
      return index < 0 ? juce::Colour(colours::kBrightText) : themed(kColours[index % 3]);
    }

    // A control for one of a module's parameters, by name (none if it has no such parameter).
    std::unique_ptr<ParamControl> controlFor(UiContext& context, const patch::Module& module, const std::string& name, juce::Colour colour) {
      if (const graph::NodeType* type = graph::findNodeType(module.type))
        for (const graph::ParamSpec& spec : type->params)
          if (spec.name == name)
            return std::make_unique<ParamControl>(context, module.id, spec, colour);
      return nullptr;
    }

    // The input: its gain beside a meter of what comes in (with its peak), then a send to
    // each lane (an empty slot for a lane not yet made).
    class FxInput : public juce::Component, private juce::Timer {
      public:
        explicit FxInput(UiContext& context) : context_(context) {
          const patch::Patch& patch = context.patch();
          gain_ = controlFor(context, patch.input, "gain", themed(0xffbbbbbb));
          if (gain_) {
            gain_->setStyle(ParamControl::Style::kKnob);
            gain_->setLabel("Gain");
            addAndMakeVisible(*gain_);
          }
          for (size_t i = 0; i < patch.lanes.size(); ++i) {
            auto send = controlFor(context, patch.lanes[i].send, "gain", laneColour(static_cast<int>(i)));
            if (!send)
              continue;
            send->setStyle(ParamControl::Style::kKnob);
            send->setLabel(juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)));
            send->setTooltip("How much of the input goes into " + juce::String(patch.lanes[i].name));
            addAndMakeVisible(*send);
            sends_.push_back(std::move(send));
          }
          startTimerHz(30);
        }
        void resized() override {
          auto area = getLocalBounds().withTrimmedLeft(kStrip).reduced(8, 6);
          auto top = area.removeFromTop(area.getHeight() / 2 - 2);
          if (gain_)
            gain_->setBounds(top.removeFromLeft(52).withSizeKeepingCentre(52, std::min(top.getHeight(), 70)));
          top.removeFromLeft(6);
          meter_ = top.withSizeKeepingCentre(top.getWidth(), 40);
          area.removeFromTop(4);
          divider_ = area.getY();
          area.removeFromTop(4);
          heading_ = area.removeFromTop(14);
          slots_.clear();
          int each = area.getWidth() / patch::kMaxEffectLanes;
          for (int i = 0; i < patch::kMaxEffectLanes; ++i) {
            juce::Rectangle<int> slot(area.getX() + i * each, area.getY(), each, area.getHeight());
            slots_.push_back(slot);
            if (i < static_cast<int>(sends_.size()))
              sends_[static_cast<size_t>(i)]->setBounds(slot.withSizeKeepingCentre(each, std::min(slot.getHeight(), 66)));
          }
        }
        void paint(juce::Graphics& g) override {
          auto bounds = getLocalBounds().toFloat();
          g.setColour(themed(0xff27292d));
          g.fillRoundedRectangle(bounds.reduced(0.5f), 5.0f);
          g.setColour(themed(0xff2e3135));
          g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.0f);
          auto strip = bounds.removeFromLeft(static_cast<float>(kStrip));
          juce::Path end;
          end.addRoundedRectangle(strip.getX() + 1.0f, strip.getY() + 1.0f, strip.getWidth() - 1.0f, strip.getHeight() - 2.0f, 4.5f, 4.5f, true, false, true, false);
          g.setColour(themed(0xff2f3136));
          g.fillPath(end);
          skin::drawVerticalText(g, "INPUT", strip.withTrimmedTop(8.0f).withTrimmedBottom(8.0f), fonts::light(12.0f), colours::kText);
          // The meter: what comes in, left over right, its peak in dB above, ticks under.
          auto meter = meter_.toFloat();
          auto label = meter.removeFromTop(13.0f);
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(10.0f));
          g.drawText("IN", label, juce::Justification::centredLeft);
          float loudest = std::max(level_[0], level_[1]);
          float db = 20.0f * std::log10(std::max(1e-5f, held_));
          g.setColour(db > -0.5f ? themed(0xffe0564a) : juce::Colour(colours::kText));
          g.drawText(held_ < 1e-4f ? juce::String::fromUTF8("-\xe2\x88\x9e") : juce::String(db, 1), label, juce::Justification::centredRight);
          (void)loudest;
          auto fillFor = [](float level) {
            float d = 20.0f * std::log10(std::max(1e-5f, level));
            return juce::jlimit(0.0f, 1.0f, (d + 48.0f) / 48.0f);
          };
          for (int side = 0; side < 2; ++side) {
            auto bar = meter.removeFromTop(6.0f);
            meter.removeFromTop(3.0f);
            g.setColour(themed(0xff1e2024));
            g.fillRoundedRectangle(bar, 2.0f);
            float fill = fillFor(level_[side]);
            juce::ColourGradient gradient(themed(0xff3aa65c), bar.getX(), 0.0f, themed(0xffd8b846), bar.getRight() - bar.getWidth() * 0.12f, 0.0f, false);
            g.setGradientFill(gradient);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * fill), 2.0f);
          }
          g.setColour(themed(0xff4a4d52));
          for (float tick : { -24.0f, -12.0f, -6.0f, 0.0f }) {
            float x = meter.getX() + meter.getWidth() * (tick + 48.0f) / 48.0f;
            g.fillRect(x - 0.5f, meter.getY(), 1.0f, 3.0f);
          }
          // Between the two halves, then the sends' heading and the empty slots.
          g.setColour(themed(0xff33363b));
          g.fillRect(static_cast<float>(kStrip + 8), static_cast<float>(divider_), bounds.getWidth() - 16.0f, 1.0f);
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(10.0f));
          g.drawText("SENDS", heading_, juce::Justification::centredLeft);
          for (size_t i = sends_.size(); i < slots_.size(); ++i) {
            auto slot = slots_[i].toFloat();
            auto circle = slot.withSizeKeepingCentre(30.0f, 30.0f).translated(0.0f, -8.0f);
            juce::Path ring;
            ring.addEllipse(circle);
            juce::Path dashed;
            const float dashes[] = { 3.0f, 3.0f };
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, ring, dashes, 2);
            g.setColour(themed(0xff44474c));
            g.fillPath(dashed);
            g.setColour(themed(0xff5a5d62));
            g.drawText(juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)), slot.withTrimmedTop(slot.getHeight() - 22.0f),
                       juce::Justification::centred);
          }
        }

      private:
        static constexpr int kStrip = 22;
        void timerCallback() override {
          float loudest = 0.0f;
          for (int side = 0; side < 2; ++side) {
            float value = 0.0f;
            context_.liveOutput(patch::kInputId, 0, value, side);
            level_[side] = std::max(value, level_[side] * 0.85f);
            loudest = std::max(loudest, value);
          }
          // The peak holds a moment, then falls.
          if (loudest >= held_) {
            held_ = loudest;
            hold_ticks_ = 45;
          }
          else if (hold_ticks_ > 0)
            hold_ticks_--;
          else
            held_ *= 0.9f;
          repaint(meter_.expanded(2));
        }
        UiContext& context_;
        std::unique_ptr<ParamControl> gain_;
        std::vector<std::unique_ptr<ParamControl>> sends_;
        std::vector<juce::Rectangle<int>> slots_;
        juce::Rectangle<int> meter_, heading_;
        int divider_ = 0;
        float level_[2] = { 0.0f, 0.0f };
        float held_ = 0.0f;
        int hold_ticks_ = 0;
    };

    // A lane's effects, in order, as rows: the list in a lane's column (scrolls when long).
    class FxEffectList : public juce::Component {
      public:
        static constexpr int kRow = 22, kGap = 3;
        FxEffectList(UiContext& context, std::string lane_id) : context_(context), lane_id_(std::move(lane_id)) { }
        std::function<void(const std::string& effect)> onEffect;
        const std::vector<patch::Module>& effects() const {
          const patch::Patch& patch = context_.patch();
          const patch::Lane* lane = patch.findLane(lane_id_);
          return lane ? lane->effects : patch.master.effects;
        }
        int height() const { return std::max(kRow, static_cast<int>(effects().size()) * (kRow + kGap) - kGap) + 4; }
        juce::Rectangle<int> row(int i) const { return { 0, 2 + i * (kRow + kGap), getWidth(), kRow }; }
        juce::Rectangle<int> removeArea(int i) const { return row(i).removeFromRight(22); }
        // Where a dragged effect would land: the gap before row `gap` (or after the last); -1 none.
        void setDropGap(int gap) {
          if (gap != drop_gap_) {
            drop_gap_ = gap;
            repaint();
          }
        }
        int gapAt(int y) const {
          int count = static_cast<int>(effects().size());
          return juce::jlimit(0, count, (y - 2 + (kRow + kGap) / 2) / (kRow + kGap));
        }
        void paint(juce::Graphics& g) override {
          const std::vector<patch::Module>& list = effects();
          if (list.empty()) {
            g.setColour(colours::kDimText);
            g.setFont(fonts::label(11.0f));
            g.drawText("Empty", getLocalBounds().withHeight(kRow), juce::Justification::centredLeft);
            return;
          }
          for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            const patch::Module& effect = list[static_cast<size_t>(i)];
            auto r = row(i);
            bool picked = effect.id == context_.layout().selected_effect;
            g.setColour(picked ? themed(0x405aa0e0) : hover_ == i ? themed(0xff383b41) : themed(0xff30333a));
            g.fillRoundedRectangle(r.toFloat(), 4.0f);
            if (picked) {
              g.setColour(themed(0xd05aa0e0));
              g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 4.0f, 1.0f);
            }
            g.setColour(effect.enabled ? skin::sectionColour(effect.type) : juce::Colour(colours::kDisabled));
            g.fillEllipse(static_cast<float>(r.getX() + 8), static_cast<float>(r.getCentreY() - 4), 8.0f, 8.0f);
            g.setColour(effect.enabled ? juce::Colour(colours::kText) : juce::Colour(colours::kDimText));
            g.setFont(fonts::label(12.0f));
            g.drawText(effect.name, r.withTrimmedLeft(24).withTrimmedRight(26), juce::Justification::centredLeft, true);
            // Remove: a small cross at the row's end, brighter under the pointer.
            auto cross = removeArea(i).toFloat().withSizeKeepingCentre(8.0f, 8.0f);
            g.setColour(hover_ == i && hover_remove_ ? juce::Colour(colours::kBrightText) : hover_ == i ? juce::Colour(colours::kText) : themed(0xff6a6c70));
            g.drawLine(cross.getX(), cross.getY(), cross.getRight(), cross.getBottom(), 1.3f);
            g.drawLine(cross.getX(), cross.getBottom(), cross.getRight(), cross.getY(), 1.3f);
          }
          if (drop_gap_ >= 0) {
            int y = drop_gap_ < static_cast<int>(list.size()) ? row(drop_gap_).getY() - 2 : row(static_cast<int>(list.size()) - 1).getBottom() + 1;
            g.setColour(colours::kBrightText);
            g.fillRoundedRectangle(0.0f, static_cast<float>(y - 1), static_cast<float>(getWidth()), 2.0f, 1.0f);
          }
        }
        int indexAt(juce::Point<int> at) const {
          for (int i = 0; i < static_cast<int>(effects().size()); ++i)
            if (row(i).contains(at))
              return i;
          return -1;
        }
        void mouseMove(const juce::MouseEvent& event) override {
          int over = indexAt(event.getPosition());
          bool remove = over >= 0 && removeArea(over).contains(event.getPosition());
          if (over != hover_ || remove != hover_remove_) {
            hover_ = over;
            hover_remove_ = remove;
            repaint();
          }
        }
        void mouseExit(const juce::MouseEvent&) override {
          hover_ = -1;
          hover_remove_ = false;
          repaint();
        }
        void mouseDown(const juce::MouseEvent&) override { dragged_ = false; }
        // Dragged: the effect goes where it is dropped (in this lane, another, or the master).
        void mouseDrag(const juce::MouseEvent& event) override {
          int index = indexAt(event.getMouseDownPosition());
          if (index < 0 || event.getDistanceFromDragStart() < 6 || removeArea(index).contains(event.getMouseDownPosition()))
            return;
          auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this);
          if (!container || container->isDragAndDropActive())
            return;
          dragged_ = true;
          juce::Image image = createComponentSnapshot(row(index), true, 1.0f);
          container->startDragging("module:" + juce::String(effects()[static_cast<size_t>(index)].id), this, juce::ScaledImage(image));
        }
        void mouseUp(const juce::MouseEvent& event) override {
          int index = indexAt(event.getPosition());
          if (event.mods.isPopupMenu() && getParentComponent()) {
            getParentComponent()->mouseUp(event.getEventRelativeTo(getParentComponent()));
            return;
          }
          if (dragged_ || index < 0)
            return;
          std::string id = effects()[static_cast<size_t>(index)].id;
          if (removeArea(index).contains(event.getPosition())) {
            context_.check(context_.editor().removeModule(id));
            return;
          }
          if (onEffect)
            onEffect(id);
        }

      private:
        UiContext& context_;
        std::string lane_id_;
        int hover_ = -1;
        bool hover_remove_ = false, dragged_ = false;
        int drop_gap_ = -1;
    };

    // A lane (or the master) in the overview: its name, mute and menu; its effects (scrolling
    // when they outgrow the column); + Effect and where it goes on one line under them, always
    // in view; its level along the foot. A click picks it (its effects show full size below); a
    // click on an effect picks it and scrolls to that effect.
    class FxLaneColumn : public juce::Component, public juce::DragAndDropTarget {
      public:
        FxLaneColumn(UiContext& context, std::string lane_id, int index, bool selected) :
            context_(context), lane_id_(std::move(lane_id)), index_(index), selected_(selected), list_(context, lane_id_) {
          const patch::Patch& patch = context.patch();
          const patch::Module* fader = &patch.master.fader;
          if (const patch::Lane* lane = patch.findLane(lane_id_))
            fader = &lane->fader;
          level_ = controlFor(context, *fader, "gain", themed(0x99bbbbbb));
          if (level_) {
            level_->setStyle(ParamControl::Style::kHSlider);
            level_->setFaderLook();
            addAndMakeVisible(*level_);
          }
          if (index_ >= 0) {
            mute_ = controlFor(context, *fader, "mute", laneColour(index_));
            if (mute_) {
              mute_->setStyle(ParamControl::Style::kTextToggle);
              mute_->setLabel("M");
              mute_->setTooltip("Mute the lane");
              addAndMakeVisible(*mute_);
            }
          }
          list_.onEffect = [this](const std::string& effect) {
            if (onEffect)
              onEffect(lane_id_, effect);
          };
          view_.setViewedComponent(&list_, false);
          view_.setScrollBarsShown(true, false);
          view_.setScrollBarThickness(4);
          view_.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, themed(0x60bbbbbb));
          addAndMakeVisible(view_);
        }
        std::function<void(const std::string& lane)> onSelect;
        std::function<void(const std::string& lane, const std::string& effect)> onEffect;
        std::function<void(const std::string& lane, juce::Component* anchor)> onAddEffect;
        std::function<void(const std::string& lane)> onMenu;

        void resized() override {
          auto area = getLocalBounds().reduced(10, 6);
          auto title = area.removeFromTop(22);
          menu_ = title.removeFromRight(22);
          if (mute_)
            mute_->setBounds(title.removeFromRight(24).withSizeKeepingCentre(22, 18));
          auto fader = area.removeFromBottom(16);
          if (level_)
            level_->setBounds(fader.withSizeKeepingCentre(fader.getWidth(), 14));
          area.removeFromBottom(4);
          footer_ = area.removeFromBottom(22);
          add_ = footer_.withWidth(std::min(90, footer_.getWidth() / 2));
          route_ = footer_.withTrimmedLeft(add_.getWidth() + 6);
          area.removeFromBottom(6);
          area.removeFromTop(4);
          view_.setBounds(area);
          list_.setSize(area.getWidth() - (list_.height() > area.getHeight() ? 7 : 0), list_.height());
        }

        void paint(juce::Graphics& g) override {
          const patch::Patch& patch = context_.patch();
          const patch::Lane* lane = patch.findLane(lane_id_);
          juce::Colour colour = laneColour(index_);
          auto bounds = getLocalBounds().toFloat().reduced(0.5f);
          g.setColour(selected_ ? themed(0xff2c2f33) : themed(0xff27292d));
          g.fillRoundedRectangle(bounds, 5.0f);
          g.setColour(selected_ ? colour.withAlpha(0.8f) : themed(0xff2e3135));
          g.drawRoundedRectangle(bounds, 5.0f, 1.0f);
          auto area = getLocalBounds().reduced(10, 6);
          g.setColour(index_ < 0 ? juce::Colour(colours::kBrightText) : colour);
          g.setFont(fonts::label(13.0f).boldened());
          g.drawText(juce::String(lane ? lane->name : std::string("Master")).toUpperCase(), area.removeFromTop(22), juce::Justification::centredLeft, true);
          g.setColour(colours::kDimText);
          for (int i = 0; i < 3; ++i)
            g.fillEllipse(static_cast<float>(menu_.getCentreX() - 6 + i * 5), static_cast<float>(menu_.getCentreY() - 1), 3.0f, 3.0f);
          // The foot: + Effect, then where it goes.
          g.setColour(hover_add_ ? juce::Colour(colours::kBrightText) : themed(0xff9a9ca0));
          g.setFont(fonts::label(11.0f));
          g.drawText("+ EFFECT", add_, juce::Justification::centredLeft);
          auto route = route_;
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(10.5f));
          g.drawText("TO", route.removeFromLeft(22), juce::Justification::centredLeft);
          auto box = route.toFloat();
          g.setColour(themed(0xff30333a));
          g.fillRoundedRectangle(box, 3.0f);
          juce::String where = "Output";
          if (lane) {
            const patch::Lane* output = patch.findLane(lane->output);
            where = output ? juce::String(output->name) : juce::String("Master");
          }
          g.setColour(colours::kText);
          g.setFont(fonts::label(12.0f));
          g.drawText(where, box.reduced(8.0f, 0.0f).withTrimmedRight(14.0f), juce::Justification::centredLeft, true);
          if (lane)
            skin::drawChevron(g, box.removeFromRight(18.0f), true, colours::kDimText);
        }

        void mouseMove(const juce::MouseEvent& event) override {
          bool over = add_.contains(event.getPosition());
          if (over != hover_add_) {
            hover_add_ = over;
            repaint(add_);
          }
        }
        void mouseExit(const juce::MouseEvent&) override {
          hover_add_ = false;
          repaint(add_);
        }
        void mouseUp(const juce::MouseEvent& event) override {
          auto at = event.getPosition();
          if (event.mods.isPopupMenu() || menu_.contains(at) || (route_.contains(at) && index_ >= 0)) {
            if (onMenu)
              onMenu(lane_id_);
            return;
          }
          if (add_.contains(at)) {
            if (onAddEffect)
              onAddEffect(lane_id_, this);
            return;
          }
          if (onSelect)
            onSelect(lane_id_);
        }

        // An effect dragged here (from a list or a panel below) lands between the rows it is over.
        bool isInterestedInDragSource(const SourceDetails& details) override {
          juce::String description = details.description.toString();
          if (!description.startsWith("module:"))
            return false;
          std::string id = description.fromFirstOccurrenceOf("module:", false, false).toStdString();
          const patch::Patch& patch = context_.patch();
          for (const patch::Module& effect : patch.master.effects)
            if (effect.id == id)
              return true;
          for (const patch::Lane& lane : patch.lanes)
            for (const patch::Module& effect : lane.effects)
              if (effect.id == id)
                return true;
          return false;
        }
        int gapFor(juce::Point<int> at) const {
          int y = at.y - view_.getY() + view_.getViewPositionY();
          if (at.y >= footer_.getY())
            return static_cast<int>(list_.effects().size());
          return list_.gapAt(y);
        }
        void itemDragEnter(const SourceDetails& details) override { list_.setDropGap(gapFor(details.localPosition)); }
        void itemDragMove(const SourceDetails& details) override { list_.setDropGap(gapFor(details.localPosition)); }
        void itemDragExit(const SourceDetails&) override { list_.setDropGap(-1); }
        void itemDropped(const SourceDetails& details) override {
          int gap = gapFor(details.localPosition);
          list_.setDropGap(-1);
          std::string id = details.description.toString().fromFirstOccurrenceOf("module:", false, false).toStdString();
          context_.check(context_.editor().moveModule(id, lane_id_, gap));
        }

      private:
        UiContext& context_;
        std::string lane_id_;
        int index_;
        bool selected_;
        std::unique_ptr<ParamControl> level_, mute_;
        FxEffectList list_;
        juce::Viewport view_;
        juce::Rectangle<int> menu_, footer_, route_, add_;
        bool hover_add_ = false;
    };

    // The overview row: the input, then the lanes and the master; "+ Lane" while there is room.
    class FxOverview : public juce::Component {
      public:
        FxOverview(UiContext& context, const std::string& selected) : context_(context) {
          input_ = std::make_unique<FxInput>(context);
          addAndMakeVisible(*input_);
          const patch::Patch& patch = context.patch();
          for (size_t i = 0; i < patch.lanes.size(); ++i)
            columns_.push_back(std::make_unique<FxLaneColumn>(context, patch.lanes[i].id, static_cast<int>(i), patch.lanes[i].id == selected));
          columns_.push_back(std::make_unique<FxLaneColumn>(context, patch::kMasterId, -1, selected == patch::kMasterId));
          for (auto& column : columns_)
            addAndMakeVisible(*column);
          can_add_ = static_cast<int>(patch.lanes.size()) < patch::kMaxEffectLanes;
        }
        std::vector<std::unique_ptr<FxLaneColumn>>& columns() { return columns_; }
        std::function<void()> onAddLane;

        void resized() override {
          auto area = getLocalBounds().reduced(6);
          input_->setBounds(area.removeFromLeft(176));
          area.removeFromLeft(8);
          // Room for four columns (three lanes and the master); an empty slot says + Lane.
          int slots = patch::kMaxEffectLanes + 1;
          int each = (area.getWidth() - (slots - 1) * 8) / slots;
          int lanes = static_cast<int>(columns_.size()) - 1;
          for (int i = 0; i < lanes; ++i)
            columns_[static_cast<size_t>(i)]->setBounds(area.getX() + i * (each + 8), area.getY(), each, area.getHeight());
          add_ = can_add_ ? juce::Rectangle<int>(area.getX() + lanes * (each + 8), area.getY(), each, area.getHeight()) : juce::Rectangle<int>();
          columns_.back()->setBounds(area.getRight() - each, area.getY(), each, area.getHeight());
        }
        void paint(juce::Graphics& g) override {
          if (add_.isEmpty())
            return;
          auto box = add_.toFloat().reduced(0.5f);
          juce::Path outline;
          outline.addRoundedRectangle(box, 5.0f);
          juce::Path dashed;
          const float dashes[] = { 4.0f, 4.0f };
          juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
          g.setColour(themed(0xff3a3d42));
          g.fillPath(dashed);
          g.setColour(themed(0xff9a9ca0));
          g.setFont(fonts::label(12.0f));
          g.drawText("+ LANE", add_, juce::Justification::centred);
        }
        void mouseUp(const juce::MouseEvent& event) override {
          if (add_.contains(event.getPosition()) && onAddLane)
            onAddLane();
        }

      private:
        UiContext& context_;
        std::unique_ptr<FxInput> input_;
        std::vector<std::unique_ptr<FxLaneColumn>> columns_;
        bool can_add_ = false;
        juce::Rectangle<int> add_;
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
          // On the lanes' header band (painted by the editor): no background of its own.
          ScopedSurface caps(Surface::kCap);
          for (size_t i = 0; i < tabs.size(); ++i) {
            auto tab = tabArea(static_cast<int>(i));
            bool on = tabs[i].first == selected;
            g.setColour(on ? colours::kEffect : colours::kDimText);
            g.setFont(fonts::label(13.0f));
            g.drawFittedText(tabs[i].second.toUpperCase(), tab.toNearestInt(), juce::Justification::centred, 1, 0.7f);
            if (on) {
              g.setColour(colours::kEffect);
              // Sitting on the header's bottom line, as a tab does.
              g.fillRect(tab.removeFromBottom(2.0f).reduced(8.0f, 0.0f));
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
          return std::min(100.0f, available / std::max<size_t>(1, tabs.size()));
        }
        juce::Rectangle<float> tabArea(int index) const {
          return { 10.0f + index * tabWidth(), 1.0f, tabWidth() - 4.0f, getHeight() - 2.0f };
        }
        juce::Rectangle<float> addArea() const {
          return { 10.0f + tabs.size() * tabWidth(), 1.0f, 32.0f, getHeight() - 2.0f };
        }
    };

    // The bar along the top of the modulator strip: drag it to resize the strip.
    // A generator's inserts, side by side at one height, scrolling sideways: open panels and
    // folded strips. At the right, the bar of tools: add, expand all, collapse all, remove all.
    class InsertRow : public juce::Component {
      public:
        static constexpr int kHeight = 196;
        InsertRow() {
          view_.setViewedComponent(&canvas_, false);
          view_.setScrollBarsShown(false, true);
          view_.setScrollBarThickness(5);
          addAndMakeVisible(view_);
          view_.addMouseListener(this, true);
        }
        // What the row's right-click menu does to all its inserts (not shown: no button).
        StripTools tools_{ "inserts" };
        // Right-click on the row's bare space.
        std::function<void()> onContext;
        // Scrolls so this insert shows once the row is laid out (-1: leave the scroll alone).
        int reveal = -1;
        void mouseDown(const juce::MouseEvent& event) override {
          juce::Component* at = event.eventComponent;
          bool bare = at == this || at == &view_ || at == &canvas_ || (at && at->getParentComponent() == &view_);
          if (bare && event.mods.isPopupMenu() && onContext)
            onContext();
        }
        void add(std::unique_ptr<juce::Component> item) {
          canvas_.addAndMakeVisible(*item);
          items_.push_back(std::move(item));
        }
        // The inserts' side strips, as wide as the sources' above them.
        void setStripWidth(float pixels) {
          for (auto& item : items_)
            if (auto* panel = dynamic_cast<ModulePanel*>(item.get()))
              panel->setStripWidth(pixels);
        }
        void resized() override {
          auto bounds = getLocalBounds();
          view_.setBounds(bounds);
          // Leave room for the scrollbar whether or not it shows, so the height never jumps.
          int height = getHeight() - 6;
          int x = 0;
          canvas_.gaps.clear();
          for (auto& item : items_) {
            auto* panel = dynamic_cast<ModulePanel*>(item.get());
            int width = panel ? panel->preferredWidth(height) : CollapsedPanel::kWidth;
            if (x > 0)
              canvas_.gaps.push_back(x - 2);
            item->setBounds(x, 0, width, height);
            x += width + 3;
          }
          canvas_.repaint();
          canvas_.setSize(std::max(x - 3, 1), height);
          if (reveal >= 0 && reveal < static_cast<int>(items_.size()) && view_.getViewWidth() > 0) {
            auto bounds = items_[static_cast<size_t>(reveal)]->getBounds();
            if (bounds.getRight() > view_.getViewPositionX() + view_.getViewWidth() || bounds.getX() < view_.getViewPositionX())
              view_.setViewPosition(std::max(0, bounds.getRight() - view_.getViewWidth()), 0);
            reveal = -1;
          }
        }

      private:
        // The inserts side by side, a line in the gap between each two.
        struct Canvas : juce::Component {
            std::vector<int> gaps;
            void paint(juce::Graphics& g) override {
              g.setColour(themed(0xff1c1d20));
              for (int x : gaps)
                g.fillRect(x, 6, 1, getHeight() - 12);
            }
        };
        juce::Viewport view_;
        Canvas canvas_;
        std::vector<std::unique_ptr<juce::Component>> items_;
    };

    // A grip between two sections: drag to resize them.
    class Resizer : public juce::Component {
      public:
        explicit Resizer(bool horizontal_drag) : horizontal_(horizontal_drag) {
          setMouseCursor(horizontal_ ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
        }
        std::function<void(int delta)> onDrag;
        // No marker at rest: the resize cursor says it drags, and a faint line shows on hover.
        void paint(juce::Graphics& g) override {
          if (!isMouseOverOrDragging())
            return;
          g.setColour(themed(0x40bbbbbb));
          auto line = horizontal_ ? getLocalBounds().toFloat().withSizeKeepingCentre(1.0f, getHeight() - 12.0f)
                                  : getLocalBounds().toFloat().withSizeKeepingCentre(getWidth() - 12.0f, 1.0f);
          g.fillRect(line);
        }
        void mouseEnter(const juce::MouseEvent&) override { repaint(); }
        void mouseExit(const juce::MouseEvent&) override { repaint(); }
        void mouseUp(const juce::MouseEvent&) override { repaint(); }
        void mouseDown(const juce::MouseEvent& event) override { last_ = horizontal_ ? event.getScreenX() : event.getScreenY(); }
        void mouseDrag(const juce::MouseEvent& event) override {
          int now = horizontal_ ? event.getScreenX() : event.getScreenY();
          int delta = now - last_;
          last_ = now;
          if (onDrag && delta != 0)
            onDrag(delta);
        }

      private:
        bool horizontal_;
        int last_ = 0;
    };

    // The master volume in the header (the plugin's output level, kept with the project, never
    // with a preset): "MASTER", a fader whose track is the output's level meter, left over
    // right, with a bright line for the volume, and the volume in dB.
    class MasterFader : public juce::Component, public juce::SettableTooltipClient {
      public:
        explicit MasterFader(UiContext& context) : context_(context) {
          setTooltip("Master volume: the output level, kept with the project (presets do not change it). "
                     "The track shows the output's level. Double-click for 0 dB.");
          setRepaintsOnMouseActivity(true);
          value_ = context_.host().hostParameter(patch::EngineHost::kMasterVolumeParameter);
        }

        // The animation tick: the meter (squared over -80 to +6 dB, a held marker that falls
        // back after about a second, red for a moment over 0 dB), and the host's automation.
        void animate() {
          bool moved = false;
          for (int channel = 0; channel < 2; ++channel) {
            float peak = context_.host().takePeak(channel);
            float db = 20.0f * std::log10(std::max(1e-4f, peak));
            float t = juce::jlimit(0.0f, 1.0f, (db + 80.0f) / 86.0f);
            float level = std::max(t * t, shown_[channel] * 0.82f);
            if (level < 0.002f)
              level = 0.0f;
            moved = moved || std::abs(level - shown_[channel]) > 0.001f;
            shown_[channel] = level;
            if (level >= held_[channel]) {
              held_[channel] = level;
              hold_ticks_[channel] = 30;
            } else if (--hold_ticks_[channel] < 0) {
              held_[channel] = std::max(level, held_[channel] * 0.9f);
              moved = moved || held_[channel] > 0.002f;
            }
            if (peak > 1.0f)
              clipped_ = 1.0f;
          }
          if (clipped_ > 0.0f) {
            clipped_ = std::max(0.0f, clipped_ - 0.028f);
            moved = true;
          }
          float value = context_.host().hostParameter(patch::EngineHost::kMasterVolumeParameter);
          if (!dragging_ && std::abs(value - value_) > 1e-6f) {
            value_ = value;
            moved = true;
          }
          if (moved)
            repaint();
        }

        void paint(juce::Graphics& g) override {
          auto bounds = getLocalBounds().toFloat();
          g.setFont(fonts::label(11.0f));
          g.setColour(colours::kDimText);
          g.drawText("MASTER", bounds.removeFromLeft(kCaption), juce::Justification::centredLeft);
          g.setColour(skin::kBodyText);
          g.drawText(levelText(), bounds.removeFromRight(kValue), juce::Justification::centredLeft);
          auto track = trackArea().toFloat();
          bool hot = isMouseOverOrDragging();
          g.setColour(themed(hot ? 0x24bbbbbb : 0x18bbbbbb));
          g.fillRoundedRectangle(track, 2.5f);
          // The meter, inside the track: left over right.
          auto inner = track.reduced(2.0f, 2.0f);
          float each = (inner.getHeight() - 1.0f) * 0.5f;
          float zero = (80.0f / 86.0f) * (80.0f / 86.0f); // where 0 dB falls
          for (int channel = 0; channel < 2; ++channel) {
            auto bar = inner.withHeight(each).translated(0.0f, channel * (each + 1.0f));
            auto lit = bar.withWidth(bar.getWidth() * shown_[channel]);
            if (lit.getWidth() > 0.5f) {
              g.setColour(clipped_ > 0.0f ? themed(0xffd23a2a) : juce::Colour(colours::kEffect));
              g.fillRoundedRectangle(lit.withRight(std::min(lit.getRight(), bar.getX() + bar.getWidth() * zero)), 1.0f);
              if (lit.getRight() > bar.getX() + bar.getWidth() * zero) {
                g.setColour(themed(0xffe0a020)); // over 0 dB
                g.fillRoundedRectangle(lit.withLeft(bar.getX() + bar.getWidth() * zero), 1.0f);
              }
            }
            if (held_[channel] > 0.002f) {
              g.setColour(colours::kBrightText.withAlpha(0.55f));
              g.fillRect(bar.getX() + bar.getWidth() * held_[channel] - 0.5f, bar.getY(), 1.0f, bar.getHeight());
            }
          }
          // The volume: a bright line across the track.
          constexpr float kHandle = 3.0f;
          float x = track.getX() + value_ * (track.getWidth() - kHandle);
          g.setColour(colours::kBrightText);
          g.fillRoundedRectangle(x, track.getY() - 3.0f, kHandle, track.getHeight() + 6.0f, 1.0f);
        }

        void mouseDown(const juce::MouseEvent& event) override {
          if (event.mods.isPopupMenu() || !trackArea().expanded(4, 6).contains(event.getPosition()))
            return;
          dragging_ = true;
          if (context_.masterVolumeGesture)
            context_.masterVolumeGesture(true);
          setFromX(event.position.x);
        }
        void mouseDrag(const juce::MouseEvent& event) override {
          if (dragging_)
            setFromX(event.position.x);
        }
        void mouseUp(const juce::MouseEvent&) override {
          if (!dragging_)
            return;
          dragging_ = false;
          if (context_.masterVolumeGesture)
            context_.masterVolumeGesture(false);
        }
        void mouseDoubleClick(const juce::MouseEvent& event) override {
          if (!event.mods.isPopupMenu() && trackArea().expanded(4, 6).contains(event.getPosition()))
            set(0.5f); // 0 dB
        }

      private:
        static constexpr int kCaption = 50, kValue = 50, kTrackHeight = 12;
        juce::Rectangle<int> trackArea() const {
          auto bounds = getLocalBounds();
          bounds.removeFromLeft(kCaption);
          bounds.removeFromRight(kValue + 8);
          return bounds.withSizeKeepingCentre(bounds.getWidth(), kTrackHeight);
        }
        void setFromX(float x) {
          auto track = trackArea().toFloat();
          set(juce::jlimit(0.0f, 1.0f, (x - track.getX()) / std::max(1.0f, track.getWidth())));
        }
        void set(float value) {
          value_ = value;
          if (context_.setMasterVolume)
            context_.setMasterVolume(value);
          else
            context_.host().setHostParameter(patch::EngineHost::kMasterVolumeParameter, value);
          repaint();
        }
        juce::String levelText() const {
          float gain = patch::EngineHost::masterVolumeGain(value_);
          if (gain <= 0.0001f)
            return juce::String::fromUTF8("\xe2\x88\x92\xe2\x88\x9e dB");
          juce::String text = juce::String(juce::Decibels::gainToDecibels(gain), 1) + " dB";
          return text.startsWithChar('-') ? juce::String::fromUTF8("\xe2\x88\x92") + text.substring(1) : text; // a true minus
        }

        UiContext& context_;
        float value_ = 0.5f;
        bool dragging_ = false;
        float shown_[2] = { 0.0f, 0.0f };
        float held_[2] = { 0.0f, 0.0f };
        int hold_ticks_[2] = { 0, 0 };
        float clipped_ = 0.0f;
    };
  } // namespace

  // ---------------------------------------------------------------- top bar

  class MainEditor::TopBar : public juce::Component {
    public:
      explicit TopBar(UiContext& context) : context_(context) {
        ScopedSurface caps(Surface::kCap); // colours fixed here are the caps'
        title_.setText(context.effectPlugin() ? "MODULITH FX" : "MODULITH", juce::dontSendNotification);
        title_.setFont(fonts::light(19.0f));
        title_.setColour(juce::Label::textColourId, colours::kAccent);
        name_.setColour(juce::Label::textColourId, colours::kText);
        addAndMakeVisible(title_);
        name_.setFont(fonts::light(21.0f));
        name_.setJustificationType(juce::Justification::centred);
        // A click opens the browser; "Rename" in the menu edits the name in place.
        name_.setEditable(false, false);
        name_.setInterceptsMouseClicks(false, false);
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
        master_ = std::make_unique<MasterFader>(context_);
        addAndMakeVisible(*master_);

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
        init_.onClick = [this] { context_.check(context_.editor().resetSound()); };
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
        // Voice settings moved to the voice bar; Init and Load sit under the dots.
        for (juce::Component* hidden : { static_cast<juce::Component*>(&voice_), static_cast<juce::Component*>(&legato_),
                                         static_cast<juce::Component*>(&mpe_), static_cast<juce::Component*>(&tuning_),
                                         static_cast<juce::Component*>(&polyphony_),
                                         static_cast<juce::Component*>(&oversampling_),
                                         static_cast<juce::Component*>(&init_), static_cast<juce::Component*>(&load_) })
          hidden->setVisible(false);
        for (juce::Component* hidden : { static_cast<juce::Component*>(&browse_), static_cast<juce::Component*>(&save_),
                                         static_cast<juce::Component*>(&undo_), static_cast<juce::Component*>(&redo_) })
          hidden->setVisible(false);
        name_button_.setTooltip("Preset browser: folders, tags and search");
        name_button_.onClick = [this] {
          if (onBrowse)
            onBrowse();
        };
        addAndMakeVisible(name_button_, 0); // behind the name it carries
        save_icon_.setTooltip("Save the preset");
        save_icon_.onClick = [this] { saveInPlace(); };
        undo_icon_.setTooltip("Undo");
        redo_icon_.setTooltip("Redo");
        undo_icon_.onClick = [this] { context_.editor().undo(); };
        redo_icon_.onClick = [this] { context_.editor().redo(); };
        more_.setTooltip("Browse, init, load, save, rename");
        more_.onClick = [this] {
          juce::PopupMenu menu;
          menu.addItem("Browse Presets", [this] {
            if (onBrowse)
              onBrowse();
          });
          menu.addItem("Save Preset", [this] { saveInPlace(); });
          menu.addItem("Save Preset As...", [this] { savePatch(); });
          menu.addItem("Open External Preset...", [this] { loadPatch(); });
          menu.addItem("Rename Preset", [this] { name_.showEditor(); });
          menu.addSeparator();
          menu.addItem("Initialize Preset", [this] {
            if (context_.check(context_.editor().resetSound()))
              context_.current_preset = juce::File();
          });
          menu.addSeparator();
          menu.addItem("Load Tuning File...", [this] { showTuningMenu(); });
          menu.addSeparator();
          menu.addSubMenu("Theme", themeMenu());
          if (addEditorItems)
            addEditorItems(menu);
          menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&more_));
        };
        for (auto* icon : { &save_icon_, &more_, &undo_icon_, &redo_icon_ })
          addAndMakeVisible(*icon);
        refresh();
      }

      // The themes to choose from, and theme files: save the current one, or make one from
      // a skin file of the upstream synth that the person has.
      juce::PopupMenu themeMenu() {
        juce::PopupMenu menu;
        juce::File folder = context_.themesFolder();
        std::string current = activeTheme().name;
        size_t built_in = builtInThemes().size();
        std::vector<Theme> themes = availableThemes(folder);
        for (size_t i = 0; i < themes.size(); ++i) {
          if (i == built_in)
            menu.addSeparator();
          Theme theme = themes[i];
          menu.addItem(theme.name + (i < built_in ? (theme.dark ? "  (dark)" : "  (light)") : ""), true,
                       theme.name == current, [theme] {
                         setActiveTheme(theme);
                         saveThemePreference(theme.name);
                       });
        }
        menu.addSeparator();
        menu.addItem("Import Skin File...", [this, folder] {
          chooser_ = std::make_unique<juce::FileChooser>("Choose a skin file of the upstream synth", juce::File(),
                                                         "*.vitalskin;*.modulithskin");
          chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                [this, folder](const juce::FileChooser& chooser) {
                                  juce::File file = chooser.getResult();
                                  if (file == juce::File())
                                    return;
                                  Theme theme;
                                  bool ok = false;
                                  try {
                                    ok = themeFromSkin(json::parse(file.loadFileAsString().toStdString()),
                                                       file.getFileNameWithoutExtension().toStdString(), theme);
                                  }
                                  catch (const json::exception&) {
                                  }
                                  if (!ok) {
                                    setStatus("That file is not a skin");
                                    return;
                                  }
                                  folder.createDirectory();
                                  folder.getChildFile(juce::File::createLegalFileName(theme.name) + ".modulith-theme")
                                      .replaceWithText(themeToJson(theme).dump(2));
                                  setActiveTheme(theme);
                                  saveThemePreference(theme.name);
                                });
        });
        menu.addItem("Save This Theme As A File", [folder] {
          const Theme& theme = activeTheme();
          folder.createDirectory();
          juce::File file = folder.getChildFile(juce::File::createLegalFileName(theme.name) + ".modulith-theme");
          file.replaceWithText(themeToJson(theme).dump(2));
          file.revealToUser();
        });
        menu.addItem("Open Themes Folder", [folder] {
          folder.createDirectory();
          folder.revealToUser();
        });
        return menu;
      }

      void setStatus(const juce::String& text) { status_.setText(text, juce::dontSendNotification); }
      std::function<void()> onBrowse;
      // Adds the editor's own items (the keyboard's) to the menu.
      std::function<void(juce::PopupMenu&)> addEditorItems;
      // While the browser is open its heading (with an X to close it) replaces the tabs.
      void setBrowsing(bool browsing) {
        browsing_ = browsing;
        repaint();
      }
      // Page tabs: the page shown, and the request to show another.
      int page = 0;
      std::function<void(int)> onPage;
      // Modulith FX has two pages: its effects and the matrix.
      int tabCount() const { return context_.effectPlugin() ? 2 : 4; }
      juce::Rectangle<int> tab(int index) const {
        static constexpr int kStart[] = { 140, 244, 356, 492, 620 };
        static constexpr int kStartFx[] = { 156, 260, 364 };
        const int* start = context_.effectPlugin() ? kStartFx : kStart;
        return { start[index], 0, start[index + 1] - start[index], getHeight() };
      }
      void mouseDown(const juce::MouseEvent& event) override {
        if (browsing_) {
          if (event.x >= tab(0).getX() && event.x < tab(tabCount() - 1).getRight() && onBrowse)
            onBrowse(); // closes it
          return;
        }
        for (int i = 0; i < tabCount(); ++i)
          if (tab(i).contains(event.getPosition()) && onPage)
            onPage(i);
      }

      // The animation tick: the master fader's meter.
      void animate() { master_->animate(); }

      void refresh() {
        const patch::Patch& patch = context_.patch();
        name_.setText(patch.name, juce::dontSendNotification);
        polyphony_.setValue(patch.voice.polyphony, juce::dontSendNotification);
        oversampling_.setSelectedId(patch.voice.oversampling, juce::dontSendNotification);
        legato_.setToggleState(patch.voice.legato, juce::dontSendNotification);
        mpe_.setToggleState(patch.voice.mpe, juce::dontSendNotification);
        tuning_.setButtonText(tuningName().isEmpty() ? juce::String("12-TET") : tuningName());
        undo_icon_.setEnabled(context_.editor().canUndo());
        redo_icon_.setEnabled(context_.editor().canRedo());
      }

      void resized() override {
        // Left: wordmark and page tabs. Centre: the preset between < and >, then save and
        // the menu. Right: undo, redo and the meter. The status line sits under the name.
        auto bounds = getLocalBounds();
        title_.setBounds(8, 6, context_.effectPlugin() ? 146 : 124, bounds.getHeight() - 12);
        int right = bounds.getWidth() - 8;
        // Undo, redo, then the master volume at the right end.
        master_->setBounds(right - kMasterWidth, 6, kMasterWidth, bounds.getHeight() - 12);
        redo_icon_.setBounds(juce::Rectangle<int>(master_->getX() - 36, 12, 20, 20).withSizeKeepingCentre(15, 15));
        undo_icon_.setBounds(juce::Rectangle<int>(master_->getX() - 68, 12, 20, 20).withSizeKeepingCentre(15, 15));
        // The preset group is centred in the window when there is room, else it sits after the tabs.
        // (Modulith FX keeps room after its tabs for the Mix fader.)
        int tabs_end = tab(tabCount() - 1).getRight() + 16 + (context_.effectPlugin() ? 170 : 0);
        int group_right = undo_icon_.getX() - 16;
        int name_width = juce::jlimit(120, 340, group_right - tabs_end - 24 * 2 - 74);
        int group_width = 24 + name_width + 24 + 74;
        int x = juce::jlimit(tabs_end, std::max(tabs_end, group_right - group_width), bounds.getCentreX() - 24 - name_width / 2);
        // The arrows keep their places whatever the preset is called, and take the bar's
        // full height and a generous width, clear of the name's box, so a click meant for an
        // arrow does not land on the name.
        previous_.setBounds(x - 12, 0, 36, bounds.getHeight());
        juce::Rectangle<int> name(x + 24, 4, name_width, 30);
        name_.setBounds(name);
        name_button_.setBounds(name.reduced(10, 0));
        next_.setBounds(name.getRight(), 0, 36, bounds.getHeight());
        save_icon_.setBounds(juce::Rectangle<int>(name.getRight() + 38, 12, 20, 20).withSizeKeepingCentre(16, 16));
        more_.setBounds(juce::Rectangle<int>(name.getRight() + 70, 12, 20, 20).withSizeKeepingCentre(16, 16));
        status_.setBounds(name.getX(), 31, name_width, 12);
      }

      // The top bar is a cap: its colours, for it and everything in it.
      void paintOverChildren(juce::Graphics&) override { setSurface(previous_surface_); }
      void paint(juce::Graphics& g) override {
        previous_surface_ = currentSurface();
        setSurface(Surface::kCap);
        g.setColour(skin::kBody);
        g.fillRect(getLocalBounds());
        // Page tabs: a grey rail along the top edge, the active page in the accent colour.
        static const char* kSynthNames[] = { "SYNTH", "MATRIX", "SEQUENCER", "ADVANCED" };
        static const char* kFxNames[] = { "EFFECTS", "MATRIX" };
        const char* const* kNames = context_.effectPlugin() ? kFxNames : kSynthNames;
        if (browsing_) {
          auto cross = juce::Rectangle<float>(tab(0).getX() + 4.0f, 0.0f, 24.0f, static_cast<float>(getHeight())).withSizeKeepingCentre(18.0f, 18.0f);
          g.setColour(skin::kBodyText);
          g.drawLine(cross.getX(), cross.getY(), cross.getRight(), cross.getBottom(), 1.3f);
          g.drawLine(cross.getX(), cross.getBottom(), cross.getRight(), cross.getY(), 1.3f);
          g.setFont(fonts::light(14.0f));
          g.setColour(colours::kBrightText);
          g.drawText("PRESET BROWSER", tab(0).getX() + 44, 0, 240, getHeight(), juce::Justification::centredLeft);
        }
        g.setColour(themed(0xff55585e));
        if (browsing_)
          g.setColour(juce::Colours::transparentBlack);
        g.fillRect(tab(0).getX(), 0, tab(tabCount() - 1).getRight() - tab(0).getX(), 3);
        g.setFont(fonts::light(13.0f));
        for (int i = 0; i < tabCount() && !browsing_; ++i) {
          auto area = tab(i);
          if (i == page) {
            g.setColour(colours::kAccent);
            g.fillRect(area.withHeight(3));
          }
          g.setColour(i == page ? colours::kModulation : themed(0xff9a9ca0));
          g.drawText(kNames[i], area.withTrimmedTop(3), juce::Justification::centred);
        }
      }

      // Steps through the browser's list (or the whole library, sorted), loading each.
      void stepPreset(int direction) {
        std::vector<juce::File> files = context_.preset_order;
        if (files.empty()) {
          for (const patch::PresetInfo& preset : context_.library().hasScanned() ? context_.library().lastScan() : context_.library().scan())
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

    private:
      Surface previous_surface_ = Surface::kDeck; // put back once the children are painted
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

      // Saves over the file the preset came from; a preset that has none asks where to go.
      void saveInPlace() {
        if (context_.current_preset.existsAsFile())
          context_.savePreset(context_.current_preset);
        else
          savePatch();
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
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&more_));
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
      FlatButton browse_{ "Browse" };
      FlatButton init_{ "Init" };
      FlatButton load_{ "Load" };
      FlatButton save_{ "Save" };
      FlatButton undo_{ "Undo" };
      FlatButton redo_{ "Redo" };
      FlatButton voice_{ "Voice" };
      bool browsing_ = false;
      static constexpr int kMasterWidth = 250;
      std::unique_ptr<MasterFader> master_;
      IconButton more_{ IconButton::Kind::kMenu };
      IconButton save_icon_{ IconButton::Kind::kSave };
      IconButton undo_icon_{ IconButton::Kind::kUndo };
      IconButton redo_icon_{ IconButton::Kind::kRedo };
      // An invisible button under the preset name: a click opens the browser.
      FlatButton name_button_{ "" };
      FlatButton previous_{ "<" };
      FlatButton next_{ ">" };
      juce::ToggleButton legato_;
      juce::ToggleButton mpe_;
      FlatButton tuning_{ "12-TET" };
      KnobSlider polyphony_;
      juce::ComboBox oversampling_;
      std::unique_ptr<juce::FileChooser> chooser_;
  };

  // ---------------------------------------------------------------- editor

  // ---------------------------------------------------------------- footer

  // A thin bar along the foot of the window, on every page: the CPU and voice readings.
  class MainEditor::Footer : public juce::Component {
    public:
      static constexpr int kHeight = 20;
      explicit Footer(UiContext& context) : context_(context) {
        ScopedSurface caps(Surface::kCap);
        readout_.setFont(fonts::label(11.0f));
        readout_.setColour(juce::Label::textColourId, colours::kDimText);
        readout_.setJustificationType(juce::Justification::centredRight);
        readout_.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(readout_);
        updateMeter();
      }
      void updateMeter() {
        graph::GraphEngine& engine = context_.host().engine();
        readout_.setText("CPU " + juce::String(engine.cpuLoad() * 100.0f, 1) + "%   Voices " +
                             juce::String(engine.numActiveVoices()),
                         juce::dontSendNotification);
      }
      void resized() override { readout_.setBounds(getLocalBounds().reduced(10, 0).removeFromRight(170)); }
      // A cap, as the top bar is.
      void paintOverChildren(juce::Graphics&) override { setSurface(previous_surface_); }
      Surface previous_surface_ = Surface::kDeck;
      void paint(juce::Graphics& g) override {
        previous_surface_ = currentSurface();
        setSurface(Surface::kCap);
        g.setColour(skin::kBody);
        g.fillRect(getLocalBounds());
        g.setColour(themed(0x14bbbbbb));
        g.fillRect(0, 0, getWidth(), 1);
      }

    private:
      UiContext& context_;
      juce::Label readout_;
  };

  MainEditor::MainEditor(UiContext& context) : context_(context) {
    shared_look_->look.applyTheme();
    theme_revision_ = themeRevision();
    setLookAndFeel(&look_);
    top_bar_ = std::make_unique<TopBar>(context);
    top_bar_->onBrowse = [this] { showBrowser(browser_ == nullptr || !browser_->isVisible()); };
    top_bar_->addEditorItems = [this](juce::PopupMenu& menu) {
      if (!context_.effectPlugin())
        menu.addSubMenu("Keyboard", keyboardMenu());
    };
    context_.stepPreset = [this](int direction) { top_bar_->stepPreset(direction); };
    top_bar_->page = context_.layout().page;
    top_bar_->onPage = [this](int page) {
      context_.layout().page = page;
      top_bar_->page = page;
      top_bar_->repaint();
      resized();
      repaint();
    };
    matrix_ = std::make_unique<MatrixPage>(context);
    addChildComponent(*matrix_);
    advanced_ = std::make_unique<AdvancedPage>(context);
    addChildComponent(*advanced_);
    sequencer_ = std::make_unique<SequencerPage>(context);
    sequencer_->onExpand = [this] { resized(); };
    addChildComponent(*sequencer_);
    // The keyboard along the foot of every page (what the sequencer has chosen lit on its page).
    keys_ = std::make_unique<OnSurface<KeyStrip>>(context); // in a two-tone theme, on the chassis
    keys_->chosen = [this] { return sequencer_->isVisible() ? sequencer_->chosenNotes() : std::vector<int>(); };
    keys_->onMenu = [this] { keyboardMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(keys_.get())); };
    addAndMakeVisible(*keys_);
    addAndMakeVisible(*top_bar_);
    footer_ = std::make_unique<Footer>(context);
    addAndMakeVisible(*footer_);
    main_view_.setViewedComponent(&canvas_, false);
    main_view_.setScrollBarsShown(true, false);
    addAndMakeVisible(main_view_);
    effects_view_.setViewedComponent(&effects_canvas_, false);
    effects_view_.setScrollBarsShown(true, false);
    addAndMakeVisible(effects_view_);
    for (juce::Viewport* view : { &main_view_, &effects_view_, &modulator_view_ })
      view->setScrollBarThickness(6);
    auto strip_resizer = std::make_unique<Resizer>(false);
    strip_resizer->onDrag = [this](int delta) {
      modulator_height_ -= delta;
      resized();
    };
    strip_resizer_ = std::move(strip_resizer);
    addAndMakeVisible(*strip_resizer_);
    auto column_resizer = std::make_unique<Resizer>(true);
    column_resizer->onDrag = [this](int delta) {
      int width = std::max(1, generator_frame_.getWidth() + lane_frame_.getWidth());
      split_ = juce::jlimit(0.3f, 0.7f, split_ + static_cast<float>(delta) / width);
      resized();
    };
    column_resizer_ = std::move(column_resizer);
    addAndMakeVisible(*column_resizer_);
    auto macro_resizer = std::make_unique<Resizer>(true);
    macro_resizer->onDrag = [this](int delta) {
      macro_width_ += delta;
      resized();
    };
    macro_resizer_ = std::move(macro_resizer);
    addAndMakeVisible(*macro_resizer_);
    macro_toggle_ = std::make_unique<OnSurface<IconButton>>(IconButton::Kind::kPanel); // on the header band
    macro_toggle_->setTooltip("Collapse or expand the macros");
    macro_toggle_->onClick = [this] {
      macro_collapsed_ = !macro_collapsed_;
      resized();
      repaint();
    };
    addAndMakeVisible(*macro_toggle_);
    // The modulation section's strip: on/off for every modulator, its title, and minimise.
    auto fold = [this] {
      modulators_collapsed_ = !modulators_collapsed_;
      resized();
      repaint();
    };
    // Minimised with a double-click on its header (no button for it); brought back with this.
    modulator_expand_ = std::make_unique<OnSurface<IconButton>>(IconButton::Kind::kPanel);
    modulator_expand_->setTooltip("Show the modulation section");
    modulator_expand_->onClick = fold;
    addChildComponent(*modulator_expand_);
    {
      ScopedSurface caps(Surface::kCap); // on the header band
      modulation_power_.colour = colours::kModulation;
    }
    modulation_power_.setTooltip("All modulators on / off");
    modulation_power_.onClick = [this] {
      // Every modulator at once, as one step to undo.
      bool on = modulation_power_.getToggleState();
      patch::Patch now = context_.patch();
      context_.editor().beginGesture();
      for (const patch::Module& modulator : now.modulators)
        if (modulator.enabled != on)
          context_.editor().setEnabled(modulator.id, on);
      context_.editor().endGesture();
    };
    addAndMakeVisible(modulation_power_);
    refreshModulationPower();
    macro_page_ = std::make_unique<OnSurface<FlatButton>>("MACROS 1-8"); // on the header band
    macro_page_->setTooltip("Switch between macros 1 to 8 and 9 to 16");
    macro_page_->onClick = [this] {
      context_.layout().macro_page = 1 - context_.layout().macro_page;
      rebuildSoon();
    };
    addAndMakeVisible(*macro_page_);
    for (juce::Viewport* view : { &main_view_, &effects_view_, &modulator_view_ })
      view->addMouseListener(this, true);
    voice_bar_ = std::make_unique<VoiceBar>(context);
    voice_bar_->onCollapseChanged = [this] { resized(); };
    addAndMakeVisible(*voice_bar_);
    // Folded, the voice bar leaves no strip behind: this, on the modulation header, brings it back.
    voice_show_ = std::make_unique<OnSurface<FlatButton>>("Voice");
    voice_show_->setTooltip("Show the voice settings");
    voice_show_->onClick = [this] {
      context_.layout().voice_collapsed = false;
      resized();
      voice_bar_->resized();
    };
    addChildComponent(*voice_show_);
    lane_route_.setFont(fonts::label(11.0f));
    {
      ScopedSurface caps(Surface::kCap);
      lane_route_.setColour(juce::Label::textColourId, themed(0xff9a9ca0));
    }
    lane_route_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(lane_route_);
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
    context_.relayout = [this] { rebuildSoon(); };
    context_.callOut = [this](std::unique_ptr<juce::Component> content, juce::Component& anchor) {
      call_outs_.erase(std::remove_if(call_outs_.begin(), call_outs_.end(), [](const auto& box) { return box == nullptr; }), call_outs_.end());
      call_outs_.emplace_back(&juce::CallOutBox::launchAsynchronously(std::move(content), anchor.getScreenBounds(), nullptr));
    };

    setWantsKeyboardFocus(true);
    context_.host().engine().setMetering(true);
    context_.host().engine().setLiveValues(true);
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
    // Where the oscillator sits, so a preset change can carry the editor to its counterpart.
    const patch::Patch& patch = context_.patch();
    for (size_t chain = 0; chain < patch.chains.size(); ++chain)
      for (size_t source = 0; source < patch.chains[chain].sources.size(); ++source)
        if (patch.chains[chain].sources[source].id == oscillator_id)
          wavetable_slot_ = { static_cast<int>(chain), static_cast<int>(source) };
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
    // Open call-outs first (a shape browser goes back to the shape it opened on).
    for (auto& box : call_outs_)
      delete box.getComponent();
    call_outs_.clear();
    wavetable_editor_ = nullptr;
    context_.openWavetableEditor = nullptr;
    context_.relayout = nullptr;
    context_.stepPreset = nullptr;
    browser_ = nullptr;
    context_.host().engine().setMetering(false);
    context_.host().engine().setLiveValues(false);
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
      for (const patch::Drive& drive : module->drives)
        signature += drive.source + "/" + std::to_string(drive.target) + ",";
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

  // The new insert is shown: its row is unfolded and scrolled to it.
  void MainEditor::addInsert(const std::string& chain_id, const std::string& type) {
    std::string id = context_.editor().addInsert(chain_id, type);
    if (!context_.check(!id.empty()))
      return;
    new_insert_ = id;
    inserts_folded_.erase(chain_id);
    generators_collapsed_.erase(chain_id);
    rebuildSoon();
  }

  // With no anchor the menu opens at the mouse.
  void MainEditor::showAddMenu(juce::Component* anchor, const juce::String& heading,
                               const std::vector<std::pair<std::string, juce::String>>& types,
                               std::function<void(const std::string&)> add) {
    juce::PopupMenu menu;
    if (heading.isNotEmpty())
      menu.addSectionHeader(heading);
    for (size_t i = 0; i < types.size(); ++i)
      menu.addItem(static_cast<int>(i) + 1, types[i].second);
    juce::PopupMenu::Options options;
    if (anchor)
      options = options.withTargetComponent(anchor);
    menu.showMenuAsync(options, [types, add](int result) {
      if (result > 0)
        add(types[result - 1].first);
    });
  }

  // The effects: the common ones, then Airwindows (each of its effects, by kind) and More.
  void MainEditor::showEffectMenu(juce::Component* anchor, const juce::String& heading, const std::string& lane_id) {
    constexpr int kAirwindowsBase = 1000, kMoreBase = 500, kRemoveAll = 100000;
    juce::PopupMenu menu;
    if (heading.isNotEmpty())
      menu.addSectionHeader(heading);
    for (size_t i = 0; i < kEffectTypes.size(); ++i)
      menu.addItem(static_cast<int>(i) + 1, kEffectTypes[i].second);
    // Airwindows: a list for each kind, in the effects' own order.
    const std::vector<graph::AirwindowsInfo>& all = graph::airwindowsAlgorithms();
    std::map<juce::String, std::vector<int>> groups;
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
      if (all[static_cast<size_t>(i)].order < 0)
        continue;
      juce::String group = juce::String(all[static_cast<size_t>(i)].group).upToFirstOccurrenceOf(" And ", false, true);
      groups[group].push_back(i);
    }
    juce::PopupMenu airwindows;
    for (auto& [group, members] : groups) {
      std::sort(members.begin(), members.end(), [&](int a, int b) {
        return juce::String(all[static_cast<size_t>(a)].name).compareIgnoreCase(all[static_cast<size_t>(b)].name) < 0;
      });
      juce::PopupMenu list;
      for (int algorithm : members)
        list.addItem(kAirwindowsBase + algorithm, all[static_cast<size_t>(algorithm)].name);
      airwindows.addSubMenu(group, list);
    }
    if (!groups.empty())
      menu.addSubMenu("Airwindows", airwindows);
    juce::PopupMenu more;
    for (size_t i = 0; i < kMoreEffectTypes.size(); ++i)
      more.addItem(kMoreBase + static_cast<int>(i), kMoreEffectTypes[i].second);
    menu.addSubMenu("More", more);
    // At the foot, apart: the lane's effects all gone (one step to undo).
    const patch::Patch& patch = context_.patch();
    const patch::Lane* lane = patch.findLane(lane_id);
    bool any = lane ? !lane->effects.empty() : !patch.master.effects.empty();
    menu.addSeparator();
    menu.addItem(kRemoveAll, "Remove All Effects", any);

    juce::PopupMenu::Options options;
    if (anchor)
      options = options.withTargetComponent(anchor);
    juce::Component::SafePointer<MainEditor> safe(this);
    menu.showMenuAsync(options, [safe, lane_id](int result) {
      if (!safe || result <= 0)
        return;
      patch::PatchEditor& editor = safe->context_.editor();
      if (result == kRemoveAll) {
        safe->context_.check(editor.clearEffects(lane_id.empty() ? std::string(patch::kMasterId) : lane_id));
        return;
      }
      std::string id;
      if (result >= kAirwindowsBase) {
        // The Airwindows module, already set to the effect chosen: one step to undo.
        editor.beginGesture();
        id = editor.addEffect(lane_id, "fx.airwindows");
        bool added = !id.empty() && editor.setAirwindows(id, result - kAirwindowsBase);
        editor.endGesture();
        safe->context_.check(added);
      }
      else if (result >= kMoreBase)
        safe->context_.check(!(id = editor.addEffect(lane_id, kMoreEffectTypes[static_cast<size_t>(result - kMoreBase)].first)).empty());
      else
        safe->context_.check(!(id = editor.addEffect(lane_id, kEffectTypes[static_cast<size_t>(result - 1)].first)).empty());
      // The new effect is the one picked, shown in its lane and scrolled into view.
      if (!id.empty() && safe->context_.effectPlugin()) {
        safe->context_.layout().selected_effect = id;
        safe->reveal_effect_ = id;
        if (lane_id != safe->selected_lane_)
          safe->selected_lane_ = lane_id;
        safe->rebuildSoon();
      }
    });
  }

  juce::PopupMenu MainEditor::keyboardMenu() {
    juce::PopupMenu menu;
    bool shown = interfacePreference(kKeyboardShown, true);
    bool below = interfacePreference(kKeyboardBelow, false);
    juce::Component::SafePointer<MainEditor> safe(this);
    auto set = [safe](const char* key, bool value) {
      setInterfacePreference(key, value);
      if (safe)
        safe->resized();
    };
    menu.addItem("Show Keyboard", true, shown, [set, shown] { set(kKeyboardShown, !shown); });
    menu.addSeparator();
    menu.addItem("Above the Modulators", shown, !below, [set] { set(kKeyboardBelow, false); });
    menu.addItem("Below the Modulators", shown, below, [set] { set(kKeyboardBelow, true); });
    return menu;
  }

  void MainEditor::showModulatorMenu(juce::Component* anchor) {
    juce::PopupMenu menu;
    if (!anchor)
      menu.addSectionHeader("Add Modulator");
    for (size_t i = 0; i < kModulatorTypes.size(); ++i) {
      // Modulith FX has no notes: only the modulators that run without them.
      const graph::NodeType* type = graph::findNodeType(kModulatorTypes[i].first);
      if (context_.effectPlugin() && type && type->polyphony == graph::Polyphony::kPoly)
        continue;
      menu.addItem(static_cast<int>(i) + 1, kModulatorTypes[i].second);
    }
    const std::vector<patch::Module>& modulators = context_.patch().modulators;
    size_t collapsed = 0;
    // The sequencer's lanes are always strips here and are removed on their own page: not counted.
    size_t count = 0;
    for (const patch::Module& modulator : modulators) {
      if (modulator.type == "mod.steps")
        continue;
      count++;
      collapsed += collapsed_.count(modulator.id);
    }
    menu.addSeparator();
    menu.addItem(101, "Expand All Modulators", collapsed > 0);
    menu.addItem(102, "Collapse All Modulators", collapsed < count);
    menu.addSeparator();
    menu.addItem(100, "Remove All Modulators", count > 0);
    juce::PopupMenu::Options options;
    if (anchor)
      options = options.withTargetComponent(anchor);
    menu.showMenuAsync(options, [this](int result) {
      if (result == 100)
        context_.check(context_.editor().clearModulators());
      else if (result == 101 || result == 102) {
        collapsed_.clear();
        if (result == 102)
          for (const patch::Module& modulator : context_.patch().modulators)
            collapsed_.insert(modulator.id);
        rebuildSoon();
      }
      else if (result > 0)
        context_.check(!context_.editor().addModulator(kModulatorTypes[result - 1].first).empty());
    });
  }

  // The board itself, a section's backdrop or column, or the bare part of a section's view.
  bool MainEditor::isEmptySpace(juce::Component* component) const {
    if (component == this || dynamic_cast<Backdrop*>(component) || dynamic_cast<Column*>(component))
      return true;
    for (const juce::Viewport* view : { &main_view_, &effects_view_, &modulator_view_ })
      if (component == view || (component && component->getParentComponent() == view))
        return true;
    return false;
  }

  void MainEditor::mouseDoubleClick(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.eventComponent != this)
      return;
    juce::Point<int> at = event.getPosition();
    bool on_header = modulators_collapsed_ ? modulator_frame_.contains(at) : modulation_strip_.contains(at);
    if (!on_header)
      return;
    modulators_collapsed_ = !modulators_collapsed_;
    resized();
    repaint();
  }

  void MainEditor::mouseDown(const juce::MouseEvent& event) {
    if (!event.mods.isPopupMenu() || !isEmptySpace(event.eventComponent))
      return;
    juce::Point<int> at = event.getEventRelativeTo(this).getPosition();
    if (generator_frame_.contains(at)) {
      // The types to add, then what acts on every generator.
      juce::PopupMenu menu;
      menu.addSectionHeader("Add Generator");
      for (size_t i = 0; i < kSourceTypes.size(); ++i)
        menu.addItem(static_cast<int>(i) + 1, kSourceTypes[i].second);
      const std::vector<patch::Chain>& chains = context_.patch().chains;
      size_t collapsed = 0;
      for (const patch::Chain& chain : chains)
        collapsed += generators_collapsed_.count(chain.id);
      menu.addSeparator();
      menu.addItem(1001, "Expand All Generators", collapsed > 0);
      menu.addItem(1002, "Collapse All Generators", collapsed < chains.size());
      menu.addSeparator();
      menu.addItem(1000, "Remove All Generators", !chains.empty());
      menu.showMenuAsync(juce::PopupMenu::Options(), [this](int result) {
        if (result == 1000)
          context_.check(context_.editor().clearChains());
        else if (result == 1001 || result == 1002) {
          generators_collapsed_.clear();
          if (result == 1002)
            for (const patch::Chain& chain : context_.patch().chains)
              generators_collapsed_.insert(chain.id);
          rebuildSoon();
        }
        else if (result > 0)
          context_.check(!context_.editor().addChain(kSourceTypes[static_cast<size_t>(result) - 1].first).empty());
      });
    } else if (lane_frame_.contains(at)) {
      std::string lane_id = selected_lane_;
      showEffectMenu(nullptr, "Add Effect", lane_id);
    } else if (modulator_frame_.contains(at)) {
      showModulatorMenu(nullptr);
    }
  }

  void MainEditor::rebuild() {
    insert_strips_.clear();
    columns_.clear();
    header_owned_.clear();
    header_faders_.clear();
    modulator_panels_.clear();
    macro_panels_.clear();
    macro_group_ = nullptr;
    macro_group_owned_ = nullptr;
    lane_tabs_ = nullptr;
    fx_overview_ = nullptr;
    fx_mix_ = nullptr;
    fx_chain_panels_.clear();
    lane_level_ = nullptr;
    lane_options_ = nullptr;
    macro_cells_.clear();
    modulator_items_.clear();
    collapsed_panels_.clear();
    add_modulator_ = nullptr;
    add_chain_ = nullptr;
    add_effect_ = nullptr;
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
      bool collapsed = generators_collapsed_.count(chain.id) > 0;
      bool folded = inserts_folded_.count(chain.id) > 0 && !chain.inserts.empty();
      if (collapsed) {
        // What is inside, so a closed generator still says what it is.
        juce::String inside;
        for (const patch::Module& source : chain.sources)
          inside += (inside.isEmpty() ? "" : ", ") + shortModuleName(source.name).toUpperCase();
        if (!chain.inserts.empty())
          inside += (inside.isEmpty() ? "" : "  +") + juce::String(chain.inserts.size()) +
              (chain.inserts.size() == 1 ? " INSERT" : " INSERTS");
        if (inside.isNotEmpty())
          route = inside + "     " + route;
      } else if (folded) {
        route += "     " + juce::String(chain.inserts.size()) + (chain.inserts.size() == 1 ? " INSERT HIDDEN" : " INSERTS HIDDEN");
      }
      auto header = std::make_unique<Caption>(context_, chain.name, route, chain.output);
      Caption* header_raw = header.get();
      auto toggle = [this, chain_id] {
        if (!generators_collapsed_.erase(chain_id))
          generators_collapsed_.insert(chain_id);
        rebuildSoon();
      };
      // Collapsing is a double-click on the caption (or its right-click menu): no button for it.
      header_raw->onToggle = toggle;
      // The amp envelope: off and hidden until asked for. Its button is grey while it is
      // off and amber while it is on, on a pad while its drawer shows.
      bool envelope_open = envelopes_open_.count(chain.id) > 0 && !collapsed;
      auto toggle_envelope = [this, chain_id] {
        if (!envelopes_open_.erase(chain_id)) {
          envelopes_open_.insert(chain_id);
          generators_collapsed_.erase(chain_id);
        }
        rebuildSoon();
      };
      header_raw->envelope = std::make_unique<IconButton>(IconButton::Kind::kEnvelope);
      header_raw->envelope->colour = chain.envelope.enabled ? themed(0xffcc8520) : themed(0xff6a6c70);
      header_raw->envelope->padded = envelope_open;
      header_raw->envelope->setTooltip(juce::String("Amp envelope (") + (chain.envelope.enabled ? "on" : "off") +
                                       "): " + (envelope_open ? "hide" : "show") + " its controls");
      header_raw->envelope->onClick = toggle_envelope;
      header_raw->addAndMakeVisible(*header_raw->envelope);
      // Hiding the inserts is on the right-click menu.
      bool has_inserts = !chain.inserts.empty() && !collapsed;
      if (header_raw->level)
        generators->track(header_raw->level.get());
      // The "+" menu; on a right-click it opens at the mouse and can collapse too.
      auto add_menu = [this, chain_id, header_raw, collapsed, folded, has_inserts](bool context) {
        juce::PopupMenu sources, inserts, menu;
        for (size_t i = 0; i < kSourceTypes.size(); ++i)
          sources.addItem(1 + static_cast<int>(i), kSourceTypes[i].second);
        for (size_t i = 0; i < kInsertTypes.size(); ++i)
          inserts.addItem(100 + static_cast<int>(i), kInsertTypes[i].second);
        if (context) {
          menu.addItem(1000, collapsed ? "Expand" : "Collapse");
          menu.addItem(1001, envelopes_open_.count(chain_id) && !collapsed ? "Hide Amp Envelope" : "Show Amp Envelope");
          if (has_inserts)
            menu.addItem(1002, folded ? "Show Inserts" : "Hide Inserts");
          menu.addSeparator();
        }
        menu.addSubMenu("Add Source", sources);
        menu.addSubMenu("Add Insert", inserts);
        auto options = context ? juce::PopupMenu::Options().withMousePosition()
                               : juce::PopupMenu::Options().withTargetComponent(&header_raw->add);
        menu.showMenuAsync(options, [this, chain_id](int result) {
          if (result == 1000) {
            if (!generators_collapsed_.erase(chain_id))
              generators_collapsed_.insert(chain_id);
            rebuildSoon();
          } else if (result == 1002) {
            if (!inserts_folded_.erase(chain_id))
              inserts_folded_.insert(chain_id);
            rebuildSoon();
          } else if (result == 1001) {
            if (generators_collapsed_.erase(chain_id) || !envelopes_open_.erase(chain_id))
              envelopes_open_.insert(chain_id);
            rebuildSoon();
          } else if (result >= 100) {
            addInsert(chain_id, kInsertTypes[result - 100].first);
          } else if (result > 0) {
            // A new source is shown: its generator opens.
            if (context_.check(!context_.editor().addSource(chain_id, kSourceTypes[result - 1].first).empty()) &&
                generators_collapsed_.erase(chain_id))
              rebuildSoon();
          }
        });
      };
      header_raw->add.onClick = [add_menu] { add_menu(false); };
      header_raw->onContext = [add_menu] { add_menu(true); };
      juce::Button* options_raw = &header_raw->options;
      header_raw->options.onClick = [this, chain_id, options_raw] {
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
        menu.addSeparator();
        menu.addItem(50, generators_collapsed_.count(chain_id) ? "Expand" : "Collapse");
        menu.addItem(51, "Collapse All Generators");
        menu.addItem(52, "Expand All Generators", !generators_collapsed_.empty());
        menu.addSeparator();
        bool hidden = inserts_folded_.count(chain_id) > 0;
        menu.addItem(5, hidden ? "Show Inserts" : "Hide Inserts", !target->inserts.empty());
        menu.addItem(6, "Hide Inserts of All Generators");
        menu.addItem(7, "Show Inserts of All Generators", !inserts_folded_.empty());
        menu.addSeparator();
        menu.addItem(3, "Remove All Inserts", !target->inserts.empty());
        menu.addItem(2, "Remove Generator");
        menu.addItem(4, "Remove All Generators");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(options_raw), [this, chain_id](int result) {
          const patch::Patch& now = context_.patch();
          const patch::Chain* chain = now.findChain(chain_id);
          if (!chain || result == 0)
            return;
          if (result == 2) {
            context_.check(context_.editor().removeChain(chain_id));
            return;
          }
          if (result == 3) {
            context_.check(context_.editor().clearInserts(chain_id));
            return;
          }
          if (result >= 50 && result <= 52) {
            if (result == 50) {
              if (!generators_collapsed_.erase(chain_id))
                generators_collapsed_.insert(chain_id);
            } else if (result == 51) {
              for (const patch::Chain& each : now.chains)
                generators_collapsed_.insert(each.id);
            } else {
              generators_collapsed_.clear();
            }
            rebuildSoon();
            return;
          }
          if (result >= 5 && result <= 7) {
            if (result == 5) {
              if (!inserts_folded_.erase(chain_id))
                inserts_folded_.insert(chain_id);
            } else if (result == 6) {
              for (const patch::Chain& each : now.chains)
                inserts_folded_.insert(each.id);
            } else {
              inserts_folded_.clear();
            }
            rebuildSoon();
            return;
          }
          if (result == 4) {
            context_.check(context_.editor().clearChains());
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
          if (result != 1 && (result < 10 || result - 10 >= static_cast<int>(now.lanes.size())))
            return; // the lanes changed while the menu was open
          std::string lane = result == 1 ? std::string(patch::kMasterId) : now.lanes[static_cast<size_t>(result - 10)].id;
          std::vector<std::string> lanes = chain->lanes;
          auto found = std::find(lanes.begin(), lanes.end(), lane);
          if (found == lanes.end())
            lanes.push_back(lane);
          else
            lanes.erase(found);
          context_.check(context_.editor().setChainLanes(chain_id, lanes));
        });
      };
      generators->beginGroup(); // this generator: caption, sources, inserts
      generators->addFixed(std::move(header), 24);

      if (collapsed)
        continue; // only the caption shows
      if (envelope_open)
        generators->addPanel(std::make_unique<ModulePanel>(context_, chain.envelope, PanelRole::kAmp)).setFramed(false);
      for (const patch::Module& source : chain.sources) {
        ModulePanel& panel = generators->addPanel(std::make_unique<ModulePanel>(context_, source, PanelRole::kSource));
        panel.setFramed(false);
        panel.onCollapse = toggle;
        // A six-operator generator's drawer, under it while open.
        if (source.type == "gen.fm6" && fm6DrawerTab(context_, source.id) >= 0)
          generators->addFixed(std::make_unique<Fm6Drawer>(context_, source.id), Fm6Drawer::kHeight);
      }
      // Inserts sit in one row that scrolls sideways, so a long chain stays one row tall.
      if (!chain.inserts.empty() && !folded) {
        auto row = std::make_unique<InsertRow>();
        row->onContext = [this, chain_id] {
          showAddMenu(nullptr, "Add Insert", kInsertTypes,
                      [this, chain_id](const std::string& type) { addInsert(chain_id, type); });
        };
        row->tools_.onAdd = [this, chain_id](juce::Component* anchor) {
          showAddMenu(anchor, {}, kInsertTypes, [this, chain_id](const std::string& type) { addInsert(chain_id, type); });
        };
        // These act on this generator's inserts only.
        row->tools_.onExpandAll = [this, chain_id] {
          if (const patch::Chain* each = context_.patch().findChain(chain_id))
            for (const patch::Module& insert : each->inserts)
              inserts_collapsed_.erase(insert.id);
          rebuildSoon();
        };
        row->tools_.onCollapseAll = [this, chain_id] {
          if (const patch::Chain* each = context_.patch().findChain(chain_id))
            for (const patch::Module& insert : each->inserts)
              inserts_collapsed_.insert(insert.id);
          rebuildSoon();
        };
        row->tools_.onRemoveAll = [this, chain_id] { context_.check(context_.editor().clearInserts(chain_id)); };
        size_t folded_count = 0;
        for (size_t i = 0; i < chain.inserts.size(); ++i) {
          const patch::Module& insert = chain.inserts[i];
          std::string insert_id = insert.id;
          if (insert.id == new_insert_)
            row->reveal = static_cast<int>(i);
          if (inserts_collapsed_.count(insert.id)) {
            folded_count++;
            auto strip = std::make_unique<CollapsedPanel>(context_, insert);
            strip->onExpand = [this, insert_id] {
              inserts_collapsed_.erase(insert_id);
              rebuildSoon();
            };
            row->add(std::move(strip));
            continue;
          }
          auto panel = std::make_unique<ModulePanel>(context_, insert, PanelRole::kInsert);
          panel->setFramed(false);
          panel->onCollapse = [this, insert_id] {
            inserts_collapsed_.insert(insert_id);
            rebuildSoon();
          };
          generators->trackPanel(panel.get());
          row->add(std::move(panel));
        }
        row->tools_.setState(folded_count > 0, folded_count < chain.inserts.size(), true);
        // No button at the row's end: a right-click on its bare space adds an insert, or
        // expands, collapses or removes them all.
        bool any_folded = folded_count > 0, any_open = folded_count < chain.inserts.size();
        row->onContext = [this, chain_id, any_folded, any_open, tools = &row->tools_] {
          juce::PopupMenu add, menu;
          for (size_t i = 0; i < kInsertTypes.size(); ++i)
            add.addItem(1 + static_cast<int>(i), kInsertTypes[i].second);
          menu.addSubMenu("Add Insert", add);
          menu.addSeparator();
          menu.addItem(1001, "Expand All Inserts", any_folded);
          menu.addItem(1002, "Collapse All Inserts", any_open);
          menu.addSeparator();
          menu.addItem(1003, "Remove All Inserts");
          // Each choice rebuilds the editor, this row included: the callbacks are copied out.
          auto expand = tools->onExpandAll, collapse = tools->onCollapseAll, remove = tools->onRemoveAll;
          menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [this, chain_id, expand, collapse, remove](int result) {
            if (result >= 1 && result <= static_cast<int>(kInsertTypes.size()))
              addInsert(chain_id, kInsertTypes[static_cast<size_t>(result - 1)].first);
            else if (result == 1001 && expand)
              expand();
            else if (result == 1002 && collapse)
              collapse();
            else if (result == 1003 && remove)
              remove();
          });
        };
        insert_strips_.push_back([raw = row.get()](float pixels) { raw->setStripWidth(pixels); });
        generators->addFixed(std::move(row), InsertRow::kHeight);
      }
    }
    // "+ Generator" stays visible under the generator list (placed in resized()).
    add_chain_ = std::make_unique<OnSurface<FlatButton>>("+ Generator"); // on the chassis, under the plates
    add_chain_->onClick = [this] {
      showAddMenu(add_chain_.get(), {}, kSourceTypes,
                  [this](const std::string& type) { context_.check(!context_.editor().addChain(type).empty()); });
    };
    addAndMakeVisible(*add_chain_);
    canvas_.addAndMakeVisible(*generators);
    columns_.push_back(std::move(generators));

    // ---- Effects (right): one tab per lane, then the master ----
    if (selected_lane_ != patch::kMasterId && !patch.findLane(selected_lane_))
      selected_lane_ = patch.lanes.empty() ? std::string(patch::kMasterId) : patch.lanes[0].id;
    if (context_.effectPlugin()) {
      // Modulith FX: every lane at once; a click picks one (or one of its effects).
      auto overview = std::make_unique<FxOverview>(context_, selected_lane_);
      for (auto& column : overview->columns()) {
        column->onSelect = [this](const std::string& lane) {
          selected_lane_ = lane;
          rebuildSoon();
        };
        column->onEffect = [this](const std::string& lane, const std::string& effect) {
          context_.layout().selected_effect = effect;
          reveal_effect_ = effect;
          if (lane != selected_lane_) {
            selected_lane_ = lane;
            rebuildSoon();
          }
          else {
            pickEffect(effect);
            resized(); // (scrolls to it)
          }
        };
        column->onAddEffect = [this](const std::string& lane, juce::Component* anchor) { showEffectMenu(anchor, {}, lane); };
        column->onMenu = [this](const std::string& lane) { showLaneMenu(lane); };
      }
      overview->onAddLane = [this] {
        std::string id = context_.editor().addLane();
        if (context_.check(!id.empty()))
          selected_lane_ = id;
      };
      addAndMakeVisible(*overview);
      fx_overview_ = std::move(overview);
      fx_mix_ = controlFor(context_, patch.mix, "mix", themed(0xff4fb6c4));
      if (fx_mix_) {
        fx_mix_->setStyle(ParamControl::Style::kHSlider);
        fx_mix_->setFaderLook();
        fx_mix_->setTooltip("Mix: the lanes against the dry input (lined up with the lanes' delay)");
        addAndMakeVisible(*fx_mix_);
      }
      fx_mix_label_.setText("MIX", juce::dontSendNotification);
      fx_mix_label_.setFont(fonts::label(11.0f));
      fx_mix_label_.setColour(juce::Label::textColourId, colours::kText);
      addAndMakeVisible(fx_mix_label_);
    }
    else {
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
    }

    auto effects = std::make_unique<Column>();
    const std::vector<patch::Module>* list = &patch.master.effects;
    const patch::Module* fader = &patch.master.fader;
    if (const patch::Lane* lane = patch.findLane(selected_lane_)) {
      list = &lane->effects;
      fader = &lane->fader;
    }
    std::string lane_id = selected_lane_;
    if (context_.effectPlugin()) {
      // Two to a row, in signal order; a click anywhere on one picks it.
      struct Picker : juce::MouseListener {
          std::function<void()> picked;
          void mouseDown(const juce::MouseEvent&) override {
            if (picked)
              picked();
          }
      };
      fx_chain_panels_.clear();
      fx_pickers_.clear();
      for (size_t i = 0; i < list->size(); i += 2) {
        std::vector<std::unique_ptr<ModulePanel>> row;
        for (size_t k = i; k < std::min(list->size(), i + 2); ++k) {
          auto panel = std::make_unique<ModulePanel>(context_, (*list)[k], PanelRole::kEffect);
          panel->setHighlighted((*list)[k].id == context_.layout().selected_effect);
          auto picker = std::make_unique<Picker>();
          picker->picked = [this, id = (*list)[k].id] { pickEffect(id); };
          panel->addMouseListener(picker.get(), true);
          fx_chain_panels_.push_back(panel.get());
          fx_pickers_.push_back(std::move(picker));
          row.push_back(std::move(panel));
        }
        effects->addPanelRow(std::move(row), 2);
      }
    }
    else {
      // Meeting the lanes' frame and header line: no boxes, no gaps, a line after each.
      effects->setFlush(true);
      for (const patch::Module& effect : *list)
        effects->addPanel(std::make_unique<ModulePanel>(context_, effect, PanelRole::kEffect)).setFramed(false);
    }
    // "+ Effect" stays visible under the lane's effects (placed in resized()).
    add_effect_ = std::make_unique<FlatButton>("+ Effect");
    add_effect_->onClick = [this, lane_id] {
      showEffectMenu(add_effect_.get(), {}, lane_id);
    };
    addAndMakeVisible(*add_effect_);
    {
      const patch::Lane* lane = patch.findLane(lane_id);
      const patch::Lane* output = lane ? patch.findLane(lane->output) : nullptr;
      lane_route_.setText(lane ? "TO " + juce::String(output ? output->name : std::string("Master")).toUpperCase() + "     LEVEL"
                               : juce::String("TO OUTPUT     LEVEL"),
                          juce::dontSendNotification);
      if (const graph::NodeType* type = graph::findNodeType(fader->type)) {
        for (const graph::ParamSpec& spec : type->params) {
          if (spec.name == "gain") {
            ScopedSurface caps(Surface::kCap); // on the lanes' header band
            lane_level_ = std::make_unique<OnSurface<ParamControl>>(context_, fader->id, spec, themed(0x99bbbbbb));
            lane_level_->setStyle(ParamControl::Style::kHSlider);
            lane_level_->setFaderLook();
            addAndMakeVisible(*lane_level_);
          }
        }
      }
      {
        auto options = std::make_unique<OnSurface<IconButton>>(IconButton::Kind::kDots);
        options->setTooltip(lane ? "Lane output, rename, remove" : "Remove all effects");
        options->onClick = [this, lane_id] { showLaneMenu(lane_id); };
        addAndMakeVisible(*options);
        lane_options_ = std::move(options);
      }
    }
    effects_canvas_.addAndMakeVisible(*effects);
    columns_.push_back(std::move(effects));

    // ---- Modulators (bottom): one height; each can collapse to its name strip ----
    // The sequencer's lanes first (narrow strips, always in reach without scrolling), then
    // the modulators in their order.
    std::vector<const patch::Module*> in_row;
    for (const patch::Module& modulator : patch.modulators)
      if (modulator.type == "mod.steps")
        in_row.push_back(&modulator);
    for (const patch::Module& modulator : patch.modulators)
      if (modulator.type != "mod.steps")
        in_row.push_back(&modulator);
    for (const patch::Module* each : in_row) {
      const patch::Module& modulator = *each;
      std::string id = modulator.id;
      // A sequencer lane is edited on its own page: here it is a strip to drag from.
      bool lane = modulator.type == "mod.steps";
      if (lane || collapsed_.count(id)) {
        auto strip = std::make_unique<CollapsedPanel>(context_, modulator);
        strip->framed = false; // the row draws the lines between its items
        strip->onExpand = [this, id, lane] {
          if (lane) {
            if (top_bar_->onPage)
              top_bar_->onPage(2);
            return;
          }
          collapsed_.erase(id);
          rebuildSoon();
        };
        modulator_canvas_.addAndMakeVisible(*strip);
        modulator_items_.push_back(strip.get());
        collapsed_panels_.push_back(std::move(strip));
      } else {
        auto panel = std::make_unique<ModulePanel>(context_, modulator, PanelRole::kModulator);
        panel->setFramed(false);
        panel->onCollapse = [this, id] {
          collapsed_.insert(id);
          rebuildSoon();
        };
        modulator_canvas_.addAndMakeVisible(*panel);
        modulator_items_.push_back(panel.get());
        modulator_panels_.push_back(std::move(panel));
      }
    }
    // Pinned at the right of the strip (placed in resized()): add, expand all, collapse all,
    // remove all. The sequencer's lanes are strips here and removed on their own page.
    add_modulator_ = std::make_unique<OnSurface<StripTools>>("modulators"); // on the header band
    add_modulator_->onAdd = [this](juce::Component* anchor) { showModulatorMenu(anchor); };
    add_modulator_->onExpandAll = [this] {
      collapsed_.clear();
      rebuildSoon();
    };
    add_modulator_->onCollapseAll = [this] {
      for (const patch::Module& modulator : context_.patch().modulators)
        if (modulator.type != "mod.steps")
          collapsed_.insert(modulator.id);
      rebuildSoon();
    };
    add_modulator_->onRemoveAll = [this] { context_.check(context_.editor().clearModulators()); };
    {
      size_t count = 0, folded = 0;
      for (const patch::Module& modulator : patch.modulators) {
        if (modulator.type == "mod.steps")
          continue;
        count++;
        folded += collapsed_.count(modulator.id);
      }
      add_modulator_->setState(folded > 0, folded < count, count > 0);
    }
    addAndMakeVisible(*add_modulator_);

    // ---- Macros (left column): eight at a time ----
    int& page = context_.layout().macro_page;
    page = juce::jlimit(0, std::max(0, (patch::kNumMacros - 1) / 8), page);
    // (Narrow, the page alone.)
    juce::String pages = page == 0 ? "1-8" : "9-16";
    macro_page_->setButtonText(macro_width_ >= 96 ? "MACROS " + pages : pages);
    for (int i = page * 8; i < page * 8 + 8 && i < patch::kNumMacros; ++i) {
      auto cell = std::make_unique<MacroCell>(context_, i);
      cell->framed = false; // one strip: the column draws the lines between
      addAndMakeVisible(*cell);
      macro_cells_.push_back(std::move(cell));
    }

    new_insert_.clear();
    signature_ = structureSignature();
    revision_ = context_.editor().revision();
    top_bar_->refresh();
    voice_bar_->refresh();
    resized();
    repaint();
  }

  void MainEditor::showLaneMenu(const std::string& lane_id) {
    const patch::Patch& current = context_.patch();
    const patch::Lane* lane = current.findLane(lane_id);
    if (!lane) {
      // The master has no output or name to change: only its effects can be cleared.
      if (lane_id != patch::kMasterId)
        return;
      juce::PopupMenu master;
      master.addItem("Remove All Effects", !current.master.effects.empty(), false,
                     [this] { context_.check(context_.editor().clearEffects(patch::kMasterId)); });
      master.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
      return;
    }
    juce::PopupMenu outputs;
    outputs.addItem(1, "Master", true, lane->output == patch::kMasterId);
    for (size_t i = 0; i < current.lanes.size(); ++i) {
      if (current.lanes[i].id != lane_id)
        outputs.addItem(10 + static_cast<int>(i), current.lanes[i].name, true, lane->output == current.lanes[i].id);
    }
    juce::PopupMenu menu;
    menu.addSubMenu("Output To", outputs);
    menu.addItem(3, "Rename Lane...");
    menu.addSeparator();
    menu.addItem(4, "Remove All Effects", !lane->effects.empty());
    menu.addItem(2, "Remove Lane");
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [this, lane_id](int result) {
      if (result == 0)
        return;
      if (result == 2) {
        context_.check(context_.editor().removeLane(lane_id));
        return;
      }
      if (result == 4) {
        context_.check(context_.editor().clearEffects(lane_id));
        return;
      }
      if (result == 3) {
        const patch::Lane* lane = context_.patch().findLane(lane_id);
        auto* window = new juce::AlertWindow("Rename Lane", "", juce::MessageBoxIconType::NoIcon, this);
        window->setLookAndFeel(&getLookAndFeel()); // ours, not the default a window would take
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
      if (result != 1 && (result < 10 || result - 10 >= static_cast<int>(now.lanes.size())))
        return; // the lanes changed while the menu was open
      std::string output = result == 1 ? std::string(patch::kMasterId) : now.lanes[static_cast<size_t>(result - 10)].id;
      context_.check(context_.editor().setLaneOutput(lane_id, output));
    });
  }

  void MainEditor::layoutCanvas() {
    if (columns_.size() < 2)
      return;
    int generator_width = main_view_.getMaximumVisibleWidth();
    // A source's strip is 65 of its face's 1434 units; a source is the column less the
    // generator plate's inset each side.
    for (const auto& set_strip : insert_strips_)
      set_strip(65.0f / 1434.0f * (generator_width - 8));
    int height = columns_[0]->layout(generator_width);
    columns_[0]->setBounds(0, 0, generator_width, height);
    canvas_.setSize(generator_width, height);
    canvas_.extent = { 0, 0, generator_width, height };

    int effects_width = effects_view_.getMaximumVisibleWidth();
    int effects_height = columns_[1]->layout(effects_width);
    columns_[1]->setBounds(0, 0, effects_width, effects_height);
    effects_canvas_.setSize(effects_width, effects_height);
    effects_canvas_.extent = { 0, 0, effects_width, effects_height };

    // Modulator strip: every item the strip's height; collapsed ones a fixed narrow width.
    // No boxes and no gaps: they meet the section's frame, a line after each.
    int panel_height = std::max(80, modulator_view_.getMaximumVisibleHeight());
    int x = 0;
    modulator_canvas_.dividers.clear();
    modulator_canvas_.divider_colour = themed(0xff1c1d20);
    for (juce::Component* item : modulator_items_) {
      auto* panel = dynamic_cast<ModulePanel*>(item);
      auto* strip = dynamic_cast<CollapsedPanel*>(item);
      int width = panel ? panel->preferredWidth(panel_height) : strip ? strip->preferredWidth(panel_height) : CollapsedPanel::kWidth;
      item->setBounds(x, 0, width, panel_height);
      modulator_canvas_.dividers.push_back(x + width);
      x += width + 1;
    }
    modulator_canvas_.repaint();
    modulator_canvas_.setSize(std::max(x, modulator_view_.getWidth()), panel_height);
  }

  // Modulith FX: the effect picked, outlined in its lane's list and on its panel.
  void MainEditor::pickEffect(const std::string& effect_id) {
    context_.layout().selected_effect = effect_id;
    for (ModulePanel* panel : fx_chain_panels_)
      panel->setHighlighted(panel->moduleId() == effect_id);
    if (fx_overview_)
      for (auto* child : fx_overview_->getChildren())
        child->repaint();
    if (fx_overview_)
      fx_overview_->repaint();
  }

  void MainEditor::rebuildSoon() {
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainEditor>(this)] {
      if (safe != nullptr)
        safe->rebuild();
    });
  }

  void MainEditor::resized() {
    lane_header_ = {}; // set below where the lanes show
    constexpr int kPad = 3;
    auto bounds = getLocalBounds();
    // The footer along the very bottom, under every page (and the wavetable editor).
    if (footer_) {
      footer_->setBounds(bounds.removeFromBottom(Footer::kHeight));
      footer_->toFront(false);
    }
    // The wavetable editor takes the rest of the window, header included.
    if (wavetable_editor_)
      wavetable_editor_->setBounds(bounds);
    top_bar_->setBounds(bounds.removeFromTop(kTopBarHeight));
    bounds.reduce(1, 1);

    // Macro column: eight cells sharing the height.
    macro_width_ = juce::jlimit(52, 180, macro_width_);
    macro_page_->setButtonText(juce::String(macro_width_ >= 96 ? "MACROS " : "") + (context_.layout().macro_page == 0 ? "1-8" : "9-16"));
    macro_frame_ = bounds.removeFromLeft(macro_collapsed_ ? 24 : macro_width_);
    for (auto& cell : macro_cells_)
      cell->setVisible(!macro_collapsed_);
    macro_resizer_->setVisible(!macro_collapsed_);
    macro_page_->setVisible(!macro_collapsed_);
    // The column is one strip: a header band (its line level with the lanes' header line),
    // then the macros edge to edge inside the frame, a line between each.
    macro_dividers_.clear();
    auto inner = macro_frame_.reduced(1);
    macro_header_ = inner.removeFromTop(28);
    if (macro_collapsed_) {
      macro_toggle_->setBounds(macro_header_.withSizeKeepingCentre(12, 12));
    } else {
      auto heading = macro_header_.reduced(kPad, 0);
      macro_toggle_->setBounds(heading.removeFromRight(16).withSizeKeepingCentre(11, 11));
      macro_page_->setBounds(heading.withSizeKeepingCentre(heading.getWidth(), 18));
      macro_dividers_.push_back(inner.removeFromTop(1));
      int count = std::max<int>(1, static_cast<int>(macro_cells_.size()));
      float each = (inner.getHeight() - (count - 1)) / static_cast<float>(count);
      for (size_t i = 0; i < macro_cells_.size(); ++i) {
        int top = inner.getY() + juce::roundToInt(i * (each + 1.0f));
        int bottom = inner.getY() + juce::roundToInt((i + 1) * (each + 1.0f)) - 1;
        macro_cells_[i]->setBounds(inner.getX(), top, inner.getWidth(), bottom - top);
        if (i + 1 < macro_cells_.size())
          macro_dividers_.push_back({ inner.getX(), bottom, inner.getWidth(), 1 });
      }
    }
    // (Placed below, once the modulators are: it stops where they join the macros.)
    auto macro_grip = bounds.removeFromLeft(6);
    // The browser covers everything but the macros.
    if (browser_)
      browser_->setBounds(bounds.withTop(kTopBarHeight));

    // The keyboard (Modulith FX has none): above the modulators, under whichever page is
    // shown, or below them at the foot of the editor; or hidden (see keyboardMenu()).
    bool fx = context_.effectPlugin();
    bool keys_shown = !fx && interfacePreference(kKeyboardShown, true);
    bool keys_below = interfacePreference(kKeyboardBelow, false);
    keys_->setVisible(keys_shown);
    if (keys_shown && keys_below) {
      keys_->setBounds(bounds.removeFromBottom(30).reduced(2, 0));
      bounds.removeFromBottom(kPad);
    }
    // Modulators along the bottom, the voice bar pinned at their right.
    modulator_height_ = juce::jlimit(160, std::max(160, bounds.getHeight() - 240), modulator_height_);
    // Minimised, the section is its header alone: the same height, so nothing moves in it.
    // The frame's top line to the line under the band, as tall as the lanes' header; its row
    // then sits level with the voice bar's title beside it.
    constexpr int kModulationHeader = 30;
    modulator_frame_ = bounds.removeFromBottom(modulators_collapsed_ ? kModulationHeader : modulator_height_);
    // Joined to the macro column: its left line is the macros' right one, no space between.
    modulator_frame_.setLeft(macro_frame_.getRight() - 1);
    // And flush with the window's right edge: its right line is the window's last column.
    modulator_frame_.setRight(getWidth());
    macro_resizer_->setBounds(macro_grip.withBottom(modulator_frame_.getY()));
    strip_resizer_->setBounds(bounds.removeFromBottom(6));
    if (keys_shown && !keys_below)
      keys_->setBounds(bounds.removeFromBottom(30).reduced(2, 0));
    bounds.removeFromBottom(kPad);
    strip_resizer_->setVisible(!modulators_collapsed_);
    modulator_view_.setVisible(!modulators_collapsed_);
    bool voice_open = !modulators_collapsed_ && !fx && !voice_bar_->collapsed();
    voice_bar_->setVisible(voice_open);
    voice_show_->setVisible(!modulators_collapsed_ && !fx && !voice_open);
    if (add_modulator_)
      add_modulator_->setVisible(!modulators_collapsed_);
    modulator_expand_->setVisible(modulators_collapsed_);
    // The section's header: a band across the top of its frame (the lanes' kind), on/off and
    // "MODULATION" (painted) at the left, minimise or bring back at the right.
    auto header_row = [](juce::Rectangle<int> header) { return header.withTrimmedTop(1).withTrimmedBottom(1); };
    if (modulators_collapsed_) {
      modulation_strip_ = modulator_frame_;
      auto row = header_row(modulation_strip_);
      modulation_power_.setBounds(row.withWidth(30).withSizeKeepingCentre(12, 12));
      modulator_expand_->setBounds(row.withLeft(row.getRight() - 30).withSizeKeepingCentre(12, 12));
    }
    else {
      auto inside = modulator_frame_;
      // The voice bar is the section's right end: its full height, up to the frame's lines.
      // Folded, it goes, and the header reaches across.
      if (voice_open)
        voice_bar_->setBounds(inside.removeFromRight(VoiceBar::kWidth + 1).reduced(0, 1).withTrimmedRight(1));
      modulation_strip_ = inside.removeFromTop(kModulationHeader);
      // The line under the header runs on across the voice bar to the section's end.
      if (voice_open)
        voice_bar_->setHeaderLine(modulation_strip_.getBottom() - 1 - voice_bar_->getY());
      auto row = header_row(modulation_strip_);
      modulation_power_.setBounds(row.withWidth(30).withSizeKeepingCentre(12, 12));
      // (No minimise button: a double-click on the header does it.)
      // + right after the title, as the lanes' + follows their tabs.
      if (add_modulator_) {
        int title = juce::roundToInt(juce::GlyphArrangement::getStringWidth(fonts::light(13.0f), "MODULATION"));
        add_modulator_->setBounds(row.getX() + 30 + title + 8, row.getY(), 24, row.getHeight());
      }
      // "VOICE" at the right end, about where the voice bar's own title sits.
      voice_show_->setBounds(row.withTrimmedRight(14).removeFromRight(60));
      // Right under the header's line, inside the frame's (the voice bar's line is its right).
      modulator_view_.setBounds(inside.withTrimmedLeft(1).withTrimmedBottom(1).withTrimmedRight(voice_open ? 0 : 1));
    }

    // The matrix and advanced pages take the place of the generators and the lanes.
    int page = context_.layout().page;
    if (fx && page > 1)
      page = context_.layout().page = 0; // (its pages: the effects and the matrix)
    bool matrix = page != 0;
    matrix_frame_ = matrix ? bounds : juce::Rectangle<int>();
    matrix_->setVisible(page == 1);
    matrix_->setBounds(bounds);
    sequencer_->setVisible(page == 2);
    if (page != 2)
      sequencer_->setExpanded(false); // large only while it is the page shown
    keys_->backed = sequencer_->expanded();
    if (sequencer_->expanded()) {
      // Large: over everything under the top bar, the keyboard along its foot.
      auto large = getLocalBounds().withTop(kTopBarHeight).withTrimmedBottom(Footer::kHeight);
      if (keys_shown)
        keys_->setBounds(large.removeFromBottom(30)); // touching the page: nothing behind shows between
      sequencer_->setBounds(large);
      sequencer_->toFront(false);
      keys_->toFront(false);
    }
    else
      sequencer_->setBounds(bounds);
    advanced_->setVisible(page == 3);
    advanced_->setBounds(bounds);
    main_view_.setVisible(!matrix);
    effects_view_.setVisible(!matrix);
    column_resizer_->setVisible(!matrix);
    lane_route_.setVisible(!matrix);
    for (juce::Component* part : { static_cast<juce::Component*>(add_chain_.get()),
                                   static_cast<juce::Component*>(add_effect_.get()), lane_tabs_.get(),
                                   static_cast<juce::Component*>(lane_level_.get()),
                                   static_cast<juce::Component*>(lane_options_.get()) })
      if (part)
        part->setVisible(!matrix);

    if (fx) {
      // The overview along the top, the chosen lane's effects under it.
      main_view_.setVisible(false);
      column_resizer_->setVisible(false);
      lane_route_.setVisible(false);
      for (juce::Component* part : { static_cast<juce::Component*>(add_chain_.get()), static_cast<juce::Component*>(lane_level_.get()),
                                     static_cast<juce::Component*>(lane_options_.get()) })
        if (part)
          part->setVisible(false);
      generator_frame_ = {};
      if (fx_mix_) {
        fx_mix_label_.setBounds(384, 0, 34, kTopBarHeight);
        fx_mix_->setBounds(418, (kTopBarHeight - 12) / 2, 104, 12);
        fx_mix_->toFront(false);
        fx_mix_label_.toFront(false);
      }
      overview_frame_ = matrix ? juce::Rectangle<int>() : bounds.removeFromTop(kFxOverviewHeight);
      if (fx_overview_) {
        fx_overview_->setVisible(!matrix);
        fx_overview_->setBounds(overview_frame_);
      }
      if (!matrix)
        bounds.removeFromTop(6);
      lane_frame_ = matrix ? juce::Rectangle<int>() : bounds;
      auto lanes = bounds.reduced(kPad);
      if (add_effect_)
        add_effect_->setBounds(lanes.removeFromBottom(20));
      effects_view_.setBounds(lanes);
      layoutCanvas();
      if (!reveal_effect_.empty() && columns_.size() > 1) {
        for (int i = 0; i < columns_[1]->getNumChildComponents(); ++i)
          if (auto* panel = dynamic_cast<ModulePanel*>(columns_[1]->getChildComponent(i)); panel && panel->moduleId() == reveal_effect_)
            effects_view_.setViewPosition(0, std::max(0, panel->getY() - 4));
        reveal_effect_.clear();
      }
      if (browser_ && browser_->isVisible())
        browser_->toFront(false);
      if (wavetable_editor_)
        wavetable_editor_->toFront(false);
      repaint();
      return;
    }
    overview_frame_ = {};
    // Generators and lanes share the rest; the grip between them trades width.
    generator_frame_ = bounds.removeFromLeft(juce::roundToInt(bounds.getWidth() * split_));
    column_resizer_->setBounds(bounds.removeFromLeft(6));
    // Flush with the window's right edge, as the modulators below are.
    lane_frame_ = bounds.withRight(getWidth());
    {
      // No frame around the generators (their plates group them), so no inset either: the
      // first plate's top lines up with the macro and lane frames beside it.
      auto generators = generator_frame_.withTrimmedBottom(kPad);
      if (add_chain_)
        add_chain_->setBounds(generators.removeFromBottom(20));
      main_view_.setBounds(generators);
    }
    auto lanes = lane_frame_.reduced(kPad);
    auto row = lanes.removeFromTop(26);
    // The band behind the row: inside the frame's line, down to the row's foot.
    lane_header_ = lane_frame_.isEmpty() ? juce::Rectangle<int>()
                                         : juce::Rectangle<int>(lane_frame_.getX() + 1, lane_frame_.getY() + 1, lane_frame_.getWidth() - 2,
                                                                row.getBottom() - lane_frame_.getY() - 1);
    if (lane_options_)
      lane_options_->setBounds(row.removeFromRight(22).withSizeKeepingCentre(14, 14));
    else
      row.removeFromRight(22);
    row.removeFromRight(8);
    if (lane_level_)
      lane_level_->setBounds(row.removeFromRight(76).withSizeKeepingCentre(76, 12));
    row.removeFromRight(8);
    lane_route_.setBounds(row.removeFromRight(170));
    if (lane_tabs_)
      lane_tabs_->setBounds(row);
    // The effects: right under the header's line, inside the frame's lines, "+ Effect" at the foot.
    auto effects_area = lane_frame_.reduced(1).withTop(lane_header_.getBottom() + 1);
    if (add_effect_)
      add_effect_->setBounds(effects_area.removeFromBottom(20).reduced(kPad, 0));
    effects_view_.setBounds(effects_area);
    layoutCanvas();
    // Rebuilding the page adds its pieces last, which would put them over an open overlay:
    // the browser and the wavetable editor stay on top.
    if (browser_ && browser_->isVisible())
      browser_->toFront(false);
    if (wavetable_editor_)
      wavetable_editor_->toFront(false);
    // The frames around the sections are painted here, not by the sections: when a grip
    // moves them, the board is drawn again so no outline is left where a frame was.
    repaint();
  }

  void MainEditor::paint(juce::Graphics& g) {
    bool matrix = !matrix_frame_.isEmpty();
    bool two_tone = themeHasSurfaces();
    if (two_tone) {
      // A two-tone theme: a dark chassis, each framed section's inside the panels' deck (the
      // generators' plates are the deck themselves).
      {
        ScopedSurface chassis(Surface::kCap);
        g.fillAll(themed(0xff1b1c1e));
      }
      g.setColour(skin::kBody);
      for (const auto& frame : { macro_frame_, matrix ? juce::Rectangle<int>() : lane_frame_, modulator_frame_, overview_frame_,
                                 matrix_frame_ })
        if (!frame.isEmpty())
          g.fillRect(frame.reduced(1));
    }
    else {
      // The board: one body colour. Sections are boxes on it, grouped by four frames.
      g.fillAll(skin::kBody);
    }
    // The frames, the header bands and their titles are the caps (in most themes, the same).
    ScopedSurface caps(Surface::kCap);
    // A header band: a faint lift over the board, or in a two-tone theme the cap itself.
    juce::Colour band_colour = two_tone ? juce::Colour(skin::kBody) : themed(0x0ebbbbbb);
    // The matrix, sequencer and advanced pages' sections are boxes of their own: no frame
    // around them all.
    bool page_framed = false;
    // The generators' plates group them: no frame around the column either.
    // The modulators are joined to the macro column, sharing its right line: square corners
    // where they meet, and neither frame's halo inside the other.
    bool joined = !macro_frame_.isEmpty() && !modulator_frame_.isEmpty() && modulator_frame_.getX() < macro_frame_.getRight();
    bool flush_bottom = joined && modulator_frame_.getBottom() == macro_frame_.getBottom();
    auto draw_frame = [&g](juce::Rectangle<int> frame, bool top_left, bool top_right, bool bottom_left, bool bottom_right,
                           juce::Rectangle<int> other) {
      auto box = frame.toFloat().reduced(0.5f);
      auto outline = [&](juce::Rectangle<float> r, float radius) {
        juce::Path path;
        path.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius, top_left, top_right, bottom_left,
                                 bottom_right);
        return path;
      };
      {
        juce::Graphics::ScopedSaveState state(g);
        if (!other.isEmpty())
          g.excludeClipRegion(other);
        g.setColour(themed(0x12bb7500));
        g.strokePath(outline(box.expanded(1.0f), 5.0f), juce::PathStrokeType(1.0f));
      }
      g.setColour(themed(0xff161614));
      g.strokePath(outline(box, 4.0f), juce::PathStrokeType(1.0f));
    };
    draw_frame(macro_frame_, true, true, true, !flush_bottom, joined ? modulator_frame_ : juce::Rectangle<int>());
    // Flush with the window's right edge: square there.
    bool flush_right = modulator_frame_.getRight() >= getWidth();
    draw_frame(modulator_frame_, !joined, !flush_right, !joined, !flush_right, joined ? macro_frame_ : juce::Rectangle<int>());
    bool lanes_flush = !lane_frame_.isEmpty() && lane_frame_.getRight() >= getWidth();
    if (!matrix && !lane_frame_.isEmpty())
      draw_frame(lane_frame_, true, !lanes_flush, true, !lanes_flush, {});
    for (const auto& frame : { matrix ? (page_framed ? matrix_frame_ : juce::Rectangle<int>()) : juce::Rectangle<int>(), overview_frame_ }) {
      if (!frame.isEmpty())
        draw_frame(frame, true, true, true, true, {});
    }
    // The macros' header band (open: a line under it) and the lines between the macros.
    if (!macro_header_.isEmpty()) {
      auto band = macro_header_.toFloat();
      juce::Path shape;
      shape.addRoundedRectangle(band.getX(), band.getY(), band.getWidth(), band.getHeight(), 3.5f, 3.5f, true, true, macro_collapsed_,
                                macro_collapsed_ && !joined);
      g.setColour(band_colour);
      g.fillPath(shape);
      ScopedSurface deck(Surface::kDeck);
      g.setColour(themed(0xff1c1d20));
      for (const auto& divider : macro_dividers_)
        g.fillRect(divider);
    }
    // The lanes' header: a band across the top of their frame, a line under it level with
    // the line under each generator's caption beside it, the tabs sitting on that line.
    if (!lane_header_.isEmpty() && !matrix) {
      auto band = lane_header_.toFloat();
      juce::Path shape;
      shape.addRoundedRectangle(band.getX(), band.getY(), band.getWidth(), band.getHeight(), 3.5f, 3.5f, true, !lanes_flush, false, false);
      g.setColour(band_colour);
      g.fillPath(shape);
      g.setColour(themed(0xff1c1d20));
      g.fillRect(band.getX(), band.getBottom(), band.getWidth(), 1.0f);
    }
    bool modulating = modulation_power_.getToggleState();
    juce::Colour title = modulating ? juce::Colour(colours::kModulation) : juce::Colour(colours::kDisabled);
    if (!modulation_strip_.isEmpty()) {
      // The header: a band inside the frame's line, as the lanes' is. Open, a line under it and
      // the voice bar beside it; minimised, the band is the whole bar.
      auto header = modulation_strip_.toFloat();
      auto band = header.withTrimmedLeft(1.0f).withTrimmedTop(1.0f).withTrimmedBottom(1.0f);
      bool reaches_right = modulators_collapsed_ || !voice_bar_->isVisible();
      if (reaches_right)
        band = band.withTrimmedRight(1.0f);
      juce::Path shape;
      // Its corners follow the frame's: square where it joins the macros and at the window's edge.
      bool round_right = reaches_right && !flush_right;
      shape.addRoundedRectangle(band.getX(), band.getY(), band.getWidth(), band.getHeight(), 3.5f, 3.5f, !joined, round_right,
                                modulators_collapsed_ && !joined, modulators_collapsed_ && round_right);
      g.setColour(band_colour);
      g.fillPath(shape);
      if (!modulators_collapsed_) {
        g.setColour(themed(0xff1c1d20));
        g.fillRect(band.getX(), band.getBottom(), band.getWidth(), 1.0f);
      }
      g.setColour(title);
      g.setFont(fonts::light(13.0f));
      g.drawText("MODULATION", band.withTrimmedLeft(29.0f), juce::Justification::centredLeft);
    }
  }

  // The section's on/off dot is lit while any modulator is on.
  void MainEditor::refreshModulationPower() {
    bool any = false;
    for (const patch::Module& modulator : context_.patch().modulators)
      any = any || modulator.enabled;
    if (any != modulation_power_.getToggleState()) {
      modulation_power_.setToggleState(any, juce::dontSendNotification);
      repaint(modulator_frame_);
    }
  }

  bool MainEditor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
      // Escape closes what is open on top: a modulation menu, then the sequencer's large view.
      if (closeRoutingMenus(*this))
        return true;
      if (sequencer_->isVisible() && sequencer_->closePopups())
        return true;
      if (sequencer_->expanded()) {
        sequencer_->setExpanded(false);
        return true;
      }
      return false;
    }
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
    // The theme changed (here or in another instance's editor): start again in its colours.
    if (theme_revision_ != themeRevision()) {
      theme_revision_ = themeRevision();
      if (context_.reloadEditor) {
        juce::MessageManager::callAsync(context_.reloadEditor);
        return;
      }
      shared_look_->look.applyTheme();
      look_.applyTheme();
      rebuild();
      sendLookAndFeelChange();
      repaint();
    }
    bool learning = context_.host().midiLearning();
    if (was_learning_ && !learning)
      top_bar_->setStatus({});
    was_learning_ = learning;
    // Every tick: displays and knobs follow the engine's live values.
    if (context_.layout().page == 0) {
      for (auto& column : columns_)
        column->animate();
    }
    else if (context_.layout().page == 1) {
      matrix_->animate();
    }
    else if (context_.layout().page == 2) {
      sequencer_->animate();
    }
    for (auto& panel : modulator_panels_)
      panel->animate();
    for (auto& cell : macro_cells_)
      cell->animate();
    keys_->animate();
    top_bar_->animate();
    if (++meter_ticks_ >= 10) {
      meter_ticks_ = 0;
      footer_->updateMeter();
      for (auto& column : columns_)
        column->updateMeters();
      for (auto& panel : modulator_panels_)
        panel->updateMeter();
      for (auto& panel : header_faders_)
        panel->updateMeter();
    }
    if (layout_revision_ != context_.layout().revision) {
      // The layout was replaced (a project was loaded with the editor open).
      layout_revision_ = context_.layout().revision;
      rebuild();
      resized();
      repaint();
    }
    int revision = context_.editor().revision();
    if (revision == revision_) {
      return;
    }
    revision_ = revision;
    refreshModulationPower();
    matrix_->refresh();
    sequencer_->refresh();
    keys_->repaint(); // the scale's notes, as they are now
    advanced_->refresh();
    if (browser_ && browser_->isVisible())
      browser_->refreshInfo();
    if (wavetable_editor_ && !wavetable_editor_->patchChanged()) {
      // Its oscillator is gone (a preset was loaded): stay in the editor on the oscillator
      // in the same place, else the patch's first one; close only when there is none.
      const patch::Patch& patch = context_.patch();
      std::string replacement;
      auto [chain, source] = wavetable_slot_;
      if (chain >= 0 && chain < static_cast<int>(patch.chains.size()) &&
          source >= 0 && source < static_cast<int>(patch.chains[static_cast<size_t>(chain)].sources.size()) &&
          patch.chains[static_cast<size_t>(chain)].sources[static_cast<size_t>(source)].type == "gen.wavetable")
        replacement = patch.chains[static_cast<size_t>(chain)].sources[static_cast<size_t>(source)].id;
      for (const patch::Chain& each : patch.chains)
        for (const patch::Module& module : each.sources)
          if (replacement.empty() && module.type == "gen.wavetable")
            replacement = module.id;
      showWavetableEditor(replacement);
    }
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
    for (auto& cell : macro_cells_)
      cell->refresh();
    for (auto& strip : collapsed_panels_)
      strip->repaint();
    if (lane_level_)
      lane_level_->refresh();
    voice_bar_->refresh();
    top_bar_->refresh();
  }
} // namespace modulith::ui2
