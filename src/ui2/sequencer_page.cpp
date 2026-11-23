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
        if (now != hover_) {
          hover_ = now;
          repaint();
        }
        static const char* kTips[] = { "Randomise this lane", "How long each step lasts", "How many steps it plays",
                                       "Bipolar: the steps swing both ways around the middle",
                                       "Smooth: how much of each step glides in from the one before", "Remove this lane" };
        setTooltip(now >= 0 ? kTips[now]
                            : handleArea().contains(event.getPosition()) ? "Drag onto a control to modulate it" : "");
      }
      void mouseExit(const juce::MouseEvent&) override {
        hover_ = -1;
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
          if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
            if (!container->isDragAndDropActive())
              container->startDragging(dragSource(id_), this);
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
      int playing_ = -1;
      Mode mode_ = kNothing;
      float drag_start_ = 0.0f;
  };

  SequencerPage::SequencerPage(UiContext& context) : context_(context) {
    view_.setViewedComponent(&canvas_, false);
    view_.setScrollBarsShown(true, false);
    view_.setScrollBarThickness(6);
    addAndMakeVisible(view_);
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
    repaint();
    for (auto& lane : lanes_)
      lane->repaint();
  }

  void SequencerPage::animate() {
    for (auto& lane : lanes_)
      lane->animate();
  }

  void SequencerPage::resized() {
    auto inner = getLocalBounds().reduced(16, 14);
    inner.removeFromTop(30); // the heading
    view_.setBounds(inner);
    int width = std::max(1, inner.getWidth() - 8);
    int y = 0;
    for (auto& lane : lanes_) {
      lane->setBounds(0, y, width, kLaneHeight);
      y += kLaneHeight + kLaneGap;
    }
    add_->setBounds(kLeft, y + 2, 74, 22);
    canvas_.setSize(width, y + 30);
  }

  void SequencerPage::paint(juce::Graphics& g) {
    drawSectionBox(g, getLocalBounds().toFloat().reduced(4.0f));
    auto heading = getLocalBounds().reduced(16, 14).removeFromTop(22);
    heading.removeFromLeft(14);
    g.setColour(colours::kText);
    g.setFont(fonts::label(12.0f));
    g.drawText("MODULATION LANES", heading.removeFromLeft(150), juce::Justification::centredLeft);
    g.setColour(colours::kDimText);
    g.setFont(fonts::label(11.5f));
    g.drawText(lanes_.empty() ? "Rows of steps in time with the host. Add one, then drag its handle onto any control."
                              : "Each is a modulation source: drag its handle onto any control, or from its strip on the Synth page.",
               heading, juce::Justification::centredLeft);
  }
} // namespace modulith::ui2
