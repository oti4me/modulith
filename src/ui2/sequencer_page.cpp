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
#include "note_sequencer.h"
#include "param_control.h"
#include "side_panels.h"

#include <cmath>
#include <limits>
#include <set>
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

  // How many steps of `rate` make a bar of the host's time signature (bar lines are drawn
  // there); 4 when the steps do not fit a bar evenly.
  int stepsPerBar(UiContext& context, int rate) {
    double bar = context.host().engine().beatsPerBar();
    double steps = bar / graph::sequenceRateBeats(static_cast<float>(rate), bar);
    int whole = static_cast<int>(std::lround(steps));
    return whole >= 1 && std::abs(steps - whole) < 0.01 ? whole : 4;
  }

  juce::Colour sequencerLaneColour(const patch::Patch& patch, const std::string& id) {
    int index = 0;
    for (const patch::Module& modulator : patch.modulators) {
      if (modulator.type != "mod.steps")
        continue;
      if (modulator.id == id)
        break;
      index++;
    }
    return laneColour(index);
  }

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
        int bar = stepsPerBar(context_, juce::roundToInt(value("rate")));
        for (int i = 0; i < count; ++i) {
          float x = area.getX() + i * width;
          if (i > 0) {
            g.setColour(themed(i % bar == 0 ? 0xff3d4046 : 0xff33363b));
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
  // scale (or, as an arpeggiator, the keys held), and a row each for octave, velocity, gate,
  // repeat and chance.
  class SequencerPage::Notes : public juce::Component, public juce::SettableTooltipClient {
    public:
      static constexpr int kBar = 104; // the settings at full width: two lines (they wrap onto more)
      static constexpr int kNumbers = 16;
      static constexpr int kCell = 13; // a row of the note grid
      enum Row { kGrid, kOctave, kVelocity, kGate, kRepeat, kChance, kNumRows };
      // The settings, in two lines.
      enum Setting { kMode, kRate, kSteps, kDirection, kKeys, kRoot, kScale, kSwing, kGateScale, kArpStyle, kArpOctaves,
                     kPlay, kStrum, kHumanise, kVoicing, kColour, kTrigger, kNumSettings };
      static constexpr int kHeight = kBar + kNumbers + kCell * patch::kSequenceRows + 6 + 24 + 6 + 44 + 6 + 24 + 6 + 24 + 6 + 34 + 12;

      explicit Notes(UiContext& context) : context_(context) { }
      // The button at the right of the settings: the page large, over the whole editor. A
      // right-click on it chooses how large.
      std::function<void()> onExpand;
      std::function<void(juce::Rectangle<int> under)> onSizeMenu;
      bool expanded = false;

      const patch::Sequencer& sequencer() const { return context_.patch().sequencer; }
      bool arpeggio() const { return sequencer().mode == 1; }
      juce::Colour colour() const { return sequencer().enabled ? themed(0xff5aa9e6) : juce::Colour(colours::kDisabled); }

      // ---- where things are ----
      // Advanced (Chords mode): each chord's notes on a piano roll, three octaves from an
      // octave under the root.
      static constexpr int kRollRows = 36, kRollCell = 9, kRollLowest = -12;
      bool advancedView() const { return chords() && context_.layout().sequencer_advanced; }
      int gridHeight() const { return advancedView() ? kRollRows * kRollCell : kCell * patch::kSequenceRows; }
      // As tall as it needs to be (taller with the piano roll).
      int preferredHeight(int width) const { return kHeight - kBar - kCell * patch::kSequenceRows + toolbar(width).height + gridHeight(); }
      // The page lays it out again when its height changes.
      std::function<void()> onLayout;
      juce::Rectangle<int> rowArea(int row) const {
        const int heights[] = { gridHeight(), 24, 44, 24, 24, 34 };
        int y = barHeight() + kNumbers;
        for (int i = 0; i < row; ++i)
          y += heights[i] + 6;
        return { kLeft, y, getWidth() - kLeft - kRight, heights[row] };
      }
      // The piano roll's row for a y, in semitones from the root; and a row's top.
      int rollNoteAt(float y) const {
        auto grid = rowArea(kGrid);
        return kRollLowest + juce::jlimit(0, kRollRows - 1, static_cast<int>((grid.getBottom() - y) / kRollCell));
      }
      float rollY(int note) const { return static_cast<float>(rowArea(kGrid).getBottom() - (note - kRollLowest + 1) * kRollCell); }
      juce::Rectangle<int> advancedButton() const { return toolbar(getWidth()).advanced; }
      float stepWidth() const { return static_cast<float>(getWidth() - kLeft - kRight) / patch::kSequenceSteps; }
      int stepAt(float x) const {
        return juce::jlimit(0, patch::kSequenceSteps - 1, static_cast<int>((x - kLeft) / stepWidth()));
      }
      juce::Rectangle<int> die(int row) const { return juce::Rectangle<int>(20, 20).withCentre({ getWidth() - kRight + 24, rowArea(row).getCentreY() }); }
      bool chords() const { return sequencer().mode == 2; }
      // The first line of settings is the same in every mode; the second holds the mode's own.
      std::vector<int> secondLine() const {
        const patch::Sequencer& seq = sequencer();
        if (seq.mode == 1)
          return { kArpStyle, kArpOctaves };
        if (seq.mode == 2) {
          std::vector<int> line = { kPlay, kStrum, kHumanise, kVoicing, kColour };
          if (seq.chord_play == 2) {
            line.push_back(kArpStyle);
            line.push_back(kArpOctaves);
          }
          return line;
        }
        return {};
      }
      static int secondWidth(int which) {
        switch (which) {
          case kArpStyle: return 104;
          case kArpOctaves: return 56;
          case kPlay: return 88;
          case kStrum:
          case kHumanise: return 60;
          case kVoicing: return 100;
          default: return 80;
        }
      }
      // Where the settings sit at a width: the common ones from the top left (as far as the
      // buttons at the top right allow), then a new line for the patterns and the mode's own.
      // Each wraps onto another line where there is no room (a narrow window, the large view).
      struct Toolbar {
          std::array<juce::Rectangle<int>, kNumSettings> settings = {};
          std::array<juce::Rectangle<int>, patch::kSequencePatterns> patterns = {};
          juce::Rectangle<int> pattern_label, detect, advanced, stop;
          int height = 0;
      };
      Toolbar toolbar(int width) const {
        static constexpr int kFirst[] = { kMode, kRate, kSteps, kDirection, kKeys, kRoot, kScale, kSwing, kGateScale, kTrigger };
        static constexpr int kFirstWidths[] = { 104, 60, 48, 112, 98, 52, 136, 50, 50, 92 };
        constexpr int kLeftEdge = 46, kGap = 8, kRowHeight = 46, kTop = 10;
        Toolbar out;
        int x = kLeftEdge, y = kTop;
        // The first line stops short of the buttons at the top right; later lines run on.
        auto limit = [&] { return y == kTop ? width - 190 : width - 16; };
        auto place = [&](int w) {
          if (x + w > limit() && x > kLeftEdge) {
            x = kLeftEdge;
            y += kRowHeight;
          }
          juce::Rectangle<int> box(x, y, w, 24);
          x += w + kGap;
          return box;
        };
        for (int i = 0; i < 10; ++i)
          out.settings[static_cast<size_t>(kFirst[i])] = place(kFirstWidths[i]);
        x = kLeftEdge;
        y += kRowHeight;
        auto block = place(208); // "PATTERN" and its four buttons
        out.pattern_label = block.withWidth(60);
        for (int i = 0; i < patch::kSequencePatterns; ++i)
          out.patterns[static_cast<size_t>(i)] = { block.getX() + 64 + i * 30, block.getY(), 26, 24 };
        for (int which : secondLine())
          out.settings[static_cast<size_t>(which)] = place(secondWidth(which));
        if (chords()) {
          out.detect = place(104);
          out.advanced = place(92);
        }
        if (stopShown())
          out.stop = place(58);
        out.height = y + kRowHeight + 2;
        return out;
      }
      int barHeight() const { return toolbar(getWidth()).height; }
      juce::Rectangle<int> setting(int which) const {
        if (!settingShown(which))
          return {};
        return toolbar(getWidth()).settings[static_cast<size_t>(which)];
      }
      bool settingShown(int which) const {
        if (which <= kGateScale || which == kTrigger)
          return true;
        for (int item : secondLine())
          if (item == which)
            return true;
        return false;
      }
      // Chords: listens to what is played and sets the root and scale.
      juce::Rectangle<int> detectButton() const { return toolbar(getWidth()).detect; }
      juce::Rectangle<int> power() const { return { 14, 14, 16, 16 }; }
      juce::Rectangle<int> expandArea() const { return { getWidth() - 40, 10, 24, 24 }; }
      juce::Rectangle<int> dieAll() const { return { getWidth() - 72, 10, 24, 24 }; }
      // Dragged onto a track in the host: the pattern as a MIDI clip.
      juce::Rectangle<int> midiHandle() const { return { getWidth() - 146, 10, 66, 24 }; }
      // Under the buttons at the top right: the host's tempo and time signature.
      juce::Rectangle<int> dawArea() const { return { getWidth() - 178, 37, 162, 14 }; }
      juce::String dawText() const {
        double bpm = context_.host().bpm();
        return juce::String(bpm, std::abs(bpm - std::round(bpm)) < 0.005 ? 0 : 2) + " BPM  " + juce::String(context_.host().meterNumerator()) + "/" +
            juce::String(context_.host().meterDenominator()) + "  FROM THE DAW";
      }
      // Back to the defaults: the pattern shown, its chords, or everything.
      juce::Rectangle<int> resetButton() const { return { getWidth() - 178, 10, 24, 24 }; }
      juce::Rectangle<int> patternButton(int index) const { return toolbar(getWidth()).patterns[static_cast<size_t>(index)]; }
      juce::Rectangle<int> stopButton() const { return toolbar(getWidth()).stop; }
      bool stopShown() const { return sequencer().keys == 2; }
      // The right edge of a note on the grid: where its length is dragged from.
      juce::Rectangle<float> noteBox(int step, int note) const {
        const patch::Sequencer& seq = sequencer();
        auto grid = rowArea(kGrid);
        float width = stepWidth();
        float x = kLeft + step * width;
        float length = juce::jlimit(0.05f, 2.0f, seq.current().steps[static_cast<size_t>(step)].gate * seq.gate);
        return { x + 2.0f, grid.getBottom() - (note + 1) * kCell + 2.0f,
                 std::min(std::max(6.0f, width * length - 3.0f), grid.getRight() - x - 2.0f), kCell - 3.0f };
      }
      bool onNoteEdge(juce::Point<float> at, int step, int note) const {
        if (sequencer().mode != 0 || !(sequencer().current().steps[static_cast<size_t>(step)].notes & (1u << note)))
          return false;
        auto box = noteBox(step, note);
        return at.x >= box.getRight() - 6.0f && at.x <= box.getRight() + 3.0f;
      }

      // ---- Chords mode: the chords along the grid ----
      struct ChordSpan {
          int start = 0, end = 0; // steps, the end not included
      };
      std::vector<ChordSpan> chordSpans() const {
        const auto& chords = sequencer().current().chords;
        std::vector<ChordSpan> spans;
        for (int step = 0; step < patch::kSequenceSteps; ++step) {
          int length = chords[static_cast<size_t>(step)].length;
          if (length <= 0)
            continue;
          int end = std::min(patch::kSequenceSteps, step + length);
          for (int at = step + 1; at < end; ++at)
            if (chords[static_cast<size_t>(at)].length > 0)
              end = at; // a chord gives way where the next one starts
          spans.push_back({ step, end });
        }
        return spans;
      }
      // Where the chord after `step` starts (or the end of the pattern's steps).
      int nextChordStart(int step) const {
        const auto& chords = sequencer().current().chords;
        for (int at = step + 1; at < patch::kSequenceSteps; ++at)
          if (chords[static_cast<size_t>(at)].length > 0)
            return at;
        return patch::kSequenceSteps;
      }
      juce::Rectangle<float> chordBox(const ChordSpan& span) const {
        auto grid = rowArea(kGrid).toFloat();
        float width = stepWidth();
        return { kLeft + span.start * width + 3.0f, grid.getY() + 4.0f, (span.end - span.start) * width - 6.0f, grid.getHeight() - 8.0f };
      }
      // The chord under x (its first step), or -1.
      int chordAt(float x) const {
        int step = stepAt(x);
        for (const ChordSpan& span : chordSpans())
          if (step >= span.start && step < span.end)
            return span.start;
        return -1;
      }
      // Whether the point is on a chord's right edge (dragged for its length); which chord.
      bool onChordEdge(juce::Point<float> at, int& start) const {
        if (!chords() || !rowArea(kGrid).toFloat().contains(at))
          return false;
        for (const ChordSpan& span : chordSpans()) {
          auto box = chordBox(span);
          if (at.x >= box.getRight() - 7.0f && at.x <= box.getRight() + 4.0f) {
            start = span.start;
            return true;
          }
        }
        return false;
      }

      void paintChords(juce::Graphics& g, juce::Colour ink) {
        const patch::Sequencer& seq = sequencer();
        const auto& chords = seq.current().chords;
        std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
        patch::sequenceChordVoicings(seq, voiced);
        auto grid = rowArea(kGrid).toFloat();
        float width = stepWidth();
        int root = seq.root;
        // An empty step under the mouse: a chord can be added there.
        if (hover_row_ == kGrid && hover_step_ >= 0 && chordAt(kLeft + (hover_step_ + 0.5f) * width) < 0) {
          auto cell = juce::Rectangle<float>(kLeft + hover_step_ * width + 3.0f, grid.getY() + 4.0f, width - 6.0f, grid.getHeight() - 8.0f);
          g.setColour(ink.withAlpha(0.08f));
          g.fillRoundedRectangle(cell, 5.0f);
          g.setColour(ink.withAlpha(0.7f));
          auto plus = cell.withSizeKeepingCentre(12.0f, 12.0f);
          g.fillRect(plus.withSizeKeepingCentre(12.0f, 1.4f));
          g.fillRect(plus.withSizeKeepingCentre(1.4f, 12.0f));
        }
        for (const ChordSpan& span : chordSpans()) {
          const patch::SequenceChord& chord = chords[static_cast<size_t>(span.start)];
          auto box = chordBox(span);
          bool selected = panel_ && panel_->isVisible() && selected_chord_ == span.start;
          bool hovered = hover_chord_ == span.start;
          bool live = span.start < seq.current().length;
          float alpha = live ? 1.0f : 0.45f;
          g.setColour(ink.withAlpha((selected ? 0.28f : hovered ? 0.2f : 0.13f) * alpha));
          g.fillRoundedRectangle(box, 5.0f);
          g.setColour(ink.withAlpha((selected ? 1.0f : 0.38f) * alpha));
          g.drawRoundedRectangle(box.reduced(0.5f), 5.0f, 1.0f);
          // Its place in the scale, large; its name; the notes it is played with.
          auto text = box.reduced(4.0f, 8.0f);
          float big = juce::jlimit(13.0f, 26.0f, std::min(text.getHeight() * 0.2f, text.getWidth() * 0.34f));
          g.setColour(colours::kBrightText.withAlpha(alpha));
          g.setFont(fonts::light(big));
          g.drawFittedText(juce::String::fromUTF8(patch::sequenceChordNumeral(seq, chord).c_str()),
                           text.removeFromTop(big * 1.5f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
          g.setColour(ink.withAlpha(alpha));
          g.setFont(fonts::light(juce::jlimit(11.0f, 15.0f, big * 0.6f)));
          g.drawFittedText(juce::String(patch::sequenceChordName(seq, chord)), text.removeFromTop(20.0f).toNearestInt(),
                           juce::Justification::centred, 1, 0.6f);
          const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(span.start)];
          juce::String names;
          std::set<int> named; // each note once (the root under it is the same note)
          for (int i = 0; i < voicing.count; ++i) {
            int note = root + voicing.notes[static_cast<size_t>(i)];
            if (!named.insert(((note % 12) + 12) % 12).second)
              continue;
            names << (names.isEmpty() ? "" : "  ") << juce::String(patch::sequenceNoteName(note));
          }
          g.setColour(themed(0xff8fa3b5).withAlpha(alpha));
          g.setFont(fonts::label(9.5f));
          g.drawFittedText(names, text.removeFromTop(16.0f).toNearestInt(), juce::Justification::centred, 1, 0.5f);
          // Its colour and inversion when they are its own.
          juce::String own;
          if (chord.note_count > 0)
            own = "notes placed";
          else if (chord.inversion >= 0)
            own << (chord.inversion == 0 ? "root" : juce::String(chord.inversion) + (chord.inversion == 1 ? "st" : chord.inversion == 2 ? "nd" : "rd") + " inv");
          if (own.isNotEmpty()) {
            g.setColour(themed(0xff6a6c70));
            g.drawFittedText(own, text.removeFromTop(14.0f).toNearestInt(), juce::Justification::centred, 1, 0.5f);
          }
          // The edge it is lengthened by.
          g.setColour(ink.withAlpha((hover_edge_ == span.start ? 0.95f : 0.5f) * alpha));
          g.fillRoundedRectangle(box.getRight() - 6.0f, box.getCentreY() - 22.0f, 3.0f, 44.0f, 1.5f);
        }
        // A chord being dragged: where it would land, or the chord it would trade places with.
        if (mode_ == kChordMove && move_target_ >= 0 && move_target_ != drag_chord_) {
          int other = -1;
          for (const ChordSpan& span : chordSpans())
            if (span.start != drag_chord_ && move_target_ >= span.start && move_target_ < span.end)
              other = span.start;
          juce::Colour amber = themed(0xffe6a030);
          juce::Rectangle<float> landing;
          if (other >= 0) {
            for (const ChordSpan& span : chordSpans())
              if (span.start == other)
                landing = chordBox(span);
          }
          else {
            int room = patch::kSequenceSteps - move_target_;
            for (int at = move_target_ + 1; at < patch::kSequenceSteps; ++at)
              if (chords[static_cast<size_t>(at)].length > 0 && at != drag_chord_) {
                room = at - move_target_;
                break;
              }
            int length = std::max(1, std::min(chords[static_cast<size_t>(drag_chord_)].length, room));
            landing = chordBox({ move_target_, move_target_ + length });
          }
          g.setColour(amber.withAlpha(0.14f));
          g.fillRoundedRectangle(landing, 5.0f);
          const float dashes[] = { 5.0f, 3.0f };
          juce::Path outline, dashed;
          outline.addRoundedRectangle(landing.reduced(0.5f), 5.0f);
          juce::PathStrokeType(1.4f).createDashedStroke(dashed, outline, dashes, 2);
          g.setColour(amber);
          g.fillPath(dashed);
          g.setFont(fonts::label(10.0f));
          g.drawText(other >= 0 ? "SWAP" : "MOVE", landing.withTrimmedBottom(6.0f), juce::Justification::centredBottom);
        }
        if (chordSpans().empty()) {
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(12.0f));
          g.drawText("Click a step to start a chord there", grid, juce::Justification::centred);
        }
      }

      // Advanced: every chord's notes on a piano roll, to be moved, added and taken away.
      void paintChordRoll(juce::Graphics& g, juce::Colour ink) {
        const patch::Sequencer& seq = sequencer();
        const auto& chords = seq.current().chords;
        std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
        patch::sequenceChordVoicings(seq, voiced);
        auto grid = rowArea(kGrid).toFloat();
        float width = stepWidth();
        // The keys: black keys' rows darker, each C marked, the root's row lit; names at the left.
        for (int note = kRollLowest; note < kRollLowest + kRollRows; ++note) {
          int pitch = ((seq.root + note) % 12 + 12) % 12;
          bool black = pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
          float y = rollY(note);
          if (black) {
            g.setColour(themed(0x22000000));
            g.fillRect(grid.getX(), y, grid.getWidth(), static_cast<float>(kRollCell));
          }
          if (note % 12 == 0) {
            g.setColour(ink.withAlpha(0.07f));
            g.fillRect(grid.getX(), y, grid.getWidth(), static_cast<float>(kRollCell));
          }
          if (pitch == 0) {
            g.setColour(themed(0xff3d4046));
            g.fillRect(grid.getX(), y + kRollCell - 1.0f, grid.getWidth(), 1.0f);
          }
          bool pointed = hover_row_ == kGrid && hover_roll_note_ == note;
          if (!black || pointed) {
            g.setColour(pointed ? juce::Colour(colours::kBrightText) : note % 12 == 0 ? ink : themed(0xff6a6c70));
            g.setFont(fonts::label(pointed ? 9.0f : 8.0f));
            g.drawText(juce::String(patch::sequenceNoteName(seq.root + note)) + (pitch == 0 ? juce::String((seq.root + note) / 12 - 2) : juce::String()),
                       juce::Rectangle<float>(kLeft - 38.0f, y - 1.0f, 32.0f, kRollCell + 2.0f), juce::Justification::centredRight);
          }
        }
        // Each chord: its steps, its name at the top, its notes as bars across them.
        for (const ChordSpan& span : chordSpans()) {
          const patch::SequenceChord& chord = chords[static_cast<size_t>(span.start)];
          auto column = juce::Rectangle<float>(kLeft + span.start * width + 2.0f, grid.getY(), (span.end - span.start) * width - 4.0f, grid.getHeight());
          bool hovered = hover_chord_ == span.start;
          g.setColour(ink.withAlpha(hovered ? 0.09f : 0.05f));
          g.fillRoundedRectangle(column, 4.0f);
          g.setColour(ink.withAlpha(0.3f));
          g.drawRoundedRectangle(column.reduced(0.5f), 4.0f, 1.0f);
          g.setColour(colours::kBrightText.withAlpha(span.start < seq.current().length ? 0.9f : 0.4f));
          g.setFont(fonts::light(13.0f));
          g.drawFittedText(juce::String::fromUTF8(patch::sequenceChordNumeral(seq, chord).c_str()) + "  " + juce::String(patch::sequenceChordName(seq, chord)) +
                               (chord.note_count > 0 ? "  *" : ""),
                           column.reduced(6.0f, 3.0f).removeFromTop(16.0f).toNearestInt(), juce::Justification::topLeft, 1, 0.6f);
          const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(span.start)];
          for (int i = 0; i < voicing.count; ++i) {
            int note = voicing.notes[static_cast<size_t>(i)];
            bool moving = mode_ == kNoteMove && drag_chord_ == span.start && note == drag_note_from_;
            if (moving)
              note = drag_note_to_;
            if (note < kRollLowest || note >= kRollLowest + kRollRows)
              continue;
            auto bar = juce::Rectangle<float>(column.getX() + 3.0f, rollY(note) + 1.0f, column.getWidth() - 6.0f, kRollCell - 2.0f);
            g.setColour(moving ? themed(0xffe6a030) : ink.withAlpha(chord.note_count > 0 ? 1.0f : 0.85f));
            g.fillRoundedRectangle(bar, 2.0f);
          }
          // Under the mouse: the row in this chord, with the note it is.
          if (hover_chord_ == span.start && hover_roll_note_ != std::numeric_limits<int>::min() && mode_ != kNoteMove) {
            auto cell = juce::Rectangle<float>(column.getX() + 3.0f, rollY(hover_roll_note_) + 1.0f, column.getWidth() - 6.0f, kRollCell - 2.0f);
            g.setColour(colours::kBrightText.withAlpha(0.5f));
            g.drawRoundedRectangle(cell, 2.0f, 1.0f);
          }
        }
        if (chordSpans().empty()) {
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(12.0f));
          g.drawText("Click a step to start a chord there", grid, juce::Justification::centred);
        }
      }

      void paint(juce::Graphics& g) override {
        const patch::Sequencer& seq = sequencer();
        const patch::SequencePattern& pattern = seq.current();
        bool arp = arpeggio();
        juce::Colour ink = colour();
        juce::Colour blue = themed(0xff5aa9e6);
        skin::drawPowerDot(g, power().toFloat(), seq.enabled, blue);

        static const char* const kModes[] = { "Sequencer", "Arpeggiator", "Chords" };
        static const char* const kPlays[] = { "Block", "Strum", "Arpeggio" };
        static const char* const kVoicings[] = { "Close", "Root Below", "Wide" };
        static const char* const kColours[] = { "Triads", "Sevenths", "Ninths" };
        static const char* const kDirections[] = { "Forward", "Backward", "Pendulum", "Free Random", "Random Walk", "Scatter Random" };
        static const char* const kKeys[] = { "Transpose", "Fixed", "Latch" };
        static const char* const kArpKeys[] = { "Held", "Held", "Latch" };
        static const char* const kStyles[] = { "Up", "Down", "Up & Down", "Random", "As Played", "Chord" };
        const graph::ParamSpec* rate = stepsSpec("rate");
        juce::String values[] = { kModes[juce::jlimit(0, 2, seq.mode)],
                                  rate ? formatValue(*rate, static_cast<float>(seq.rate)) : juce::String(),
                                  juce::String(pattern.length),
                                  kDirections[juce::jlimit(0, 5, seq.direction)],
                                  (arp ? kArpKeys : kKeys)[juce::jlimit(0, 2, seq.keys)],
                                  juce::MidiMessage::getMidiNoteName(seq.root, true, true, 3),
                                  patch::sequenceScales()[static_cast<size_t>(seq.scale)].name,
                                  juce::String(juce::roundToInt(seq.swing * 100.0f)) + "%",
                                  juce::String(juce::roundToInt(seq.gate * 100.0f)) + "%",
                                  kStyles[juce::jlimit(0, 5, seq.arp_style)],
                                  juce::String(seq.arp_octaves),
                                  kPlays[juce::jlimit(0, 2, seq.chord_play)],
                                  juce::String(juce::roundToInt(seq.strum * 1000.0f)) + " ms",
                                  juce::String(juce::roundToInt(seq.humanise * 100.0f)) + "%",
                                  kVoicings[juce::jlimit(0, 2, seq.voicing)],
                                  kColours[juce::jlimit(0, 2, seq.colour)],
                                  seq.transport ? "Transport" : "Keys" };
        static const char* const kLabels[] = { "MODE", "RATE", "STEPS", "DIRECTION", "KEYS", "ROOT", "SCALE", "SWING", "GATE", "STYLE",
                                               "OCTAVES", "PLAY", "STRUM", "HUMANISE", "VOICING", "COLOUR", "TRIGGER" };
        for (int i = 0; i < kNumSettings; ++i) {
          if (!settingShown(i))
            continue;
          auto box = setting(i);
          // The root and the scale are the step pattern's: an arpeggio plays the keys as they are.
          bool unused = (arp && (i == kRoot || i == kScale)) || (i == kStrum && seq.chord_play != 1);
          g.setColour(themed(hover_setting_ == i ? 0x20bbbbbb : 0x10bbbbbb));
          g.fillRoundedRectangle(box.toFloat(), 3.0f);
          g.setColour(unused ? juce::Colour(colours::kDisabled) : juce::Colour(colours::kText));
          g.setFont(fonts::light(13.0f));
          g.drawFittedText(values[i], box, juce::Justification::centred, 1, 0.75f);
          g.setColour(themed(0xff838486));
          g.setFont(fonts::label(9.5f));
          g.drawText(kLabels[i], box.withY(box.getBottom() + 3).withHeight(12).expanded(10, 0), juce::Justification::centred);
        }
        // The patterns.
        g.setColour(themed(0xff838486));
        g.setFont(fonts::label(9.5f));
        g.drawText("PATTERN", toolbar(getWidth()).pattern_label, juce::Justification::centredLeft);
        for (int i = 0; i < patch::kSequencePatterns; ++i) {
          auto box = patternButton(i);
          bool on = i == seq.pattern;
          bool written = !(seq.patterns[static_cast<size_t>(i)] == patch::SequencePattern());
          g.setColour(on ? blue.withAlpha(0.24f) : themed(hover_pattern_ == i ? 0x20bbbbbb : 0x10bbbbbb));
          g.fillRoundedRectangle(box.toFloat(), 4.0f);
          g.setColour(on ? blue : written ? juce::Colour(colours::kText) : themed(0xff6a6c70));
          g.setFont(fonts::light(13.0f));
          g.drawText(juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)), box, juce::Justification::centred);
        }
        if (chords()) {
          auto box = detectButton();
          g.setColour(listening_ ? blue.withAlpha(hover_detect_ ? 0.34f : 0.24f) : themed(hover_detect_ ? 0x20bbbbbb : 0x10bbbbbb));
          g.fillRoundedRectangle(box.toFloat(), 4.0f);
          g.setColour(listening_ ? blue : juce::Colour(colours::kText));
          g.setFont(fonts::light(13.0f));
          g.drawFittedText(listening_ ? "Set Key" : "Detect Key", box, juce::Justification::centred, 1, 0.8f);
          if (listening_) {
            g.setColour(blue);
            g.setFont(fonts::label(9.5f));
            g.drawText("LISTENING", box.withY(box.getBottom() + 3).withHeight(12).expanded(10, 0), juce::Justification::centred);
          }
        }
        if (chords()) {
          auto box = advancedButton();
          bool on = context_.layout().sequencer_advanced;
          g.setColour(on ? blue.withAlpha(hover_advanced_ ? 0.34f : 0.24f) : themed(hover_advanced_ ? 0x20bbbbbb : 0x10bbbbbb));
          g.fillRoundedRectangle(box.toFloat(), 4.0f);
          g.setColour(on ? blue : juce::Colour(colours::kText));
          g.setFont(fonts::light(13.0f));
          g.drawFittedText("Advanced", box, juce::Justification::centred, 1, 0.8f);
        }
        if (stopShown()) {
          auto box = stopButton();
          bool running = context_.host().sequencerRunning();
          g.setColour(running ? themed(0xffe0564a).withAlpha(hover_stop_ ? 0.34f : 0.22f) : themed(0x10bbbbbb));
          g.fillRoundedRectangle(box.toFloat(), 4.0f);
          g.setColour(running ? themed(0xffe0564a) : themed(0xff6a6c70));
          g.fillRect(juce::Rectangle<float>(8.0f, 8.0f).withCentre({ box.getX() + 13.0f, static_cast<float>(box.getCentreY()) }));
          g.setFont(fonts::light(13.0f));
          g.drawText("Stop", box.withTrimmedLeft(22), juce::Justification::centredLeft);
        }
        // The MIDI handle: a page with a note on it, in a dashed box (it is dragged out).
        {
          auto box = midiHandle().toFloat();
          g.setColour(blue.withAlpha(hover_midi_ ? 0.26f : 0.14f));
          g.fillRoundedRectangle(box, 3.0f);
          const float dashes[] = { 3.0f, 2.5f };
          juce::Path outline, dashed;
          outline.addRoundedRectangle(box.reduced(0.5f), 3.0f);
          juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
          g.setColour(blue.withAlpha(0.7f));
          g.fillPath(dashed);
          auto icon = juce::Rectangle<float>(10.0f, 13.0f).withCentre({ box.getX() + 13.0f, box.getCentreY() });
          juce::Path page;
          page.startNewSubPath(icon.getX(), icon.getY());
          page.lineTo(icon.getRight() - 3.0f, icon.getY());
          page.lineTo(icon.getRight(), icon.getY() + 3.0f);
          page.lineTo(icon.getRight(), icon.getBottom());
          page.lineTo(icon.getX(), icon.getBottom());
          page.closeSubPath();
          g.setColour(blue);
          g.strokePath(page, juce::PathStrokeType(1.1f));
          g.fillEllipse(icon.getX() + 2.0f, icon.getBottom() - 5.0f, 3.0f, 2.6f);
          g.fillRect(icon.getX() + 4.4f, icon.getY() + 4.0f, 1.0f, 5.5f);
          g.setFont(fonts::label(11.0f));
          g.drawText("MIDI", box.withTrimmedLeft(22.0f), juce::Justification::centredLeft);
        }
        // The host's tempo and time signature, as the sequencer is following them now.
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(10.0f));
        g.drawText(dawText(), dawArea(), juce::Justification::centredRight);
        // Reset: an arrow going round, back to where it started.
        {
          auto box = resetButton().toFloat();
          g.setColour(themed(hover_reset_ ? 0x24bbbbbb : 0x10bbbbbb));
          g.fillRoundedRectangle(box, 3.0f);
          g.setColour(hover_reset_ ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
          auto c = box.getCentre();
          float radius = 5.5f;
          juce::Path arc;
          arc.addCentredArc(c.x, c.y, radius, radius, 0.0f, -2.2f, 2.6f, true);
          g.strokePath(arc, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
          auto tip = c.getPointOnCircumference(radius, -2.2f);
          juce::Path head;
          head.addTriangle(tip.x - 3.2f, tip.y - 0.8f, tip.x + 1.6f, tip.y - 3.6f, tip.x + 1.2f, tip.y + 2.2f);
          g.fillPath(head);
        }
        // Randomise everything: a die. Expand: corners pulling apart (or together, to go back).
        {
          auto box = dieAll().toFloat();
          g.setColour(themed(hover_all_ ? 0x24bbbbbb : 0x10bbbbbb));
          g.fillRoundedRectangle(box, 3.0f);
          drawDie(g, box.withSizeKeepingCentre(15.0f, 15.0f), hover_all_ ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
        }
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
          g.setColour(i == playing ? ink : themed(i < pattern.length ? 0xff7c7e82 : 0xff4a4d53));
          g.drawText(juce::String(i + 1), juce::Rectangle<float>(kLeft + i * width, static_cast<float>(barHeight()), width, kNumbers - 2.0f),
                     juce::Justification::centred);
        }
        static const char* const kNames[] = { "NOTE", "OCTAVE", "VELOCITY", "GATE", "REPEAT", "CHANCE" };
        for (int row = 0; row < kNumRows; ++row) {
          auto area = rowArea(row);
          // How many steps the row goes round in: the pattern's, or its own.
          int length = row == kGrid ? pattern.length : seq.rowLength(row - 1);
          bool own = row != kGrid && pattern.row_length[static_cast<size_t>(row - 1)] > 0;
          juce::String note = row == kGrid ? juce::String(arp ? "THE KEYS HELD" : "IN THE SCALE")
              : own ? juce::String(length) + (length == 1 ? " STEP" : " STEPS")
              : row == kGate ? juce::String("LENGTH, TIE") : juce::String();
          g.setColour(colours::kText);
          g.setFont(fonts::label(11.0f));
          g.drawText(row == kGrid && chords() ? "CHORDS" : kNames[row], juce::Rectangle<int>(14, area.getCentreY() - (note.isNotEmpty() ? 13 : 7), 80, 14),
                     juce::Justification::centredLeft);
          if (note.isNotEmpty()) {
            g.setColour(own ? ink : themed(0xff6a6c70));
            g.setFont(fonts::label(9.5f));
            g.drawText(note, juce::Rectangle<int>(14, area.getCentreY() + 1, 96, 12), juce::Justification::centredLeft);
          }
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(area.toFloat(), 4.0f);
          // Steps past the length are left dark.
          if (length < patch::kSequenceSteps) {
            g.setColour(themed(0x66191a1c));
            g.fillRect(juce::Rectangle<float>(kLeft + length * width, static_cast<float>(area.getY()),
                                              (patch::kSequenceSteps - length) * width, static_cast<float>(area.getHeight())));
          }
          if (playing >= 0 && !(arp && row == kGrid)) {
            g.setColour(ink.withAlpha(0.1f));
            g.fillRect(juce::Rectangle<float>(kLeft + playing * width, static_cast<float>(area.getY()), width,
                                              static_cast<float>(area.getHeight())));
          }
          if (!(arp && row == kGrid)) {
            int bar = stepsPerBar(context_, seq.rate);
            for (int i = 1; i < patch::kSequenceSteps; ++i) {
              g.setColour(themed(i % bar == 0 ? 0xff3d4046 : 0xff33363b));
              g.fillRect(kLeft + i * width, static_cast<float>(area.getY()), 1.0f, static_cast<float>(area.getHeight()));
            }
          }
          // Under the mouse: the step's cell in this row lights up.
          if (hover_row_ == row && hover_step_ >= 0 && row != kGrid) {
            g.setColour(ink.withAlpha(0.16f));
            g.fillRect(juce::Rectangle<float>(kLeft + hover_step_ * width, static_cast<float>(area.getY()), width,
                                              static_cast<float>(area.getHeight())));
          }
          if (!(arp && row == kGrid))
            drawDie(g, die(row).toFloat().withSizeKeepingCentre(15.0f, 15.0f), themed(0xff8a8c90));
        }

        auto grid = rowArea(kGrid);
        if (arp) {
          // No notes to place: the arpeggio is made of the keys.
          g.setColour(colours::kText);
          g.setFont(fonts::light(16.0f));
          g.drawText("Arpeggiator", grid.withTrimmedBottom(grid.getHeight() / 2 + 2), juce::Justification::centredBottom);
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(12.0f));
          g.drawFittedText("Hold a chord: its notes are played one step at a time, in the order chosen under Style, over the "
                           "octaves chosen. The rows below shape each step as they do for a pattern.",
                           grid.withTrimmedTop(grid.getHeight() / 2 + 4).reduced(40, 0), juce::Justification::centredTop, 3);
        }
        else if (advancedView())
          paintChordRoll(g, ink);
        else if (chords())
          paintChords(g, ink);
        else {
          // The grid: the notes of the scale from the root (bottom row) up.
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
            if (!(pattern.steps[static_cast<size_t>(hover_step_)].notes & (1u << hover_note_))) {
              g.setColour(colours::kBrightText);
              g.setFont(fonts::label(9.5f));
              g.drawText(juce::MidiMessage::getMidiNoteName(seq.root + patch::sequenceRowSemitones(seq.scale, hover_note_), true, true, 3),
                         cell, juce::Justification::centred);
            }
          }
          for (int i = 0; i < patch::kSequenceSteps; ++i) {
            const patch::SequenceStep& step = pattern.steps[static_cast<size_t>(i)];
            for (int note = 0; note < patch::kSequenceRows; ++note) {
              if (!(step.notes & (1u << note)))
                continue;
              g.setColour(i < pattern.length ? ink : ink.withAlpha(0.35f));
              g.fillRoundedRectangle(noteBox(i, note), 2.0f);
            }
          }
        }

        // The rows: every step has a value, played when the row comes round to it.
        for (int i = 0; i < patch::kSequenceSteps; ++i) {
          const patch::SequenceStep& step = pattern.steps[static_cast<size_t>(i)];
          float x = kLeft + i * width;
          auto fill = [&](int row) { return i < seq.rowLength(row - 1) ? ink : ink.withAlpha(0.3f); };
          auto grey = [&](int row) { return themed(i < seq.rowLength(row - 1) ? 0xff4a4d53 : 0xff37393e); };
          // A rest in the pattern plays nothing, whatever the rows say: shown fainter.
          float present = arp || (chords() ? chordAt(x + width * 0.5f) >= 0 : step.notes != 0) ? 1.0f : 0.45f;
          auto octave = rowArea(kOctave);
          g.setColour((step.octave != 0 ? juce::Colour(colours::kText) : themed(0xff6a6c70)).withMultipliedAlpha(i < seq.rowLength(0) ? present : 0.4f));
          g.setFont(fonts::label(11.0f));
          g.drawText((step.octave > 0 ? "+" : "") + juce::String(step.octave),
                     juce::Rectangle<float>(x, static_cast<float>(octave.getY()), width, static_cast<float>(octave.getHeight())),
                     juce::Justification::centred);
          auto bar = [&](int row, float value, bool lit) {
            auto area = rowArea(row).toFloat();
            float tall = std::max(2.0f, value * (area.getHeight() - 4.0f));
            g.setColour((lit ? fill(row).withMultipliedAlpha(0.78f) : grey(row)).withMultipliedAlpha(present));
            g.fillRoundedRectangle(x + width * 0.14f, area.getBottom() - 2.0f - tall, width * 0.72f, tall, 2.0f);
          };
          bar(kVelocity, step.velocity, true);
          bar(kChance, step.chance, step.chance < 0.995f);
          // Gate: its length along the step, and on into the next when it ties.
          auto gate = rowArea(kGate).toFloat();
          g.setColour(fill(kGate).withMultipliedAlpha(0.78f * present));
          g.fillRoundedRectangle(x + 4.0f, gate.getCentreY() - 4.0f, std::max(4.0f, (width - 8.0f) * std::min(1.0f, step.gate)), 8.0f, 2.0f);
          if (step.gate > 1.0f && i + 1 < patch::kSequenceSteps) {
            g.setColour(fill(kGate).withMultipliedAlpha(0.42f * present));
            g.fillRoundedRectangle(x + width - 4.0f, gate.getCentreY() - 4.0f, (width - 4.0f) * (step.gate - 1.0f), 8.0f, 2.0f);
          }
          // Repeat: a mark for each hit.
          auto repeat = rowArea(kRepeat).toFloat();
          float each = (width - 12.0f) / step.repeat;
          for (int hit = 0; hit < step.repeat; ++hit) {
            g.setColour((step.repeat > 1 ? fill(kRepeat).withMultipliedAlpha(0.8f) : grey(kRepeat)).withMultipliedAlpha(present));
            g.fillRoundedRectangle(x + 6.0f + hit * each, repeat.getCentreY() - 3.0f, each - 2.0f, 6.0f, 1.0f);
          }
        }
      }

      // The sequencer, changed by `edit` and put back as one step to undo (or part of a gesture).
      template <typename Edit>
      void change(Edit edit) {
        patch::Sequencer next = sequencer();
        edit(next);
        context_.check(context_.editor().setSequencer(next));
        repaint();
      }

      void mouseMove(const juce::MouseEvent& event) override {
        static const char* const kTips[] = {
          "Sequencer: the pattern of notes below. Arpeggiator: the keys you hold, a step at a time. Chords: a progression of chords.",
          "How long each step lasts",
          "How many steps the pattern has",
          "The order the steps are played in. Free Random: any step. Random Walk: a step on or back. Scatter Random: every step once a pass, shuffled.",
          "Transpose: the key held is the root. Fixed: any key plays it as written. Latch: it keeps playing after the keys are "
          "let go (Stop ends it).",
          "The root the rows are named by (and played from when Keys is Fixed)",
          "The scale the rows follow",
          "Swing: how late every second step is",
          "Gate: scales every step's length",
          "The order the held keys are played in",
          "How many octaves the arpeggio climbs",
          "Block: each chord at once. Strum: its notes one after another, low to high. Arpeggio: a note a step at a time.",
          "How far apart a strum's notes are (drag up or down)",
          "Humanise: how loose the timing and velocity are (drag up or down)",
          "Close: the chord's notes only. Root Below: its root under it. Wide: spread out.",
          "Triads, sevenths or ninths, for every chord that does not choose its own",
          "Keys: a key held runs it. Transport: it also plays whenever the DAW plays, from the root (a key held transposes it).",
        };
        juce::String tip;
        auto at = event.getPosition();
        // What is under the mouse lights up, and says what it is.
        int row = -1, step = -1, note = -1;
        bool arp = arpeggio();
        for (int i = 0; i < kNumRows; ++i) {
          if (!rowArea(i).contains(at) || (arp && i == kGrid))
            continue;
          row = i;
          step = stepAt(event.position.x);
          note = i == kGrid && !chords() ? noteAt(event.position.y) : -1;
        }
        int over_chord = -1, over_edge = -1;
        int over_roll = std::numeric_limits<int>::min();
        if (row == kGrid && chords()) {
          if (advancedView() || !onChordEdge(event.position, over_edge))
            over_edge = -1;
          over_chord = chordAt(event.position.x);
          if (advancedView())
            over_roll = rollNoteAt(event.position.y);
        }
        bool over_detect = chords() && detectButton().contains(at);
        bool over_advanced = chords() && advancedButton().contains(at);
        if (over_chord != hover_chord_ || over_edge != hover_edge_ || over_detect != hover_detect_ || over_roll != hover_roll_note_ ||
            over_advanced != hover_advanced_) {
          hover_chord_ = over_chord;
          hover_edge_ = over_edge;
          hover_detect_ = over_detect;
          hover_roll_note_ = over_roll;
          hover_advanced_ = over_advanced;
          repaint();
        }
        int over_setting = -1, over_pattern = -1;
        for (int i = 0; i < kNumSettings; ++i)
          if (settingShown(i) && setting(i).contains(at))
            over_setting = i;
        for (int i = 0; i < patch::kSequencePatterns; ++i)
          if (patternButton(i).contains(at))
            over_pattern = i;
        bool over_expand = expandArea().contains(at), over_all = dieAll().contains(at);
        bool over_midi = midiHandle().contains(at);
        bool over_reset = resetButton().contains(at);
        if (over_reset != hover_reset_) {
          hover_reset_ = over_reset;
          repaint();
        }
        bool over_stop = stopShown() && stopButton().contains(at);
        if (row != hover_row_ || step != hover_step_ || note != hover_note_ || over_expand != hover_expand_ ||
            over_all != hover_all_ || over_stop != hover_stop_ || over_midi != hover_midi_ || over_setting != hover_setting_ || over_pattern != hover_pattern_) {
          hover_row_ = row;
          hover_step_ = step;
          hover_note_ = note;
          hover_expand_ = over_expand;
          hover_all_ = over_all;
          hover_midi_ = over_midi;
          hover_stop_ = over_stop;
          hover_setting_ = over_setting;
          hover_pattern_ = over_pattern;
          repaint();
        }
        // The end of a note is dragged for its length.
        bool edge = (row == kGrid && !chords() && onNoteEdge(event.position, step, note)) || over_edge >= 0;
        setMouseCursor(edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        if (over_expand)
          tip = expanded ? "Back to the page (right-click for the size)" : "Open the sequencer large, over the whole window (right-click for the size)";
        if (over_all)
          tip = "Randomise every row of this pattern";
        if (over_midi)
          tip = "Drag onto a track to drop this pattern as MIDI. Click to save it as a file.";
        if (over_reset)
          tip = "Back to the defaults: this pattern, its chords, or the whole sequencer";
        if (over_stop)
          tip = "Stop the latched run";
        if (over_advanced)
          tip = context_.layout().sequencer_advanced ? "Back to the chords as blocks"
                                                     : "Each chord's notes on a piano roll: move, add or take out notes by hand";
        if (over_detect)
          tip = listening_ ? "Click to set the root and scale from what you have played since"
                           : "Play a phrase or some chords, then click again: the root and scale are set to fit";
        if (over_pattern >= 0)
          tip = "Pattern " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + over_pattern)) + " (right-click to copy or clear)";
        if (over_setting >= 0)
          tip = kTips[over_setting];
        if (row >= 0) {
          const patch::Sequencer& seq = sequencer();
          const patch::SequenceStep& value = seq.current().steps[static_cast<size_t>(step)];
          juce::String where = "Step " + juce::String(step + 1) + ": ";
          switch (row) {
            case kGrid:
              if (advancedView()) {
                if (over_chord < 0) {
                  tip = where + "click to start a chord here";
                  break;
                }
                bool sounding = false;
                std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
                patch::sequenceChordVoicings(seq, voiced);
                const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(over_chord)];
                for (int i = 0; i < voicing.count; ++i)
                  sounding = sounding || voicing.notes[static_cast<size_t>(i)] == over_roll;
                tip = juce::String(patch::sequenceNoteName(seq.root + over_roll)) + juce::String((seq.root + over_roll) / 12 - 2) +
                    (sounding ? "  (drag to move it, click to take it out)" : "  (click to add it to this chord)") +
                    "  -  right-click for automatic notes";
                break;
              }
              if (chords()) {
                if (over_chord < 0) {
                  tip = where + "click to start a chord here";
                  break;
                }
                const patch::SequenceChord& chord = seq.current().chords[static_cast<size_t>(over_chord)];
                int end = over_chord;
                for (const ChordSpan& span : chordSpans())
                  if (span.start == over_chord)
                    end = span.end;
                tip = "Steps " + juce::String(over_chord + 1) + (end - over_chord > 1 ? " to " + juce::String(end) : juce::String()) + ": " +
                    juce::String::fromUTF8(patch::sequenceChordNumeral(seq, chord).c_str()) + "  " + juce::String(patch::sequenceChordName(seq, chord)) +
                    (over_edge >= 0 ? "  (drag for its length)" : "  (click to change it, drag to move it, right-click to remove it)");
                break;
              }
              tip = where + juce::MidiMessage::getMidiNoteName(seq.root + patch::sequenceRowSemitones(seq.scale, note), true, true, 3) +
                  (edge ? "  (drag for its length)" : (value.notes & (1u << note)) ? "  (click to remove)" : "  (click to add)");
              break;
            case kOctave: tip = where + "octave " + (value.octave > 0 ? "+" : "") + juce::String(value.octave) + "  (drag up or down)"; break;
            case kVelocity: tip = where + "velocity " + juce::String(juce::roundToInt(value.velocity * 100.0f)) + "%"; break;
            case kGate: tip = where + "gate " + juce::String(juce::roundToInt(value.gate * 100.0f)) + "% of a step" + (value.gate > 1.0f ? ", tied" : ""); break;
            case kRepeat: tip = where + juce::String(value.repeat) + (value.repeat == 1 ? " hit" : " hits") + "  (click for more)"; break;
            default: tip = where + "chance " + juce::String(juce::roundToInt(value.chance * 100.0f)) + "%"; break;
          }
          if (row != kGrid)
            tip << "  -  right-click for the row's own length";
        }
        for (int i = 0; i < kNumRows; ++i)
          if (!(arp && i == kGrid) && die(i).contains(at))
            tip = "Randomise this row";
        if (power().expanded(4).contains(at))
          tip = "Sequencer on / off: while on, the keys play it, not the notes themselves";
        setTooltip(tip);
      }

      void mouseExit(const juce::MouseEvent&) override {
        hover_row_ = hover_step_ = hover_note_ = hover_setting_ = hover_pattern_ = hover_chord_ = hover_edge_ = -1;
        hover_expand_ = hover_all_ = hover_stop_ = hover_midi_ = hover_detect_ = hover_reset_ = hover_advanced_ = false;
        hover_roll_note_ = std::numeric_limits<int>::min();
        repaint();
      }

      void mouseDown(const juce::MouseEvent& event) override {
        mode_ = -1;
        auto at = event.getPosition();
        // A press anywhere else closes the chord's panel.
        if (panel_ && panel_->isVisible()) {
          panel_->setVisible(false);
          repaint();
        }
        if (event.mods.isPopupMenu()) {
          if (chords() && rowArea(kGrid).contains(at)) {
            int hit = chordAt(event.position.x);
            if (hit >= 0)
              chordMenu(hit);
            return;
          }
          if (expandArea().contains(at) && onSizeMenu)
            onSizeMenu(localAreaToGlobal(expandArea()));
          for (int i = 0; i < patch::kSequencePatterns; ++i)
            if (patternButton(i).contains(at))
              patternMenu(i);
          for (int row = kOctave; row < kNumRows; ++row)
            if (rowArea(row).contains(at) || juce::Rectangle<int>(0, rowArea(row).getY(), kLeft, rowArea(row).getHeight()).contains(at))
              rowLengthMenu(row);
          return;
        }
        if (expandArea().contains(at)) {
          if (onExpand)
            onExpand();
          return;
        }
        if (midiHandle().contains(at)) {
          mode_ = kMidiDrag; // dragged out as a file, or clicked to save one
          return;
        }
        if (resetButton().contains(at)) {
          resetMenu();
          return;
        }
        if (dieAll().contains(at)) {
          randomise(-1);
          return;
        }
        if (stopShown() && stopButton().contains(at)) {
          context_.host().stopSequencer();
          repaint();
          return;
        }
        if (chords() && detectButton().contains(at)) {
          detectKey();
          return;
        }
        if (chords() && advancedButton().contains(at)) {
          context_.layout().sequencer_advanced = !context_.layout().sequencer_advanced;
          closePanel();
          if (onLayout)
            onLayout();
          repaint();
          return;
        }
        if (advancedView() && rowArea(kGrid).contains(at)) {
          int hit = chordAt(event.position.x);
          if (hit < 0) {
            addChord(stepAt(event.position.x), false);
            return;
          }
          int note = rollNoteAt(event.position.y);
          std::vector<int> notes = chordNotes(hit);
          if (std::find(notes.begin(), notes.end(), note) != notes.end()) {
            // On a note: dragged to move it, or clicked to take it out.
            mode_ = kNoteMove;
            drag_chord_ = hit;
            drag_note_from_ = drag_note_to_ = note;
            return;
          }
          if (notes.size() < 8) {
            notes.push_back(note);
            setChordNotes(hit, notes);
          }
          return;
        }
        if (chords() && rowArea(kGrid).contains(at)) {
          int edge = -1;
          if (onChordEdge(event.position, edge)) {
            mode_ = kChordEdge;
            drag_chord_ = edge;
            context_.editor().beginGesture();
            return;
          }
          int hit = chordAt(event.position.x);
          if (hit >= 0) {
            mode_ = kChordMove; // a click opens it, a drag moves it
            drag_chord_ = hit;
            move_target_ = -1;
          }
          else
            addChord(stepAt(event.position.x));
          return;
        }
        if (power().expanded(5).contains(at)) {
          change([](patch::Sequencer& seq) { seq.enabled = !seq.enabled; });
          return;
        }
        for (int i = 0; i < patch::kSequencePatterns; ++i) {
          if (patternButton(i).contains(at)) {
            change([i](patch::Sequencer& seq) { seq.pattern = i; });
            return;
          }
        }
        for (int i = 0; i < kNumSettings; ++i) {
          if (!settingShown(i) || !setting(i).contains(at))
            continue;
          if (i == kSwing || i == kGateScale || i == kStrum || i == kHumanise) {
            mode_ = 100 + i; // these are dragged
            const patch::Sequencer& seq = sequencer();
            drag_start_ = i == kSwing ? seq.swing : i == kGateScale ? seq.gate : i == kStrum ? seq.strum : seq.humanise;
            context_.editor().beginGesture();
          }
          else
            chooseSetting(i);
          return;
        }
        bool arp = arpeggio();
        for (int row = 0; row < kNumRows; ++row) {
          if (arp && row == kGrid)
            continue;
          if (die(row).expanded(2).contains(at)) {
            randomise(row);
            return;
          }
          if (!rowArea(row).contains(at))
            continue;
          mode_ = row;
          drag_step_ = stepAt(event.position.x);
          const patch::SequenceStep& step = sequencer().current().steps[static_cast<size_t>(drag_step_)];
          if (row == kRepeat) {
            mode_ = -1;
            int which = drag_step_;
            change([which](patch::Sequencer& seq) {
              patch::SequenceStep& target = seq.current().steps[static_cast<size_t>(which)];
              target.repeat = target.repeat % 4 + 1;
            });
            return;
          }
          context_.editor().beginGesture();
          if (row == kGrid) {
            int note = noteAt(event.position.y);
            if (onNoteEdge(event.position, drag_step_, note)) {
              // The end of a note: its length, as on the gate row (the pattern's gate taken out).
              mode_ = kGate;
              from_edge_ = true;
              apply(event);
              return;
            }
            // The first cell decides: a drag from an empty cell draws notes, from a note rubs them out.
            drawing_ = !(step.notes & (1u << note));
          }
          from_edge_ = false;
          drag_start_ = static_cast<float>(step.octave);
          apply(event);
          return;
        }
      }
      void mouseDrag(const juce::MouseEvent& event) override {
        if (mode_ == kMidiDrag) {
          if (event.getDistanceFromDragStart() < 5)
            return;
          // Out of the plugin: the host takes the file as it would one from the Finder.
          mode_ = kMidiDragged;
          juce::File file = writeMidi(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Modulith"));
          if (file.existsAsFile())
            juce::DragAndDropContainer::performExternalDragDropOfFiles({ file.getFullPathName() }, false, this);
          return;
        }
        if (mode_ == kMidiDragged)
          return;
        if (mode_ == kNoteMove) {
          int note = rollNoteAt(event.position.y);
          if (note != drag_note_to_) {
            drag_note_to_ = note;
            moved_note_ = true;
            repaint();
          }
          return;
        }
        if (mode_ == kChordMove) {
          if (event.getDistanceFromDragStart() < 5 && move_target_ < 0)
            return;
          int offset = juce::roundToInt(event.getDistanceFromDragStartX() / stepWidth());
          int target = juce::jlimit(0, patch::kSequenceSteps - 1, drag_chord_ + offset);
          setMouseCursor(juce::MouseCursor::DraggingHandCursor);
          if (target != move_target_) {
            move_target_ = target;
            repaint();
          }
          return;
        }
        if (mode_ == kChordEdge) {
          int start = drag_chord_;
          int end = juce::roundToInt((event.position.x - kLeft) / stepWidth());
          int length = juce::jlimit(1, nextChordStart(start) - start, end - start);
          change([start, length](patch::Sequencer& seq) { seq.current().chords[static_cast<size_t>(start)].length = length; });
          return;
        }
        if (mode_ >= 100 && mode_ < 200) {
          int which = mode_ - 100;
          // 160 pixels for the whole range.
          float range = which == kGateScale ? 1.9f : which == kStrum ? 0.08f : 1.0f;
          float value = drag_start_ - event.getDistanceFromDragStartY() / 160.0f * range;
          change([value, which](patch::Sequencer& seq) {
            switch (which) {
              case kSwing: seq.swing = juce::jlimit(0.0f, 1.0f, value); break;
              case kGateScale: seq.gate = juce::jlimit(0.1f, 2.0f, value); break;
              case kStrum: seq.strum = juce::jlimit(0.0f, 0.08f, value); break;
              default: seq.humanise = juce::jlimit(0.0f, 1.0f, value); break;
            }
          });
        }
        else if (mode_ >= 0)
          apply(event);
      }
      void mouseUp(const juce::MouseEvent&) override {
        if (mode_ == kNoteMove) {
          mode_ = -1;
          std::vector<int> notes = chordNotes(drag_chord_);
          auto found = std::find(notes.begin(), notes.end(), drag_note_from_);
          if (found != notes.end()) {
            if (!moved_note_ || drag_note_to_ == drag_note_from_) {
              if (!moved_note_ && notes.size() > 1)
                notes.erase(found); // a click: taken out (the last note stays)
            }
            else if (std::find(notes.begin(), notes.end(), drag_note_to_) != notes.end())
              notes.erase(found); // onto a note it already has: the two become one
            else
              *found = drag_note_to_;
            setChordNotes(drag_chord_, notes);
          }
          moved_note_ = false;
          repaint();
          return;
        }
        if (mode_ == kChordMove) {
          int from = drag_chord_, to = move_target_;
          mode_ = -1;
          move_target_ = -1;
          setMouseCursor(juce::MouseCursor::NormalCursor);
          if (to < 0)
            openPanel(from); // a click, not a drag
          else if (to == from)
            repaint();
          else
            moveChord(from, to);
          return;
        }
        if (mode_ == kMidiDrag)
          saveMidi(); // a click, not a drag
        else if (mode_ >= 0 && mode_ != kMidiDragged)
          context_.editor().endGesture();
        mode_ = -1;
      }

      // One pass of the pattern shown, as a MIDI file in `folder` (or at `target`); the file, or none.
      juce::File writeMidi(const juce::File& folder, juce::File target = {}) {
        const patch::Sequencer& seq = sequencer();
        double beats_per_second = std::max(0.1, static_cast<double>(context_.host().engine().beatsPerSecond()));
        patch::RenderedSequence pass = patch::renderSequence(seq, beats_per_second, juce::Random::getSystemRandom().nextInt() | 1,
                                                             context_.host().engine().beatsPerBar());
        constexpr int kTicks = 960;
        juce::MidiMessageSequence track;
        juce::String pattern_name = "Pattern " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + seq.pattern));
        track.addEvent(juce::MidiMessage::textMetaEvent(3, pattern_name), 0.0);
        track.addEvent(juce::MidiMessage::timeSignatureMetaEvent(context_.host().meterNumerator(), context_.host().meterDenominator()), 0.0);
        track.addEvent(juce::MidiMessage::tempoMetaEvent(juce::roundToInt(1000000.0 / beats_per_second)), 0.0);
        for (const patch::SequenceNote& note : pass.notes) {
          double on = note.on * kTicks;
          // A note ends before the same note starts again, and inside the pass.
          double off = std::min(pass.beats * kTicks, (note.on + note.length) * kTicks);
          for (const patch::SequenceNote& later : pass.notes)
            if (later.note == note.note && later.on > note.on + 1e-9)
              off = std::min(off, later.on * kTicks);
          if (off - on < 1.0)
            off = on + 1.0;
          track.addEvent(juce::MidiMessage::noteOn(1, note.note, juce::jlimit(0.01f, 1.0f, note.velocity)), on);
          track.addEvent(juce::MidiMessage::noteOff(1, note.note), off);
        }
        // The clip is as long as the pass, however its last note ends.
        track.addEvent(juce::MidiMessage::endOfTrack(), pass.beats * kTicks);
        track.sort();
        track.updateMatchedPairs();
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote(kTicks);
        midi.addTrack(track);
        if (target == juce::File()) {
          juce::String name = juce::File::createLegalFileName(juce::String(context_.patch().name) + " " + pattern_name);
          target = folder.getChildFile(name.trim().isEmpty() ? juce::String("Pattern") : name).withFileExtension("mid");
        }
        if (!target.getParentDirectory().createDirectory())
          return {};
        target.deleteFile(); // written afresh, never added to
        juce::FileOutputStream stream(target);
        if (!stream.openedOk() || !midi.writeTo(stream))
          return {};
        stream.flush();
        return target;
      }

      void animate() {
        // The tempo or time signature changed in the host: shown at once.
        juce::String daw = dawText();
        if (daw != shown_daw_) {
          shown_daw_ = daw;
          repaint(dawArea().expanded(2));
          repaint(rowArea(kGrid).getUnion(rowArea(kChance))); // bar lines follow the meter
        }
        int now = context_.host().sequencerStep();
        bool running = context_.host().sequencerRunning();
        if (now != playing_ || running != running_) {
          playing_ = now;
          running_ = running;
          repaint();
        }
      }

    private:
      static constexpr int kMidiDrag = 200, kMidiDragged = 201, kChordEdge = 300, kChordMove = 301, kNoteMove = 302;

      // A chord's notes as they sound (placed by hand, or worked out), from the root.
      std::vector<int> chordNotes(int start) const {
        std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
        patch::sequenceChordVoicings(sequencer(), voiced);
        const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(start)];
        return std::vector<int>(voicing.notes.begin(), voicing.notes.begin() + voicing.count);
      }
      // Places a chord's notes by hand.
      void setChordNotes(int start, std::vector<int> notes) {
        std::sort(notes.begin(), notes.end());
        notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
        change([start, notes](patch::Sequencer& seq) {
          patch::SequenceChord& chord = seq.current().chords[static_cast<size_t>(start)];
          chord.notes = {};
          chord.note_count = std::min(8, static_cast<int>(notes.size()));
          for (int i = 0; i < chord.note_count; ++i)
            chord.notes[static_cast<size_t>(i)] = notes[static_cast<size_t>(i)];
        });
      }

      // The scale went to or from Chromatic: chords are numbered differently there (by
      // semitone, with a quality) and are turned into the nearest of the new kind.
      static void keepChords(patch::Sequencer& seq, int old_scale) {
        patch::Sequencer before = seq;
        before.scale = old_scale;
        bool was = patch::sequenceChromatic(before), now = patch::sequenceChromatic(seq);
        if (was == now)
          return;
        const std::vector<int>& notes = patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones;
        for (patch::SequenceChord& chord : seq.current().chords) {
          if (chord.length <= 0)
            continue;
          if (now) {
            // To semitones, keeping the quality it had.
            int quality = patch::sequenceChordQuality(before, chord);
            chord.degree = patch::sequenceRowSemitones(old_scale, chord.degree);
            chord.quality = quality;
          }
          else {
            // To the note of the new scale nearest its note (from below).
            int semitone = ((chord.degree % 12) + 12) % 12, best = 0;
            for (int place = 0; place < static_cast<int>(notes.size()); ++place)
              if (notes[static_cast<size_t>(place)] <= semitone)
                best = place;
            chord.degree = best;
            chord.quality = -1;
          }
        }
      }

      // Where a dragged chord would land: the chord already there (swapped with), or the step.
      void moveChord(int from, int to) {
        if (from == to)
          return;
        int other = -1;
        for (const ChordSpan& span : chordSpans())
          if (span.start != from && to >= span.start && to < span.end)
            other = span.start;
        change([from, to, other](patch::Sequencer& seq) {
          auto& chords = seq.current().chords;
          if (other >= 0) {
            // Onto another chord: the two trade places (each keeps the steps it had).
            patch::SequenceChord a = chords[static_cast<size_t>(from)], b = chords[static_cast<size_t>(other)];
            std::swap(a.length, b.length);
            chords[static_cast<size_t>(from)] = b;
            chords[static_cast<size_t>(other)] = a;
            return;
          }
          patch::SequenceChord moved = chords[static_cast<size_t>(from)];
          chords[static_cast<size_t>(from)] = {};
          int room = patch::kSequenceSteps - to;
          for (int at = to + 1; at < patch::kSequenceSteps; ++at)
            if (chords[static_cast<size_t>(at)].length > 0) {
              room = at - to;
              break;
            }
          moved.length = std::max(1, std::min(moved.length, room));
          chords[static_cast<size_t>(to)] = moved;
        });
        openPanel(to);
      }

      // A progression: a shape of lengths, and each chord one that often follows the last.
      static void randomChords(patch::Sequencer& seq, std::mt19937& engine) {
        static const std::vector<std::vector<int>> kShapes = { { 4, 4, 4, 4 }, { 4, 4, 4, 4 }, { 8, 4, 4 }, { 4, 4, 8 },
                                                               { 2, 2, 4, 4, 4 }, { 8, 8 }, { 4, 4, 4, 2, 2 } };
        std::uniform_real_distribution<float> next(0.0f, 1.0f);
        const std::vector<int>& shape = kShapes[static_cast<size_t>(next(engine) * kShapes.size()) % kShapes.size()];
        auto& chords = seq.current().chords;
        chords = {};
        int degree = 0, at = 0;
        for (size_t i = 0; i < shape.size() && at < patch::kSequenceSteps; ++i) {
          if (i > 0) {
            std::vector<int> likely = patch::sequenceChordSuggestions(seq, degree);
            int pick = static_cast<int>(next(engine) * std::min<size_t>(3, likely.size())) % static_cast<int>(likely.size());
            degree = likely[static_cast<size_t>(pick)];
          }
          chords[static_cast<size_t>(at)] = { std::min(shape[i], patch::kSequenceSteps - at), degree, -1, -1 };
          at += shape[i];
        }
      }

      // A chord at an empty step: the one that most often follows the chord before, as long
      // as the gap allows, up to four steps.
      void addChord(int step, bool open = true) {
        int degree = 0;
        for (const ChordSpan& span : chordSpans())
          if (span.start < step)
            degree = patch::sequenceChordSuggestions(sequencer(), sequencer().current().chords[static_cast<size_t>(span.start)].degree).front();
        int length = std::min(4, nextChordStart(step) - step);
        change([step, length, degree](patch::Sequencer& seq) { seq.current().chords[static_cast<size_t>(step)] = { length, degree, -1, -1 }; });
        if (open)
          openPanel(step);
      }
      void chordMenu(int start) {
        juce::PopupMenu menu;
        menu.addItem(1, "Change...");
        bool placed = sequencer().current().chords[static_cast<size_t>(start)].note_count > 0;
        menu.addItem(4, "Automatic Notes", placed);
        menu.addItem(2, "Remove Chord");
        menu.addItem(3, "Remove All Chords");
        show(menu, chordBox({ start, start + 1 }).toNearestInt(), [this, start](int result) {
          if (result == 1)
            openPanel(start);
          else
            change([start, result](patch::Sequencer& seq) {
              if (result == 4) {
                seq.current().chords[static_cast<size_t>(start)].note_count = 0;
                seq.current().chords[static_cast<size_t>(start)].notes = {};
              }
              else if (result == 2)
                seq.current().chords[static_cast<size_t>(start)] = {};
              else
                seq.current().chords = {};
            });
        });
      }
      // The pattern shown (notes, rows and chords), only its chords, or the whole sequencer:
      // every setting and pattern, keeping it on and in the mode it is in.
      void resetMenu() {
        const patch::Sequencer& seq = sequencer();
        juce::String name = juce::String::charToString(static_cast<juce::juce_wchar>('A' + seq.pattern));
        juce::PopupMenu menu;
        menu.addSectionHeader("Reset to the defaults");
        if (chords())
          menu.addItem(3, "Chords of Pattern " + name);
        menu.addItem(1, "Pattern " + name + (chords() ? " (chords and rows)" : ""));
        menu.addItem(2, "The Whole Sequencer");
        show(menu, resetButton(), [this](int result) {
          change([result](patch::Sequencer& seq) {
            if (result == 3)
              seq.current().chords = patch::defaultSequenceChords();
            else if (result == 1)
              seq.current() = patch::SequencePattern();
            else {
              patch::Sequencer fresh;
              fresh.enabled = seq.enabled;
              fresh.mode = seq.mode;
              seq = fresh;
            }
          });
          if (result == 2)
            listening_ = false;
        });
      }

      void detectKey() {
        if (!listening_) {
          context_.host().listenForKey();
          listening_ = true;
          repaint();
          return;
        }
        int key = 0;
        bool minor = false;
        if (!context_.host().detectedKey(key, minor)) {
          if (context_.report)
            context_.report("Play a few more notes (a phrase or some chords), then click Set Key");
          return;
        }
        listening_ = false;
        change([key, minor](patch::Sequencer& seq) {
          seq.root = 60 + key - (key >= 6 ? 12 : 0);
          int old = seq.scale;
          seq.scale = minor ? 1 : 0;
          keepChords(seq, old);
        });
        if (context_.report)
          context_.report("Key set to " + patch::sequenceNoteName(key) + (minor ? " minor" : " major"));
      }

      void saveMidi() {
        juce::File start = juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
                               .getChildFile(juce::File::createLegalFileName(juce::String(context_.patch().name) + " pattern.mid"));
        chooser_ = std::make_unique<juce::FileChooser>("Save the pattern as MIDI", start, "*.mid");
        juce::Component::SafePointer<Notes> safe(this);
        chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                  juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe](const juce::FileChooser& chooser) {
                                juce::File file = chooser.getResult();
                                if (!safe || file == juce::File())
                                  return;
                                file = file.withFileExtension("mid");
                                if (safe->writeMidi({}, file) == juce::File() && safe->context_.report)
                                  safe->context_.report("Could not write " + file.getFullPathName().toStdString());
                              });
      }
      static void drawDie(juce::Graphics& g, juce::Rectangle<float> cube, juce::Colour colour) {
        g.setColour(colour);
        g.drawRoundedRectangle(cube, 3.0f, 1.2f);
        for (auto spot : { juce::Point<float>(0.28f, 0.28f), juce::Point<float>(0.5f, 0.5f), juce::Point<float>(0.72f, 0.72f) })
          g.fillEllipse(juce::Rectangle<float>(2.4f, 2.4f).withCentre(cube.getRelativePoint(spot.x, spot.y)));
      }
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
        // From a note's end on the grid, the length seen includes the pattern's gate.
        if (row == kGate && from_edge_)
          along /= std::max(0.1f, sequencer().gate);
        int note = noteAt(event.position.y);
        bool drawing = drawing_;
        float octave = drag_start_ - event.getDistanceFromDragStartY() / 14.0f;
        change([=](patch::Sequencer& seq) {
          patch::SequenceStep& target = seq.current().steps[static_cast<size_t>(step)];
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
      // One row, or (-1) every row, of the pattern shown.
      void randomise(int row) {
        std::mt19937 engine(std::random_device{}());
        std::uniform_real_distribution<float> next(0.0f, 1.0f);
        change([&](patch::Sequencer& seq) {
          if ((row == kGrid || row < 0) && seq.mode == 2)
            randomChords(seq, engine);
          for (patch::SequenceStep& step : seq.current().steps) {
            // A note of the first octave and a bit, with the odd rest.
            if ((row == kGrid || row < 0) && seq.mode == 0)
              step.notes = next(engine) < 0.2f ? 0u : 1u << static_cast<int>(next(engine) * 8.0f);
            if (row == kOctave || row < 0)
              step.octave = next(engine) < 0.6f ? 0 : static_cast<int>(next(engine) * 3.0f) - 1;
            if (row == kVelocity || row < 0)
              step.velocity = 0.4f + 0.6f * next(engine);
            if (row == kGate || row < 0)
              step.gate = next(engine) < 0.15f ? 1.5f : 0.25f + 0.7f * next(engine);
            if (row == kRepeat || row < 0)
              step.repeat = next(engine) < 0.8f ? 1 : 2 + static_cast<int>(next(engine) * 2.99f);
            if (row == kChance || row < 0)
              step.chance = next(engine) < 0.6f ? 1.0f : 0.4f + 0.6f * next(engine);
          }
        });
      }
      void show(juce::PopupMenu& menu, juce::Rectangle<int> under, std::function<void(int)> chosen) {
        juce::Component::SafePointer<Notes> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(under)),
                           [safe, chosen](int result) {
                             if (safe && result > 0)
                               chosen(result);
                           });
      }
      void chooseSetting(int which) {
        const patch::Sequencer& seq = sequencer();
        juce::PopupMenu menu;
        auto names = [&](std::initializer_list<const char*> list, int current) {
          int item = 1;
          for (const char* name : list) {
            menu.addItem(item, name, true, item - 1 == current);
            item++;
          }
        };
        switch (which) {
          case kMode: names({ "Sequencer", "Arpeggiator", "Chords" }, seq.mode); break;
          case kPlay: names({ "Block", "Strum", "Arpeggio" }, seq.chord_play); break;
          case kVoicing: names({ "Close", "Root Below", "Wide" }, seq.voicing); break;
          case kColour: names({ "Triads", "Sevenths", "Ninths" }, seq.colour); break;
          case kTrigger: names({ "Keys", "Transport" }, seq.transport ? 1 : 0); break;
          case kRate: {
            const graph::ParamSpec* rate = stepsSpec("rate");
            for (int i = 0; rate && i <= juce::roundToInt(rate->max); ++i)
              menu.addItem(i + 1, formatValue(*rate, static_cast<float>(i)), true, i == seq.rate);
            break;
          }
          case kSteps:
            for (int i = 1; i <= patch::kSequenceSteps; ++i)
              menu.addItem(i, juce::String(i), true, i == seq.current().length);
            break;
          case kDirection: names({ "Forward", "Backward", "Pendulum", "Free Random", "Random Walk", "Scatter Random" }, seq.direction); break;
          case kKeys:
            if (arpeggio()) {
              menu.addItem(1, "Held", true, seq.keys != 2);
              menu.addItem(3, "Latch", true, seq.keys == 2);
            }
            else
              names({ "Transpose", "Fixed", "Latch" }, seq.keys);
            break;
          case kRoot:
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
          case kScale: {
            int item = 1;
            for (const patch::SequenceScale& scale : patch::sequenceScales()) {
              menu.addItem(item, scale.name, true, item - 1 == seq.scale);
              item++;
            }
            break;
          }
          case kArpStyle: names({ "Up", "Down", "Up & Down", "Random", "As Played", "Chord" }, seq.arp_style); break;
          default:
            for (int i = 1; i <= 4; ++i)
              menu.addItem(i, juce::String(i), true, i == seq.arp_octaves);
            break;
        }
        show(menu, setting(which), [this, which](int result) {
          change([which, result](patch::Sequencer& seq) {
            switch (which) {
              case kMode: seq.mode = result - 1; break;
              case kRate: seq.rate = result - 1; break;
              case kSteps: seq.current().length = result; break;
              case kDirection: seq.direction = result - 1; break;
              case kKeys: seq.keys = result - 1; break;
              case kRoot: seq.root = result - 1; break;
              case kScale: {
                int old = seq.scale;
                seq.scale = result - 1;
                keepChords(seq, old);
                break;
              }
              case kArpStyle: seq.arp_style = result - 1; break;
              case kPlay: seq.chord_play = result - 1; break;
              case kVoicing: seq.voicing = result - 1; break;
              case kColour: seq.colour = result - 1; break;
              case kTrigger: seq.transport = result == 2; break;
              default: seq.arp_octaves = result; break;
            }
          });
        });
      }
      // A row's own length: it goes round on its own against the notes.
      void rowLengthMenu(int row) {
        int own = sequencer().current().row_length[static_cast<size_t>(row - 1)];
        juce::PopupMenu menu;
        menu.addSectionHeader("Row length");
        menu.addItem(100, "Follow the pattern", true, own == 0);
        for (int i = 1; i <= patch::kSequenceSteps; ++i)
          menu.addItem(i, juce::String(i) + (i == 1 ? " step" : " steps"), true, own == i);
        show(menu, rowArea(row).withWidth(120).withX(14), [this, row](int result) {
          change([row, result](patch::Sequencer& seq) { seq.current().row_length[static_cast<size_t>(row - 1)] = result == 100 ? 0 : result; });
        });
      }
      void patternMenu(int index) {
        juce::PopupMenu menu;
        juce::String name = juce::String::charToString(static_cast<juce::juce_wchar>('A' + index));
        menu.addSectionHeader("Pattern " + name);
        for (int i = 0; i < patch::kSequencePatterns; ++i)
          if (i != index)
            menu.addItem(i + 1, "Copy to " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)));
        menu.addSeparator();
        menu.addItem(50, "Clear the Notes");
        menu.addItem(51, "Reset to a New Pattern");
        show(menu, patternButton(index), [this, index](int result) {
          change([index, result](patch::Sequencer& seq) {
            patch::SequencePattern& pattern = seq.patterns[static_cast<size_t>(index)];
            if (result == 50) {
              for (patch::SequenceStep& step : pattern.steps)
                step.notes = 0;
            }
            else if (result == 51)
              pattern = patch::SequencePattern();
            else
              seq.patterns[static_cast<size_t>(result - 1)] = pattern;
          });
        });
      }

      UiContext& context_;
      int mode_ = -1; // the row being dragged in (or 100 + a setting)
      int drag_step_ = 0;
      bool drawing_ = true;
      bool from_edge_ = false;
      float drag_start_ = 0.0f;
      int playing_ = -1;
      bool running_ = false;
      int hover_row_ = -1, hover_step_ = -1, hover_note_ = -1, hover_setting_ = -1, hover_pattern_ = -1;
      bool hover_expand_ = false, hover_all_ = false, hover_stop_ = false, hover_midi_ = false, hover_detect_ = false;
      int hover_chord_ = -1, hover_edge_ = -1;
      bool hover_reset_ = false, hover_advanced_ = false;
      int hover_roll_note_ = std::numeric_limits<int>::min();
      juce::String shown_daw_;
      int drag_note_from_ = 0, drag_note_to_ = 0;
      bool moved_note_ = false;
      int drag_chord_ = -1;
      int move_target_ = -1; // where a chord being dragged would land
      int selected_chord_ = -1;
      bool listening_ = false;
      std::unique_ptr<juce::FileChooser> chooser_;
      std::unique_ptr<juce::Component> panel_;

    public:
      // Shows the panel for the chord starting at `start`, under it.
      void openPanel(int start);
      // The patch changed: the panel closes if its chord or the mode has gone.
      void syncPanel() {
        if (!panel_ || !panel_->isVisible())
          return;
        if (!chords() || sequencer().current().chords[static_cast<size_t>(juce::jlimit(0, patch::kSequenceSteps - 1, selected_chord_))].length <= 0) {
          panel_->setVisible(false);
          repaint();
        }
        else
          panel_->repaint();
      }
      // Closes the panel; whether it was open.
      bool closePanel() {
        if (!panel_ || !panel_->isVisible())
          return false;
        panel_->setVisible(false);
        repaint();
        return true;
      }
      friend class ChordPanel;
  };

  // A chord's settings, under it: its place in the scale, its colour, inversion and length,
  // and the chords that often follow it (a click puts one after it).
  class ChordPanel : public juce::Component {
    public:
      static constexpr int kWidth = 500, kHeight = 222, kQualityRow = 30;
      ChordPanel(SequencerPage::Notes& notes, int start) : notes_(notes), start_(start) { setSize(kWidth, kHeight); }
      // In a chromatic scale it has a row more, for the quality.
      int heightNow() const { return kHeight + (patch::sequenceChromatic(notes_.sequencer()) ? kQualityRow : 0); }
      void setChord(int start) {
        start_ = start;
        setSize(kWidth, heightNow());
        repaint();
      }

      struct Chip {
          juce::Rectangle<int> box;
          juce::String text, sub;
          bool on = false;
          bool suggestion = false;
          std::function<void()> act;
      };
      std::vector<Chip> chips() {
        std::vector<Chip> out;
        const patch::Sequencer& seq = notes_.sequencer();
        const patch::SequenceChord chord = seq.current().chords[static_cast<size_t>(start_)];
        int start = start_;
        auto set = [this, start](std::function<void(patch::SequenceChord&)> edit) {
          notes_.change([start, edit](patch::Sequencer& next) { edit(next.current().chords[static_cast<size_t>(start)]); });
          repaint();
        };
        bool chromatic = patch::sequenceChromatic(seq);
        int extra = chromatic ? kQualityRow : 0;
        if (chromatic) {
          // Any of the twelve notes from the root, then its quality.
          for (int note = 0; note < 12; ++note) {
            patch::SequenceChord as = chord;
            as.degree = note;
            out.push_back({ { 90 + note * 33, 36, 31, 38 }, juce::String(patch::sequenceNoteName(seq.root + note)),
                            juce::String::fromUTF8(patch::sequenceChordNumeral(seq, as).c_str()), chord.degree % 12 == note, false,
                            [set, note] { set([note](patch::SequenceChord& c) { c.degree = note; c.note_count = 0; }); } });
          }
          static const char* const kQualities[] = { "Auto", "Major", "Minor", "Dim", "Aug" };
          for (int i = 0; i < 5; ++i) {
            int quality = i - 1;
            out.push_back({ { 90 + i * 62, 82, 56, 24 }, kQualities[i], {}, chord.quality == quality, false,
                            [set, quality] { set([quality](patch::SequenceChord& c) { c.quality = quality; c.note_count = 0; }); } });
          }
        }
        else {
          // Places in the scale.
          for (int degree = 0; degree < 7; ++degree) {
            patch::SequenceChord as = chord;
            as.degree = degree;
            out.push_back({ { 90 + degree * 56, 36, 52, 38 }, juce::String::fromUTF8(patch::sequenceChordNumeral(seq, as).c_str()),
                            juce::String(patch::sequenceChordName(seq, as)), chord.degree % 7 == degree, false,
                            [set, degree] { set([degree](patch::SequenceChord& c) { c.degree = degree; c.note_count = 0; }); } });
          }
        }
        // Colours: the sequencer's, or its own.
        static const char* const kColours[] = { "Default", "Triad", "7", "9", "sus2", "sus4", "add9", "6" };
        static const int kWidths[] = { 62, 46, 30, 30, 44, 44, 44, 30 };
        int x = 90;
        for (int i = 0; i < 8; ++i) {
          int colour = i - 1;
          out.push_back({ { x, 82 + extra, kWidths[i], 24 }, kColours[i], {}, chord.colour == colour, false,
                          [set, colour] { set([colour](patch::SequenceChord& c) { c.colour = colour; c.note_count = 0; }); } });
          x += kWidths[i] + 5;
        }
        // Inversions: chosen to move least, or its own.
        static const char* const kInversions[] = { "Auto", "Root", "1st", "2nd", "3rd" };
        // A third inversion only for a chord of four notes or more.
        int colour = chord.colour >= 0 ? chord.colour : seq.colour;
        int inversions = colour == 0 || colour == 3 || colour == 4 ? 4 : 5;
        for (int i = 0; i < inversions; ++i) {
          int inversion = i - 1;
          out.push_back({ { 90 + i * 62, 112 + extra, 56, 24 }, kInversions[i], {}, chord.inversion == inversion, false,
                          [set, inversion] { set([inversion](patch::SequenceChord& c) { c.inversion = inversion; c.note_count = 0; }); } });
        }
        // Length, as far as the next chord allows.
        static const int kLengths[] = { 1, 2, 3, 4, 6, 8, 12, 16 };
        int room = notes_.nextChordStart(start_) - start_;
        for (int i = 0; i < 8; ++i) {
          int length = kLengths[i];
          if (length > room)
            break;
          out.push_back({ { 90 + i * 40, 142 + extra, 34, 24 }, juce::String(length), {}, chord.length == length, false,
                          [set, length] { set([length](patch::SequenceChord& c) { c.length = length; }); } });
        }
        // What often follows: a click puts it in the steps after this chord (in place of one
        // starting there), as long as this one, and opens it.
        int after = start_ + std::max(1, chord.length);
        int place = 0;
        for (int degree : patch::sequenceChordSuggestions(seq, chord.degree)) {
          patch::SequenceChord as = chord;
          as.degree = degree;
          as.colour = -1;
          as.inversion = -1;
          as.quality = -1;
          SequencerPage::Notes* notes = &notes_;
          int length = chord.length;
          out.push_back({ { 90 + place * 62, 176 + extra, 56, 34 }, juce::String::fromUTF8(patch::sequenceChordNumeral(seq, as).c_str()),
                          juce::String(patch::sequenceChordName(seq, as)), false, true, [notes, after, degree, length] {
                            if (after >= patch::kSequenceSteps)
                              return;
                            int fits = std::min(length, patch::kSequenceSteps - after);
                            notes->change([after, degree, fits](patch::Sequencer& next) {
                              auto& chords = next.current().chords;
                              // What started inside the new chord's steps is taken over.
                              for (int at = after + 1; at < after + fits; ++at)
                                chords[static_cast<size_t>(at)] = {};
                              chords[static_cast<size_t>(after)] = { fits, degree, -1, -1 };
                            });
                            notes->openPanel(after);
                          } });
          place++;
        }
        return out;
      }

      void paint(juce::Graphics& g) override {
        const patch::Sequencer& seq = notes_.sequencer();
        const patch::SequenceChord& chord = seq.current().chords[static_cast<size_t>(start_)];
        auto panel = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(themed(0xfa25272c).withAlpha(1.0f));
        g.fillRoundedRectangle(panel, 9.0f);
        g.setColour(themed(0xff3a3c40));
        g.drawRoundedRectangle(panel, 9.0f, 1.0f);
        juce::Colour blue = themed(0xff5aa9e6);
        int end = start_ + 1;
        for (const auto& span : notes_.chordSpans())
          if (span.start == start_)
            end = span.end;
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(11.0f));
        g.drawText("Step " + juce::String(start_ + 1) + (end - start_ > 1 ? " to " + juce::String(end) : juce::String()),
                   juce::Rectangle<int>(16, 10, 90, 18), juce::Justification::centredLeft);
        g.setColour(colours::kBrightText);
        g.setFont(fonts::light(15.0f));
        g.drawText(juce::String::fromUTF8(patch::sequenceChordNumeral(seq, chord).c_str()) + "   " + juce::String(patch::sequenceChordName(seq, chord)),
                   juce::Rectangle<int>(110, 8, 260, 22), juce::Justification::centredLeft);
        // Remove, at the top right.
        g.setColour(hover_remove_ ? themed(0xffe0564a) : juce::Colour(colours::kDimText));
        g.setFont(fonts::label(11.0f));
        g.drawText("Remove", removeArea(), juce::Justification::centredRight);
        bool chromatic = patch::sequenceChromatic(seq);
        int extra = chromatic ? kQualityRow : 0;
        if (getHeight() != heightNow())
          setSize(kWidth, heightNow());
        static const char* const kHeads[] = { "CHORD", "COLOUR", "INVERSION", "LENGTH", "NEXT" };
        static const int kY[] = { 48, 87, 117, 147, 186 };
        g.setColour(themed(0xff838486));
        g.setFont(fonts::label(9.5f));
        for (int i = 0; i < 5; ++i)
          g.drawText(chromatic && i == 0 ? "NOTE" : kHeads[i], juce::Rectangle<int>(16, kY[i] + (i > 0 ? extra : 0), 70, 14),
                     juce::Justification::centredLeft);
        if (chromatic)
          g.drawText("QUALITY", juce::Rectangle<int>(16, 87, 70, 14), juce::Justification::centredLeft);
        int index = 0;
        for (const Chip& chip : chips()) {
          bool hovered = index++ == hover_;
          juce::Colour amber = themed(0xffe6a030);
          if (chip.suggestion) {
            g.setColour(amber.withAlpha(hovered ? 0.24f : 0.12f));
            g.fillRoundedRectangle(chip.box.toFloat(), 5.0f);
            g.setColour(amber.withAlpha(0.45f));
            g.drawRoundedRectangle(chip.box.toFloat().reduced(0.5f), 5.0f, 1.0f);
          }
          else {
            g.setColour(chip.on ? blue.withAlpha(0.26f) : themed(hovered ? 0x22bbbbbb : 0x10bbbbbb));
            g.fillRoundedRectangle(chip.box.toFloat(), 4.0f);
          }
          auto box = chip.box;
          juce::Colour text = chip.suggestion ? amber.brighter(0.2f) : chip.on ? blue : juce::Colour(colours::kText);
          if (chip.sub.isNotEmpty()) {
            g.setColour(text);
            g.setFont(fonts::light(13.0f));
            g.setFont(fonts::light(box.getWidth() < 40 ? 12.0f : 13.0f));
            g.drawFittedText(chip.text, box.removeFromTop(box.getHeight() / 2 + 2).withTrimmedTop(3), juce::Justification::centred, 1, 0.6f);
            g.setColour(chip.suggestion ? amber.withAlpha(0.7f) : juce::Colour(colours::kDimText));
            g.setFont(fonts::label(9.0f));
            g.drawFittedText(chip.sub, box.withTrimmedBottom(2), juce::Justification::centred, 1, 0.6f);
          }
          else {
            g.setColour(text);
            g.setFont(fonts::light(12.5f));
            g.drawFittedText(chip.text, box, juce::Justification::centred, 1, 0.7f);
          }
        }
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(10.0f));
        g.drawFittedText("Chords that often follow this one. A click puts it next.", juce::Rectangle<int>(350, 176 + extra, 136, 34),
                         juce::Justification::centredLeft, 2, 1.0f);
      }

      void mouseMove(const juce::MouseEvent& event) override {
        int now = -1, index = 0;
        for (const Chip& chip : chips()) {
          if (chip.box.contains(event.getPosition()))
            now = index;
          index++;
        }
        bool remove = removeArea().contains(event.getPosition());
        if (now != hover_ || remove != hover_remove_) {
          hover_ = now;
          hover_remove_ = remove;
          repaint();
        }
      }
      void mouseExit(const juce::MouseEvent&) override {
        hover_ = -1;
        hover_remove_ = false;
        repaint();
      }
      void mouseDown(const juce::MouseEvent& event) override {
        if (removeArea().contains(event.getPosition())) {
          int start = start_;
          setVisible(false);
          notes_.change([start](patch::Sequencer& seq) { seq.current().chords[static_cast<size_t>(start)] = {}; });
          return;
        }
        for (const Chip& chip : chips()) {
          if (chip.box.contains(event.getPosition())) {
            chip.act();
            return;
          }
        }
      }

    private:
      juce::Rectangle<int> removeArea() const { return { getWidth() - 86, 10, 70, 18 }; }
      SequencerPage::Notes& notes_;
      int start_ = 0;
      int hover_ = -1;
      bool hover_remove_ = false;
  };

  void SequencerPage::Notes::openPanel(int start) {
    selected_chord_ = start;
    if (!panel_) {
      panel_ = std::make_unique<ChordPanel>(*this, start);
      addChildComponent(*panel_);
    }
    static_cast<ChordPanel*>(panel_.get())->setChord(start);
    auto box = chordBox({ start, start + 1 });
    auto grid = rowArea(kGrid);
    int x = juce::jlimit(kLeft, std::max(kLeft, getWidth() - ChordPanel::kWidth - 8), static_cast<int>(box.getX()));
    panel_->setTopLeftPosition(x, std::min(grid.getBottom() - 34, getHeight() - panel_->getHeight() - 4));
    panel_->setVisible(true);
    panel_->toFront(false);
    repaint();
  }

  SequencerPage::SequencerPage(UiContext& context) : context_(context) {
    view_.setViewedComponent(&canvas_, false);
    view_.setScrollBarsShown(true, false);
    view_.setScrollBarThickness(6);
    addAndMakeVisible(view_);
    notes_ = std::make_unique<Notes>(context_);
    notes_->onExpand = [this] { setExpanded(!expanded_); };
    notes_->onLayout = [this] { resized(); };
    notes_->onSizeMenu = [this](juce::Rectangle<int> under) {
      // How large the large view is.
      juce::PopupMenu menu;
      menu.addSectionHeader("Large view size");
      static constexpr float kSizes[] = { 1.2f, 1.4f, 1.6f, 1.8f, 2.0f };
      float current = context_.layout().sequencer_scale;
      for (int i = 0; i < 5; ++i)
        menu.addItem(i + 1, juce::String(juce::roundToInt(kSizes[i] * 100.0f)) + "%", true, std::abs(kSizes[i] - current) < 0.01f);
      juce::Component::SafePointer<SequencerPage> safe(this);
      menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(under), [safe](int result) {
        if (!safe || result <= 0)
          return;
        safe->context_.layout().sequencer_scale = kSizes[result - 1];
        safe->resized();
        safe->repaint();
      });
    };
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
    notes_->syncPanel();
    if (notes_->getHeight() != notes_->preferredHeight(notes_->getWidth()))
      resized(); // the mode changed, and with it how tall the notes are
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
    float scale = expanded_ ? juce::jlimit(1.0f, 2.0f, context_.layout().sequencer_scale) : 1.0f;
    int width = std::max(1, juce::roundToInt((inner.getWidth() - 8) / scale));
    juce::AffineTransform larger = juce::AffineTransform::scale(scale);
    auto place = [&](juce::Component& part, int x, int y, int w, int h) {
      part.setTransform(larger);
      part.setBounds(x, y, w, h);
    };
    int notes_height = notes_->preferredHeight(width);
    place(*notes_, 0, 0, width, notes_height);
    int y = notes_height + 8;
    place(*heading_, 0, y, width, 22);
    y += 30;
    for (auto& lane : lanes_) {
      place(*lane, 0, y, width, kLaneHeight);
      y += kLaneHeight + kLaneGap;
    }
    place(*add_, kLeft, y + 2, 74, 22);
    canvas_.setSize(juce::roundToInt(width * scale), juce::roundToInt((y + 30) * scale));
  }

  bool SequencerPage::closePopups() { return notes_->closePanel(); }
  void SequencerPage::openChordPanel(int start) { notes_->openPanel(start); }

  juce::File SequencerPage::writePatternMidi(const juce::File& folder) {
    return notes_->writeMidi(folder);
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
