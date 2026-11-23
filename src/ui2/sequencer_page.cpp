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

#include "sequencer_page.h"

#include "node_library.h"
#include "param_control.h"
#include "side_panels.h"

#include <cmath>
#include <random>

namespace modulith::ui2 {
  namespace {
    constexpr int kLaneHeight = 70;
    constexpr int kLaneGap = 10;
    constexpr int kLeft = 138; // the handle and the name
    constexpr int kRight = 262; // randomise, rate, steps, bipolar, smooth, remove

    // A lane's colour, by its place.
    juce::Colour laneColour(int index) {
      static const juce::uint32 kColours[] = { 0xffe6a030, 0xffc97fbf, 0xff3fae3a, 0xff5aa9e6,
                                               0xff2fb8a6, 0xffe0564a, 0xff9a86e8, 0xffd6c23a };
      return themed(kColours[index % 8]);
    }

    const graph::ParamSpec* stepsSpec(const std::string& name) {
      for (const graph::ParamSpec& spec : graph::stepsType().params)
        if (spec.name == name)
          return &spec;
      return nullptr;
    }
  } // namespace

  // One lane: the handle and name, the steps, and its settings at the right.
  class SequencerPage::Lane : public juce::Component, public juce::SettableTooltipClient {
    public:
      Lane(UiContext& context, std::string id, int index) : context_(context), id_(std::move(id)), index_(index) { }

      const std::string& id() const { return id_; }

      float value(const std::string& name) const {
        const patch::Module* module = context_.patch().findModule(id_);
        const graph::ParamSpec* spec = stepsSpec(name);
        if (!module || !spec)
          return 0.0f;
        auto set = module->params.find(name);
        return set == module->params.end() ? spec->default_value : set->second;
      }
      int steps() const { return juce::jlimit(1, graph::kMaxSequenceSteps, juce::roundToInt(value("steps"))); }
      bool bipolar() const { return value("bipolar") >= 0.5f; }

      // ---- where things are ----
      juce::Rectangle<int> handleArea() const { return { 14, getHeight() / 2 - 12, 24, 24 }; }
      juce::Rectangle<int> grid() const { return getLocalBounds().withTrimmedLeft(kLeft).withTrimmedRight(kRight); }
      juce::Rectangle<int> box(int which) const {
        // 0 randomise, 1 rate, 2 steps, 3 bipolar, 4 smooth, 5 remove
        static constexpr int kX[] = { 14, 46, 112, 160, 190, 236 };
        static constexpr int kW[] = { 20, 58, 40, 22, 38, 20 };
        return { getWidth() - kRight + kX[which], 8, kW[which], 24 };
      }
      int boxAt(juce::Point<int> at) const {
        for (int i = 0; i < 6; ++i)
          if (box(i).expanded(2, 3).contains(at))
            return i;
        return -1;
      }

      void paint(juce::Graphics& g) override {
        const patch::Module* module = context_.patch().findModule(id_);
        if (!module)
          return;
        bool enabled = module->enabled;
        juce::Colour colour = enabled ? laneColour(index_) : juce::Colour(colours::kDisabled);
        bool connected = false;
        for (const patch::Routing& routing : context_.patch().routings)
          connected = connected || routing.source == id_;
        drawModulationPie(g, handleArea().toFloat().withSizeKeepingCentre(16.0f, 16.0f), connected);
        g.setColour(colour);
        g.setFont(fonts::label(12.0f));
        g.drawFittedText(juce::String(module->name).toUpperCase(), juce::Rectangle<int>(46, 0, kLeft - 52, getHeight()),
                         juce::Justification::centredLeft, 1, 0.8f);

        // The steps.
        auto area = grid();
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(area.toFloat(), 4.0f);
        int count = steps();
        float width = static_cast<float>(area.getWidth()) / count;
        bool two_way = bipolar();
        if (playing_ >= 0 && playing_ < count) {
          g.setColour(themed(0x14bbbbbb));
          g.fillRect(juce::Rectangle<float>(area.getX() + playing_ * width, static_cast<float>(area.getY()), width,
                                            static_cast<float>(area.getHeight())));
        }
        if (hover_step_ >= 0 && hover_step_ < count) {
          g.setColour(colour.withAlpha(0.12f));
          g.fillRect(juce::Rectangle<float>(area.getX() + hover_step_ * width, static_cast<float>(area.getY()), width,
                                            static_cast<float>(area.getHeight())));
        }
        for (int i = 0; i < count; ++i) {
          float x = area.getX() + i * width;
          if (i > 0) {
            g.setColour(themed(i % 4 == 0 ? 0xff3d4046 : 0xff33363b));
            g.fillRect(x, static_cast<float>(area.getY()), 1.0f, static_cast<float>(area.getHeight()));
          }
          float v = juce::jlimit(0.0f, 1.0f, value("step_" + std::to_string(i + 1)));
          auto bar = juce::Rectangle<float>(x + std::min(4.0f, width * 0.12f), 0.0f, width - 2.0f * std::min(4.0f, width * 0.12f), 0.0f);
          float top = area.getY() + 3.0f, bottom = area.getBottom() - 3.0f, middle = area.getCentreY();
          float y = bottom - v * (bottom - top);
          if (two_way)
            bar = bar.withY(std::min(y, middle)).withHeight(std::max(2.0f, std::abs(y - middle)));
          else
            bar = bar.withY(y).withHeight(std::max(2.0f, bottom - y));
          g.setColour(colour.withAlpha(i == playing_ ? 1.0f : 0.8f));
          g.fillRoundedRectangle(bar, 2.0f);
        }
        if (two_way) {
          g.setColour(themed(0xff55585e));
          g.fillRect(area.getX(), area.getCentreY(), area.getWidth(), 1);
        }

        // Settings.
        auto field = [&](int which, const juce::String& text, const char* label, bool lit = false) {
          auto bounds = box(which);
          g.setColour(lit ? colour.withAlpha(0.22f) : themed(0x10bbbbbb));
          g.fillRoundedRectangle(bounds.toFloat(), 3.0f);
          g.setColour(lit ? colour : juce::Colour(colours::kText));
          g.setFont(fonts::light(13.0f));
          g.drawFittedText(text, bounds, juce::Justification::centred, 1, 0.75f);
          g.setColour(themed(0xff838486));
          g.setFont(fonts::label(9.5f));
          g.drawText(label, bounds.withY(bounds.getBottom() + 3).withHeight(12).expanded(14, 0), juce::Justification::centred);
        };
        const graph::ParamSpec* rate = stepsSpec("rate");
        field(1, rate ? formatValue(*rate, value("rate")) : juce::String(), "RATE");
        field(2, juce::String(count), "STEPS");
        field(3, juce::String::fromUTF8("\xc2\xb1"), "", two_way);
        field(4, juce::String(juce::roundToInt(value("smooth") * 100.0f)) + "%", "SMOOTH");
        // Randomise: a die. Remove: an x, red under the mouse.
        auto die = box(0).toFloat().withSizeKeepingCentre(15.0f, 15.0f);
        g.setColour(hover_ == 0 ? juce::Colour(colours::kBrightText) : themed(0xff8a8c90));
        g.drawRoundedRectangle(die, 3.0f, 1.2f);
        for (auto spot : { juce::Point<float>(0.28f, 0.28f), juce::Point<float>(0.5f, 0.5f), juce::Point<float>(0.72f, 0.72f) })
          g.fillEllipse(juce::Rectangle<float>(2.4f, 2.4f).withCentre(die.getRelativePoint(spot.x, spot.y)));
        auto cross = box(5).toFloat().withSizeKeepingCentre(8.0f, 8.0f);
        g.setColour(hover_ == 5 ? themed(0xffe0564a) : themed(0xff6a6c70));
        g.drawLine({ cross.getTopLeft(), cross.getBottomRight() }, 1.4f);
        g.drawLine({ cross.getTopRight(), cross.getBottomLeft() }, 1.4f);
      }

      void mouseMove(const juce::MouseEvent& event) override {
        int now = boxAt(event.getPosition());
        // The step under the mouse lights up, and says what it holds.
        int step = -1;
        if (grid().contains(event.getPosition()))
          step = juce::jlimit(0, steps() - 1, static_cast<int>((event.position.x - grid().getX()) / (static_cast<float>(grid().getWidth()) / steps())));
        if (now != hover_ || step != hover_step_) {
          hover_ = now;
          hover_step_ = step;
          repaint();
        }
        if (step >= 0) {
          float v = value("step_" + std::to_string(step + 1));
          setTooltip("Step " + juce::String(step + 1) + ": " + juce::String(juce::roundToInt((bipolar() ? v * 2.0f - 1.0f : v) * 100.0f)) + "%");
          return;
        }
        static const char* kTips[] = { "Randomise this lane", "How long each step lasts", "How many steps it plays",
                                       "Bipolar: the steps swing both ways around the middle",
                                       "Smooth: how much of each step glides in from the one before", "Remove this lane" };
        setTooltip(now >= 0 ? kTips[now]
                            : handleArea().contains(event.getPosition()) ? "Drag onto a control to modulate it" : "");
      }
      void mouseExit(const juce::MouseEvent&) override {
        hover_ = -1;
        hover_step_ = -1;
        repaint();
      }

      void mouseDown(const juce::MouseEvent& event) override {
        mode_ = kNothing;
        if (event.mods.isPopupMenu()) {
          // What the lane modulates, each with its amount, then the lane's own items.
          auto items = sourceMenuItems(context_, id_);
          const patch::Module* module = context_.patch().findModule(id_);
          bool enabled = !module || module->enabled;
          UiContext& context = context_;
          std::string id = id_;
          items.emplace_back(enabled ? "Disable" : "Enable", [&context, id, enabled] { context.check(context.editor().setEnabled(id, !enabled)); });
          items.emplace_back("Remove Lane", [&context, id] { context.check(context.editor().removeModule(id)); });
          showRoutingMenu(context_, *this, id_, true, std::move(items));
          return;
        }
        auto at = event.getPosition();
        if (handleArea().expanded(4).contains(at)) {
          mode_ = kHandle;
          return;
        }
        if (grid().contains(at)) {
          mode_ = kSteps;
          context_.editor().beginGesture();
          setStepAt(event.position);
          return;
        }
        switch (boxAt(at)) {
          case 0: randomise(); break;
          case 1: chooseRate(); break;
          case 2: chooseSteps(); break;
          case 3: context_.check(context_.editor().setParam(id_, "bipolar", bipolar() ? 0.0f : 1.0f)); break;
          case 4:
            mode_ = kSmooth;
            drag_start_ = value("smooth");
            context_.editor().beginGesture();
            break;
          case 5: {
            // Removing rebuilds the page, this lane included: after the click has returned.
            UiContext& context = context_;
            std::string id = id_;
            juce::MessageManager::callAsync([&context, id] { context.check(context.editor().removeModule(id)); });
            break;
          }
          default: break;
        }
        repaint();
      }
      void mouseDrag(const juce::MouseEvent& event) override {
        if (mode_ == kSteps)
          setStepAt(event.position);
        else if (mode_ == kSmooth) {
          float smooth = juce::jlimit(0.0f, 1.0f, drag_start_ - event.getDistanceFromDragStartY() / 150.0f);
          context_.editor().setParam(id_, "smooth", smooth);
          repaint();
        }
        else if (mode_ == kHandle) {
          startModulationDrag(*this, id_);
        }
      }
      void mouseUp(const juce::MouseEvent&) override {
        if (mode_ == kSteps || mode_ == kSmooth)
          context_.editor().endGesture();
        mode_ = kNothing;
      }

      // The step in play; returns whether it moved.
      void animate() {
        float step = -1.0f;
        int now = context_.liveOutput(id_, 1, step) && context_.playing() ? juce::roundToInt(step) : -1;
        if (now != playing_) {
          playing_ = now;
          repaint(grid());
        }
      }

    private:
      enum Mode { kNothing, kSteps, kSmooth, kHandle };

      // Drawing across the lane: the step under the mouse takes the height of the mouse.
      void setStepAt(juce::Point<float> at) {
        auto area = grid().toFloat();
        int count = steps();
        int step = juce::jlimit(0, count - 1, static_cast<int>((at.x - area.getX()) / (area.getWidth() / count)));
        float v = juce::jlimit(0.0f, 1.0f, (area.getBottom() - 3.0f - at.y) / std::max(1.0f, area.getHeight() - 6.0f));
        context_.editor().setParam(id_, "step_" + std::to_string(step + 1), v);
        repaint();
      }
      void randomise() {
        std::mt19937 engine(std::random_device{}());
        std::uniform_real_distribution<float> next(0.0f, 1.0f);
        context_.editor().beginGesture();
        for (int i = 0; i < graph::kMaxSequenceSteps; ++i)
          context_.editor().setParam(id_, "step_" + std::to_string(i + 1), next(engine));
        context_.editor().endGesture();
      }
      void chooseRate() {
        const graph::ParamSpec* rate = stepsSpec("rate");
        if (!rate)
          return;
        juce::PopupMenu menu;
        int current = juce::roundToInt(value("rate"));
        for (int i = 0; i <= juce::roundToInt(rate->max); ++i)
          menu.addItem(i + 1, formatValue(*rate, static_cast<float>(i)), true, i == current);
        choose(menu, box(1), "rate", 0.0f);
      }
      void chooseSteps() {
        juce::PopupMenu menu;
        int current = steps();
        for (int i = 1; i <= graph::kMaxSequenceSteps; ++i)
          menu.addItem(i, juce::String(i), true, i == current);
        choose(menu, box(2), "steps", 1.0f);
      }
      // Shows `menu` under a box; item n sets `name` to n - 1 + first.
      void choose(juce::PopupMenu& menu, juce::Rectangle<int> under, const std::string& name, float first) {
        juce::Component::SafePointer<Lane> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(under)),
                           [safe, name, first](int result) {
                             if (safe && result > 0) {
                               safe->context_.check(safe->context_.editor().setParam(safe->id_, name, result - 1 + first));
                               safe->repaint();
                             }
                           });
      }

      UiContext& context_;
      std::string id_;
      int index_ = 0;
      int hover_ = -1;
      int hover_step_ = -1;
      int playing_ = -1;
      Mode mode_ = kNothing;
      float drag_start_ = 0.0f;
  };

  // The heading over the lanes.
  class SequencerPage::Heading : public juce::Component {
    public:
      bool empty = true;
      void paint(juce::Graphics& g) override {
        auto area = getLocalBounds().withTrimmedLeft(14);
        g.setColour(colours::kText);
        g.setFont(fonts::label(12.0f));
        g.drawText("MODULATION LANES", area.removeFromLeft(150), juce::Justification::centredLeft);
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(11.5f));
        g.drawText(empty ? "Rows of steps in time with the host. Add one, then drag its handle onto any control."
                         : "Each is a modulation source: drag its handle onto any control, or from its strip on the Synth page.",
                   area, juce::Justification::centredLeft);
      }
  };

  // The note sequencer: its settings along the top, the notes of each step on a grid of the
  // scale, and a row each for octave, velocity, gate, repeat and chance.
  class SequencerPage::Notes : public juce::Component, public juce::SettableTooltipClient {
    public:
      static constexpr int kBar = 58;
      static constexpr int kNumbers = 16;
      static constexpr int kCell = 13; // a row of the note grid
      enum Row { kGrid, kOctave, kVelocity, kGate, kRepeat, kChance, kNumRows };
      static constexpr int kHeight = kBar + kNumbers + kCell * patch::kSequenceRows + 6 + 24 + 6 + 44 + 6 + 24 + 6 + 24 + 6 + 34 + 12;

      explicit Notes(UiContext& context) : context_(context) { }
      // The button at the right of the settings: the page large, over the whole editor.
      std::function<void()> onExpand;
      bool expanded = false;
      juce::Rectangle<int> expandArea() const { return { getWidth() - 40, 10, 24, 24 }; }

      const patch::Sequencer& pattern() const { return context_.patch().sequencer; }
      juce::Colour colour() const { return pattern().enabled ? themed(0xff5aa9e6) : juce::Colour(colours::kDisabled); }

      // ---- where things are ----
      juce::Rectangle<int> rowArea(int row) const {
        static constexpr int kHeights[] = { kCell * patch::kSequenceRows, 24, 44, 24, 24, 34 };
        int y = kBar + kNumbers;
        for (int i = 0; i < row; ++i)
          y += kHeights[i] + 6;
        return { kLeft, y, getWidth() - kLeft - kRight, kHeights[row] };
      }
      float stepWidth() const { return static_cast<float>(getWidth() - kLeft - kRight) / patch::kSequenceSteps; }
      int stepAt(float x) const {
        return juce::jlimit(0, patch::kSequenceSteps - 1, static_cast<int>((x - kLeft) / stepWidth()));
      }
      juce::Rectangle<int> die(int row) const { return juce::Rectangle<int>(20, 20).withCentre({ getWidth() - kRight + 24, rowArea(row).getCentreY() }); }
      // The settings: 0 rate, 1 steps, 2 direction, 3 keys, 4 root, 5 scale, 6 swing, 7 gate.
      juce::Rectangle<int> setting(int which) const {
        static constexpr int kX[] = { 0, 78, 142, 256, 372, 440, 602, 668 };
        static constexpr int kW[] = { 66, 52, 102, 104, 56, 150, 54, 54 };
        return { 46 + kX[which], 10, kW[which], 24 };
      }
      juce::Rectangle<int> power() const { return { 14, 14, 16, 16 }; }

      void paint(juce::Graphics& g) override {
        const patch::Sequencer& seq = pattern();
        juce::Colour ink = colour();
        skin::drawPowerDot(g, power().toFloat(), seq.enabled, themed(0xff5aa9e6));

        static const char* const kDirections[] = { "Forward", "Backward", "Pendulum", "Random" };
        static const char* const kKeys[] = { "Transpose", "Fixed", "Latch" };
        const graph::ParamSpec* rate = stepsSpec("rate");
        juce::String values[] = { rate ? formatValue(*rate, static_cast<float>(seq.rate)) : juce::String(),
                                  juce::String(seq.length),
                                  kDirections[juce::jlimit(0, 3, seq.direction)],
                                  kKeys[juce::jlimit(0, 2, seq.keys)],
                                  juce::MidiMessage::getMidiNoteName(seq.root, true, true, 3),
                                  patch::sequenceScales()[static_cast<size_t>(seq.scale)].name,
                                  juce::String(juce::roundToInt(seq.swing * 100.0f)) + "%",
                                  juce::String(juce::roundToInt(seq.gate * 100.0f)) + "%" };
        static const char* const kLabels[] = { "RATE", "STEPS", "DIRECTION", "KEYS", "ROOT", "SCALE", "SWING", "GATE" };
        for (int i = 0; i < 8; ++i) {
          auto box = setting(i);
          g.setColour(themed(0x10bbbbbb));
          g.fillRoundedRectangle(box.toFloat(), 3.0f);
          g.setColour(colours::kText);
          g.setFont(fonts::light(13.0f));
          g.drawFittedText(values[i], box, juce::Justification::centred, 1, 0.75f);
          g.setColour(themed(0xff838486));
          g.setFont(fonts::label(9.5f));
          g.drawText(kLabels[i], box.withY(box.getBottom() + 3).withHeight(12).expanded(10, 0), juce::Justification::centred);
        }

        // Expand: corners pulling apart (or together, to go back).
        {
          auto box = expandArea().toFloat();
          g.setColour(themed(hover_expand_ ? 0x24bbbbbb : 0x10bbbbbb));
          g.fillRoundedRectangle(box, 3.0f);
          g.setColour(hover_expand_ ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
          auto inner = box.reduced(6.5f);
          float arm = 4.0f;
          juce::Path corners;
          for (int corner = 0; corner < 4; ++corner) {
            float x = corner % 2 == 0 ? inner.getX() : inner.getRight(), y = corner < 2 ? inner.getY() : inner.getBottom();
            float dx = corner % 2 == 0 ? arm : -arm, dy = corner < 2 ? arm : -arm;
            if (expanded) {
              // Pointing in: the corner sits inside.
              corners.startNewSubPath(x + dx, y);
              corners.lineTo(x + dx, y + dy);
              corners.lineTo(x, y + dy);
            }
            else {
              corners.startNewSubPath(x + dx, y);
              corners.lineTo(x, y);
              corners.lineTo(x, y + dy);
            }
          }
          g.strokePath(corners, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }

        float width = stepWidth();
        int playing = context_.host().sequencerStep();
        // Step numbers.
        g.setFont(fonts::label(9.5f));
        for (int i = 0; i < patch::kSequenceSteps; ++i) {
          g.setColour(i == playing ? ink : themed(i < seq.length ? 0xff7c7e82 : 0xff4a4d53));
          g.drawText(juce::String(i + 1), juce::Rectangle<float>(kLeft + i * width, static_cast<float>(kBar), width, kNumbers - 2.0f),
                     juce::Justification::centred);
        }
        static const char* const kNames[] = { "NOTE", "OCTAVE", "VELOCITY", "GATE", "REPEAT", "CHANCE" };
        static const char* const kNotes[] = { "in the scale", "", "", "length, tie", "", "" };
        for (int row = 0; row < kNumRows; ++row) {
          auto area = rowArea(row);
          g.setColour(colours::kText);
          g.setFont(fonts::label(11.0f));
          bool noted = kNotes[row][0] != 0;
          g.drawText(kNames[row], juce::Rectangle<int>(14, area.getCentreY() - (noted ? 13 : 7), 80, 14), juce::Justification::centredLeft);
          if (noted) {
            g.setColour(themed(0xff6a6c70));
            g.setFont(fonts::label(9.5f));
            g.drawText(juce::String(kNotes[row]).toUpperCase(), juce::Rectangle<int>(14, area.getCentreY() + 1, 90, 12),
                       juce::Justification::centredLeft);
          }
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(area.toFloat(), 4.0f);
          // Steps past the length are left dark.
          if (seq.length < patch::kSequenceSteps) {
            g.setColour(themed(0x66191a1c));
            g.fillRect(juce::Rectangle<float>(kLeft + seq.length * width, static_cast<float>(area.getY()),
                                              (patch::kSequenceSteps - seq.length) * width, static_cast<float>(area.getHeight())));
          }
          if (playing >= 0) {
            g.setColour(ink.withAlpha(0.1f));
            g.fillRect(juce::Rectangle<float>(kLeft + playing * width, static_cast<float>(area.getY()), width,
                                              static_cast<float>(area.getHeight())));
          }
          for (int i = 1; i < patch::kSequenceSteps; ++i) {
            g.setColour(themed(i % 4 == 0 ? 0xff3d4046 : 0xff33363b));
            g.fillRect(kLeft + i * width, static_cast<float>(area.getY()), 1.0f, static_cast<float>(area.getHeight()));
          }
          // Under the mouse: the step's cell in this row lights up.
          if (hover_row_ == row && hover_step_ >= 0 && row != kGrid) {
            g.setColour(ink.withAlpha(0.16f));
            g.fillRect(juce::Rectangle<float>(kLeft + hover_step_ * width, static_cast<float>(area.getY()), width,
                                              static_cast<float>(area.getHeight())));
          }
          // The die.
          auto cube = die(row).toFloat().withSizeKeepingCentre(15.0f, 15.0f);
          g.setColour(themed(0xff8a8c90));
          g.drawRoundedRectangle(cube, 3.0f, 1.2f);
          for (auto spot : { juce::Point<float>(0.28f, 0.28f), juce::Point<float>(0.5f, 0.5f), juce::Point<float>(0.72f, 0.72f) })
            g.fillEllipse(juce::Rectangle<float>(2.4f, 2.4f).withCentre(cube.getRelativePoint(spot.x, spot.y)));
        }

        // The grid: the notes of the scale from the root (bottom row) up.
        auto grid = rowArea(kGrid);
        int scale_size = static_cast<int>(patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones.size());
        for (int note = 0; note < patch::kSequenceRows; ++note) {
          float y = static_cast<float>(grid.getBottom() - (note + 1) * kCell);
          if (note % scale_size == 0) {
            g.setColour(themed(0x0abbbbbb)); // the root, in each octave
            g.fillRect(static_cast<float>(grid.getX()), y, static_cast<float>(grid.getWidth()), static_cast<float>(kCell));
          }
          if (note > 0) {
            g.setColour(themed(0xff2f3237));
            g.fillRect(static_cast<float>(grid.getX()), y + kCell, static_cast<float>(grid.getWidth()), 1.0f);
          }
          bool pointed = hover_row_ == kGrid && hover_note_ == note;
          g.setColour(pointed ? juce::Colour(colours::kBrightText) : themed(0xff6a6c70));
          g.setFont(fonts::label(pointed ? 10.0f : 9.0f));
          g.drawText(juce::MidiMessage::getMidiNoteName(seq.root + patch::sequenceRowSemitones(seq.scale, note), true, false, 3),
                     juce::Rectangle<float>(kLeft - 34.0f, y, 28.0f, static_cast<float>(kCell)), juce::Justification::centredRight);
        }
        if (hover_row_ == kGrid && hover_step_ >= 0 && hover_note_ >= 0) {
          // Under the mouse: its row and its step faintly, the cell itself outlined, with the
          // note it would play written in it (when the cell is empty).
          float y = static_cast<float>(grid.getBottom() - (hover_note_ + 1) * kCell);
          g.setColour(ink.withAlpha(0.07f));
          g.fillRect(static_cast<float>(grid.getX()), y, static_cast<float>(grid.getWidth()), static_cast<float>(kCell));
          g.fillRect(kLeft + hover_step_ * width, static_cast<float>(grid.getY()), width, static_cast<float>(grid.getHeight()));
          auto cell = juce::Rectangle<float>(kLeft + hover_step_ * width + 1.0f, y + 1.0f, width - 1.0f, kCell - 1.0f);
          g.setColour(ink.withAlpha(0.22f));
          g.fillRoundedRectangle(cell, 2.0f);
          g.setColour(ink.withAlpha(0.9f));
          g.drawRoundedRectangle(cell.reduced(0.5f), 2.0f, 1.0f);
          if (!(seq.steps[static_cast<size_t>(hover_step_)].notes & (1u << hover_note_))) {
            g.setColour(colours::kBrightText);
            g.setFont(fonts::label(9.5f));
            g.drawText(juce::MidiMessage::getMidiNoteName(seq.root + patch::sequenceRowSemitones(seq.scale, hover_note_), true, true, 3),
                       cell, juce::Justification::centred);
          }
        }
        for (int i = 0; i < patch::kSequenceSteps; ++i) {
          const patch::SequenceStep& step = seq.steps[static_cast<size_t>(i)];
          float x = kLeft + i * width;
          bool live = i < seq.length;
          juce::Colour fill = live ? ink : ink.withAlpha(0.35f);
          float length = juce::jlimit(0.05f, 2.0f, step.gate * seq.gate);
          for (int note = 0; note < patch::kSequenceRows; ++note) {
            if (!(step.notes & (1u << note)))
              continue;
            g.setColour(fill);
            g.fillRoundedRectangle(x + 2.0f, grid.getBottom() - (note + 1) * kCell + 2.0f,
                                   std::min(std::max(6.0f, width * length - 3.0f), grid.getRight() - x - 2.0f), kCell - 3.0f, 2.0f);
          }
          if (step.notes == 0)
            continue;
          // Octave.
          auto octave = rowArea(kOctave);
          g.setColour(step.octave != 0 ? juce::Colour(colours::kText) : themed(0xff6a6c70));
          g.setFont(fonts::label(11.0f));
          g.drawText((step.octave > 0 ? "+" : "") + juce::String(step.octave),
                     juce::Rectangle<float>(x, static_cast<float>(octave.getY()), width, static_cast<float>(octave.getHeight())),
                     juce::Justification::centred);
          // Velocity and chance: bars.
          auto bar = [&](int row, float value, bool lit) {
            auto area = rowArea(row).toFloat();
            float tall = std::max(2.0f, value * (area.getHeight() - 4.0f));
            g.setColour(lit ? fill.withAlpha(0.78f) : themed(0xff4a4d53));
            g.fillRoundedRectangle(x + width * 0.14f, area.getBottom() - 2.0f - tall, width * 0.72f, tall, 2.0f);
          };
          bar(kVelocity, step.velocity, true);
          bar(kChance, step.chance, step.chance < 0.995f);
          // Gate: its length along the step, and on into the next when it ties.
          auto gate = rowArea(kGate).toFloat();
          g.setColour(fill.withAlpha(0.78f));
          g.fillRoundedRectangle(x + 4.0f, gate.getCentreY() - 4.0f, std::max(4.0f, (width - 8.0f) * std::min(1.0f, step.gate)), 8.0f, 2.0f);
          if (step.gate > 1.0f && i + 1 < patch::kSequenceSteps) {
            g.setColour(fill.withAlpha(0.42f));
            g.fillRoundedRectangle(x + width - 4.0f, gate.getCentreY() - 4.0f, (width - 4.0f) * (step.gate - 1.0f), 8.0f, 2.0f);
          }
          // Repeat: a mark for each hit.
          auto repeat = rowArea(kRepeat).toFloat();
          float each = (width - 12.0f) / step.repeat;
          for (int hit = 0; hit < step.repeat; ++hit) {
            g.setColour(step.repeat > 1 ? fill.withAlpha(0.8f) : themed(0xff4a4d53));
            g.fillRoundedRectangle(x + 6.0f + hit * each, repeat.getCentreY() - 3.0f, each - 2.0f, 6.0f, 1.0f);
          }
        }
      }

      // The pattern, changed by `edit` and put back as one step to undo (or part of a gesture).
      template <typename Edit>
      void change(Edit edit) {
        patch::Sequencer next = pattern();
        edit(next);
        context_.check(context_.editor().setSequencer(next));
        repaint();
      }

      void mouseMove(const juce::MouseEvent& event) override {
        static const char* const kTips[] = { "How long each step lasts", "How many steps the pattern has",
                                             "The order the steps are played in",
                                             "Transpose: the key held is the root. Fixed: any key plays it as written. Latch: it keeps "
                                             "playing after the key is let go.",
                                             "The root the rows are named by (and played from when Keys is Fixed)", "The scale the rows follow",
                                             "Swing: how late every second step is", "Gate: scales every step's length" };
        juce::String tip;
        // What is under the mouse lights up, and says what it is.
        int row = -1, step = -1, note = -1;
        for (int i = 0; i < kNumRows; ++i) {
          if (!rowArea(i).contains(event.getPosition()))
            continue;
          row = i;
          step = stepAt(event.position.x);
          note = i == kGrid ? noteAt(event.position.y) : -1;
        }
        bool over_expand = expandArea().contains(event.getPosition());
        if (row != hover_row_ || step != hover_step_ || note != hover_note_ || over_expand != hover_expand_) {
          hover_row_ = row;
          hover_step_ = step;
          hover_note_ = note;
          hover_expand_ = over_expand;
          repaint();
        }
        if (over_expand)
          tip = expanded ? "Back to the page" : "Open the sequencer large, over the whole window";
        if (row >= 0) {
          const patch::Sequencer& seq = pattern();
          const patch::SequenceStep& at = seq.steps[static_cast<size_t>(step)];
          juce::String where = "Step " + juce::String(step + 1) + ": ";
          switch (row) {
            case kGrid:
              tip = where + juce::MidiMessage::getMidiNoteName(seq.root + patch::sequenceRowSemitones(seq.scale, note), true, true, 3) +
                  ((at.notes & (1u << note)) ? "  (click to remove)" : "  (click to add)");
              break;
            case kOctave: tip = where + "octave " + (at.octave > 0 ? "+" : "") + juce::String(at.octave) + "  (drag up or down)"; break;
            case kVelocity: tip = where + "velocity " + juce::String(juce::roundToInt(at.velocity * 100.0f)) + "%"; break;
            case kGate: tip = where + "gate " + juce::String(juce::roundToInt(at.gate * 100.0f)) + "% of a step" + (at.gate > 1.0f ? ", tied" : ""); break;
            case kRepeat: tip = where + juce::String(at.repeat) + (at.repeat == 1 ? " hit" : " hits") + "  (click for more)"; break;
            default: tip = where + "chance " + juce::String(juce::roundToInt(at.chance * 100.0f)) + "%"; break;
          }
        }
        if (power().expanded(4).contains(event.getPosition()))
          tip = "Sequencer on / off: while on, a held key plays the pattern";
        for (int i = 0; i < 8; ++i)
          if (setting(i).contains(event.getPosition()))
            tip = kTips[i];
        for (int row = 0; row < kNumRows; ++row)
          if (die(row).contains(event.getPosition()))
            tip = "Randomise this row";
        setTooltip(tip);
      }

      void mouseDown(const juce::MouseEvent& event) override {
        mode_ = -1;
        if (event.mods.isPopupMenu())
          return;
        auto at = event.getPosition();
        if (expandArea().contains(at)) {
          if (onExpand)
            onExpand();
          return;
        }
        if (power().expanded(5).contains(at)) {
          change([](patch::Sequencer& seq) { seq.enabled = !seq.enabled; });
          return;
        }
        for (int i = 0; i < 8; ++i) {
          if (!setting(i).contains(at))
            continue;
          if (i >= 6) {
            mode_ = 100 + i; // swing and gate are dragged
            drag_start_ = i == 6 ? pattern().swing : pattern().gate;
            context_.editor().beginGesture();
          }
          else
            chooseSetting(i);
          return;
        }
        for (int row = 0; row < kNumRows; ++row) {
          if (die(row).expanded(2).contains(at)) {
            randomise(row);
            return;
          }
          if (!rowArea(row).contains(at))
            continue;
          mode_ = row;
          drag_step_ = stepAt(event.position.x);
          const patch::SequenceStep& step = pattern().steps[static_cast<size_t>(drag_step_)];
          if (row == kRepeat) {
            mode_ = -1;
            int which = drag_step_;
            change([which](patch::Sequencer& seq) { seq.steps[static_cast<size_t>(which)].repeat = seq.steps[static_cast<size_t>(which)].repeat % 4 + 1; });
            return;
          }
          context_.editor().beginGesture();
          if (row == kGrid) {
            // The first cell decides: a drag from an empty cell draws notes, from a note rubs them out.
            int note = noteAt(event.position.y);
            drawing_ = !(step.notes & (1u << note));
          }
          drag_start_ = static_cast<float>(step.octave);
          apply(event);
          return;
        }
      }
      void mouseDrag(const juce::MouseEvent& event) override {
        if (mode_ >= 100) {
          float value = drag_start_ - event.getDistanceFromDragStartY() / 160.0f * (mode_ == 107 ? 1.9f : 1.0f);
          bool swing = mode_ == 106;
          change([value, swing](patch::Sequencer& seq) {
            if (swing)
              seq.swing = juce::jlimit(0.0f, 1.0f, value);
            else
              seq.gate = juce::jlimit(0.1f, 2.0f, value);
          });
        }
        else if (mode_ >= 0)
          apply(event);
      }
      void mouseUp(const juce::MouseEvent&) override {
        if (mode_ >= 0)
          context_.editor().endGesture();
        mode_ = -1;
      }

      void mouseExit(const juce::MouseEvent&) override {
        hover_row_ = hover_step_ = hover_note_ = -1;
        hover_expand_ = false;
        repaint();
      }

      void animate() {
        int now = context_.host().sequencerStep();
        if (now != playing_) {
          playing_ = now;
          repaint();
        }
      }

    private:
      int noteAt(float y) const {
        auto grid = rowArea(kGrid);
        return juce::jlimit(0, patch::kSequenceRows - 1, static_cast<int>((grid.getBottom() - y) / kCell));
      }
      // A press or a drag in a row.
      void apply(const juce::MouseEvent& event) {
        int row = mode_;
        auto area = rowArea(row).toFloat();
        int step = row == kGate || row == kOctave ? drag_step_ : stepAt(event.position.x);
        float up = juce::jlimit(0.0f, 1.0f, (area.getBottom() - 2.0f - event.position.y) / std::max(1.0f, area.getHeight() - 4.0f));
        float along = (event.position.x - (kLeft + step * stepWidth())) / stepWidth();
        int note = noteAt(event.position.y);
        bool drawing = drawing_;
        float octave = drag_start_ - event.getDistanceFromDragStartY() / 14.0f;
        change([=](patch::Sequencer& seq) {
          patch::SequenceStep& target = seq.steps[static_cast<size_t>(step)];
          switch (row) {
            case kGrid:
              if (drawing)
                target.notes |= 1u << note;
              else
                target.notes &= ~(1u << note);
              break;
            case kOctave: target.octave = juce::jlimit(-2, 2, juce::roundToInt(octave)); break;
            case kVelocity: target.velocity = std::max(0.02f, up); break;
            case kGate: target.gate = juce::jlimit(0.05f, 2.0f, along); break;
            case kChance: target.chance = up; break;
            default: break;
          }
        });
      }
      void randomise(int row) {
        std::mt19937 engine(std::random_device{}());
        std::uniform_real_distribution<float> next(0.0f, 1.0f);
        change([&](patch::Sequencer& seq) {
          for (patch::SequenceStep& step : seq.steps) {
            switch (row) {
              // A note of the first octave and a bit, with the odd rest.
              case kGrid: step.notes = next(engine) < 0.2f ? 0u : 1u << static_cast<int>(next(engine) * 8.0f); break;
              case kOctave: step.octave = next(engine) < 0.6f ? 0 : static_cast<int>(next(engine) * 3.0f) - 1; break;
              case kVelocity: step.velocity = 0.4f + 0.6f * next(engine); break;
              case kGate: step.gate = next(engine) < 0.15f ? 1.5f : 0.25f + 0.7f * next(engine); break;
              case kRepeat: step.repeat = next(engine) < 0.8f ? 1 : 2 + static_cast<int>(next(engine) * 2.99f); break;
              case kChance: step.chance = next(engine) < 0.6f ? 1.0f : 0.4f + 0.6f * next(engine); break;
              default: break;
            }
          }
        });
      }
      void chooseSetting(int which) {
        const patch::Sequencer& seq = pattern();
        juce::PopupMenu menu;
        switch (which) {
          case 0: {
            const graph::ParamSpec* rate = stepsSpec("rate");
            for (int i = 0; rate && i <= juce::roundToInt(rate->max); ++i)
              menu.addItem(i + 1, formatValue(*rate, static_cast<float>(i)), true, i == seq.rate);
            break;
          }
          case 1:
            for (int i = 1; i <= patch::kSequenceSteps; ++i)
              menu.addItem(i, juce::String(i), true, i == seq.length);
            break;
          case 2: {
            int item = 1;
            for (const char* name : { "Forward", "Backward", "Pendulum", "Random" }) {
              menu.addItem(item, name, true, item - 1 == seq.direction);
              item++;
            }
            break;
          }
          case 3: {
            int item = 1;
            for (const char* name : { "Transpose", "Fixed", "Latch" }) {
              menu.addItem(item, name, true, item - 1 == seq.keys);
              item++;
            }
            break;
          }
          case 4:
            // An octave to a list, C1 to B5.
            for (int octave = 1; octave <= 5; ++octave) {
              juce::PopupMenu notes;
              for (int note = 0; note < 12; ++note) {
                int midi = (octave + 2) * 12 + note;
                notes.addItem(midi + 1, juce::MidiMessage::getMidiNoteName(midi, true, true, 3), true, midi == seq.root);
              }
              menu.addSubMenu("Octave " + juce::String(octave), notes, true, nullptr, seq.root / 12 - 2 == octave);
            }
            break;
          default: {
            int item = 1;
            for (const patch::SequenceScale& scale : patch::sequenceScales()) {
              menu.addItem(item, scale.name, true, item - 1 == seq.scale);
              item++;
            }
            break;
          }
        }
        juce::Component::SafePointer<Notes> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(setting(which))),
                           [safe, which](int result) {
                             if (!safe || result <= 0)
                               return;
                             safe->change([which, result](patch::Sequencer& seq) {
                               switch (which) {
                                 case 0: seq.rate = result - 1; break;
                                 case 1: seq.length = result; break;
                                 case 2: seq.direction = result - 1; break;
                                 case 3: seq.keys = result - 1; break;
                                 case 4: seq.root = result - 1; break;
                                 default: seq.scale = result - 1; break;
                               }
                             });
                           });
      }

      UiContext& context_;
      int mode_ = -1; // the row being dragged in (or 106 swing, 107 gate)
      int drag_step_ = 0;
      bool drawing_ = true;
      float drag_start_ = 0.0f;
      int playing_ = -1;
      int hover_row_ = -1, hover_step_ = -1, hover_note_ = -1;
      bool hover_expand_ = false;
  };

  SequencerPage::SequencerPage(UiContext& context) : context_(context) {
    view_.setViewedComponent(&canvas_, false);
    view_.setScrollBarsShown(true, false);
    view_.setScrollBarThickness(6);
    addAndMakeVisible(view_);
    notes_ = std::make_unique<Notes>(context_);
    notes_->onExpand = [this] { setExpanded(!expanded_); };
    canvas_.addAndMakeVisible(*notes_);
    heading_ = std::make_unique<Heading>();
    canvas_.addAndMakeVisible(*heading_);
    add_ = std::make_unique<juce::TextButton>("+ Lane");
    add_->setTooltip("Add a modulation lane");
    add_->onClick = [this] { context_.check(!context_.editor().addModulator("mod.steps").empty()); };
    canvas_.addAndMakeVisible(*add_);
    refresh();
  }

  SequencerPage::~SequencerPage() = default;

  void SequencerPage::refresh() {
    std::string signature;
    std::vector<std::string> ids;
    for (const patch::Module& modulator : context_.patch().modulators) {
      if (modulator.type != "mod.steps")
        continue;
      ids.push_back(modulator.id);
      signature += modulator.id + ";";
    }
    if (signature != signature_) {
      signature_ = signature;
      lanes_.clear();
      for (size_t i = 0; i < ids.size(); ++i) {
        auto lane = std::make_unique<Lane>(context_, ids[i], static_cast<int>(i));
        canvas_.addAndMakeVisible(*lane);
        lanes_.push_back(std::move(lane));
      }
      resized();
    }
    add_->setEnabled(static_cast<int>(lanes_.size()) < kMaxLanes);
    heading_->empty = lanes_.empty();
    heading_->repaint();
    notes_->repaint();
    repaint();
    for (auto& lane : lanes_)
      lane->repaint();
  }

  void SequencerPage::animate() {
    notes_->animate();
    for (auto& lane : lanes_)
      lane->animate();
  }

  void SequencerPage::resized() {
    auto inner = getLocalBounds().reduced(16, 14);
    view_.setBounds(inner);
    // Large, everything is drawn bigger: laid out at a smaller size and scaled up.
    float scale = expanded_ ? kExpandedScale : 1.0f;
    int width = std::max(1, juce::roundToInt((inner.getWidth() - 8) / scale));
    juce::AffineTransform larger = juce::AffineTransform::scale(scale);
    auto place = [&](juce::Component& part, int x, int y, int w, int h) {
      part.setTransform(larger);
      part.setBounds(x, y, w, h);
    };
    place(*notes_, 0, 0, width, Notes::kHeight);
    int y = Notes::kHeight + 8;
    place(*heading_, 0, y, width, 22);
    y += 30;
    for (auto& lane : lanes_) {
      place(*lane, 0, y, width, kLaneHeight);
      y += kLaneHeight + kLaneGap;
    }
    place(*add_, kLeft, y + 2, 74, 22);
    canvas_.setSize(juce::roundToInt(width * scale), juce::roundToInt((y + 30) * scale));
  }

  void SequencerPage::setExpanded(bool expanded) {
    if (expanded == expanded_)
      return;
    expanded_ = expanded;
    notes_->expanded = expanded;
    setOpaque(expanded);
    if (onExpand)
      onExpand(); // the editor gives it the whole window, or its place back
    resized();
    repaint();
  }

  void SequencerPage::paint(juce::Graphics& g) {
    if (expanded_)
      g.fillAll(skin::kBody); // over the rest of the editor
    drawSectionBox(g, getLocalBounds().toFloat().reduced(4.0f));
  }
} // namespace modulith::ui2
