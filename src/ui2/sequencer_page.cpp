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

#include "chord_edit.h"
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
    constexpr int kGap = 3; // between sections, as on the synth page
    constexpr int kSide = 268; // the settings, in sections down the left
    constexpr int kTopBar = 48; // on and off, the mode, where the host is, the patterns and tools
    constexpr int kLabels = 200; // a row's name and tools (and the note grid's keys), before its steps
    constexpr int kRight = 44; // after the steps (a lane's randomise and remove)
    constexpr int kLaneHeight = 30;
    constexpr int kLanesHead = 36; // the lanes' title and + Lane

    // The sequencer's colour: the theme's own accent (the generators'), blue in the default theme.
    juce::Colour accent() {
      juce::Colour generator = themedAccent(0xffd07f14, "generator");
      return generator == juce::Colour(0xffd07f14) ? juce::Colour(0xff5aa9e6) : generator;
    }

    // A die (randomise).
    void drawDie(juce::Graphics& g, juce::Rectangle<float> cube, juce::Colour colour) {
      g.setColour(colour);
      g.drawRoundedRectangle(cube, cube.getWidth() * 0.2f, 1.2f);
      float spot = std::max(2.2f, cube.getWidth() * 0.16f);
      for (auto at : { juce::Point<float>(0.28f, 0.28f), juce::Point<float>(0.5f, 0.5f), juce::Point<float>(0.72f, 0.72f) })
        g.fillEllipse(juce::Rectangle<float>(spot, spot).withCentre(cube.getRelativePoint(at.x, at.y)));
    }
    // An arrow going round, back to where it started (reset).
    void drawReset(juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour colour) {
      g.setColour(colour);
      juce::Path arc;
      arc.addCentredArc(c.x, c.y, radius, radius, 0.0f, -2.2f, 2.6f, true);
      g.strokePath(arc, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      auto tip = c.getPointOnCircumference(radius, -2.2f);
      float s = radius / 5.5f;
      juce::Path head;
      head.addTriangle(tip.x - 3.2f * s, tip.y - 0.8f * s, tip.x + 1.6f * s, tip.y - 3.6f * s, tip.x + 1.2f * s, tip.y + 2.2f * s);
      g.fillPath(head);
    }
    // A page with a note on it (a MIDI file).
    void drawMidiPage(juce::Graphics& g, juce::Rectangle<float> icon, juce::Colour colour) {
      juce::Path page;
      page.startNewSubPath(icon.getX(), icon.getY());
      page.lineTo(icon.getRight() - 3.0f, icon.getY());
      page.lineTo(icon.getRight(), icon.getY() + 3.0f);
      page.lineTo(icon.getRight(), icon.getBottom());
      page.lineTo(icon.getX(), icon.getBottom());
      page.closeSubPath();
      g.setColour(colour);
      g.strokePath(page, juce::PathStrokeType(1.1f));
      g.fillEllipse(icon.getX() + 2.0f, icon.getBottom() - 5.0f, 3.0f, 2.6f);
      g.fillRect(icon.getX() + 4.4f, icon.getY() + 4.0f, 1.0f, 5.5f);
    }
    // A knob as the synth page draws them (see LookAndFeel::drawRotarySlider): a shadow, the
    // unlit ring, the value arc, the body with its rim, and the hand.
    void drawKnobAt(juce::Graphics& g, juce::Point<float> centre, float arc_radius, float position, juce::Colour colour, bool bipolar = false) {
      constexpr float kStart = -2.35619f, kEnd = 2.35619f;
      float u = arc_radius / 20.0f;
      float body_radius = arc_radius - 3.0f * u;
      {
        juce::Point<float> focus(centre.x, centre.y + 4.0f * u);
        float outer = 22.5f * u;
        juce::ColourGradient shadow(skin::kShadow, focus.x, focus.y, skin::kShadow.withAlpha(0.0f), focus.x, focus.y + outer, true);
        shadow.addColour(15.5f / 22.5f, skin::kShadow);
        shadow.addColour(18.5f / 22.5f, skin::kShadow.withAlpha(0.42f));
        shadow.addColour(20.5f / 22.5f, skin::kShadow.withAlpha(0.14f));
        g.setGradientFill(shadow);
        g.fillEllipse(juce::Rectangle<float>(outer * 2.0f, outer * 2.0f).withCentre(focus));
      }
      float thickness = std::max(1.3f, 1.4f * u);
      juce::Path track;
      track.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, kStart, kEnd, true);
      g.setColour(themed(0xff39332e));
      g.strokePath(track, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
      float angle = kStart + juce::jlimit(0.0f, 1.0f, position) * (kEnd - kStart);
      float origin = bipolar ? 0.0f : kStart;
      if (std::abs(angle - origin) > 0.02f) {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, std::min(origin, angle), std::max(origin, angle), true);
        g.setColour(colour);
        g.strokePath(value, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
      }
      auto body = juce::Rectangle<float>(body_radius * 2.0f, body_radius * 2.0f).withCentre(centre);
      g.setColour(skin::kBody);
      g.fillEllipse(body);
      g.setColour(themed(0xff39332e));
      g.drawEllipse(body.reduced(0.5f), std::max(1.0f, 0.5f * u));
      g.setColour(themed(0xffbbbbbb));
      g.drawLine(juce::Line<float>(centre.getPointOnCircumference(body_radius * 0.2f, angle), centre.getPointOnCircumference(body_radius, angle)),
                 std::max(1.6f, 1.0f * u));
    }
    // A small down arrow (a list opens).
    void drawDropArrow(juce::Graphics& g, juce::Point<float> c, juce::Colour colour) {
      juce::Path arrow;
      arrow.startNewSubPath(c.x - 3.5f, c.y - 1.5f);
      arrow.lineTo(c.x, c.y + 2.0f);
      arrow.lineTo(c.x + 3.5f, c.y - 1.5f);
      g.setColour(colour);
      g.strokePath(arrow, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // An on/off switch: a rounded track and its thumb.
    void drawSwitch(juce::Graphics& g, juce::Rectangle<float> track, bool on, juce::Colour colour) {
      g.setColour(on ? colour.withAlpha(0.55f) : themed(0xff3a3d44));
      g.fillRoundedRectangle(track, track.getHeight() / 2.0f);
      float size = track.getHeight() - 4.0f;
      g.setColour(on ? juce::Colour(colours::kBrightText) : themed(0xff9a9da3));
      g.fillEllipse(on ? track.getRight() - 2.0f - size : track.getX() + 2.0f, track.getY() + 2.0f, size, size);
    }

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

  // One lane, a line: the handle and name, its rate, steps, bipolar and smooth, then its steps
  // (lined up with the note sequencer's), and randomise and remove at the right.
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
      juce::Rectangle<int> handleArea() const { return { 8, getHeight() / 2 - 11, 22, 22 }; }
      juce::Rectangle<int> grid() const { return { kLabels, 4, std::max(1, getWidth() - kLabels - kRight), getHeight() - 8 }; }
      juce::Rectangle<int> box(int which) const {
        // 0 randomise, 1 rate, 2 steps, 3 bipolar, 4 smooth, 5 remove
        int y = getHeight() / 2 - 10;
        switch (which) {
          case 0: return { getWidth() - kRight + 6, y, 18, 20 };
          case 1: return { 76, y, 34, 20 };
          case 2: return { 112, y, 34, 20 };
          case 3: return { 148, y, 14, 20 };
          case 4: return { 164, y, 34, 20 };
          default: return { getWidth() - kRight + 24, y, 16, 20 };
        }
      }
      int boxAt(juce::Point<int> at) const {
        for (int i = 0; i < 6; ++i)
          if (box(i).contains(at))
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
        drawModulationPie(g, handleArea().toFloat().withSizeKeepingCentre(14.0f, 14.0f), connected);
        g.setColour(colour);
        g.setFont(fonts::label(11.5f));
        g.drawFittedText(juce::String(module->name).toUpperCase(), juce::Rectangle<int>(34, 0, 40, getHeight()),
                         juce::Justification::centredLeft, 1, 0.7f);

        // The steps.
        auto area = grid();
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(area.toFloat(), 3.0f);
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
            g.fillRect(x, static_cast<float>(area.getY()) + 3.0f, 1.0f, static_cast<float>(area.getHeight()) - 6.0f);
          }
          float v = juce::jlimit(0.0f, 1.0f, value("step_" + std::to_string(i + 1)));
          float inset = std::min(3.0f, width * 0.1f);
          auto stripe = juce::Rectangle<float>(x + inset, 0.0f, width - 2.0f * inset, 0.0f);
          float top = area.getY() + 2.0f, bottom = area.getBottom() - 2.0f, middle = area.getCentreY();
          float y = bottom - v * (bottom - top);
          if (two_way)
            stripe = stripe.withY(std::min(y, middle)).withHeight(std::max(2.0f, std::abs(y - middle)));
          else
            stripe = stripe.withY(y).withHeight(std::max(2.0f, bottom - y));
          g.setColour(colour.withAlpha(i == playing_ ? 1.0f : 0.8f));
          g.fillRoundedRectangle(stripe, 2.0f);
        }
        if (two_way) {
          g.setColour(themed(0xff55585e));
          g.fillRect(area.getX(), area.getCentreY(), area.getWidth(), 1);
        }

        // Its settings, as values (each says what it is under the mouse).
        auto field = [&](int which, const juce::String& text, bool lit) {
          auto bounds = box(which);
          if (hover_ == which) {
            g.setColour(themed(0x18bbbbbb));
            g.fillRoundedRectangle(bounds.toFloat(), 3.0f);
          }
          g.setColour(lit ? colour : juce::Colour(colours::kText));
          g.setFont(fonts::light(12.0f));
          g.drawFittedText(text, bounds, juce::Justification::centred, 1, 0.7f);
        };
        const graph::ParamSpec* rate = stepsSpec("rate");
        field(1, rate ? formatValue(*rate, value("rate")) : juce::String(), false);
        field(2, juce::String(count) + " st", false);
        field(3, juce::String::fromUTF8("\xc2\xb1"), two_way);
        field(4, juce::String(juce::roundToInt(value("smooth") * 100.0f)) + "%", value("smooth") > 0.005f);
        drawDie(g, box(0).toFloat().withSizeKeepingCentre(13.0f, 13.0f), hover_ == 0 ? juce::Colour(colours::kBrightText) : themed(0xff8a8c90));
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
        static const char* kTips[] = { "Randomise this lane", "Rate: how long each step lasts", "Steps: how many it plays",
                                       "Bipolar: the steps swing both ways around the middle",
                                       "Smooth: how much of each step glides in from the one before (drag up or down)", "Remove this lane" };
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
        if (handleArea().expanded(2).contains(at)) {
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

      // The step in play.
      void animate() {
        float step = -1.0f;
        // A lane runs with the host's transport (it needs no voice): lit while that plays or a note sounds.
        bool running = context_.playing() || context_.host().transportPlaying();
        int now = context_.liveOutput(id_, 1, step) && running ? juce::roundToInt(step) : -1;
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
        float v = juce::jlimit(0.0f, 1.0f, (area.getBottom() - 2.0f - at.y) / std::max(1.0f, area.getHeight() - 4.0f));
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

  // The section the lanes sit in: its title, and what to do with them.
  class SequencerPage::LanesFrame : public juce::Component {
    public:
      LanesFrame() { setInterceptsMouseClicks(false, false); }
      bool empty = true;
      void paint(juce::Graphics& g) override {
        drawSectionBox(g, getLocalBounds().toFloat());
        g.setColour(colours::kText);
        g.setFont(fonts::label(10.5f));
        g.drawText("MODULATION LANES", juce::Rectangle<int>(14, 0, 160, kLanesHead), juce::Justification::centredLeft);
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(11.0f));
        g.drawText("drag a handle onto any control", juce::Rectangle<int>(180, 0, std::max(0, getWidth() - 180 - 100), kLanesHead),
                   juce::Justification::centredRight);
        if (empty)
          g.drawText("Rows of steps in time with the host, each a modulation source. Add one with + Lane.",
                     juce::Rectangle<int>(14, kLanesHead, getWidth() - 28, kLaneHeight), juce::Justification::centredLeft);
      }
  };

  // The keys from C1 to C6: those held lit, the notes the sequencer is playing lit softer,
  // and the notes of its scale marked.
  KeyStrip::KeyStrip(UiContext& context) : context_(context) { setInterceptsMouseClicks(true, false); }

      KeyStrip::~KeyStrip() { release(); }

      // The same layout paint() draws: white keys side by side, black keys over the upper 60%
      // of the gap between two white keys.
      int KeyStrip::noteAt(juce::Point<float> point, float* velocity) const {
        auto black = [](int note) {
          int pitch = note % 12;
          return pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
        };
        auto area = getLocalBounds().toFloat();
        if (!area.contains(point))
          return -1;
        int whites = 0;
        for (int note = kLow; note <= kHigh; ++note)
          whites += black(note) ? 0 : 1;
        float key = area.getWidth() / static_cast<float>(whites);
        float black_height = area.getHeight() * 0.6f;
        // Lower on a key plays it harder.
        auto hit = [&](int note, float height) {
          if (velocity)
            *velocity = juce::jlimit(0.2f, 1.0f, 0.2f + 0.8f * (point.y - area.getY()) / height);
          return note;
        };
        int index = 0;
        std::array<float, 128> left = {};
        for (int note = kLow; note <= kHigh; ++note) {
          if (!black(note))
            left[static_cast<size_t>(note)] = area.getX() + key * static_cast<float>(index++);
        }
        if (point.y < area.getY() + black_height) {
          for (int note = kLow + 1; note <= kHigh; ++note) {
            if (!black(note))
              continue;
            float x = left[static_cast<size_t>(note - 1)] + key * 0.69f;
            if (point.x >= x && point.x < x + key * 0.62f)
              return hit(note, black_height);
          }
        }
        int white = juce::jlimit(0, whites - 1, static_cast<int>((point.x - area.getX()) / key));
        for (int note = kLow; note <= kHigh; ++note) {
          if (!black(note) && white-- == 0)
            return hit(note, area.getHeight());
        }
        return -1;
      }

      void KeyStrip::press(int note, float velocity) {
        if (note == playing_)
          return;
        release();
        if (note < 0)
          return;
        context_.host().playKey(note, velocity, true);
        playing_ = note;
      }

      void KeyStrip::release() {
        if (playing_ < 0)
          return;
        context_.host().playKey(playing_, 0.0f, false);
        playing_ = -1;
      }

      void KeyStrip::mouseDown(const juce::MouseEvent& event) {
        if (event.mods.isPopupMenu()) {
          if (onMenu)
            onMenu();
          return;
        }
        float velocity = 1.0f;
        int note = noteAt(event.position, &velocity);
        press(note, velocity);
      }

      void KeyStrip::mouseDrag(const juce::MouseEvent& event) {
        if (event.mods.isPopupMenu())
          return;
        float velocity = 1.0f;
        int note = noteAt(event.position, &velocity);
        press(note, velocity);
      }

      void KeyStrip::mouseUp(const juce::MouseEvent&) { release(); }

      void KeyStrip::animate() {
        if (chosen) {
          std::vector<int> now = chosen();
          if (now != chosen_) {
            chosen_ = now;
            repaint();
          }
        }
        std::array<juce::uint32, 8> now = {};
        for (int note = kLow; note <= kHigh; ++note) {
          if (context_.host().keyHeld(note))
            now[static_cast<size_t>(note >> 5)] |= 1u << (note & 31);
          if (context_.host().sequencerSounding(note))
            now[static_cast<size_t>(4 + (note >> 5))] |= 1u << (note & 31);
        }
        if (now != shown_) {
          shown_ = now;
          repaint();
        }
      }

      void KeyStrip::paint(juce::Graphics& g) {
        if (backed)
          g.fillAll(skin::kBody);
        const patch::Sequencer& seq = context_.patch().sequencer;
        // The scale's notes, as pitch classes, while the sequencer plays one.
        std::array<bool, 12> in_scale = {};
        bool marked = seq.enabled && seq.mode != 1;
        if (marked)
          for (int semitone : patch::sequenceScales()[static_cast<size_t>(juce::jlimit(0, static_cast<int>(patch::sequenceScales().size()) - 1, seq.scale))].semitones)
            in_scale[static_cast<size_t>(((seq.root + semitone) % 12 + 12) % 12)] = true;
        auto held = [&](int note) { return (shown_[static_cast<size_t>(note >> 5)] >> (note & 31)) & 1u; };
        auto sounding = [&](int note) {
          return ((shown_[static_cast<size_t>(4 + (note >> 5))] >> (note & 31)) & 1u) ||
                 std::find(chosen_.begin(), chosen_.end(), note) != chosen_.end();
        };
        auto black = [](int note) {
          int pitch = note % 12;
          return pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
        };
        auto area = getLocalBounds().toFloat();
        int whites = 0;
        for (int note = kLow; note <= kHigh; ++note)
          whites += black(note) ? 0 : 1;
        float key = area.getWidth() / static_cast<float>(whites);
        juce::Colour lit = accent();
        g.setColour(themed(0xff0c0d0f));
        g.fillRoundedRectangle(area, 3.0f);
        // White keys are light and black keys dark in every theme: on a light surface the
        // neutrals run the other way, so the two swap.
        bool dark = surfaceIsDark();
        juce::Colour white_key = themed(dark ? 0xffd9dade : 0xff1b1c20);
        juce::Colour black_key = themed(dark ? 0xff1b1c20 : 0xffd9dade);
        std::array<float, 128> left = {};
        int index = 0;
        for (int note = kLow; note <= kHigh; ++note) {
          if (black(note))
            continue;
          float x = area.getX() + index * key;
          left[static_cast<size_t>(note)] = x;
          auto body = juce::Rectangle<float>(x + 0.75f, area.getY(), key - 1.5f, area.getHeight() - 1.0f);
          juce::Colour fill = white_key;
          if (held(note))
            fill = lit;
          else if (sounding(note))
            fill = fill.interpolatedWith(lit, 0.6f);
          g.setColour(fill);
          g.fillRoundedRectangle(body, 2.0f);
          if (in_scale[static_cast<size_t>(note % 12)] && !held(note) && !sounding(note)) {
            g.setColour(lit);
            g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre({ body.getCentreX(), body.getBottom() - 6.0f }));
          }
          index++;
        }
        for (int note = kLow; note <= kHigh; ++note) {
          if (!black(note))
            continue;
          float x = left[static_cast<size_t>(note - 1)] + key * 0.69f;
          auto body = juce::Rectangle<float>(x, area.getY(), key * 0.62f, area.getHeight() * 0.6f);
          juce::Colour fill = black_key;
          if (held(note))
            fill = lit;
          else if (sounding(note))
            fill = fill.interpolatedWith(lit, 0.7f);
          g.setColour(fill);
          g.fillRoundedRectangle(body, 1.5f);
          if (in_scale[static_cast<size_t>(note % 12)] && !held(note) && !sounding(note)) {
            g.setColour(lit);
            g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre({ body.getCentreX(), body.getBottom() - 5.0f }));
          }
        }
      }


  // The note sequencer, laid out as the synth page is: a bar along the top (on and off, the
  // mode, where the host is, the patterns and tools), its settings in sections down the left,
  // and a section at the right of rows: the notes of each step on a grid of the scale (or the
  // chords, or the keys held), then velocity, octave, gate, repeat and chance.
  class SequencerPage::Notes : public juce::Component, public juce::SettableTooltipClient {
    public:
      static constexpr int kCell = 17; // a row of the note grid
      static constexpr int kDrawer = 296; // the chord drawer (Chords mode), at the right
      static constexpr int kVoices = 84; // the voice leading under the chords
      static constexpr int kRuler = 30; // the bar numbers over the steps
      enum Row { kGrid, kOctave, kVelocity, kGate, kRepeat, kChance, kNumRows };
      // The rows from the top down.
      static constexpr int kOrder[kNumRows] = { kGrid, kVelocity, kOctave, kGate, kRepeat, kChance };
      // The settings chosen from a list, by where the list opens.
      enum Setting { kRate, kSteps, kDirection, kRoot, kScale, kArpStyle, kGenerateStyle };
      // Everything that is clicked (a tab, a key or a row's tool takes one each, from its first).
      enum Control {
        kNone = -1,
        kPower = 0, kModeTab = 1, kPlayStop = 4, kPatternTab = 5, kResetTool = 9, kDieTool = 10, kMidiTool = 11, kExpandTool = 12,
        kRateKnob = 13, kSwingKnob = 14, kGateKnob = 15, kDirectionPill = 16, kStepsDown = 17, kStepsValue = 18, kStepsUp = 19,
        kTriggerTab = 20, kKeysTab = 22, kRootPill = 25, kScalePill = 26, kScaleDie = 27, kScaleKey = 28, kDetect = 40,
        kGenerateDie = 41, kGeneratePill = 42, kKeepRhythm = 43, kExport = 44, kArpStyleTab = 45, kOctavesTab = 51,
        kPlayTab = 55, kStrumKnob = 58, kHumaniseKnob = 59, kVoicingTab = 60, kColourTab = 63, kAdvanced = 66,
        kRowDie = 67, kRowLength = 73, kRowReset = 79, kArpStylePill = 85, kChordGenerate = 86, kSmoothToggle = 87,
        kTriggerPill = 88, kStopKey = 89, kTransportToggle = 90, kFreshToggle = 91, kSnapToggle = 92, kSettingsFold = 93,
        kNumControls = 94
      };
      enum CardKind { kPlaybackCard, kTriggerCard, kScaleCard, kGenerateCard, kExportCard, kArpeggioCard, kPerformanceCard, kVoicingCard,
                      kArpKeysCard };
      struct Card {
          CardKind kind;
          juce::Rectangle<int> area;
      };
      struct Layout {
          juce::Rectangle<int> top, main;
          std::vector<Card> cards;
          std::array<juce::Rectangle<int>, kNumControls> at = {};
          // The transport readout (each empty where there is no room) and the patterns' label.
          juce::Rectangle<int> position, meter, bpm, from_daw, pattern_label;
      };
      static constexpr const char* kGenerateStyles[] = { "Random", "Rising", "Falling", "Arch", "Pedal", "Leaps" };

      explicit Notes(UiContext& context) : context_(context) { setWantsKeyboardFocus(true); }
      // The advanced roll with these chords' notes picked and the lane on velocity or chance.
      void showPicked(const std::vector<int>& chords, bool chance) {
        lane_chance_ = chance;
        pickChords(chords);
      }
      // The expand tool: the page large, over the whole editor. A right-click on it chooses
      // how large.
      std::function<void()> onExpand;
      std::function<void(juce::Rectangle<int> under)> onSizeMenu;
      // The page lays it out again when its height changes.
      std::function<void()> onLayout;
      bool expanded = false;

      const patch::Sequencer& sequencer() const { return context_.patch().sequencer; }
      bool arpeggio() const { return sequencer().mode == 1; }
      bool chords() const { return sequencer().mode == 2; }
      juce::Colour colour() const { return sequencer().enabled ? accent() : juce::Colour(colours::kDisabled); }

      // ---- where things are ----
      // Advanced (Chords mode): each chord's notes on a piano roll, three octaves from an
      // octave under the root.
      static constexpr int kRollRows = 36, kRollCell = 12, kRollLowest = -12;
      static constexpr int kRollTiles = 40; // the chords' tiles over the roll
      static constexpr int kRollLevels = 70; // and under it, each note's velocity
      bool advancedView() const { return chords() && context_.layout().sequencer_advanced; }
      // (The chords as tiles need only their numeral, name and notes.)
      static constexpr int kChordsHeight = 120;
      static constexpr int kArpHeight = 240; // the keys as chips, then the path
      int gridHeight() const {
        return advancedView() ? kRollTiles + kRollRows * kRollCell + kRollLevels : chords() ? kChordsHeight : arpeggio() ? kArpHeight : kCell * patch::kSequenceRows;
      }
      int rowHeight(int row) const {
        switch (row) {
          case kGrid: return gridHeight();
          case kVelocity: return 56;
          case kChance: return 36;
          default: return 26;
        }
      }
      // The chord drawer (Chords mode): open on the chord chosen, unless it was closed.
      bool drawerShown() const { return chords() && drawer_view_ && drawer_view_->isVisible(); }
      int drawerHeight() const;
      // Docked at the right of the rows when they keep room enough for their steps; else (a
      // narrow window, the large view) it floats over their right end.
      bool drawerDocked() const {
        return drawerShown() && getWidth() - side() - kGap - kDrawer - kGap - kLabels - kRight >= patch::kSequenceSteps * 26;
      }
      // Where the rows' section ends (the drawer, docked, is at the right of it).
      int mainRight() const { return getWidth() - (drawerDocked() ? kDrawer + kGap : 0); }
      // Where the page puts the lanes: under the rows (and under a floating drawer).
      int lanesTop() const {
        return std::max(mainBottom(), drawerShown() && !drawerDocked() ? kTopBar + kGap + drawerHeight() : 0) + kGap;
      }
      // Where the steps start and end, and the rows' names.
      // The settings column, open or folded to a strip (the rows get its room).
      static constexpr int kSideFolded = 26;
      bool settingsFolded() const { return context_.layout().sequencer_settings_folded; }
      int side() const { return settingsFolded() ? kSideFolded : kSide; }
      int left() const { return side() + kGap + kLabels; }
      int right() const { return std::max(left() + patch::kSequenceSteps, mainRight() - kRight); }
      // Under the chords as tiles: each chord's notes, and how they move into the next.
      bool showVoices() const { return chords() && !advancedView(); }
      juce::Rectangle<int> voiceArea() const {
        if (!showVoices())
          return {};
        return { left(), rowArea(kGrid).getBottom() + 12, right() - left(), kVoices };
      }
      int labelX() const { return side() + kGap + 14; }
      juce::Rectangle<int> rowArea(int row) const {
        int y = kTopBar + kGap + kRuler;
        for (int r : kOrder) {
          if (r == row)
            return { left(), y, right() - left(), rowHeight(r) };
          y += rowHeight(r) + (r == kGrid ? 12 : 8);
          if (r == kGrid && showVoices())
            y += kVoices + 12;
        }
        return {};
      }
      int mainBottom() const { return rowArea(kChance).getBottom() + 14; }
      // The sections down the left, by mode, with their heights.
      std::vector<std::pair<CardKind, int>> cardList() const {
        if (settingsFolded())
          return {}; // folded: none shown
        if (arpeggio())
          return { { kPlaybackCard, 156 }, { kArpeggioCard, 222 }, { kArpKeysCard, 104 }, { kGenerateCard, 140 } };
        if (chords())
          return { { kPlaybackCard, 156 }, { kPerformanceCard, sequencer().chord_play == 2 ? 186 : 152 }, { kVoicingCard, 136 },
                   { kScaleCard, 182 } };
        return { { kPlaybackCard, 156 }, { kTriggerCard, 112 }, { kScaleCard, 150 }, { kGenerateCard, 96 }, { kExportCard, 82 } };
      }
      int columnBottom() const {
        int y = kTopBar + kGap;
        for (const auto& card : cardList())
          y += card.second + kGap;
        return y - kGap;
      }
      // As tall as the taller of the settings and the rows (taller with the piano roll).
      int preferredHeight(int) const {
        return std::max({ mainBottom(), columnBottom(), drawerShown() ? kTopBar + kGap + drawerHeight() : 0 });
      }

      Layout layout() const {
        Layout out;
        auto& at = out.at;
        int width = getWidth();
        out.top = { 0, 0, width, kTopBar };
        at[kPower] = { 14, 16, 16, 16 };
        static constexpr int kModeWidths[] = { 92, 104, 70 };
        int x = 40;
        for (int i = 0; i < 3; ++i) {
          at[static_cast<size_t>(kModeTab + i)] = { x, 12, kModeWidths[i], 24 };
          x += kModeWidths[i];
        }
        int tools = width - 12;
        for (int which : { kExpandTool, kMidiTool, kDieTool, kResetTool }) {
          tools -= 24;
          at[static_cast<size_t>(which)] = { tools, 12, 24, 24 };
          tools -= 6;
        }
        int patterns = tools - 12 - 4 * 28;
        for (int i = 0; i < patch::kSequencePatterns; ++i)
          at[static_cast<size_t>(kPatternTab + i)] = { patterns + i * 28, 12, 28, 24 };
        out.pattern_label = { patterns - 62, 12, 56, 24 };
        // Where the host is, centred in the room between (as much of it as fits).
        int from = x + 16, room = out.pattern_label.getX() - 16 - from;
        bool pill = room >= 380, meter = room >= 296;
        int need = pill ? 380 : meter ? 296 : 142;
        if (room >= 142) {
          int cx = from + (room - need) / 2;
          at[kPlayStop] = { cx, 11, 26, 26 };
          out.position = { cx + 36, 10, 104, 28 };
          if (meter) {
            out.meter = { cx + 162, 10, 40, 28 };
            out.bpm = { cx + 210, 10, 86, 28 };
          }
          if (pill)
            out.from_daw = { cx + 306, 14, 74, 20 };
        }

        // The settings.
        auto knob = [](int cx, int cy) { return juce::Rectangle<int>(cx - 28, cy - 22, 56, 74); };
        int y = kTopBar + kGap;
        for (const auto& [kind, height] : cardList()) {
          juce::Rectangle<int> card(0, y, kSide, height);
          out.cards.push_back({ kind, card });
          int cx = card.getX(), cy = card.getY();
          switch (kind) {
            case kPlaybackCard:
              at[kRateKnob] = knob(cx + 54, cy + 56);
              at[kSwingKnob] = knob(cx + 134, cy + 56);
              at[kGateKnob] = knob(cx + 214, cy + 56);
              at[kDirectionPill] = { cx + 14, cy + 118, 150, 24 };
              at[kStepsDown] = { cx + 172, cy + 118, 24, 24 };
              at[kStepsValue] = { cx + 196, cy + 118, 34, 24 };
              at[kStepsUp] = { cx + 230, cy + 118, 24, 24 };
              break;
            case kTriggerCard:
              for (int i = 0; i < 2; ++i)
                at[static_cast<size_t>(kTriggerTab + i)] = { cx + 14 + i * 120, cy + 30, 120, 24 };
              if (arpeggio()) {
                at[kKeysTab] = { cx + 14, cy + 78, 120, 24 };
                at[static_cast<size_t>(kKeysTab + 2)] = { cx + 134, cy + 78, 120, 24 };
              }
              else
                for (int i = 0; i < 3; ++i)
                  at[static_cast<size_t>(kKeysTab + i)] = { cx + 14 + i * 80, cy + 78, 80, 24 };
              break;
            case kScaleCard: {
              at[kScaleDie] = { cx + kSide - 36, cy + 6, 22, 22 };
              at[kRootPill] = { cx + 14, cy + 32, 66, 24 };
              at[kScalePill] = { cx + 86, cy + 32, 168, 24 };
              static constexpr int kWhites[] = { 0, 2, 4, 5, 7, 9, 11 };
              float key = 240.0f / 7.0f;
              for (int i = 0; i < 7; ++i) {
                int x0 = cx + 14 + juce::roundToInt(i * key), x1 = cx + 14 + juce::roundToInt((i + 1) * key);
                at[static_cast<size_t>(kScaleKey + kWhites[i])] = { x0, cy + 64, x1 - x0, 44 };
              }
              static constexpr int kBlacks[] = { 1, 3, 6, 8, 10 }, kAfter[] = { 0, 1, 3, 4, 5 };
              for (int i = 0; i < 5; ++i)
                at[static_cast<size_t>(kScaleKey + kBlacks[i])] = { cx + 14 + juce::roundToInt((kAfter[i] + 1) * key - key * 0.3f), cy + 64,
                                                                    juce::roundToInt(key * 0.6f), 26 };
              at[kDetect] = { cx + 14, cy + 116, 240, 22 };
              if (chords())
                at[kTriggerPill] = { cx + 86, cy + 148, 168, 22 }; // what runs it, and the keys, in one list
              break;
            }
            case kGenerateCard:
              if (arpeggio()) {
                at[kGenerateDie] = { cx + 14, cy + 54, 240, 32 }; // "All rows"
                at[kFreshToggle] = { cx + 14, cy + 102, 240, 18 };
                break;
              }
              at[kGenerateDie] = { cx + 14, cy + 30, 52, 52 };
              {
                at[kGeneratePill] = { cx + 76, cy + 32, 178, 24 };
                at[kKeepRhythm] = { cx + 76, cy + 64, 178, 18 };
              }
              break;
            case kExportCard: at[kExport] = { cx + 14, cy + 30, 240, 40 }; break;
            case kArpeggioCard:
              // The orders as pictures, then the octaves.
              for (int i = 0; i < 6; ++i)
                at[static_cast<size_t>(kArpStyleTab + i)] = { cx + 14 + (i % 3) * 82, cy + 30 + (i / 3) * 64, 76, 58 };
              for (int i = 0; i < 4; ++i)
                at[static_cast<size_t>(kOctavesTab + i)] = { cx + 14 + i * 60, cy + 182, 60, 24 };
              break;
            case kArpKeysCard:
              at[kKeysTab] = { cx + 14, cy + 30, 96, 24 };
              at[static_cast<size_t>(kKeysTab + 2)] = { cx + 110, cy + 30, 96, 24 };
              at[kStopKey] = { cx + 214, cy + 30, 40, 24 };
              at[kTransportToggle] = { cx + 14, cy + 68, 240, 18 };
              break;
            case kPerformanceCard:
              for (int i = 0; i < 3; ++i)
                at[static_cast<size_t>(kPlayTab + i)] = { cx + 14 + i * 80, cy + 30, 80, 24 };
              at[kStrumKnob] = knob(cx + 74, cy + 90);
              at[kHumaniseKnob] = knob(cx + 194, cy + 90);
              if (sequencer().chord_play == 2) {
                at[kArpStylePill] = { cx + 14, cy + 152, 150, 24 };
                for (int i = 0; i < 4; ++i)
                  at[static_cast<size_t>(kOctavesTab + i)] = { cx + 172 + i * 21, cy + 152, 21, 24 };
              }
              break;
            case kVoicingCard:
              for (int i = 0; i < 3; ++i) {
                at[static_cast<size_t>(kVoicingTab + i)] = { cx + 14 + i * 80, cy + 30, 80, 24 };
                at[static_cast<size_t>(kColourTab + i)] = { cx + 14 + i * 80, cy + 78, 80, 24 };
              }
              at[kSmoothToggle] = { cx + 14, cy + 110, 240, 18 };
              break;
          }
          y += height + kGap;
        }

        // The rows, each with its tools by its name.
        out.main = { side() + kGap, kTopBar + kGap, std::max(0, mainRight() - side() - kGap), mainBottom() - kTopBar - kGap };
        // Folds the settings to a strip (at the top of the strip, folded, to open them again).
        at[kSettingsFold] = settingsFolded() ? juce::Rectangle<int>(3, kTopBar + kGap + 8, 20, 20)
                                             : juce::Rectangle<int>(kSide - 34, kTopBar + kGap + 6, 22, 22);
        if (chords()) {
          // (Left of a floating drawer, which covers the rows' right end.)
          int end = drawerShown() && !drawerDocked() ? std::min(right(), width - kDrawer - kGap - 14) : right();
          at[kAdvanced] = { end - 106, out.main.getY() + 5, 106, 20 };
          if (advancedView())
            at[kSnapToggle] = { end - 106 - 160, out.main.getY() + 5, 150, 20 }; // in Generate's place
          else
            at[kChordGenerate] = { end - 106 - 112, out.main.getY() + 4, 100, 22 };
        }
        for (int row = 0; row < kNumRows; ++row) {
          if (row == kGrid && arpeggio())
            continue;
          auto area = rowArea(row);
          bool tall = row == kGrid || row == kVelocity;
          int tx = tall ? labelX() : labelX() + 78;
          int ty = tall ? area.getY() + (row == kGrid ? 40 : 34) : area.getCentreY() - 10;
          at[static_cast<size_t>(kRowDie + row)] = { tx, ty, 20, 20 };
          at[static_cast<size_t>(kRowLength + row)] = { tx + 24, ty + 1, 30, 18 };
          at[static_cast<size_t>(kRowReset + row)] = { tx + 58, ty, 20, 20 };
        }
        return out;
      }
      // What is under a point (the scale's black keys over its white ones).
      int controlAt(juce::Point<int> point, const Layout& lay) const {
        for (int pitch : { 1, 3, 6, 8, 10 })
          if (lay.at[static_cast<size_t>(kScaleKey + pitch)].contains(point))
            return kScaleKey + pitch;
        for (int i = 0; i < kNumControls; ++i)
          if (lay.at[static_cast<size_t>(i)].contains(point))
            return i;
        return kNone;
      }
      // ---- the sections that scroll ----
      // The bar along the top stays; under it the settings (left), the rows and lanes
      // (centre) and the chord drawer (right) each scroll on their own. Everything is laid out
      // as if nothing had scrolled; a section is drawn, and the mouse read, by its scroll.
      enum Region { kTopRegion, kLeftRegion, kMainRegion };
      juce::Rectangle<int> leftRegion() const { return { 0, kTopBar + kGap, side(), std::max(0, getHeight() - kTopBar - kGap) }; }
      juce::Rectangle<int> mainRegion() const {
        return { side() + kGap, kTopBar + kGap, std::max(0, mainRight() - side() - kGap), std::max(0, getHeight() - kTopBar - kGap) };
      }
      juce::Rectangle<int> drawerRegion() const { return { getWidth() - kDrawer, kTopBar + kGap, kDrawer, std::max(0, getHeight() - kTopBar - kGap) }; }
      int regionAt(juce::Point<float> at) const {
        if (at.y < static_cast<float>(kTopBar + kGap))
          return kTopRegion;
        return at.x < static_cast<float>(side() + kGap) ? kLeftRegion : kMainRegion;
      }
      float scrollOf(int region) const { return region == kLeftRegion ? left_scroll_ : region == kMainRegion ? main_scroll_ : 0.0f; }
      float mainScroll() const { return main_scroll_; }
      // How far each can scroll: as far as its content goes below the page.
      float leftMost() const { return static_cast<float>(std::max(0, columnBottom() + 4 - getHeight())); }
      float mainMost() const { return static_cast<float>(std::max(0, lanesTop() + lanes_height + 4 - getHeight())); }
      void scrollBy(int region, float pixels) {
        float& scroll = region == kLeftRegion ? left_scroll_ : main_scroll_;
        float most = region == kLeftRegion ? leftMost() : mainMost();
        float now = juce::jlimit(0.0f, most, scroll + pixels);
        if (region == kTopRegion || now == scroll)
          return;
        scroll = now;
        repaint();
        if (region == kMainRegion && onScroll)
          onScroll();
      }
      // The content moved (a mode, a lane): no scroll past its end.
      void clampScroll() {
        float left = juce::jlimit(0.0f, leftMost(), left_scroll_), main = juce::jlimit(0.0f, mainMost(), main_scroll_);
        if (left != left_scroll_ || main != main_scroll_) {
          left_scroll_ = left;
          main_scroll_ = main;
          repaint();
          if (onScroll)
            onScroll();
        }
      }
      // A rectangle laid out (as if not scrolled) where it is on the page now.
      juce::Rectangle<int> onScreen(juce::Rectangle<int> area) const {
        int region = regionAt(area.getCentre().toFloat());
        return area.translated(0, -juce::roundToInt(scrollOf(region)));
      }
      // The mouse, as if nothing had scrolled.
      juce::MouseEvent inSection(const juce::MouseEvent& e, int region) const {
        juce::Point<float> by(0.0f, scrollOf(region));
        return juce::MouseEvent(e.source, e.position + by, e.mods, e.pressure, e.orientation, e.rotation, e.tiltX, e.tiltY, e.eventComponent,
                                e.originalComponent, e.eventTime, e.mouseDownPosition + by, e.mouseDownTime, e.getNumberOfClicks(),
                                e.mouseWasDraggedSinceMouseDown());
      }
      void mouseMove(const juce::MouseEvent& event) override { moveIn(inSection(event, regionAt(event.position))); }
      void mouseDown(const juce::MouseEvent& event) override {
        drag_region_ = regionAt(event.position);
        downIn(inSection(event, drag_region_));
      }
      void mouseDrag(const juce::MouseEvent& event) override { dragIn(inSection(event, drag_region_)); }
      void mouseUp(const juce::MouseEvent& event) override { upIn(inSection(event, drag_region_)); }
      // The advanced roll: a double-click on a note takes it out.
      void mouseDoubleClick(const juce::MouseEvent& raw) override {
        if (settingsFolded() && regionAt(raw.position) == kLeftRegion) {
          press(kSettingsFold); // the folded strip: open again
          return;
        }
        juce::MouseEvent event = inSection(raw, regionAt(raw.position));
        if (event.mods.isPopupMenu() || !advancedView())
          return;
        patch::NoteRef ref = rollNoteUnder(event.position);
        if (ref.chord < 0)
          return;
        changeRoll([ref](patch::Sequencer& seq) { patch::deleteNotes(seq, { ref }); });
        selection_ = patch::validNotes(sequencer(), selection_);
        repaint();
      }
      // The advanced roll's keys, for the notes picked (the chosen chord's when none are).
      bool keyPressed(const juce::KeyPress& key) override {
        if (!advancedView() || !isShowing())
          return false;
        auto mods = key.getModifiers();
        int code = key.getKeyCode();
        bool command = mods.isCommandDown();
        const patch::Sequencer& seq = sequencer();
        patch::NoteSelection picked = patch::validNotes(seq, selection_);
        selection_ = picked;
        if (code == juce::KeyPress::escapeKey) {
          if (picked.empty())
            return false; // nothing picked: Escape goes on to close what is open
          selection_.clear();
          repaint();
          return true;
        }
        if (command && code == 'A') {
          selection_ = patch::allChordNotes(seq);
          repaint();
          return true;
        }
        if (command && (code == 'C' || code == 'X')) {
          patch::NoteSelection notes = toolNotes();
          if (notes.empty())
            return true;
          clipboard_ = patch::copyNotes(seq, notes);
          if (code == 'X') {
            changeRoll([notes](patch::Sequencer& next) { patch::deleteNotes(next, notes); });
            selection_.clear();
          }
          return true;
        }
        if (command && code == 'V') {
          int target = patch::chordSpan(seq, selected_chord_) > 0 ? selected_chord_ : (patch::chordStarts(seq).empty() ? -1 : patch::chordStarts(seq).front());
          if (target < 0 || clipboard_.empty())
            return true;
          patch::NoteSelection pasted;
          patch::ChordClipboard clip = clipboard_;
          changeRoll([&pasted, clip, target](patch::Sequencer& next) { pasted = patch::pasteNotes(next, clip, target); });
          selection_ = pasted;
          repaint();
          return true;
        }
        if (command && code == 'D') {
          std::vector<int> chords = toolChords(), placed;
          changeRoll([&placed, chords](patch::Sequencer& next) { placed = patch::duplicateChords(next, chords); });
          if (!placed.empty())
            pickChords(placed);
          return true;
        }
        if (command && (code == 'E' || code == 'J' || code == 'L')) {
          std::vector<int> chords = toolChords();
          changeRoll([chords, code](patch::Sequencer& next) {
            if (code == 'E') {
              for (auto it = chords.rbegin(); it != chords.rend(); ++it)
                patch::splitChord(next, *it);
            }
            else if (code == 'J')
              patch::joinChords(next, chords);
            else
              patch::legatoChords(next, chords);
          });
          selection_ = patch::validNotes(sequencer(), selection_);
          repaint();
          return true;
        }
        if (command)
          return false; // the rest (undo, redo) is the editor's
        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
          if (picked.empty())
            return false;
          changeRoll([picked](patch::Sequencer& next) { patch::deleteNotes(next, picked); });
          selection_.clear();
          repaint();
          return true;
        }
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) {
          if (picked.empty())
            return false;
          int direction = code == juce::KeyPress::upKey ? 1 : -1;
          patch::Transpose how = mods.isShiftDown() ? patch::Transpose::kOctave
                                 : mods.isAltDown() ? patch::Transpose::kSemitone
                                                    : patch::Transpose::kScaleStep;
          patch::NoteSelection moved;
          changeRoll([&moved, picked, how, direction](patch::Sequencer& next) {
            if (!patch::transposeNotes(next, picked, how, direction, moved))
              moved = picked; // at the roll's edge: nothing moved
          });
          selection_ = moved;
          repaint();
          return true;
        }
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) {
          if (picked.empty())
            return false;
          float delta = (code == juce::KeyPress::rightKey ? 1.0f : -1.0f) * (mods.isAltDown() ? 0.25f : 1.0f);
          bool resize = mods.isShiftDown();
          changeRoll([picked, delta, resize](patch::Sequencer& next) {
            if (resize)
              patch::resizeNotes(next, picked, delta);
            else
              patch::moveNoteStarts(next, picked, delta);
          });
          repaint();
          return true;
        }
        if (code == 'I' || code == 'i') {
          std::vector<int> chords = toolChords();
          if (chords.empty())
            return false;
          int direction = mods.isShiftDown() ? -1 : 1;
          changeRoll([chords, direction](patch::Sequencer& next) { patch::invertChords(next, chords, direction); });
          pickChords(chords);
          return true;
        }
        return false;
      }
      void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override {
        scrollBy(regionAt(event.position), -wheel.deltaY * 260.0f);
        moveIn(inSection(event, regionAt(event.position)));
      }
      // The page: the lanes' height (they scroll with the rows), and when the rows scrolled.
      int lanes_height = 0;
      // Where the drawer goes: a layer the page keeps over the lanes, laid out as this is.
      std::function<juce::Component*()> drawerHost;
      std::function<void()> onScroll;
      juce::Rectangle<int> setting(int which) const {
        Layout lay = layout();
        switch (which) {
          case kRate: return lay.at[kRateKnob];
          case kSteps: return lay.at[kStepsValue].isEmpty() ? lay.at[static_cast<size_t>(kRowLength + kGrid)] : lay.at[kStepsValue];
          case kDirection: return lay.at[kDirectionPill];
          case kRoot: return lay.at[kRootPill];
          case kScale: return lay.at[kScalePill];
          case kArpStyle: return lay.at[kArpStylePill];
          default: return lay.at[kGeneratePill];
        }
      }
      juce::Rectangle<int> resetButton() const { return layout().at[kResetTool]; }
      juce::Rectangle<int> patternButton(int index) const { return layout().at[static_cast<size_t>(kPatternTab + index)]; }
      // The piano roll's row for a y, in semitones from the root; and a row's top.
      // The foot of the roll (the notes' velocities are under it).
      int rollBottom() const { return rowArea(kGrid).getBottom() - kRollLevels; }
      int rollNoteAt(float y) const {
        return kRollLowest + juce::jlimit(0, kRollRows - 1, static_cast<int>((static_cast<float>(rollBottom()) - y) / kRollCell));
      }
      // Each note's velocity, under the roll: a stem and a head for each note of a chord.
      juce::Rectangle<int> levelArea() const {
        if (!advancedView())
          return {};
        return { left(), rollBottom() + 14, right() - left(), kRollLevels - 14 };
      }
      // The note of chord `start` (lowest first) whose stem is nearest x, of `count`.
      int levelNoteAt(int start, int count, float x) const {
        int end = start + 1;
        for (const ChordSpan& span : chordSpans())
          if (span.start == start)
            end = span.end;
        float from = left() + start * stepWidth() + 2.0f, to = left() + end * stepWidth() - 2.0f;
        return juce::jlimit(0, std::max(0, count - 1), static_cast<int>((x - from) / std::max(1.0f, (to - from) / std::max(1, count))));
      }
      // The chords' tiles over the roll; whether a point is on them.
      bool onRollTiles(juce::Point<float> at) const {
        auto grid = rowArea(kGrid);
        return advancedView() && at.y >= grid.getY() && at.y < grid.getY() + kRollTiles - 4;
      }
      // Snap to the scale: the note of the scale nearest `note` (semitones from the root).
      int snapped(int note) const {
        const patch::Sequencer& seq = sequencer();
        if (!context_.layout().sequencer_snap || patch::sequenceChromatic(seq))
          return note;
        const std::vector<int>& notes = patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones;
        int best = note, distance = 99;
        for (int octave = -3; octave <= 3; ++octave)
          for (int semitone : notes) {
            int candidate = semitone + 12 * octave;
            if (std::abs(candidate - note) < distance) {
              distance = std::abs(candidate - note);
              best = candidate;
            }
          }
        return juce::jlimit(kRollLowest, kRollLowest + kRollRows - 1, best);
      }
      bool inScale(int note) const {
        const patch::Sequencer& seq = sequencer();
        if (patch::sequenceChromatic(seq))
          return true;
        int pitch = ((note % 12) + 12) % 12;
        for (int semitone : patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones)
          if (semitone % 12 == pitch)
            return true;
        return false;
      }
      float rollY(int note) const { return static_cast<float>(rollBottom() - (note - kRollLowest + 1) * kRollCell); }
      // A note's bar in the roll: from where it starts in its chord, for as long as it lasts.
      juce::Rectangle<float> noteBar(int start, int span, const patch::ChordNote& note) const {
        float width = stepWidth();
        float length = note.length > 0.0f ? note.length : static_cast<float>(span) - note.start;
        return { left() + (static_cast<float>(start) + note.start) * width + 1.0f, rollY(note.note) + 1.0f,
                 std::max(5.0f, length * width - 2.0f), kRollCell - 3.0f };
      }
      // The note in the roll under a point: on its row inside its chord (chord -1: none).
      patch::NoteRef rollNoteUnder(juce::Point<float> at) const {
        if (!advancedView() || onRollTiles(at) || levelArea().toFloat().contains(at) || !rowArea(kGrid).toFloat().contains(at))
          return {};
        int chord = chordAt(at.x);
        if (chord < 0)
          return {};
        int note = rollNoteAt(at.y);
        int span = patch::chordSpan(sequencer(), chord);
        for (const patch::ChordNote& n : patch::chordNoteList(sequencer(), chord))
          if (n.note == note) {
            auto bar = noteBar(chord, span, n);
            if (at.x >= bar.getX() - 3.0f && at.x <= bar.getRight() + 3.0f)
              return { chord, note };
          }
        return {};
      }
      // Whether a point is on the end of a note's bar (dragged for its length).
      bool onNoteEnd(juce::Point<float> at, patch::NoteRef ref) const {
        if (ref.chord < 0)
          return false;
        int span = patch::chordSpan(sequencer(), ref.chord);
        for (const patch::ChordNote& n : patch::chordNoteList(sequencer(), ref.chord))
          if (n.note == ref.note) {
            auto bar = noteBar(ref.chord, span, n);
            return at.x >= bar.getRight() - 6.0f && at.x <= bar.getRight() + 3.0f;
          }
        return false;
      }
      bool isPicked(patch::NoteRef ref) const { return std::find(selection_.begin(), selection_.end(), ref) != selection_.end(); }
      // The chords the tools act on: those with notes picked, else the chosen one.
      std::vector<int> toolChords() const {
        std::vector<int> chosen = patch::chordsOf(patch::validNotes(sequencer(), selection_));
        if (chosen.empty() && patch::chordSpan(sequencer(), selected_chord_) > 0)
          chosen.push_back(selected_chord_);
        return chosen;
      }
      // The notes the tools act on: those picked, else the chosen chord's.
      patch::NoteSelection toolNotes() const {
        patch::NoteSelection picked = patch::validNotes(sequencer(), selection_);
        if (picked.empty())
          for (int chord : toolChords())
            for (const patch::ChordNote& n : patch::chordNoteList(sequencer(), chord))
              if (n.note >= kRollLowest && n.note < kRollLowest + kRollRows)
                picked.push_back({ chord, n.note });
        return picked;
      }
      // Every note of these chords picked (after a tool reshaped them).
      void pickChords(const std::vector<int>& chords) {
        patch::NoteSelection picked;
        for (int chord : chords)
          for (const patch::ChordNote& n : patch::chordNoteList(sequencer(), chord))
            if (n.note >= kRollLowest && n.note < kRollLowest + kRollRows)
              picked.push_back({ chord, n.note });
        selection_ = picked;
        if (!chords.empty())
          selected_chord_ = chords.front();
        repaint();
      }
      // The words over the lane under the roll: velocity or chance.
      juce::Rectangle<int> laneTab(bool chance) const {
        auto levels = levelArea();
        return { labelX() + (chance ? 74 : 0), levels.getY() + 1, chance ? 62 : 70, 16 };
      }
      float stepWidth() const { return static_cast<float>(right() - left()) / patch::kSequenceSteps; }
      int stepAt(float x) const {
        return juce::jlimit(0, patch::kSequenceSteps - 1, static_cast<int>((x - left()) / stepWidth()));
      }
      // The host's tempo and time signature, as the sequencer follows them now.
      juce::String bpmText() const {
        double bpm = context_.host().bpm();
        return juce::String(bpm, std::abs(bpm - std::round(bpm)) < 0.005 ? 0 : 2);
      }
      juce::String meterText() const {
        return juce::String(context_.host().meterNumerator()) + "/" + juce::String(context_.host().meterDenominator());
      }
      // Where the host is (bar, beat, sixteenth) while it plays; else where the sequencer is.
      juce::String positionText() const {
        double bar = std::max(0.25, static_cast<double>(context_.host().engine().beatsPerBar()));
        double beats = 0.0;
        if (context_.host().transportPlaying())
          beats = std::max(0.0, context_.host().songPosition() * context_.host().bpm() / 60.0);
        else if (context_.host().sequencerStep() >= 0)
          beats = context_.host().sequencerStep() * graph::sequenceRateBeats(static_cast<float>(sequencer().rate), static_cast<float>(bar));
        int bars = static_cast<int>(std::floor(beats / bar));
        double within = beats - bars * bar;
        int beat = static_cast<int>(std::floor(within));
        int sixteenth = static_cast<int>(std::floor((within - beat) * 4.0));
        return juce::String(bars + 1) + " . " + juce::String(beat + 1) + " . " + juce::String(sixteenth + 1);
      }
      // The right edge of a note on the grid: where its length is dragged from.
      juce::Rectangle<float> noteBox(int step, int note) const {
        const patch::Sequencer& seq = sequencer();
        auto grid = rowArea(kGrid);
        float width = stepWidth();
        float x = left() + step * width;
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
        return { left() + span.start * width + 3.0f, grid.getY() + 4.0f, (span.end - span.start) * width - 6.0f, grid.getHeight() - 8.0f };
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
        if (hover_row_ == kGrid && hover_step_ >= 0 && chordAt(left() + (hover_step_ + 0.5f) * width) < 0) {
          auto cell = juce::Rectangle<float>(left() + hover_step_ * width + 3.0f, grid.getY() + 4.0f, width - 6.0f, grid.getHeight() - 8.0f);
          g.setColour(ink.withAlpha(0.08f));
          g.fillRoundedRectangle(cell, 5.0f);
          g.setColour(ink.withAlpha(0.7f));
          auto plus = cell.withSizeKeepingCentre(12.0f, 12.0f);
          g.fillRect(plus.withSizeKeepingCentre(12.0f, 1.4f));
          g.fillRect(plus.withSizeKeepingCentre(1.4f, 12.0f));
        }
        int playing = context_.host().sequencerStep();
        for (const ChordSpan& span : chordSpans()) {
          const patch::SequenceChord& chord = chords[static_cast<size_t>(span.start)];
          auto box = chordBox(span);
          bool selected = drawerShown() && selected_chord_ == span.start;
          bool hovered = hover_chord_ == span.start;
          bool live = span.start < seq.current().length;
          float alpha = live ? 1.0f : 0.45f;
          // A card in the accent, deeper at its foot; the chosen one lighter, and outlined.
          juce::Colour top = ink.withMultipliedBrightness(selected ? 0.66f : hovered ? 0.58f : 0.52f);
          juce::Colour foot = ink.withMultipliedBrightness(selected ? 0.52f : 0.42f);
          g.setGradientFill(juce::ColourGradient(top.withMultipliedAlpha(alpha), box.getX(), box.getY(), foot.withMultipliedAlpha(alpha), box.getX(),
                                                 box.getBottom(), false));
          g.fillRoundedRectangle(box, 7.0f);
          if (selected) {
            g.setColour(ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.7f));
            g.drawRoundedRectangle(box.reduced(1.0f), 7.0f, 2.0f);
          }
          // Its place in the scale, large; its name; the notes it is played with.
          auto text = box.reduced(12.0f, 8.0f).withTrimmedRight(8.0f);
          float big = juce::jlimit(14.0f, 26.0f, std::min(box.getHeight() * 0.24f, box.getWidth() * 0.3f));
          g.setColour(colours::kBrightText.withAlpha(alpha));
          g.setFont(fonts::light(big));
          g.drawFittedText(juce::String::fromUTF8(patch::placedChordNumeral(seq, chord).c_str()),
                           text.removeFromTop(big * 1.35f).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
          g.setColour(ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.6f).withAlpha(alpha));
          g.setFont(fonts::light(juce::jlimit(11.0f, 15.0f, big * 0.6f)));
          g.drawFittedText(juce::String(patch::placedChordName(seq, chord)), text.removeFromTop(20.0f).toNearestInt(),
                           juce::Justification::centredLeft, 1, 0.6f);
          const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(span.start)];
          juce::String names;
          std::set<int> named; // each note once (the root under it is the same note)
          for (int i = 0; i < voicing.count; ++i) {
            int note = root + voicing.notes[static_cast<size_t>(i)];
            if (!named.insert(((note % 12) + 12) % 12).second)
              continue;
            names << (names.isEmpty() ? "" : " ") << juce::String(patch::sequenceNoteName(note));
          }
          g.setColour(ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.35f).withAlpha(0.9f * alpha));
          g.setFont(fonts::label(10.0f));
          g.drawFittedText(names, text.removeFromTop(16.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.5f);
          // Its inversion, or notes placed by hand, when they are its own.
          juce::String own;
          if (chord.note_count > 0)
            own = "notes placed";
          else if (chord.inversion >= 0)
            own << (chord.inversion == 0 ? "root" : juce::String(chord.inversion) + (chord.inversion == 1 ? "st" : chord.inversion == 2 ? "nd" : "rd") + " inv");
          if (own.isNotEmpty()) {
            g.setColour(colours::kBrightText.withAlpha(0.5f * alpha));
            g.setFont(fonts::label(9.5f));
            g.drawFittedText(own, text.removeFromTop(14.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.5f);
          }
          // The edge it is lengthened by.
          g.setColour(juce::Colours::white.withAlpha((hover_edge_ == span.start ? 0.7f : 0.32f) * alpha));
          g.fillRoundedRectangle(box.getRight() - 9.0f, box.getCentreY() - 19.0f, 4.0f, 38.0f, 2.0f);
          // Playing: a bar along its foot.
          if (playing >= span.start && playing < span.end) {
            g.setColour(colours::kBrightText);
            g.fillRoundedRectangle(box.getX() + 12.0f, box.getBottom() - 11.0f, 40.0f, 4.0f, 2.0f);
          }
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

      // Under the tiles: each chord's notes, and threads from each to the nearest note of the
      // next, so a smooth or a jumpy progression is seen before it is heard.
      void paintVoices(juce::Graphics& g, juce::Colour ink) {
        auto area = voiceArea().toFloat();
        if (area.isEmpty())
          return;
        const patch::Sequencer& seq = sequencer();
        int lx = labelX();
        g.setColour(colours::kText);
        g.setFont(fonts::label(10.5f));
        g.drawText("VOICE LEADING", juce::Rectangle<int>(lx, static_cast<int>(area.getY()) + 2, 120, 14), juce::Justification::centredLeft);
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(10.0f));
        g.drawFittedText(seq.smooth ? "each chord moves as little as it can" : "each chord in root position",
                         juce::Rectangle<int>(lx, static_cast<int>(area.getY()) + 18, kLabels - 30, 28), juce::Justification::topLeft, 2, 0.9f);
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(area, 4.0f);
        std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
        patch::sequenceChordVoicings(seq, voiced);
        auto spans = chordSpans();
        if (spans.empty())
          return;
        int low = 1000, high = -1000;
        for (const ChordSpan& span : spans) {
          const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(span.start)];
          for (int i = 0; i < voicing.count; ++i) {
            low = std::min(low, voicing.notes[static_cast<size_t>(i)]);
            high = std::max(high, voicing.notes[static_cast<size_t>(i)]);
          }
        }
        if (high < low)
          return;
        if (high - low < 12) {
          int middle = (low + high) / 2;
          low = middle - 6;
          high = middle + 6;
        }
        auto yOf = [&](int note) {
          return area.getBottom() - 9.0f - static_cast<float>(note - low) / static_cast<float>(high - low) * (area.getHeight() - 18.0f);
        };
        float width = stepWidth();
        // The threads, from each note to the nearest of the next chord.
        for (size_t k = 0; k + 1 < spans.size(); ++k) {
          const patch::ChordVoicing& from = voiced[static_cast<size_t>(spans[k].start)];
          const patch::ChordVoicing& to = voiced[static_cast<size_t>(spans[k + 1].start)];
          if (to.count == 0)
            continue;
          float xa = left() + spans[k].end * width - 6.0f, xb = left() + spans[k + 1].start * width + 6.0f;
          for (int i = 0; i < from.count; ++i) {
            int note = from.notes[static_cast<size_t>(i)], nearest = to.notes[0];
            for (int j = 1; j < to.count; ++j)
              if (std::abs(to.notes[static_cast<size_t>(j)] - note) < std::abs(nearest - note))
                nearest = to.notes[static_cast<size_t>(j)];
            juce::Path thread;
            thread.startNewSubPath(xa, yOf(note));
            thread.cubicTo(xa + 14.0f, yOf(note), xb - 14.0f, yOf(nearest), xb, yOf(nearest));
            g.setColour(ink.withAlpha(0.45f));
            g.strokePath(thread, juce::PathStrokeType(1.5f));
          }
        }
        // Each chord's notes, across its steps (the chosen chord lighter).
        for (const ChordSpan& span : spans) {
          const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(span.start)];
          bool chosen = drawerShown() && span.start == selected_chord_;
          float alpha = span.start < seq.current().length ? 1.0f : 0.45f;
          float x0 = left() + span.start * width + 6.0f, x1 = left() + span.end * width - 6.0f;
          g.setColour((chosen ? ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.7f) : ink.withAlpha(0.85f)).withMultipliedAlpha(alpha));
          for (int i = 0; i < voicing.count; ++i)
            g.fillRoundedRectangle(x0, yOf(voicing.notes[static_cast<size_t>(i)]) - 3.0f, std::max(4.0f, x1 - x0), 6.0f, 3.0f);
        }
      }

      // Advanced: every chord's notes on a piano roll, to be moved, added and taken away.
      void paintChordRoll(juce::Graphics& g, juce::Colour ink) {
        const patch::Sequencer& seq = sequencer();
        // Another pattern shown: what was picked was in the last one.
        if (seq.pattern != picked_pattern_) {
          if (picked_pattern_ >= 0)
            selection_.clear();
          picked_pattern_ = seq.pattern;
        }
        selection_ = patch::validNotes(seq, selection_);
        const auto& chords = seq.current().chords;
        std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
        patch::sequenceChordVoicings(seq, voiced);
        auto grid = rowArea(kGrid).toFloat();
        auto roll = grid.withTrimmedTop(static_cast<float>(kRollTiles)).withTrimmedBottom(static_cast<float>(kRollLevels));
        // The notes' velocities, under the roll.
        auto levels = levelArea().toFloat();
        // Velocity or chance: the words to choose which the lane shows, the chosen one lit.
        for (bool chance : { false, true }) {
          bool on = lane_chance_ == chance;
          auto tab = laneTab(chance);
          g.setColour(on ? accent() : juce::Colour(colours::kDimText));
          g.setFont(fonts::label(10.5f));
          g.drawText(chance ? "CHANCE" : "VELOCITY", tab, juce::Justification::centredLeft);
          if (on)
            g.fillRect(tab.getX(), tab.getBottom(), static_cast<int>(juce::GlyphArrangement::getStringWidth(fonts::label(10.5f), chance ? "CHANCE" : "VELOCITY")), 1);
        }
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(10.0f));
        g.drawFittedText(lane_chance_ ? "how likely each note is to play" : "each note's share of the step's velocity",
                         juce::Rectangle<int>(labelX(), static_cast<int>(levels.getY()) + 20, kLabels - 30, 28), juce::Justification::topLeft, 2, 0.9f);
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(levels, 4.0f);
        float width = stepWidth();
        // Notes named as the chords are (with flats), and their octave.
        auto rollName = [](int midi) { return juce::String(patch::sequenceNoteName(midi)) + juce::String(midi / 12 - 2); };
        auto black = [](int pitch) { return pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10; };
        // The rows: the scale's lighter (notes off it can be placed, but stand out), black keys
        // darker, a line under each C; a key at the left of each with its name.
        for (int note = kRollLowest; note < kRollLowest + kRollRows; ++note) {
          int midi = seq.root + note;
          int pitch = ((midi % 12) + 12) % 12;
          float y = rollY(note);
          juce::Colour row = colours::kDisplay;
          if (!inScale(note))
            row = row.darker(0.35f);
          if (black(pitch))
            row = row.darker(0.12f);
          g.setColour(row);
          g.fillRect(roll.getX(), y, roll.getWidth(), kRollCell - 1.0f);
          if (pitch == 0) {
            g.setColour(themed(0xff3d4046));
            g.fillRect(roll.getX(), y + kRollCell - 1.0f, roll.getWidth(), 1.0f);
          }
          bool pointed = hover_row_ == kGrid && hover_roll_note_ == note;
          auto key = juce::Rectangle<float>(left() - 44.0f, y, 38.0f, kRollCell - 1.0f);
          g.setColour(black(pitch) ? themed(0xff2a2c31) : themed(0xffd9dade));
          g.fillRoundedRectangle(key, 2.0f);
          if (pointed) {
            g.setColour(ink);
            g.drawRoundedRectangle(key.reduced(0.5f), 2.0f, 1.0f);
          }
          if (!black(pitch) || pointed) {
            g.setColour(black(pitch) ? themed(0xffc8c9cc) : themed(0xff1b1c1e));
            g.setFont(fonts::label(8.5f));
            g.drawText(juce::String(patch::sequenceNoteName(midi)) + (pitch == 0 ? juce::String(midi / 12 - 2) : juce::String()), key,
                       juce::Justification::centred);
          }
        }
        for (int i = 1; i < patch::kSequenceSteps; ++i) {
          g.setColour(themed(i % stepsPerBar(context_, seq.rate) == 0 ? 0xff3d4046 : 0xff2a2c31));
          g.fillRect(left() + i * width, roll.getY(), 1.0f, roll.getHeight());
        }
        // Each chord: its tile over the roll (the chosen one lighter; edited when its notes
        // were placed by hand), and its notes as bars across its steps, each named.
        juce::String key_name = juce::String(patch::sequenceNoteName(seq.root)) + " " +
                                juce::String(patch::sequenceScales()[static_cast<size_t>(seq.scale)].name).toLowerCase();
        for (const ChordSpan& span : chordSpans()) {
          const patch::SequenceChord& chord = chords[static_cast<size_t>(span.start)];
          bool chosen = selected_chord_ == span.start;
          bool live = span.start < seq.current().length;
          float alpha = live ? 1.0f : 0.45f;
          auto tile = juce::Rectangle<float>(left() + span.start * width + 2.0f, grid.getY(), (span.end - span.start) * width - 4.0f, 34.0f);
          g.setColour(ink.withMultipliedBrightness(chosen ? 0.68f : hover_chord_ == span.start ? 0.58f : 0.5f).withMultipliedAlpha(alpha));
          g.fillRoundedRectangle(tile, 5.0f);
          auto words = tile.reduced(10.0f, 0.0f);
          juce::String numeral = juce::String::fromUTF8(patch::placedChordNumeral(seq, chord).c_str());
          g.setColour(colours::kBrightText.withAlpha(alpha));
          g.setFont(fonts::light(14.0f));
          float numeral_width = juce::GlyphArrangement::getStringWidth(fonts::light(14.0f), numeral);
          g.drawText(numeral, words, juce::Justification::centredLeft);
          g.setColour(ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.7f).withAlpha(alpha));
          g.setFont(fonts::light(12.0f));
          juce::String rhythm = chord.rhythm > 0 && chord.rhythm < static_cast<int>(patch::sequenceRhythms().size())
                                    ? juce::String::fromUTF8("  \xc2\xb7  ") + patch::sequenceRhythms()[static_cast<size_t>(chord.rhythm)].name
                                    : juce::String();
          g.drawFittedText(juce::String(patch::placedChordName(seq, chord)) + (chord.note_count > 0 ? juce::String::fromUTF8("  \xe2\x80\xa2 edited") : juce::String()) + rhythm,
                           words.withTrimmedLeft(numeral_width + 10.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
          auto column = juce::Rectangle<float>(tile.getX(), roll.getY(), tile.getWidth(), roll.getHeight());
          if (hover_chord_ == span.start) {
            g.setColour(ink.withAlpha(0.05f));
            g.fillRect(column);
          }
          const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(span.start)];
          std::vector<patch::ChordNote> notes = patch::chordNoteList(seq, span.start);
          int chord_span = span.end - span.start;
          // Its notes as bars: each from where it starts, for as long as it lasts; those picked
          // bright and outlined; one less likely to play, fainter.
          for (const patch::ChordNote& n : notes) {
            if (n.note < kRollLowest || n.note >= kRollLowest + kRollRows)
              continue;
            bool picked = isPicked({ span.start, n.note });
            auto bar = noteBar(span.start, chord_span, n);
            juce::Colour fill = picked ? ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.55f)
                                : chosen ? ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.3f)
                                         : ink;
            g.setColour(fill.withMultipliedAlpha(alpha * (0.35f + 0.65f * n.chance)));
            g.fillRoundedRectangle(bar, 3.0f);
            if (picked) {
              g.setColour(colours::kBrightText);
              g.drawRoundedRectangle(bar.reduced(0.5f), 3.0f, 1.2f);
            }
            if (bar.getWidth() > 26.0f) {
              g.setColour(juce::Colours::black.withAlpha(0.7f));
              g.setFont(fonts::label(8.5f));
              g.drawText(rollName(seq.root + n.note) + (n.chance < 0.995f ? "  " + juce::String(juce::roundToInt(n.chance * 100.0f)) + "%" : juce::String()),
                         bar.withTrimmedLeft(5.0f), juce::Justification::centredLeft);
            }
          }
          // Its notes' velocities (or chances): a stem and a head each, lowest note first.
          if (!notes.empty()) {
            float each = column.getWidth() / static_cast<float>(notes.size());
            for (size_t i = 0; i < notes.size(); ++i) {
              float value = lane_chance_ ? notes[i].chance : notes[i].level;
              float cx = column.getX() + (static_cast<float>(i) + 0.5f) * each;
              float top = levels.getBottom() - 5.0f - value * (levels.getHeight() - 14.0f);
              bool picked = isPicked({ span.start, notes[i].note });
              juce::Colour head = (picked ? juce::Colour(colours::kBrightText)
                                   : chosen ? ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.75f)
                                            : ink).withMultipliedAlpha(alpha);
              g.setColour(head.withMultipliedAlpha(0.55f));
              g.fillRect(cx - 1.0f, top, 2.0f, levels.getBottom() - 3.0f - top);
              bool over = hover_level_chord_ == span.start && hover_level_note_ == static_cast<int>(i);
              g.setColour(head.withMultipliedAlpha(over ? 0.35f : 0.18f));
              g.fillEllipse(juce::Rectangle<float>(15.0f, 15.0f).withCentre({ cx, top }));
              g.setColour(head);
              g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre({ cx, top }));
            }
          }
          (void)voicing;
          // Under the mouse: the row in this chord, with the note it is.
          if (hover_chord_ == span.start && hover_roll_note_ != std::numeric_limits<int>::min() && mode_ != kNoteDrag && mode_ != kMarquee) {
            auto cell = juce::Rectangle<float>(column.getX() + 1.0f, rollY(hover_roll_note_) + 1.0f, column.getWidth() - 2.0f, kRollCell - 3.0f);
            g.setColour(colours::kBrightText.withAlpha(0.5f));
            g.drawRoundedRectangle(cell, 3.0f, 1.0f);
          }
        }
        // The box being drawn round notes.
        if (mode_ == kMarquee && !marquee_.isEmpty()) {
          g.setColour(accent().withAlpha(0.12f));
          g.fillRect(marquee_);
          g.setColour(accent().withAlpha(0.8f));
          g.drawRect(marquee_, 1.0f);
        }
        // A note being dragged: where from, where to, and whether that is in the key.
        if (mode_ == kNoteDrag && drag_moved_ && drag_now_.chord >= 0) {
          int span = patch::chordSpan(seq, drag_now_.chord);
          for (const patch::ChordNote& n : patch::chordNoteList(seq, drag_now_.chord)) {
            if (n.note != drag_now_.note)
              continue;
            auto bar = noteBar(drag_now_.chord, span, n);
            juce::String tag;
            if (drag_resize_)
              tag = "length " + juce::String(n.length > 0.0f ? n.length : span - n.start, 2) + " steps";
            else {
              tag = rollName(seq.root + drag_ref_.note) + juce::String::fromUTF8(" \xe2\x86\x92 ") + rollName(seq.root + n.note) +
                    juce::String::fromUTF8("  \xc2\xb7  ") + (inScale(n.note) ? "in " : "not in ") + key_name;
              if (n.start > 0.0f)
                tag << juce::String::fromUTF8("  \xc2\xb7  +") << juce::String(n.start, 2) << " steps";
              if (drag_copy_)
                tag = "copy  " + tag;
            }
            juce::Colour amber = themed(0xffe6a030);
            float tag_width = juce::GlyphArrangement::getStringWidth(fonts::label(10.5f), tag) + 16.0f;
            auto box = juce::Rectangle<float>(tag_width, 18.0f).withCentre({ bar.getCentreX(), bar.getY() - 12.0f });
            box.setX(juce::jlimit(roll.getX(), std::max(roll.getX(), roll.getRight() - tag_width), box.getX()));
            g.setColour(themed(0xff0c0d0f).withAlpha(0.95f));
            g.fillRoundedRectangle(box, 4.0f);
            g.setColour(amber);
            g.setFont(fonts::label(10.5f));
            g.drawText(tag, box, juce::Justification::centred);
          }
        }
        if (chordSpans().empty()) {
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(12.0f));
          g.drawText("Click a step to start a chord there", grid, juce::Justification::centred);
        }
      }

      // ---- drawing ----
      // Tabs: the words, the chosen one in the accent with a bar under it, a hairline under all.
      void drawTabs(juce::Graphics& g, const Layout& lay, int first, int count, const juce::StringArray& names, int chosen,
                    bool enabled = true) const {
        juce::Rectangle<int> span;
        for (int i = 0; i < count; ++i)
          span = span.isEmpty() ? lay.at[static_cast<size_t>(first + i)] : span.getUnion(lay.at[static_cast<size_t>(first + i)]);
        if (span.isEmpty())
          return;
        g.setColour(themed(0xff35373b));
        g.fillRect(span.getX(), span.getBottom() - 1, span.getWidth(), 1);
        juce::Colour lit = enabled ? accent() : juce::Colour(colours::kDisabled);
        for (int i = 0; i < count; ++i) {
          auto box = lay.at[static_cast<size_t>(first + i)];
          if (box.isEmpty())
            continue;
          bool on = i == chosen;
          g.setColour(!enabled ? juce::Colour(colours::kDisabled)
                      : on ? lit
                      : hover_control_ == first + i ? juce::Colour(colours::kBrightText)
                                                     : juce::Colour(colours::kText));
          g.setFont(fonts::label(12.0f));
          g.drawFittedText(names[i], box.withTrimmedBottom(2), juce::Justification::centred, 1, 0.7f);
          if (on) {
            g.setColour(lit);
            g.fillRect(box.getX() + 4, box.getBottom() - 2, box.getWidth() - 8, 2);
          }
        }
      }
      // A value that opens a list.
      void drawPill(juce::Graphics& g, juce::Rectangle<int> box, int control, const juce::String& text, bool enabled = true) const {
        if (box.isEmpty())
          return;
        g.setColour(themed(hover_control_ == control ? 0x20bbbbbb : 0x10bbbbbb));
        g.fillRoundedRectangle(box.toFloat(), 3.0f);
        g.setColour(enabled ? juce::Colour(colours::kText) : juce::Colour(colours::kDisabled));
        g.setFont(fonts::light(13.0f));
        g.drawFittedText(text, box.withTrimmedLeft(10).withTrimmedRight(22), juce::Justification::centredLeft, 1, 0.75f);
        drawDropArrow(g, { box.getRight() - 12.0f, box.getCentreY() + 0.0f }, colours::kDimText);
      }
      // A knob with its value and name under it.
      void drawKnob(juce::Graphics& g, juce::Rectangle<int> box, int control, float position, const juce::String& value,
                    const char* name, bool enabled = true) const {
        if (box.isEmpty())
          return;
        juce::Colour ink = enabled && sequencer().enabled ? accent() : juce::Colour(colours::kDisabled);
        if (hover_control_ == control || mode_ == 100 + control)
          ink = ink.brighter(0.15f);
        drawKnobAt(g, { box.getCentreX() + 0.0f, box.getY() + 22.0f }, 19.0f, position, ink);
        g.setColour(enabled ? juce::Colour(colours::kText) : juce::Colour(colours::kDisabled));
        g.setFont(fonts::light(12.5f));
        g.drawFittedText(value, box.withY(box.getY() + 45).withHeight(14), juce::Justification::centred, 1, 0.7f);
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(9.5f));
        g.drawText(name, box.withY(box.getY() + 60).withHeight(12), juce::Justification::centred);
      }
      void drawTool(juce::Graphics& g, juce::Rectangle<int> box, int control) const {
        if (box.isEmpty())
          return;
        bool over = hover_control_ == control;
        auto area = box.toFloat();
        g.setColour(themed(over ? 0x24bbbbbb : 0x10bbbbbb));
        g.fillRoundedRectangle(area, 3.0f);
        juce::Colour ink = over ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText);
        switch (control) {
          case kResetTool: drawReset(g, area.getCentre(), 5.5f, ink); break;
          case kDieTool: drawDie(g, area.withSizeKeepingCentre(14.0f, 14.0f), ink); break;
          case kMidiTool: drawMidiPage(g, juce::Rectangle<float>(10.0f, 13.0f).withCentre(area.getCentre()), accent()); break;
          default: {
            g.setColour(ink);
            auto inner = area.reduced(6.5f);
            float arm = 4.0f;
            juce::Path corners;
            for (int corner = 0; corner < 4; ++corner) {
              float x = corner % 2 == 0 ? inner.getX() : inner.getRight(), y = corner < 2 ? inner.getY() : inner.getBottom();
              float dx = corner % 2 == 0 ? arm : -arm, dy = corner < 2 ? arm : -arm;
              // Corners pulling apart (or, large, together: to go back).
              corners.startNewSubPath(x + dx, y);
              corners.lineTo(expanded ? x + dx : x, expanded ? y + dy : y);
              corners.lineTo(x, y + dy);
            }
            g.strokePath(corners, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
            break;
          }
        }
      }
      void drawCardTitle(juce::Graphics& g, juce::Rectangle<int> card, const juce::String& title, int dy = 9) const {
        g.setColour(colours::kText);
        g.setFont(fonts::label(10.5f));
        g.drawText(title, card.getX() + 14, card.getY() + dy, card.getWidth() - 28, 14, juce::Justification::centredLeft);
      }

      void paint(juce::Graphics& g) override {
        clampScroll();
        Layout lay = layout();
        drawSectionBox(g, lay.top.toFloat());
        paintTop(g, lay);
        {
          juce::Graphics::ScopedSaveState state(g);
          g.reduceClipRegion(leftRegion());
          g.addTransform(juce::AffineTransform::translation(0.0f, -left_scroll_));
          for (const Card& card : lay.cards) {
            drawSectionBox(g, card.area.toFloat());
            paintCard(g, lay, card);
          }
          if (settingsFolded()) {
            // Folded: a strip with its name up it, and the button to open it.
            auto strip = leftRegion().withTrimmedBottom(0).toFloat().withY(static_cast<float>(kTopBar + kGap) + left_scroll_);
            drawSectionBox(g, strip);
            skin::drawVerticalText(g, "SETTINGS", strip.withTrimmedTop(40.0f).withTrimmedBottom(20.0f).withHeight(140.0f), fonts::label(11.0f),
                                   colours::kText);
          }
          drawFoldButton(g, lay.at[kSettingsFold]);
        }
        {
          juce::Graphics::ScopedSaveState state(g);
          g.reduceClipRegion(mainRegion());
          g.addTransform(juce::AffineTransform::translation(0.0f, -main_scroll_));
          drawSectionBox(g, lay.main.toFloat());
          paintRows(g, lay);
        }
        // Where each is scrolled to: a thumb in the gap at its right.
        auto thumb = [&](juce::Rectangle<int> region, float scroll, float most, float x) {
          if (most <= 0.0f)
            return;
          float shown = static_cast<float>(region.getHeight()), whole = shown + most;
          float length = std::max(24.0f, shown * shown / whole);
          float y = static_cast<float>(region.getY()) + (shown - length) * scroll / most;
          g.setColour(themed(0x40bbbbbb));
          g.fillRoundedRectangle(x, y, 3.0f, length, 1.5f);
        };
        thumb(leftRegion(), left_scroll_, leftMost(), static_cast<float>(side()));
        thumb(mainRegion(), main_scroll_, mainMost(), static_cast<float>(mainRight() - 4));
      }

      // The panel icon the editor's other sections fold with (a panel with a side bar).
      void drawFoldButton(juce::Graphics& g, juce::Rectangle<int> box) const {
        if (box.isEmpty())
          return;
        bool over = hover_control_ == kSettingsFold;
        auto icon = box.toFloat().withSizeKeepingCentre(12.0f, 12.0f);
        float x = icon.getX(), y = icon.getY(), w = icon.getWidth(), h = icon.getHeight();
        juce::Path path;
        path.addRoundedRectangle(x, y + h * 0.1f, w, h * 0.8f, 2.0f);
        path.startNewSubPath(x + w * 0.68f, y + h * 0.1f);
        path.lineTo(x + w * 0.68f, y + h * 0.9f);
        g.setColour(over ? juce::Colour(colours::kBrightText) : themed(0xff9a9ca0));
        g.strokePath(path, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      }

      void paintTop(juce::Graphics& g, const Layout& lay) {
        const patch::Sequencer& seq = sequencer();
        const auto& at = lay.at;
        skin::drawPowerDot(g, at[kPower].toFloat(), seq.enabled, accent());
        drawTabs(g, lay, kModeTab, 3, { "Sequencer", "Arpeggiator", "Chords" }, seq.mode);

        // Where the host is: playing (or a latched run, which a click stops), the position,
        // the time signature and tempo it is following.
        if (!at[kPlayStop].isEmpty()) {
          bool running = context_.host().sequencerRunning();
          bool latched = running && seq.keys == 2;
          bool over = hover_control_ == kPlayStop;
          juce::Colour green = themed(0xff4cc38a), red = themed(0xffe0564a);
          auto box = at[kPlayStop].toFloat();
          g.setColour(latched ? red.withAlpha(over ? 0.32f : 0.2f) : running ? green.withAlpha(0.18f) : themed(0x10bbbbbb));
          g.fillRoundedRectangle(box, 4.0f);
          if (latched) {
            g.setColour(red);
            g.fillRect(juce::Rectangle<float>(8.0f, 8.0f).withCentre(box.getCentre()));
          }
          else {
            juce::Path play;
            auto c = box.getCentre();
            play.addTriangle(c.x - 3.5f, c.y - 5.0f, c.x - 3.5f, c.y + 5.0f, c.x + 5.0f, c.y);
            g.setColour(running ? green : juce::Colour(colours::kDimText));
            g.fillPath(play);
          }
          bool moving = running || context_.host().transportPlaying();
          g.setColour(moving ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kDimText));
          g.setFont(fonts::light(19.0f));
          g.drawText(positionText(), lay.position, juce::Justification::centredLeft);
          if (!lay.meter.isEmpty()) {
            g.setColour(themed(0xff3a3c40));
            g.fillRect(lay.meter.getX() - 11, 15, 1, 18);
            g.setColour(colours::kText);
            g.setFont(fonts::light(15.0f));
            g.drawText(meterText(), lay.meter, juce::Justification::centredLeft);
            juce::String bpm = bpmText();
            int width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(fonts::light(15.0f), bpm)) + 1;
            g.drawText(bpm, lay.bpm.withWidth(width), juce::Justification::centredLeft);
            g.setColour(colours::kDimText);
            g.setFont(fonts::label(9.5f));
            g.drawText("BPM", lay.bpm.withTrimmedLeft(width + 6), juce::Justification::centredLeft);
          }
          if (!lay.from_daw.isEmpty()) {
            g.setColour(green.withAlpha(0.12f));
            g.fillRoundedRectangle(lay.from_daw.toFloat(), 10.0f);
            g.setColour(green);
            g.setFont(fonts::label(9.5f));
            g.drawText("FROM DAW", lay.from_daw, juce::Justification::centred);
          }
        }

        // The patterns (a pattern never written is dim), and the tools.
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(9.5f));
        g.drawText("PATTERN", lay.pattern_label, juce::Justification::centredRight);
        drawTabs(g, lay, kPatternTab, patch::kSequencePatterns, { "A", "B", "C", "D" }, seq.pattern);
        for (int i = 0; i < patch::kSequencePatterns; ++i) {
          bool written = !(seq.patterns[static_cast<size_t>(i)] == patch::SequencePattern());
          if (i != seq.pattern && !written) {
            // Dimmed over what drawTabs wrote.
            auto box = at[static_cast<size_t>(kPatternTab + i)].withTrimmedBottom(2);
            g.setColour(themed(0xff6a6c70));
            g.setFont(fonts::label(12.0f));
            g.drawText(juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)), box, juce::Justification::centred);
          }
        }
        for (int tool : { kResetTool, kDieTool, kMidiTool, kExpandTool })
          drawTool(g, at[static_cast<size_t>(tool)], tool);
      }

      void paintCard(juce::Graphics& g, const Layout& lay, const Card& card) {
        const patch::Sequencer& seq = sequencer();
        const auto& at = lay.at;
        juce::Colour ink = colour();
        switch (card.kind) {
          case kPlaybackCard: {
            drawCardTitle(g, card.area, "PLAYBACK");
            const graph::ParamSpec* rate = stepsSpec("rate");
            float rates = rate ? std::max(1.0f, rate->max) : 1.0f;
            drawKnob(g, at[kRateKnob], kRateKnob, static_cast<float>(seq.rate) / rates,
                     rate ? formatValue(*rate, static_cast<float>(seq.rate)) : juce::String(), "RATE");
            drawKnob(g, at[kSwingKnob], kSwingKnob, seq.swing, percent(seq.swing), "SWING");
            drawKnob(g, at[kGateKnob], kGateKnob, (seq.gate - 0.1f) / 1.9f, percent(seq.gate), "GATE");
            static const char* const kDirections[] = { "Forward", "Backward", "Pendulum", "Free Random", "Random Walk", "Scatter Random" };
            drawPill(g, at[kDirectionPill], kDirectionPill, kDirections[juce::jlimit(0, 5, seq.direction)]);
            // Steps: one fewer, how many (a list), one more.
            auto stepper = at[kStepsDown].getUnion(at[kStepsUp]);
            g.setColour(themed(0x10bbbbbb));
            g.fillRoundedRectangle(stepper.toFloat(), 3.0f);
            for (int which : { kStepsDown, kStepsValue, kStepsUp })
              if (hover_control_ == which) {
                g.setColour(themed(0x14bbbbbb));
                g.fillRoundedRectangle(at[static_cast<size_t>(which)].toFloat(), 3.0f);
              }
            g.setColour(colours::kDimText);
            g.setFont(fonts::light(15.0f));
            g.drawText(juce::String::fromUTF8("\xe2\x88\x92"), at[kStepsDown], juce::Justification::centred);
            g.drawText("+", at[kStepsUp], juce::Justification::centred);
            g.setColour(colours::kText);
            g.setFont(fonts::light(13.0f));
            g.drawText(juce::String(seq.current().length), at[kStepsValue], juce::Justification::centred);
            break;
          }
          case kTriggerCard:
            drawCardTitle(g, card.area, "TRIGGER");
            drawTabs(g, lay, kTriggerTab, 2, { "Transport", "Keys" }, seq.transport ? 0 : 1);
            drawCardTitle(g, card.area, "KEYS", 57);
            if (arpeggio())
              drawTabs(g, lay, kKeysTab, 3, { "Held", "", "Latch" }, seq.keys == 2 ? 2 : 0);
            else
              drawTabs(g, lay, kKeysTab, 3, { "Transpose", "Fixed", "Latch" }, seq.keys);
            break;
          case kScaleCard: {
            drawCardTitle(g, card.area, chords() ? "KEY" : "SCALE");
            drawDie(g, at[kScaleDie].toFloat().withSizeKeepingCentre(13.0f, 13.0f),
                    hover_control_ == kScaleDie ? juce::Colour(colours::kBrightText) : themed(0xff8a8c90));
            drawPill(g, at[kRootPill], kRootPill, juce::MidiMessage::getMidiNoteName(seq.root, true, true, 3));
            drawPill(g, at[kScalePill], kScalePill, patch::sequenceScales()[static_cast<size_t>(seq.scale)].name);
            // The scale on a keyboard: the root lit, its notes marked (a click sets the root).
            std::array<bool, 12> in_scale = {};
            for (int semitone : patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones)
              in_scale[static_cast<size_t>(((seq.root + semitone) % 12 + 12) % 12)] = true;
            int root = ((seq.root % 12) + 12) % 12;
            auto key = [&](int pitch, bool black) {
              auto box = at[static_cast<size_t>(kScaleKey + pitch)].toFloat();
              juce::Colour fill = black ? themed(0xff1b1c20) : themed(0xffd9dade);
              if (pitch == root)
                fill = ink;
              else if (hover_control_ == kScaleKey + pitch)
                fill = fill.interpolatedWith(ink, 0.3f);
              g.setColour(fill);
              g.fillRoundedRectangle(black ? box : box.reduced(0.75f, 0.0f), 2.0f);
              if (in_scale[static_cast<size_t>(pitch)] && pitch != root) {
                g.setColour(ink);
                float dot = black ? 4.5f : 5.5f;
                g.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre({ box.getCentreX(), box.getBottom() - (black ? 6.0f : 7.0f) }));
              }
            };
            for (int pitch : { 0, 2, 4, 5, 7, 9, 11 })
              key(pitch, false);
            for (int pitch : { 1, 3, 6, 8, 10 })
              key(pitch, true);
            auto detect = at[kDetect].toFloat();
            if (listening_) {
              g.setColour(ink.withAlpha(hover_control_ == kDetect ? 0.3f : 0.2f));
              g.fillRoundedRectangle(detect, 3.0f);
            }
            g.setColour(listening_ ? ink : themed(hover_control_ == kDetect ? 0xff55585e : 0xff3a3c40));
            g.drawRoundedRectangle(detect.reduced(0.5f), 3.0f, 1.0f);
            g.setColour(listening_ ? ink : juce::Colour(colours::kText));
            g.setFont(fonts::label(11.0f));
            g.drawText(listening_ ? "Listening: click to set the key" : "Detect key from what you play", at[kDetect], juce::Justification::centred);
            if (!at[kTriggerPill].isEmpty()) {
              g.setColour(colours::kText);
              g.setFont(fonts::label(10.5f));
              g.drawText("TRIGGER", card.area.getX() + 14, at[kTriggerPill].getY(), 70, at[kTriggerPill].getHeight(), juce::Justification::centredLeft);
              static const char* const kKeyNames[] = { "Transpose", "Fixed", "Latch" };
              drawPill(g, at[kTriggerPill], kTriggerPill,
                       juce::String(seq.transport ? "Transport" : "Keys") + juce::String::fromUTF8("  \xc2\xb7  ") + kKeyNames[juce::jlimit(0, 2, seq.keys)]);
            }
            break;
          }
          case kGenerateCard: {
            drawCardTitle(g, card.area, "GENERATE");
            auto die = at[kGenerateDie].toFloat();
            if (!arpeggio()) {
              g.setColour(ink.withAlpha(hover_control_ == kGenerateDie ? 0.26f : 0.14f));
              g.fillRoundedRectangle(die, 5.0f);
              drawDie(g, die.withSizeKeepingCentre(24.0f, 24.0f), ink);
            }
            if (arpeggio()) {
              g.setColour(colours::kDimText);
              g.setFont(fonts::label(11.5f));
              g.drawText("Randomise the rows, keep the keys", card.area.getX() + 14, card.area.getY() + 30, 240, 16, juce::Justification::centredLeft);
              auto all = at[kGenerateDie].toFloat();
              g.setColour(ink.withAlpha(hover_control_ == kGenerateDie ? 0.26f : 0.14f));
              g.fillRoundedRectangle(all, 5.0f);
              drawDie(g, juce::Rectangle<float>(15.0f, 15.0f).withCentre({ all.getCentreX() - 34.0f, all.getCentreY() }), ink);
              g.setColour(ink);
              g.setFont(fonts::label(12.5f));
              g.drawText("All rows", all.withTrimmedLeft(all.getWidth() / 2.0f - 20.0f), juce::Justification::centredLeft);
              auto fresh = at[kFreshToggle];
              drawSwitch(g, juce::Rectangle<float>(static_cast<float>(fresh.getX()), fresh.getY() + 1.0f, 30.0f, 16.0f), seq.fresh, ink);
              g.setColour(hover_control_ == kFreshToggle ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
              g.setFont(fonts::label(11.5f));
              g.drawText("New each pass", fresh.withTrimmedLeft(38), juce::Justification::centredLeft);
              break;
            }
            drawPill(g, at[kGeneratePill], kGeneratePill, kGenerateStyles[juce::jlimit(0, 5, generate_style_)]);
            auto keep = at[kKeepRhythm];
            drawSwitch(g, juce::Rectangle<float>(static_cast<float>(keep.getX()), keep.getY() + 1.0f, 30.0f, 16.0f), keep_rhythm_, ink);
            g.setColour(hover_control_ == kKeepRhythm ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
            g.setFont(fonts::label(11.5f));
            g.drawText("Keep the rhythm", keep.withTrimmedLeft(38), juce::Justification::centredLeft);
            break;
          }
          case kExportCard: {
            drawCardTitle(g, card.area, "EXPORT");
            auto box = at[kExport].toFloat();
            g.setColour(accent().withAlpha(hover_control_ == kExport ? 0.16f : 0.08f));
            g.fillRoundedRectangle(box, 4.0f);
            g.setColour(accent().withAlpha(0.45f));
            g.drawRoundedRectangle(box.reduced(0.5f), 4.0f, 1.0f);
            drawMidiPage(g, juce::Rectangle<float>(12.0f, 15.0f).withCentre({ box.getX() + 20.0f, box.getCentreY() }), accent());
            g.setColour(colours::kBrightText);
            g.setFont(fonts::light(13.0f));
            g.drawText("Drag to your DAW", at[kExport].withTrimmedLeft(40).withTrimmedTop(4).withHeight(18), juce::Justification::centredLeft);
            g.setColour(colours::kDimText);
            g.setFont(fonts::label(10.0f));
            g.drawText(juce::String::fromUTF8("one pass as MIDI  \xc2\xb7  click to save"), at[kExport].withTrimmedLeft(40).withTrimmedTop(22).withHeight(14),
                       juce::Justification::centredLeft);
            break;
          }
          case kArpeggioCard: {
            drawCardTitle(g, card.area, "ARPEGGIO");
            static const char* const kStyles[] = { "Up", "Down", "Up & Down", "Random", "As Played", "Chord" };
            for (int i = 0; i < 6; ++i) {
              auto tile = at[static_cast<size_t>(kArpStyleTab + i)].toFloat();
              bool on = seq.arp_style == i, over = hover_control_ == kArpStyleTab + i;
              g.setColour(on ? ink.withAlpha(0.2f) : themed(over ? 0x20bbbbbb : 0x10bbbbbb));
              g.fillRoundedRectangle(tile, 5.0f);
              if (on) {
                g.setColour(ink);
                g.drawRoundedRectangle(tile.reduced(0.5f), 5.0f, 1.0f);
              }
              juce::Colour line = on ? ink : over ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText);
              drawArpShape(g, i, juce::Rectangle<float>(40.0f, 22.0f).withCentre({ tile.getCentreX(), tile.getY() + 19.0f }), line);
              g.setColour(line);
              g.setFont(fonts::label(10.5f));
              g.drawText(kStyles[i], tile.withTrimmedTop(36.0f).withHeight(16.0f), juce::Justification::centred);
            }
            drawCardTitle(g, card.area, "OCTAVES", 164);
            drawTabs(g, lay, kOctavesTab, 4, { "1", "2", "3", "4" }, seq.arp_octaves - 1);
            break;
          }
          case kArpKeysCard: {
            drawCardTitle(g, card.area, "KEYS");
            drawTabs(g, lay, kKeysTab, 3, { "Held", "", "Latch" }, seq.keys == 2 ? 2 : 0);
            // Stop: ends a latched run.
            bool running = context_.host().sequencerRunning() && seq.keys == 2;
            auto stop = at[kStopKey].toFloat();
            juce::Colour red = themed(0xffe0564a);
            g.setColour(running ? red.withAlpha(hover_control_ == kStopKey ? 0.32f : 0.2f) : themed(0x10bbbbbb));
            g.fillRoundedRectangle(stop, 4.0f);
            g.setColour(running ? red : themed(0xff6a6c70));
            g.fillRect(juce::Rectangle<float>(8.0f, 8.0f).withCentre(stop.getCentre()));
            auto daw = at[kTransportToggle];
            drawSwitch(g, juce::Rectangle<float>(static_cast<float>(daw.getX()), daw.getY() + 1.0f, 30.0f, 16.0f), seq.transport, ink);
            g.setColour(hover_control_ == kTransportToggle ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
            g.setFont(fonts::label(11.5f));
            g.drawText("Plays with the DAW too", daw.withTrimmedLeft(38), juce::Justification::centredLeft);
            break;
          }
          case kPerformanceCard: {
            drawCardTitle(g, card.area, "PERFORMANCE");
            drawTabs(g, lay, kPlayTab, 3, { "Block", "Strum", "Arpeggio" }, seq.chord_play);
            drawKnob(g, at[kStrumKnob], kStrumKnob, seq.strum / 0.08f, juce::String(juce::roundToInt(seq.strum * 1000.0f)) + " ms", "STRUM",
                     seq.chord_play == 1);
            drawKnob(g, at[kHumaniseKnob], kHumaniseKnob, seq.humanise, percent(seq.humanise), "HUMANISE");
            if (seq.chord_play == 2) {
              static const char* const kStyles[] = { "Up", "Down", "Up & Down", "Random", "As Played", "Chord" };
              drawPill(g, at[kArpStylePill], kArpStylePill, kStyles[juce::jlimit(0, 5, seq.arp_style)]);
              drawTabs(g, lay, kOctavesTab, 4, { "1", "2", "3", "4" }, seq.arp_octaves - 1);
            }
            break;
          }
          case kVoicingCard:
            drawCardTitle(g, card.area, "VOICING");
            drawTabs(g, lay, kVoicingTab, 3, { "Close", "Root Below", "Wide" }, seq.voicing);
            drawCardTitle(g, card.area, "COLOUR", 57);
            drawTabs(g, lay, kColourTab, 3, { "Triads", "Sevenths", "Ninths" }, seq.colour);
            {
              auto smooth = at[kSmoothToggle];
              drawSwitch(g, juce::Rectangle<float>(static_cast<float>(smooth.getX()), smooth.getY() + 1.0f, 30.0f, 16.0f), seq.smooth, ink);
              g.setColour(hover_control_ == kSmoothToggle ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
              g.setFont(fonts::label(11.5f));
              g.drawText("Smooth voice leading", smooth.withTrimmedLeft(38), juce::Justification::centredLeft);
            }
            break;
        }
      }

      void paintRows(juce::Graphics& g, const Layout& lay) {
        const patch::Sequencer& seq = sequencer();
        const patch::SequencePattern& pattern = seq.current();
        const auto& at = lay.at;
        bool arp = arpeggio();
        juce::Colour ink = colour();
        float width = stepWidth();
        int playing = context_.host().sequencerStep();
        int bar = stepsPerBar(context_, seq.rate);

        // The bars over the steps, and where the sequencer is.
        int ruler = lay.main.getY() + 9;
        for (int i = 0; i < patch::kSequenceSteps; ++i) {
          float x = left() + i * width;
          // (The Advanced switch sits over the last bars' numbers in Chords mode.)
          auto header = at[kChordGenerate].isEmpty() ? at[kSnapToggle] : at[kChordGenerate];
          bool covered = !header.isEmpty() && x + 5.0f > header.getX() - 8.0f;
          if (i % bar == 0 && covered) {
            g.setColour(themed(0xff44464b));
            g.fillRect(x, ruler + 9.0f, 1.0f, 5.0f);
          }
          else if (i % bar == 0) {
            g.setColour(themed(0xff44464b));
            g.fillRect(x, static_cast<float>(ruler), 1.0f, 14.0f);
            g.setColour(i < pattern.length ? juce::Colour(colours::kText) : themed(0xff55585e));
            g.setFont(fonts::label(10.5f));
            g.drawText(juce::String(i / bar + 1), juce::Rectangle<float>(x + 5.0f, ruler - 1.0f, 30.0f, 13.0f), juce::Justification::centredLeft);
          }
          else {
            g.setColour(themed(0xff35373b));
            g.fillRect(x, ruler + 9.0f, 1.0f, 5.0f);
          }
        }
        auto first = rowArea(kGrid), last = rowArea(kChance);
        if (playing >= 0 && !arp) {
          float x = left() + playing * width;
          g.setColour(ink.withAlpha(0.06f));
          g.fillRect(x, static_cast<float>(first.getY()), width, static_cast<float>(last.getBottom() - first.getY()));
          juce::Path marker;
          float c = x + width * 0.5f;
          marker.addTriangle(c - 5.0f, ruler + 15.0f, c + 5.0f, ruler + 15.0f, c, ruler + 20.0f);
          g.setColour(ink);
          g.fillPath(marker);
        }
        if (chords()) {
          // Advanced: each chord's notes by hand, on a piano roll.
          auto box = at[kAdvanced];
          bool on = context_.layout().sequencer_advanced;
          g.setColour(on ? ink : hover_control_ == kAdvanced ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
          g.setFont(fonts::label(11.5f));
          g.drawText("Advanced", box.withTrimmedRight(40), juce::Justification::centredRight);
          drawSwitch(g, juce::Rectangle<float>(box.getRight() - 32.0f, box.getCentreY() - 8.0f, 30.0f, 16.0f), on, accent());
          if (!at[kSnapToggle].isEmpty()) {
            // Snap to the scale: a dragged note lands on the scale's notes.
            auto snap = at[kSnapToggle];
            bool snapping = context_.layout().sequencer_snap;
            g.setColour(hover_control_ == kSnapToggle ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
            g.setFont(fonts::label(11.5f));
            g.drawText("Snap to the scale", snap.withTrimmedRight(40), juce::Justification::centredRight);
            drawSwitch(g, juce::Rectangle<float>(snap.getRight() - 32.0f, snap.getCentreY() - 8.0f, 30.0f, 16.0f), snapping, accent());
          }
          // Generate: a progression, each chord one that often follows the last.
          auto make = at[kChordGenerate].toFloat();
          if (!make.isEmpty()) {
            g.setColour(ink.withAlpha(hover_control_ == kChordGenerate ? 0.26f : 0.14f));
            g.fillRoundedRectangle(make, 4.0f);
            drawDie(g, juce::Rectangle<float>(13.0f, 13.0f).withCentre({ make.getX() + 16.0f, make.getCentreY() }), ink);
            g.setColour(ink);
            g.setFont(fonts::label(11.5f));
            g.drawText("Generate", make.withTrimmedLeft(30.0f), juce::Justification::centredLeft);
          }
        }

        static const char* const kNames[] = { "NOTE", "OCTAVE", "VELOCITY", "GATE", "REPEAT", "CHANCE" };
        for (int row = 0; row < kNumRows; ++row) {
          auto area = rowArea(row);
          // How many steps the row goes round in: the pattern's, or its own.
          int length = row == kGrid ? pattern.length : seq.rowLength(row - 1);
          bool own = row != kGrid && pattern.row_length[static_cast<size_t>(row - 1)] > 0;
          bool tall = row == kGrid || row == kVelocity;
          juce::String name = row == kGrid && chords() ? "PROGRESSION" : row == kGrid && arp ? "ARPEGGIO" : kNames[row];
          juce::String note;
          if (row == kGrid) {
            if (arp) {
              static const char* const kStyles[] = { "Up", "Down", "Up & Down", "Random", "As Played", "Chord" };
              note = juce::String(kStyles[juce::jlimit(0, 5, seq.arp_style)]) + juce::String::fromUTF8("  \xc2\xb7  ") + juce::String(seq.arp_octaves) +
                     (seq.arp_octaves == 1 ? " octave" : " octaves");
            }
            else if (chords()) {
              int bars = (pattern.length + bar - 1) / bar;
              note = juce::String(bars) + (bars == 1 ? " bar" : " bars") + juce::String::fromUTF8("  \xc2\xb7  ") +
                     juce::String(patch::sequenceNoteName(seq.root)) + " " +
                     juce::String(patch::sequenceScales()[static_cast<size_t>(seq.scale)].name).toLowerCase();
            }
            else
              note = juce::String(patch::sequenceNoteName(seq.root)) + " " +
                     juce::String(patch::sequenceScales()[static_cast<size_t>(seq.scale)].name).toLowerCase() + juce::String::fromUTF8("  \xc2\xb7  ") +
                     juce::String(patch::kSequenceRows) + " notes";
          }
          else if (row == kVelocity && own)
            note = juce::String(length) + (length == 1 ? " step" : " steps");
          g.setColour(colours::kText);
          g.setFont(fonts::label(10.5f));
          g.drawText(name, juce::Rectangle<int>(labelX(), tall ? area.getY() + 2 : area.getCentreY() - 7, 80, 14), juce::Justification::centredLeft);
          if (note.isNotEmpty()) {
            g.setColour(own ? ink : juce::Colour(colours::kDimText));
            g.setFont(fonts::label(10.0f));
            g.drawFittedText(note, juce::Rectangle<int>(labelX(), area.getY() + 18, kLabels - 60, 13), juce::Justification::centredLeft, 1, 0.8f);
          }
          // Its tools: randomise, its length (lit when it is its own), back to the defaults.
          auto die = at[static_cast<size_t>(kRowDie + row)];
          if (!die.isEmpty()) {
            drawDie(g, die.toFloat().withSizeKeepingCentre(13.0f, 13.0f),
                    hover_control_ == kRowDie + row ? juce::Colour(colours::kBrightText) : themed(0xff8a8c90));
            auto chip = at[static_cast<size_t>(kRowLength + row)];
            g.setColour(own ? ink.withAlpha(0.18f) : themed(hover_control_ == kRowLength + row ? 0x24bbbbbb : 0x10bbbbbb));
            g.fillRoundedRectangle(chip.toFloat(), 3.0f);
            g.setColour(own ? ink : juce::Colour(colours::kText));
            g.setFont(fonts::label(10.5f));
            g.drawText(juce::String(length), chip, juce::Justification::centred);
            drawReset(g, at[static_cast<size_t>(kRowReset + row)].toFloat().getCentre(), 5.0f,
                      hover_control_ == kRowReset + row ? juce::Colour(colours::kBrightText) : themed(0xff8a8c90));
          }
          if (row == kGrid && !chords())
            continue; // the grid (and the arpeggio) draw their own
          g.setColour(colours::kDisplay);
          g.fillRoundedRectangle(area.toFloat(), 3.0f);
          // Steps past the length are left dark.
          if (length < patch::kSequenceSteps) {
            g.setColour(themed(0x66191a1c));
            g.fillRect(juce::Rectangle<float>(left() + length * width, static_cast<float>(area.getY()),
                                              (patch::kSequenceSteps - length) * width, static_cast<float>(area.getHeight())));
          }
          if (!(arp && row == kGrid) && !(chords() && row == kGrid)) {
            for (int i = 1; i < patch::kSequenceSteps; ++i) {
              g.setColour(themed(i % bar == 0 ? 0xff3d4046 : 0xff33363b));
              g.fillRect(left() + i * width, area.getY() + 4.0f, 1.0f, area.getHeight() - 8.0f);
            }
          }
          // Under the mouse: the step's cell in this row lights up.
          if (hover_row_ == row && hover_step_ >= 0 && row != kGrid) {
            g.setColour(ink.withAlpha(0.16f));
            g.fillRect(juce::Rectangle<float>(left() + hover_step_ * width, static_cast<float>(area.getY()), width,
                                              static_cast<float>(area.getHeight())));
          }
        }

        auto grid = rowArea(kGrid);
        if (arp)
          paintArp(g, ink);
        else if (advancedView())
          paintChordRoll(g, ink);
        else if (chords()) {
          paintChords(g, ink);
          paintVoices(g, ink);
        }
        else
          paintGrid(g, ink, bar);

        // The rows: every step has a value, played when the row comes round to it.
        for (int i = 0; i < patch::kSequenceSteps; ++i) {
          const patch::SequenceStep& step = pattern.steps[static_cast<size_t>(i)];
          float x = left() + i * width;
          auto fill = [&](int row) { return i < seq.rowLength(row - 1) ? ink : ink.withAlpha(0.3f); };
          auto grey = [&](int row) { return themed(i < seq.rowLength(row - 1) ? 0xff4a4d53 : 0xff37393e); };
          // A rest in the pattern plays nothing, whatever the rows say: shown fainter.
          float present = arp || (chords() ? chordAt(x + width * 0.5f) >= 0 : step.notes != 0) ? 1.0f : 0.45f;
          // Velocity: a stem and a head.
          {
            auto area = rowArea(kVelocity).toFloat();
            float top = area.getBottom() - 6.0f - step.velocity * (area.getHeight() - 14.0f);
            float cx = x + width * 0.5f;
            juce::Colour lollipop = fill(kVelocity).withMultipliedAlpha(present);
            g.setColour(lollipop.withMultipliedAlpha(0.55f));
            g.fillRect(cx - 1.0f, top, 2.0f, area.getBottom() - 3.0f - top);
            g.setColour(lollipop.withMultipliedAlpha(0.18f));
            g.fillEllipse(juce::Rectangle<float>(15.0f, 15.0f).withCentre({ cx, top }));
            g.setColour(lollipop);
            g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre({ cx, top }));
          }
          // Octave: a chip with the shift; nothing (a dot) at 0.
          {
            auto area = rowArea(kOctave).toFloat();
            auto cell = juce::Rectangle<float>(x, area.getY(), width, area.getHeight());
            float alpha = i < seq.rowLength(kOctave - 1) ? present : 0.4f;
            if (step.octave != 0) {
              g.setColour(ink.withAlpha(0.2f * alpha));
              g.fillRoundedRectangle(cell.reduced(std::min(10.0f, width * 0.18f), 4.0f), 8.0f);
              g.setColour(ink.withMultipliedAlpha(alpha));
              g.setFont(fonts::label(10.5f));
              g.drawText((step.octave > 0 ? "+" : "") + juce::String(step.octave), cell, juce::Justification::centred);
            }
            else {
              g.setColour(themed(0xff55585e).withMultipliedAlpha(alpha));
              g.fillEllipse(juce::Rectangle<float>(2.5f, 2.5f).withCentre(cell.getCentre()));
            }
          }
          // Gate: its length along the step, and on into the next when it ties.
          auto gate = rowArea(kGate).toFloat();
          g.setColour(fill(kGate).withMultipliedAlpha(0.85f * present));
          g.fillRoundedRectangle(x + 4.0f, gate.getCentreY() - 4.0f, std::max(4.0f, (width - 8.0f) * std::min(1.0f, step.gate)), 8.0f, 4.0f);
          if (step.gate > 1.0f && i + 1 < patch::kSequenceSteps) {
            g.setColour(fill(kGate).withMultipliedAlpha(0.42f * present));
            g.fillRoundedRectangle(x + width - 4.0f, gate.getCentreY() - 4.0f, (width - 4.0f) * (step.gate - 1.0f), 8.0f, 4.0f);
          }
          // Repeat: a mark for each hit.
          auto repeat = rowArea(kRepeat).toFloat();
          float each = (width - 12.0f) / step.repeat;
          for (int hit = 0; hit < step.repeat; ++hit) {
            g.setColour((step.repeat > 1 ? fill(kRepeat).withMultipliedAlpha(0.85f) : grey(kRepeat)).withMultipliedAlpha(present));
            g.fillRoundedRectangle(x + 6.0f + hit * each, repeat.getCentreY() - 4.0f, each - 2.0f, 8.0f, 3.0f);
          }
          // Chance: a bar, with its figure when it is less than certain.
          {
            auto area = rowArea(kChance).toFloat();
            bool less = step.chance < 0.995f;
            float tall = std::max(2.0f, step.chance * (area.getHeight() - 15.0f));
            g.setColour((less ? fill(kChance).withMultipliedAlpha(0.85f) : grey(kChance)).withMultipliedAlpha(present));
            g.fillRoundedRectangle(x + width * 0.2f, area.getBottom() - 3.0f - tall, width * 0.6f, tall, 3.0f);
            if (less) {
              g.setColour(fill(kChance).withMultipliedAlpha(present));
              g.setFont(fonts::label(9.0f));
              g.drawText(percent(step.chance), juce::Rectangle<float>(x, area.getY() + 1.0f, width, 11.0f), juce::Justification::centred);
            }
          }
        }
      }
      static juce::String percent(float value) { return juce::String(juce::roundToInt(value * 100.0f)) + "%"; }

      // An order of the arpeggio as a picture.
      static void drawArpShape(juce::Graphics& g, int style, juce::Rectangle<float> box, juce::Colour colour) {
        static const std::vector<std::vector<juce::Point<float>>> kShapes = {
          { { 0.0f, 1.0f }, { 0.35f, 0.55f }, { 0.6f, 0.7f }, { 1.0f, 0.0f } }, // up
          { { 0.0f, 0.0f }, { 0.35f, 0.45f }, { 0.6f, 0.3f }, { 1.0f, 1.0f } }, // down
          { { 0.0f, 1.0f }, { 0.5f, 0.0f }, { 1.0f, 1.0f } }, // up and down
          { { 0.0f, 0.5f }, { 0.2f, 0.0f }, { 0.4f, 0.9f }, { 0.6f, 0.15f }, { 0.8f, 0.75f }, { 1.0f, 0.35f } }, // random
          { { 0.0f, 0.35f }, { 0.3f, 0.8f }, { 0.55f, 0.1f }, { 1.0f, 0.6f } }, // as played
        };
        g.setColour(colour);
        if (style == 5) {
          // Chord: the keys together.
          for (int i = 0; i < 3; ++i) {
            float y = box.getY() + box.getHeight() * (0.05f + 0.45f * static_cast<float>(i));
            g.drawLine(box.getX() + box.getWidth() * 0.1f, y, box.getRight() - box.getWidth() * 0.1f, y, 1.6f);
          }
          return;
        }
        juce::Path path;
        const auto& points = kShapes[static_cast<size_t>(juce::jlimit(0, 4, style))];
        for (size_t i = 0; i < points.size(); ++i) {
          juce::Point<float> at(box.getX() + points[i].x * box.getWidth(), box.getY() + points[i].y * box.getHeight());
          if (i == 0)
            path.startNewSubPath(at);
          else
            path.lineTo(at);
        }
        g.strokePath(path, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      }

      // The keys the arpeggio goes by, as they are now (or, with none, the key's chord to
      // show what it would do), and whether those are only an example.
      std::vector<int> arpKeys(bool& example) const {
        std::array<int, 16> got = {};
        int count = context_.host().sequencerArpKeys(got);
        std::vector<int> keys(got.begin(), got.begin() + count);
        example = keys.empty();
        if (example)
          for (int i = 0; i < 3; ++i)
            keys.push_back(sequencer().root + patch::sequenceRowSemitones(sequencer().scale, 2 * i));
        return keys;
      }
      // The arpeggio: the keys it goes by as chips, then over the steps the path it takes
      // through them (each note at the left), the step playing lit. It follows the keys.
      void paintArp(juce::Graphics& g, juce::Colour ink) {
        const patch::Sequencer& seq = sequencer();
        const patch::SequencePattern& pattern = seq.current();
        auto grid = rowArea(kGrid);
        bool example = false;
        std::vector<int> keys = arpKeys(example);
        std::vector<int> sorted = keys;
        std::sort(sorted.begin(), sorted.end());
        // The keys, as chips (in the order they went down, for As Played).
        const std::vector<int>& shown = seq.arp_style == 4 ? keys : sorted;
        int x = left();
        juce::Colour chip_ink = example ? juce::Colour(colours::kDimText) : ink;
        for (int note : shown) {
          if (x + 52 > right() - 160)
            break;
          auto chip = juce::Rectangle<float>(static_cast<float>(x), grid.getY() + 2.0f, 52.0f, 26.0f);
          g.setColour(chip_ink.withAlpha(example ? 0.08f : 0.18f));
          g.fillRoundedRectangle(chip, 13.0f);
          g.setColour(chip_ink.withAlpha(0.5f));
          g.drawRoundedRectangle(chip.reduced(0.5f), 13.0f, 1.0f);
          g.setColour(chip_ink);
          g.setFont(fonts::light(13.0f));
          g.drawText(juce::MidiMessage::getMidiNoteName(note, true, true, 3), chip, juce::Justification::centred);
          x += 58;
        }
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(11.0f));
        g.drawText(example ? "Hold a chord: its notes are played a step at a time (this shows the key's chord)"
                   : seq.keys == 2 ? "latched: a new chord replaces it"
                                   : "held: let go, it stops",
                   juce::Rectangle<int>(x + 6, grid.getY() + 2, std::max(0, right() - x - 6), 26), juce::Justification::centredLeft);

        // The path.
        auto area = juce::Rectangle<float>(static_cast<float>(left()), grid.getY() + 40.0f, static_cast<float>(right() - left()),
                                           static_cast<float>(grid.getHeight()) - 40.0f);
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(area, 4.0f);
        int count = static_cast<int>(sorted.size());
        int octaves = juce::jlimit(1, 4, seq.arp_octaves);
        std::vector<int> levels;
        for (int octave = 0; octave < octaves; ++octave)
          for (int note : sorted)
            levels.push_back(note + 12 * octave);
        std::sort(levels.begin(), levels.end());
        levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
        int many = std::max(1, static_cast<int>(levels.size()) - 1);
        auto yOf = [&](int note) {
          auto found = std::lower_bound(levels.begin(), levels.end(), note);
          int index = static_cast<int>(found - levels.begin());
          return area.getBottom() - 12.0f - static_cast<float>(index) * (area.getHeight() - 24.0f) / static_cast<float>(many);
        };
        // Each note's line, and its name on a key at the left.
        int every = static_cast<int>(levels.size()) > 16 ? 2 : 1;
        for (size_t i = 0; i < levels.size(); ++i) {
          float y = yOf(levels[i]);
          g.setColour(themed(0xff2c2f35));
          g.fillRect(area.getX() + 6.0f, y, area.getWidth() - 12.0f, 1.0f);
          if (static_cast<int>(i) % every != 0)
            continue;
          int pitch = ((levels[i] % 12) + 12) % 12;
          bool black = pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
          auto key = juce::Rectangle<float>(static_cast<float>(left()) - 40.0f, y - 7.0f, 34.0f, 14.0f);
          g.setColour(black ? themed(0xff2a2c31) : themed(0xffd9dade));
          g.fillRoundedRectangle(key, 2.5f);
          g.setColour(black ? themed(0xffc8c9cc) : themed(0xff1b1c1e));
          g.setFont(fonts::label(8.5f));
          g.drawText(juce::MidiMessage::getMidiNoteName(levels[i], true, true, 3), key, juce::Justification::centred);
        }
        if (count == 0)
          return;
        // The note each step plays this pass (Random: an example, as it is drawn afresh).
        auto mod = [](long long a, long long b) {
          long long rest = a % b;
          return rest < 0 ? rest + b : rest;
        };
        int playing = context_.host().sequencerStep();
        bool running = context_.host().sequencerRunning() && !example;
        int offset = running ? context_.host().sequencerArpOffset() : 0;
        long long span = static_cast<long long>(count) * octaves;
        float width = stepWidth();
        std::vector<juce::Point<float>> line;
        for (int step = 0; step < patch::kSequenceSteps; ++step) {
          long long a = step + offset;
          std::vector<int> notes;
          if (seq.arp_style == 5) {
            for (int note : sorted)
              notes.push_back(note + 12 * static_cast<int>(mod(a, octaves)));
          }
          else {
            long long at = 0;
            switch (seq.arp_style) {
              case 1: at = span - 1 - mod(a, span); break;
              case 2: {
                long long period = std::max<long long>(1, 2 * span - 2);
                long long place = mod(a, period);
                at = place < span ? place : period - place;
                break;
              }
              case 3: at = static_cast<long long>((static_cast<juce::uint32>(step) * 2654435761u) >> 16) % span; break;
              default: at = mod(a, span); break;
            }
            const std::vector<int>& order = seq.arp_style == 4 ? keys : sorted;
            notes.push_back(order[static_cast<size_t>(at % count)] + 12 * static_cast<int>(at / count));
          }
          float cx = static_cast<float>(left()) + (static_cast<float>(step) + 0.5f) * width;
          bool live = step < pattern.length;
          bool now = running && step == playing;
          for (int note : notes) {
            float cy = yOf(note);
            if (seq.arp_style != 5 && seq.arp_style != 3 && live)
              line.push_back({ cx, cy });
            float size = now ? 16.0f : 12.0f;
            g.setColour(ink.withAlpha((live ? 0.25f : 0.1f) * (example ? 0.6f : 1.0f)));
            g.fillEllipse(juce::Rectangle<float>(size + 6.0f, size + 6.0f).withCentre({ cx, cy }));
            juce::Colour dot = now ? ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.75f) : ink;
            g.setColour(dot.withAlpha((live ? 1.0f : 0.35f) * (example || seq.arp_style == 3 ? 0.6f : 1.0f)));
            g.fillEllipse(juce::Rectangle<float>(size, size).withCentre({ cx, cy }));
          }
        }
        if (line.size() > 1) {
          juce::Path path;
          path.startNewSubPath(line.front());
          for (size_t i = 1; i < line.size(); ++i)
            path.lineTo(line[i]);
          g.setColour(ink.withAlpha(example ? 0.25f : 0.5f));
          g.strokePath(path, juce::PathStrokeType(2.0f));
        }
        if (seq.arp_style == 3) {
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(10.0f));
          g.drawText("random: a new key each step (an example)", area.reduced(10.0f, 6.0f), juce::Justification::topRight);
        }
      }


      // The note grid: the notes of the scale from the root (bottom row) up, each row's note on
      // a key at its left, the notes written with their names.
      void paintGrid(juce::Graphics& g, juce::Colour ink, int bar) {
        const patch::Sequencer& seq = sequencer();
        const patch::SequencePattern& pattern = seq.current();
        auto grid = rowArea(kGrid);
        float width = stepWidth();
        int scale_size = static_cast<int>(patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones.size());
        for (int note = 0; note < patch::kSequenceRows; ++note) {
          float y = static_cast<float>(grid.getBottom() - (note + 1) * kCell);
          int midi = seq.root + patch::sequenceRowSemitones(seq.scale, note);
          int pitch = ((midi % 12) + 12) % 12;
          bool black = pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
          g.setColour(colours::kDisplay);
          g.fillRect(static_cast<float>(grid.getX()), y, static_cast<float>(grid.getWidth()), kCell - 1.0f);
          if (note % scale_size == 0) {
            g.setColour(themed(0x0cbbbbbb)); // the root, in each octave
            g.fillRect(static_cast<float>(grid.getX()), y, static_cast<float>(grid.getWidth()), kCell - 1.0f);
          }
          else if (black) {
            g.setColour(themed(0x18000000));
            g.fillRect(static_cast<float>(grid.getX()), y, static_cast<float>(grid.getWidth()), kCell - 1.0f);
          }
          bool pointed = hover_row_ == kGrid && hover_note_ == note;
          auto chip = juce::Rectangle<float>(left() - 40.0f, y, 34.0f, kCell - 1.0f);
          g.setColour(black ? themed(0xff2a2c31) : themed(0xffd9dade));
          g.fillRoundedRectangle(chip, 2.5f);
          if (pointed) {
            g.setColour(ink);
            g.drawRoundedRectangle(chip.reduced(0.5f), 2.5f, 1.0f);
          }
          g.setColour(black ? themed(0xffc8c9cc) : themed(0xff1b1c1e));
          g.setFont(fonts::label(9.0f));
          g.drawText(juce::MidiMessage::getMidiNoteName(midi, true, pitch == 0, 3), chip, juce::Justification::centred);
        }
        // The steps past the length, and the bar lines.
        if (pattern.length < patch::kSequenceSteps) {
          g.setColour(themed(0x66191a1c));
          g.fillRect(juce::Rectangle<float>(left() + pattern.length * width, static_cast<float>(grid.getY()),
                                            (patch::kSequenceSteps - pattern.length) * width, static_cast<float>(grid.getHeight())));
        }
        for (int i = 1; i < patch::kSequenceSteps; ++i) {
          g.setColour(themed(i % bar == 0 ? 0xff3d4046 : 0xff2c2e33));
          g.fillRect(left() + i * width, static_cast<float>(grid.getY()), 1.0f, static_cast<float>(grid.getHeight()));
        }
        if (hover_row_ == kGrid && hover_step_ >= 0 && hover_note_ >= 0) {
          // Under the mouse: its row and its step faintly, the cell itself outlined, with the
          // note it would play written in it (when the cell is empty).
          float y = static_cast<float>(grid.getBottom() - (hover_note_ + 1) * kCell);
          g.setColour(ink.withAlpha(0.07f));
          g.fillRect(static_cast<float>(grid.getX()), y, static_cast<float>(grid.getWidth()), static_cast<float>(kCell));
          g.fillRect(left() + hover_step_ * width, static_cast<float>(grid.getY()), width, static_cast<float>(grid.getHeight()));
          auto cell = juce::Rectangle<float>(left() + hover_step_ * width + 1.0f, y + 1.0f, width - 1.0f, kCell - 2.0f);
          g.setColour(ink.withAlpha(0.22f));
          g.fillRoundedRectangle(cell, 3.0f);
          g.setColour(ink.withAlpha(0.9f));
          g.drawRoundedRectangle(cell.reduced(0.5f), 3.0f, 1.0f);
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
            auto box = noteBox(i, note);
            g.setColour(i < pattern.length ? ink : ink.withAlpha(0.35f));
            g.fillRoundedRectangle(box, 3.0f);
            if (box.getWidth() > 24.0f) {
              g.setColour(juce::Colours::black.withAlpha(i < pattern.length ? 0.7f : 0.4f));
              g.setFont(fonts::label(9.0f));
              g.drawText(juce::MidiMessage::getMidiNoteName(seq.root + patch::sequenceRowSemitones(seq.scale, note), true, true, 3),
                         box.withTrimmedLeft(4.0f), juce::Justification::centredLeft);
            }
          }
        }
      }

      // The sequencer, changed by `edit` and put back as one step to undo (or part of a gesture).
      // An edit in the advanced roll: what it does to the notes it is for, and nothing else
      // (automatic chords after it keep the notes they had, not voiced again from it).
      template <typename Edit>
      void changeRoll(Edit edit) {
        change([&edit](patch::Sequencer& seq) {
          patch::Sequencer before = seq;
          edit(seq);
          patch::keepOtherVoicings(seq, before);
        });
      }
      template <typename Edit>
      void change(Edit edit) {
        patch::Sequencer next = sequencer();
        edit(next);
        context_.check(context_.editor().setSequencer(next));
        repaint();
      }

      juce::String controlTip(int control) const {
        if (control == kSettingsFold)
          return settingsFolded() ? "Show the settings" : "Fold the settings away (the rows get the room)";
        if (control >= kModeTab && control < kModeTab + 3)
          return "Sequencer: the pattern of notes. Arpeggiator: the keys you hold, a step at a time. Chords: a progression of chords.";
        if (control >= kPatternTab && control < kPatternTab + patch::kSequencePatterns)
          return "Pattern " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + control - kPatternTab)) + " (right-click to copy or clear)";
        if (control >= kTriggerTab && control < kTriggerTab + 2)
          return "Transport: it plays whenever the DAW plays, from the root (a key held transposes it). Keys: only a key held runs it.";
        if (control >= kKeysTab && control < kKeysTab + 3)
          return arpeggio() ? "Held: the keys down are played. Latch: they keep playing after they are let go (until Stop)."
                            : "Transpose: the key held is the root. Fixed: any key plays it as written. Latch: it keeps playing after the "
                              "keys are let go (until Stop).";
        if (control >= kScaleKey && control < kScaleKey + 12)
          return "Set the root to " + juce::String(patch::sequenceNoteName(control - kScaleKey));
        if (control >= kArpStyleTab && control < kArpStyleTab + 6) {
          static const char* const kTips[] = { "Up: the keys from the lowest, octave by octave", "Down: from the highest",
                                               "Up & Down: up, then back down", "Random: any key each step",
                                               "As Played: in the order they went down", "Chord: all the keys together, an octave up each step" };
          return kTips[control - kArpStyleTab];
        }
        if (control >= kOctavesTab && control < kOctavesTab + 4)
          return "How many octaves the arpeggio climbs";
        if (control >= kPlayTab && control < kPlayTab + 3)
          return "Block: each chord at once. Strum: its notes one after another, low to high. Arpeggio: a note a step at a time.";
        if (control >= kVoicingTab && control < kVoicingTab + 3)
          return "Close: the chord's notes only. Root Below: its root under it. Wide: spread out.";
        if (control >= kColourTab && control < kColourTab + 3)
          return "Triads, sevenths or ninths, for every chord that does not choose its own";
        if (control >= kRowDie && control < kRowDie + kNumRows)
          return "Randomise this row";
        if (control >= kRowLength && control < kRowLength + kNumRows)
          return control == kRowLength + kGrid ? "How many steps the pattern has" : "The row's own length: it goes round on its own against the notes";
        if (control >= kRowReset && control < kRowReset + kNumRows)
          return "This row back to the defaults";
        switch (control) {
          case kPower: return "Sequencer on / off: while on, the keys play it, not the notes themselves";
          case kPlayStop:
            return context_.host().sequencerRunning() && sequencer().keys == 2 ? "Stop the latched run"
                                                                               : "Lit while it plays: from the DAW's transport, or a key held";
          case kResetTool: return "Back to the defaults: this pattern, its chords, or the whole sequencer";
          case kDieTool: return "Randomise every row of this pattern";
          case kMidiTool:
          case kExport: return "Drag onto a track to drop this pattern as MIDI. Click to save it as a file.";
          case kExpandTool:
            return expanded ? "Back to the page (right-click for the size)" : "Open the sequencer large, over the whole window (right-click for the size)";
          case kRateKnob: return "Rate: how long each step lasts (drag, or click for the list)";
          case kSwingKnob: return "Swing: how late every second step is";
          case kGateKnob: return "Gate: scales every step's length";
          case kDirectionPill:
            return "The order the steps are played in. Free Random: any step. Random Walk: a step on or back. Scatter Random: every step once a "
                   "pass, shuffled.";
          case kStepsDown: return "One step fewer";
          case kStepsUp: return "One step more";
          case kStepsValue: return "How many steps the pattern has";
          case kRootPill: return "The root the rows are named by (and played from when Keys is Fixed)";
          case kScalePill: return "The scale the rows follow";
          case kScaleDie: return "A key at random: a root and a scale";
          case kDetect:
            return listening_ ? "Click to set the root and scale from what you have played since"
                              : "Play a phrase or some chords, then click again: the root and scale are set to fit";
          case kGenerateDie:
            return arpeggio() ? "Randomise every row (the keys are the notes)" : "A new pattern in the style chosen (keeping which steps play, with Keep the rhythm)";
          case kGeneratePill: return "The shape a new pattern takes";
          case kKeepRhythm: return "Keep the rhythm: a new pattern changes the notes only, not which steps play or how long";
          case kStrumKnob: return "How far apart a strum's notes are";
          case kHumaniseKnob: return "Humanise: how loose the timing and velocity are";
          case kArpStylePill: return "The order the chord's notes are played in";
          case kSnapToggle: return "Snap to the scale: a dragged note lands only on notes of the scale; off, on any semitone";
          case kStopKey: return "Stop the latched run";
          case kTransportToggle: return "Plays with the DAW too: while the DAW plays it runs from the key's chord with no key held (a chord held takes over)";
          case kFreshToggle: return "New each pass: each time round the rows are randomised afresh (those written here are kept)";
          case kChordGenerate: return "A new progression: a shape of lengths, each chord one that often follows the last";
          case kSmoothToggle: return "Smooth voice leading: chords left on Auto move as little as they can from the one before; off, each is in root position";
          case kTriggerPill: return "What runs it (the transport, or keys) and what the keys do";
          case kAdvanced:
            return context_.layout().sequencer_advanced ? "Back to the chords as blocks"
                                                        : "Each chord's notes on a piano roll: move, add or take out notes by hand";
          default: return {};
        }
      }

      void moveIn(const juce::MouseEvent& event) {
        juce::String tip;
        auto at = event.getPosition();
        Layout lay = layout();
        int control = controlAt(at, lay);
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
          if (advancedView() && !onRollTiles(event.position) && !levelArea().contains(at))
            over_roll = rollNoteAt(event.position.y);
        }
        int over_level_chord = -1, over_level_note = -1;
        if (levelArea().contains(at) && over_chord >= 0) {
          std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
          patch::sequenceChordVoicings(sequencer(), voiced);
          over_level_chord = over_chord;
          over_level_note = levelNoteAt(over_chord, voiced[static_cast<size_t>(over_chord)].count, event.position.x);
        }
        if (over_level_chord != hover_level_chord_ || over_level_note != hover_level_note_) {
          hover_level_chord_ = over_level_chord;
          hover_level_note_ = over_level_note;
          repaint();
        }
        if (over_chord != hover_chord_ || over_edge != hover_edge_ || over_roll != hover_roll_note_ || control != hover_control_ ||
            row != hover_row_ || step != hover_step_ || note != hover_note_) {
          hover_chord_ = over_chord;
          hover_edge_ = over_edge;
          hover_roll_note_ = over_roll;
          hover_control_ = control;
          hover_row_ = row;
          hover_step_ = step;
          hover_note_ = note;
          repaint();
        }
        // The end of a note is dragged for its length.
        bool edge = (row == kGrid && !chords() && onNoteEdge(event.position, step, note)) || over_edge >= 0 ||
                    (advancedView() && onNoteEnd(event.position, rollNoteUnder(event.position)));
        setMouseCursor(edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        if (control != kNone)
          tip = controlTip(control);
        if (row >= 0) {
          const patch::Sequencer& seq = sequencer();
          const patch::SequenceStep& value = seq.current().steps[static_cast<size_t>(step)];
          juce::String where = "Step " + juce::String(step + 1) + ": ";
          switch (row) {
            case kGrid:
              if (advancedView() && over_level_chord >= 0) {
                std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
                patch::sequenceChordVoicings(seq, voiced);
                const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(over_level_chord)];
                int midi = seq.root + voicing.notes[static_cast<size_t>(juce::jlimit(0, 7, over_level_note))];
                const patch::SequenceChord& chord = seq.current().chords[static_cast<size_t>(over_level_chord)];
                tip = juce::String(patch::sequenceNoteName(midi)) + juce::String(midi / 12 - 2) + ": " +
                      (lane_chance_ ? juce::String(juce::roundToInt(chord.noteChance(over_level_note) * 100.0f)) + "% likely to play"
                                    : juce::String(juce::roundToInt(chord.level(over_level_note) * 100.0f)) + "% of the step's velocity") +
                      "  (drag; a picked note's moves all picked; shift: a ramp)";
                break;
              }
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
                    (sounding ? "  (click to pick, shift to add; drag to move, Alt copies, its end for length; double-click removes)"
                              : "  (click to add it; drag for a box round notes)") +
                    juce::String::fromUTF8("  -  arrows transpose, right-click for the tools");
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
                    juce::String::fromUTF8(patch::placedChordNumeral(seq, chord).c_str()) + "  " + juce::String(patch::placedChordName(seq, chord)) +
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
        setTooltip(tip);
      }

      void mouseExit(const juce::MouseEvent&) override {
        hover_row_ = hover_step_ = hover_note_ = hover_chord_ = hover_edge_ = hover_control_ = -1;
        hover_level_chord_ = hover_level_note_ = -1;
        hover_roll_note_ = std::numeric_limits<int>::min();
        repaint();
      }

      // A press on one of the controls.
      void press(int control) {
        auto between = [control](int first, int count) { return control >= first && control < first + count; };
        if (control == kSettingsFold) {
          bool& folded = context_.layout().sequencer_settings_folded;
          folded = !folded;
          left_scroll_ = 0.0f;
          hover_control_ = -1;
          if (onLayout)
            onLayout();
          resized();
          repaint();
          return;
        }
        if (between(kModeTab, 3)) {
          int mode = control - kModeTab;
          change([mode](patch::Sequencer& seq) { seq.mode = mode; });
          if (onLayout)
            onLayout();
          return;
        }
        if (between(kPatternTab, patch::kSequencePatterns)) {
          int index = control - kPatternTab;
          change([index](patch::Sequencer& seq) { seq.pattern = index; });
          return;
        }
        if (between(kTriggerTab, 2)) {
          bool transport = control == kTriggerTab;
          change([transport](patch::Sequencer& seq) { seq.transport = transport; });
          return;
        }
        if (between(kKeysTab, 3)) {
          int keys = control - kKeysTab;
          change([keys](patch::Sequencer& seq) { seq.keys = keys; });
          return;
        }
        if (between(kScaleKey, 12)) {
          int pitch = control - kScaleKey;
          change([pitch](patch::Sequencer& seq) { seq.root = juce::jlimit(0, 127, (seq.root / 12) * 12 + pitch); });
          return;
        }
        if (between(kArpStyleTab, 6)) {
          int style = control - kArpStyleTab;
          change([style](patch::Sequencer& seq) { seq.arp_style = style; });
          return;
        }
        if (between(kOctavesTab, 4)) {
          int octaves = control - kOctavesTab + 1;
          change([octaves](patch::Sequencer& seq) { seq.arp_octaves = octaves; });
          return;
        }
        if (between(kPlayTab, 3)) {
          int play = control - kPlayTab;
          change([play](patch::Sequencer& seq) { seq.chord_play = play; });
          if (onLayout)
            onLayout(); // the arpeggio's own settings come and go
          return;
        }
        if (between(kVoicingTab, 3)) {
          int voicing = control - kVoicingTab;
          change([voicing](patch::Sequencer& seq) { seq.voicing = voicing; });
          return;
        }
        if (between(kColourTab, 3)) {
          int which = control - kColourTab;
          change([which](patch::Sequencer& seq) { seq.colour = which; });
          return;
        }
        if (between(kRowDie, kNumRows)) {
          randomise(control - kRowDie);
          return;
        }
        if (between(kRowLength, kNumRows)) {
          if (control == kRowLength + kGrid)
            chooseSetting(kSteps);
          else
            rowLengthMenu(control - kRowLength);
          return;
        }
        if (between(kRowReset, kNumRows)) {
          resetRow(control - kRowReset);
          return;
        }
        switch (control) {
          case kChordGenerate: randomise(kGrid); break;
          case kSnapToggle:
            context_.layout().sequencer_snap = !context_.layout().sequencer_snap;
            repaint();
            break;
          case kStopKey:
            context_.host().stopSequencer();
            repaint();
            break;
          case kTransportToggle: change([](patch::Sequencer& seq) { seq.transport = !seq.transport; }); break;
          case kFreshToggle: change([](patch::Sequencer& seq) { seq.fresh = !seq.fresh; }); break;
          case kSmoothToggle: change([](patch::Sequencer& seq) { seq.smooth = !seq.smooth; }); break;
          case kTriggerPill: triggerMenu(); break;
          case kPower: change([](patch::Sequencer& seq) { seq.enabled = !seq.enabled; }); break;
          case kPlayStop:
            if (context_.host().sequencerRunning() && sequencer().keys == 2) {
              context_.host().stopSequencer();
              repaint();
            }
            break;
          case kResetTool: resetMenu(); break;
          case kDieTool: randomise(-1); break;
          case kMidiTool:
          case kExport: mode_ = kMidiDrag; break; // dragged out as a file, or clicked to save one
          case kExpandTool:
            if (onExpand)
              onExpand();
            break;
          case kRateKnob:
          case kSwingKnob:
          case kGateKnob:
          case kStrumKnob:
          case kHumaniseKnob: {
            // These are dragged (the rate a click also opens as a list).
            const patch::Sequencer& seq = sequencer();
            mode_ = 100 + control;
            drag_start_ = control == kRateKnob ? static_cast<float>(seq.rate)
                        : control == kSwingKnob ? seq.swing
                        : control == kGateKnob ? seq.gate
                        : control == kStrumKnob ? seq.strum
                                                : seq.humanise;
            context_.editor().beginGesture();
            break;
          }
          case kDirectionPill: chooseSetting(kDirection); break;
          case kStepsValue: chooseSetting(kSteps); break;
          case kStepsDown:
          case kStepsUp: {
            int by = control == kStepsUp ? 1 : -1;
            change([by](patch::Sequencer& seq) { seq.current().length = juce::jlimit(1, patch::kSequenceSteps, seq.current().length + by); });
            break;
          }
          case kRootPill: chooseSetting(kRoot); break;
          case kScalePill: chooseSetting(kScale); break;
          case kScaleDie: randomKey(); break;
          case kDetect: detectKey(); break;
          case kGenerateDie:
            if (arpeggio())
              randomise(-1);
            else
              generate();
            break;
          case kGeneratePill: chooseSetting(kGenerateStyle); break;
          case kKeepRhythm:
            keep_rhythm_ = !keep_rhythm_;
            repaint();
            break;
          case kArpStylePill: chooseSetting(kArpStyle); break;
          case kAdvanced: toggleAdvanced(); break;
          default: break;
        }
      }

      void downIn(const juce::MouseEvent& event) {
        mode_ = -1;
        auto at = event.getPosition();
        Layout lay = layout();
        int control = controlAt(at, lay);
        if (event.mods.isPopupMenu()) {
          if (advancedView() && rowArea(kGrid).contains(at)) {
            // The roll's tools, for the notes picked (a note right-clicked is picked first).
            grabKeyboardFocus();
            patch::NoteRef ref = rollNoteUnder(event.position);
            int hit = chordAt(event.position.x);
            if (ref.chord >= 0 && !isPicked(ref))
              selection_ = { ref };
            else if (ref.chord < 0 && hit >= 0) {
              // Bare space over a chord none of the picked notes are in: the tools are for it.
              bool in_it = false;
              for (const patch::NoteRef& picked : patch::validNotes(sequencer(), selection_))
                in_it = in_it || picked.chord == hit;
              if (!in_it)
                selection_.clear();
            }
            if (hit >= 0)
              selected_chord_ = hit;
            repaint();
            rollMenu(hit, event.position);
            return;
          }
          if (chords() && rowArea(kGrid).contains(at)) {
            int hit = chordAt(event.position.x);
            if (hit >= 0)
              chordMenu(hit);
            return;
          }
          if (control == kExpandTool && onSizeMenu)
            onSizeMenu(localAreaToGlobal(lay.at[kExpandTool]));
          if (control >= kPatternTab && control < kPatternTab + patch::kSequencePatterns)
            patternMenu(control - kPatternTab);
          for (int row = kOctave; row < kNumRows; ++row) {
            auto area = rowArea(row);
            if (area.contains(at) || juce::Rectangle<int>(side() + kGap, area.getY(), kLabels, area.getHeight()).contains(at))
              rowLengthMenu(row);
          }
          return;
        }
        if (control != kNone) {
          press(control);
          return;
        }
        if (advancedView()) {
          for (bool chance : { false, true })
            if (laneTab(chance).contains(at)) {
              lane_chance_ = chance;
              repaint();
              return;
            }
        }
        if (levelArea().contains(at)) {
          int hit = chordAt(event.position.x);
          if (hit >= 0) {
            std::vector<patch::ChordNote> notes = patch::chordNoteList(sequencer(), hit);
            int count = static_cast<int>(notes.size());
            if (count > 0) {
              mode_ = kLevelDrag;
              drag_chord_ = selected_chord_ = hit;
              drag_note_from_ = levelNoteAt(hit, count, event.position.x);
              const patch::ChordNote& under = notes[static_cast<size_t>(juce::jlimit(0, count - 1, drag_note_from_))];
              drag_ref_ = { hit, under.note };
              drag_before_ = sequencer();
              drag_level_ = lane_chance_ ? under.chance : under.level;
              // A picked note's stem moves every picked note's with it (shift: a ramp to it).
              lane_group_ = isPicked(drag_ref_) && patch::validNotes(sequencer(), selection_).size() > 1;
              drag_picked_ = patch::validNotes(sequencer(), selection_);
              if (!lane_group_ && !event.mods.isShiftDown())
                selection_ = { drag_ref_ };
              context_.editor().beginGesture();
              setLaneAt(event.position.y, event.mods.isShiftDown());
            }
          }
          return;
        }
        if (advancedView() && rowArea(kGrid).contains(at)) {
          grabKeyboardFocus();
          int hit = chordAt(event.position.x);
          if (onRollTiles(event.position)) {
            // A tile: that chord chosen, its notes picked (shift: added to those picked).
            if (hit >= 0) {
              patch::NoteSelection keep = event.mods.isShiftDown() ? selection_ : patch::NoteSelection();
              pickChords({ hit });
              if (event.mods.isShiftDown()) {
                keep.insert(keep.end(), selection_.begin(), selection_.end());
                selection_ = patch::validNotes(sequencer(), keep);
              }
            }
            else
              addChord(stepAt(event.position.x), false);
            return;
          }
          patch::NoteRef ref = rollNoteUnder(event.position);
          if (ref.chord >= 0) {
            selected_chord_ = ref.chord;
            if (event.mods.isShiftDown()) {
              // Shift: picked or unpicked, nothing moves.
              if (isPicked(ref))
                selection_.erase(std::find(selection_.begin(), selection_.end(), ref));
              else
                selection_.push_back(ref);
              repaint();
              return;
            }
            if (!isPicked(ref))
              selection_ = { ref };
            // Dragged: moved (its end: lengthened; Alt: copied), every picked note with it.
            mode_ = kNoteDrag;
            drag_ref_ = drag_now_ = ref;
            drag_before_ = sequencer();
            drag_picked_ = patch::validNotes(drag_before_, selection_);
            if (std::find(drag_picked_.begin(), drag_picked_.end(), ref) == drag_picked_.end())
              drag_picked_ = { ref };
            drag_resize_ = onNoteEnd(event.position, ref);
            drag_copy_ = event.mods.isAltDown() && !drag_resize_;
            drag_moved_ = false;
            repaint();
            return;
          }
          // Empty: a click adds a note (or starts a chord); a drag draws a box round notes.
          mode_ = kRollPress;
          press_at_ = event.position;
          press_chord_ = hit;
          marquee_base_ = event.mods.isShiftDown() ? selection_ : patch::NoteSelection();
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
        if (voiceArea().contains(at)) {
          // The voice leading: a click chooses the chord there.
          int hit = chordAt(event.position.x);
          if (hit >= 0)
            openPanel(hit);
          return;
        }
        bool arp = arpeggio();
        for (int row = 0; row < kNumRows; ++row) {
          if ((arp && row == kGrid) || !rowArea(row).contains(at))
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
      void dragIn(const juce::MouseEvent& event) {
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
        if (mode_ == kLevelDrag) {
          setLaneAt(event.position.y, event.mods.isShiftDown());
          return;
        }
        if (mode_ == kRollPress) {
          if (event.getDistanceFromDragStart() < 4)
            return;
          mode_ = kMarquee;
        }
        if (mode_ == kMarquee) {
          // Everything the box covers (with what was picked before, shift held).
          marquee_ = juce::Rectangle<float>(press_at_, event.position);
          float width = stepWidth();
          float from = (marquee_.getX() - left()) / width, to = (marquee_.getRight() - left()) / width;
          int high = rollNoteAt(marquee_.getY()), low = rollNoteAt(marquee_.getBottom());
          patch::NoteSelection picked = marquee_base_;
          for (const patch::NoteRef& ref : patch::notesInBox(sequencer(), from, to, low, high))
            picked.push_back(ref);
          selection_ = patch::validNotes(sequencer(), picked);
          repaint();
          return;
        }
        if (mode_ == kNoteDrag) {
          if (!drag_moved_ && event.getDistanceFromDragStart() < 3)
            return;
          if (!drag_moved_) {
            drag_moved_ = true;
            context_.editor().beginGesture();
          }
          dragNotes(event);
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
          int end = juce::roundToInt((event.position.x - left()) / stepWidth());
          int length = juce::jlimit(1, nextChordStart(start) - start, end - start);
          change([start, length](patch::Sequencer& seq) { seq.current().chords[static_cast<size_t>(start)].length = length; });
          return;
        }
        if (mode_ >= 100 && mode_ < 200) {
          int which = mode_ - 100;
          if (which == kRateKnob) {
            // A step of the list every 12 pixels.
            const graph::ParamSpec* rate = stepsSpec("rate");
            int most = rate ? juce::roundToInt(rate->max) : 0;
            int value = juce::jlimit(0, most, juce::roundToInt(drag_start_ - event.getDistanceFromDragStartY() / 12.0f));
            if (value != sequencer().rate)
              change([value](patch::Sequencer& seq) { seq.rate = value; });
            return;
          }
          // 160 pixels for the whole range.
          float range = which == kGateKnob ? 1.9f : which == kStrumKnob ? 0.08f : 1.0f;
          float value = drag_start_ - event.getDistanceFromDragStartY() / 160.0f * range;
          change([value, which](patch::Sequencer& seq) {
            switch (which) {
              case kSwingKnob: seq.swing = juce::jlimit(0.0f, 1.0f, value); break;
              case kGateKnob: seq.gate = juce::jlimit(0.1f, 2.0f, value); break;
              case kStrumKnob: seq.strum = juce::jlimit(0.0f, 0.08f, value); break;
              default: seq.humanise = juce::jlimit(0.0f, 1.0f, value); break;
            }
          });
        }
        else if (mode_ >= 0)
          apply(event);
      }
      void upIn(const juce::MouseEvent& event) {
        if (mode_ == kRollPress) {
          // A click on the roll's bare space: a note added there (picked), or a chord started.
          mode_ = -1;
          int chord = press_chord_;
          if (chord < 0) {
            addChord(stepAt(press_at_.x), false);
            return;
          }
          int note = rollNoteAt(press_at_.y); // the row clicked: a note off the scale can be placed
          std::vector<patch::ChordNote> notes = patch::chordNoteList(sequencer(), chord);
          bool there = std::any_of(notes.begin(), notes.end(), [note](const patch::ChordNote& n) { return n.note == note; });
          if (!there && static_cast<int>(notes.size()) < patch::kMaxChordNotes) {
            changeRoll([chord, note](patch::Sequencer& seq) {
              std::vector<patch::ChordNote> list = patch::chordNoteList(seq, chord);
              list.push_back({ note });
              patch::setChordNoteList(seq, chord, list);
            });
            if (event.mods.isShiftDown())
              selection_.push_back({ chord, note });
            else
              selection_ = { { chord, note } };
          }
          else if (!event.mods.isShiftDown())
            selection_.clear();
          selected_chord_ = chord;
          repaint();
          return;
        }
        if (mode_ == kMarquee) {
          mode_ = -1;
          marquee_ = {};
          repaint();
          return;
        }
        if (mode_ == kNoteDrag) {
          mode_ = -1;
          if (drag_moved_)
            context_.editor().endGesture();
          drag_moved_ = false;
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
        int was = mode_;
        mode_ = -1;
        if (was == kMidiDrag)
          saveMidi(); // a click, not a drag
        else if (was >= 0 && was != kMidiDragged)
          context_.editor().endGesture();
        // The rate, clicked rather than dragged: its list.
        if (was == 100 + kRateKnob && !event.mouseWasDraggedSinceMouseDown())
          chooseSetting(kRate);
        repaint();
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
        // The host moved on, or changed its tempo or time signature: shown at once.
        juce::String readout = positionText() + "|" + bpmText() + "|" + meterText();
        if (readout != shown_readout_) {
          bool meter_changed = shown_readout_.fromFirstOccurrenceOf("|", false, false) != readout.fromFirstOccurrenceOf("|", false, false);
          shown_readout_ = readout;
          repaint(0, 0, getWidth(), kTopBar);
          if (meter_changed)
            repaint(); // bar lines follow the meter
        }
        int now = context_.host().sequencerStep();
        bool running = context_.host().sequencerRunning();
        if (arpeggio()) {
          bool example = false;
          std::vector<int> keys = arpKeys(example);
          int offset = context_.host().sequencerArpOffset();
          if (keys != shown_arp_ || offset != shown_offset_) {
            shown_arp_ = keys;
            shown_offset_ = offset;
            repaint();
          }
        }
        if (now != playing_ || running != running_) {
          playing_ = now;
          running_ = running;
          repaint();
        }
      }

    private:
      static constexpr int kMidiDrag = 200, kMidiDragged = 201, kChordEdge = 300, kChordMove = 301, kNoteMove = 302, kLevelDrag = 303;
      static constexpr int kRollPress = 304, kMarquee = 305, kNoteDrag = 306;
      // The lane under the roll dragged to the height of y: the note's velocity (or chance),
      // every picked note's moving with it, or (shift) a ramp from the first picked to it.
      void setLaneAt(float y, bool ramp) {
        auto area = levelArea().toFloat();
        float value = juce::jlimit(0.0f, 1.0f, (area.getBottom() - 5.0f - y) / std::max(1.0f, area.getHeight() - 14.0f));
        patch::NoteSelection picked = lane_group_ || ramp ? drag_picked_ : patch::NoteSelection{ drag_ref_ };
        if (ramp && std::find(picked.begin(), picked.end(), drag_ref_) == picked.end())
          picked.push_back(drag_ref_);
        patch::Sequencer before = drag_before_;
        patch::NoteRef dragged = drag_ref_;
        bool chance = lane_chance_;
        float from = drag_level_;
        changeRoll([=](patch::Sequencer& seq) {
          seq = before;
          if (chance) {
            if (ramp) {
              // Chance has no ramp of its own: the picked notes all take it.
              patch::setNoteChances(seq, picked, value);
              return;
            }
            patch::setNoteChances(seq, picked, value);
            return;
          }
          if (ramp) {
            // From the first picked note's level (as it was) to this one.
            patch::NoteSelection ordered = patch::orderedByTime(before, picked);
            float first = 1.0f;
            if (!ordered.empty())
              for (const patch::ChordNote& n : patch::chordNoteList(before, ordered.front().chord))
                if (n.note == ordered.front().note)
                  first = n.level;
            patch::setNoteLevels(seq, picked, value, first);
          }
          else if (picked.size() > 1)
            patch::offsetNoteLevels(seq, before, picked, value - from);
          else
            patch::setNoteLevels(seq, { dragged }, value);
        });
      }
      // The picked notes dragged: up or down by rows (snapped to the scale when Snap is on;
      // Alt copies them there), along by steps (Cmd: quarter steps), or by an end for length.
      void dragNotes(const juce::MouseEvent& event) {
        float width = stepWidth();
        float along = (event.position.x - event.mouseDownPosition.x) / width;
        bool fine = event.mods.isCommandDown();
        float steps = fine ? std::round(along * 4.0f) / 4.0f : std::round(along);
        int rows = static_cast<int>(std::lround((event.mouseDownPosition.y - event.position.y) / kRollCell));
        bool snap = context_.layout().sequencer_snap;
        patch::Sequencer before = drag_before_;
        patch::NoteSelection picked = drag_picked_; // as they were when the drag began, every move
        patch::NoteRef dragged = drag_ref_;
        patch::NoteSelection now = picked;
        patch::NoteRef dragged_now = dragged;
        bool resize = drag_resize_, copy = drag_copy_;
        change([&](patch::Sequencer& seq) {
          seq = before;
          if (resize) {
            patch::setNoteTiming(seq, before, picked, dragged, 0.0f, steps);
            patch::keepOtherVoicings(seq, before);
            return;
          }
          if (copy) {
            patch::NoteSelection added;
            if (rows != 0 && patch::copyNotesBy(seq, picked, rows, added)) {
              now = added;
              dragged_now = { dragged.chord, dragged.note + rows };
            }
            patch::keepOtherVoicings(seq, before);
            return;
          }
          if (rows != 0) {
            patch::NoteSelection moved;
            patch::Sequencer shifted = seq;
            if (patch::shiftNotes(shifted, picked, rows, snap, moved)) {
              // Where the dragged note went: it is the moved note of its chord at the same place.
              int target = snap ? patch::nearestInScale(seq, dragged.note + rows) : dragged.note + rows;
              seq = shifted;
              now = moved;
              dragged_now = { dragged.chord, target };
            }
          }
          if (steps != 0.0f) {
            patch::Sequencer moved_in_pitch = seq;
            patch::setNoteTiming(seq, moved_in_pitch, now, dragged_now, steps, 0.0f);
          }
          patch::keepOtherVoicings(seq, before); // nothing else in the progression moves
        });
        selection_ = patch::validNotes(sequencer(), now);
        drag_now_ = dragged_now;
        repaint();
      }

      // The note being levelled (drag_note_from_ of drag_chord_) to the height of y.
      void setLevelAt(float y) {
        auto area = levelArea().toFloat();
        float level = juce::jlimit(0.0f, 1.0f, (area.getBottom() - 5.0f - y) / std::max(1.0f, area.getHeight() - 14.0f));
        int start = drag_chord_, note = juce::jlimit(0, 7, drag_note_from_);
        change([start, note, level](patch::Sequencer& seq) { seq.current().chords[static_cast<size_t>(start)].levels[static_cast<size_t>(note)] = level; });
      }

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
        // Notes placed by hand keep their places in the scale.
        patch::refitPlacedNotes(seq, old_scale);
        patch::Sequencer before = seq;
        before.scale = old_scale;
        bool was = patch::sequenceChromatic(before), now = patch::sequenceChromatic(seq);
        if (was == now)
          return;
        const std::vector<int>& notes = patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones;
        for (patch::SequencePattern& every : seq.patterns)
        for (patch::SequenceChord& chord : every.chords) {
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
      // The advanced roll's tools: for the notes picked, else the chord clicked (`hit`).
      void rollMenu(int hit, juce::Point<float> at) {
        const patch::Sequencer& seq = sequencer();
        patch::NoteSelection notes = toolNotes();
        std::vector<int> chords = toolChords();
        bool any = !notes.empty();
        bool has_chord = hit >= 0 || !chords.empty();
        int chord = hit >= 0 ? hit : (chords.empty() ? -1 : chords.front());
        juce::PopupMenu menu;
        juce::String heading = !selection_.empty() ? juce::String(patch::validNotes(seq, selection_).size()) + " notes picked in " +
                                                         juce::String(chords.size()) + (chords.size() == 1 ? " chord" : " chords")
                               : chord >= 0 ? juce::String(patch::placedChordName(seq, seq.current().chords[static_cast<size_t>(chord)]))
                                            : juce::String("Chords");
        menu.addSectionHeader(heading);
        menu.addItem(1, "Select All", true, false);
        menu.addItem(2, "Copy", any);
        menu.addItem(3, "Cut", any);
        menu.addItem(4, "Paste", !clipboard_.empty() && has_chord);
        menu.addItem(5, "Duplicate", has_chord);
        menu.addItem(6, "Delete", any);
        menu.addSeparator();
        juce::PopupMenu transpose;
        transpose.addItem(10, juce::String::fromUTF8("Up a Scale Step  (\xe2\x86\x91)"), any);
        transpose.addItem(11, juce::String::fromUTF8("Down a Scale Step  (\xe2\x86\x93)"), any);
        transpose.addItem(12, juce::String::fromUTF8("Up a Semitone  (Alt \xe2\x86\x91)"), any);
        transpose.addItem(13, juce::String::fromUTF8("Down a Semitone  (Alt \xe2\x86\x93)"), any);
        transpose.addItem(14, juce::String::fromUTF8("Up an Octave  (Shift \xe2\x86\x91)"), any);
        transpose.addItem(15, juce::String::fromUTF8("Down an Octave  (Shift \xe2\x86\x93)"), any);
        transpose.addItem(22, "Fit to Scale", any);
        menu.addSubMenu("Transpose", transpose, any);
        juce::PopupMenu harmony;
        harmony.addItem(20, "Invert Up  (I)", has_chord);
        harmony.addItem(21, "Invert Down  (Shift I)", has_chord);
        harmony.addItem(23, "Voice-lead from the Chord Before", has_chord);
        juce::PopupMenu voicings;
        static const char* const kVoicings[] = { "Close", "Open", "Drop 2", "Drop 3", "Drop 2 + 4", "Spread" };
        for (int i = 0; i < 6; ++i)
          voicings.addItem(30 + i, kVoicings[i], has_chord);
        harmony.addSubMenu("Voicing", voicings, has_chord);
        juce::PopupMenu tones;
        static const char* const kTones[] = { "Add 6th", "Add 7th", "Add 9th", "Sus2", "Sus4", "Triad Only" };
        for (int i = 0; i < 6; ++i)
          tones.addItem(40 + i, kTones[i], has_chord);
        harmony.addSubMenu("Chord Tones", tones, has_chord);
        juce::PopupMenu intervals;
        static const char* const kIntervals[] = { "A Third Above", "A Fourth Above", "A Fifth Above", "An Octave Above", "An Octave Below" };
        for (int i = 0; i < 5; ++i)
          intervals.addItem(50 + i, kIntervals[i], any);
        harmony.addSubMenu("Add Interval", intervals, any);
        std::vector<patch::ChordSubstitute> swaps = chord >= 0 ? patch::chordSubstitutes(seq, chord) : std::vector<patch::ChordSubstitute>();
        juce::PopupMenu substitutes;
        for (size_t i = 0; i < swaps.size() && i < 20; ++i)
          substitutes.addItem(60 + static_cast<int>(i), juce::String(swaps[i].name) + juce::String::fromUTF8("  \xe2\x80\x94  ") + juce::String(swaps[i].kind));
        harmony.addSubMenu("Substitute", substitutes, !swaps.empty());
        menu.addSubMenu("Chord", harmony, has_chord);
        juce::PopupMenu timing;
        static const float kStrums[] = { 0.125f, 0.25f, 0.5f };
        static const char* const kStrumNames[] = { "Tight", "Medium", "Wide" };
        static const char* const kDirections[] = { "Strum Up", "Strum Down", "Strum Alternating" };
        for (int d = 0; d < 3; ++d) {
          juce::PopupMenu strum;
          for (int a = 0; a < 3; ++a)
            strum.addItem(100 + d * 3 + a, kStrumNames[a], has_chord);
          timing.addSubMenu(kDirections[d], strum, has_chord);
        }
        juce::PopupMenu humanise;
        humanise.addItem(110, "Light", has_chord);
        humanise.addItem(111, "Medium", has_chord);
        humanise.addItem(112, "Heavy", has_chord);
        timing.addSubMenu("Humanise", humanise, has_chord);
        timing.addItem(113, "Reset Timing", has_chord);
        timing.addSeparator();
        timing.addItem(114, "Split Chord  (Cmd E)", has_chord);
        timing.addItem(115, "Join with the Next  (Cmd J)", has_chord);
        timing.addItem(116, "Legato  (Cmd L)", has_chord);
        timing.addSeparator();
        timing.addItem(0, juce::String::fromUTF8("\xe2\x86\x90 \xe2\x86\x92 move a step (Alt: a quarter), Shift: length"), false);
        menu.addSubMenu("Timing", timing, has_chord);
        juce::PopupMenu velocity;
        velocity.addItem(120, "Ramp Up", any);
        velocity.addItem(121, "Ramp Down", any);
        velocity.addItem(122, "Full", any);
        velocity.addItem(123, "Three Quarters", any);
        velocity.addItem(124, "Half", any);
        menu.addSubMenu("Velocity", velocity, any);
        juce::PopupMenu chance;
        static const int kChances[] = { 100, 75, 50, 25 };
        for (int i = 0; i < 4; ++i)
          chance.addItem(130 + i, juce::String(kChances[i]) + "%", any);
        menu.addSubMenu("Chance", chance, any);
        juce::PopupMenu rhythm;
        int current_rhythm = chord >= 0 ? seq.current().chords[static_cast<size_t>(chord)].rhythm : 0;
        for (size_t i = 0; i < patch::sequenceRhythms().size(); ++i)
          rhythm.addItem(140 + static_cast<int>(i), patch::sequenceRhythms()[i].name, has_chord, static_cast<int>(i) == current_rhythm);
        menu.addSubMenu("Rhythm", rhythm, has_chord);
        juce::PopupMenu ideas;
        static const char* const kArps[] = { "Arpeggiate Up", "Arpeggiate Down", "Arpeggiate Up, Held", "Arpeggiate Down, Held", "Arpeggiate at Random" };
        for (int i = 0; i < 5; ++i)
          ideas.addItem(160 + i, kArps[i], has_chord);
        ideas.addSeparator();
        ideas.addItem(170, "Passing Notes to the Next Chord", has_chord);
        ideas.addItem(171, "Add the Bass", has_chord);
        ideas.addItem(172, "Add a Top Line", has_chord);
        menu.addSubMenu("Ideas", ideas, has_chord);
        menu.addSeparator();
        bool placed = chord >= 0 && seq.current().chords[static_cast<size_t>(chord)].note_count > 0;
        menu.addItem(80, "Automatic Notes", placed);
        menu.addItem(81, "Remove Chord", chord >= 0);
        menu.addItem(82, "Remove All Chords", !patch::chordStarts(seq).empty());
        show(menu, juce::Rectangle<int>(at.toInt(), at.toInt() + juce::Point<int>(1, 1)), [this, notes, chords, chord, swaps](int result) {
          applyRollTool(result, notes, chords, chord, swaps);
        });
      }
      void applyRollTool(int result, const patch::NoteSelection& notes, const std::vector<int>& chords, int chord,
                         const std::vector<patch::ChordSubstitute>& swaps) {
        unsigned seed = tool_seed_++;
        patch::NoteSelection now = notes;
        bool reshaped = false; // the chords' notes changed: pick them all again
        if (result == 1) {
          selection_ = patch::allChordNotes(sequencer());
          repaint();
          return;
        }
        if (result == 2 || result == 3) {
          clipboard_ = patch::copyNotes(sequencer(), notes);
          if (result == 2)
            return;
        }
        if (result == 4) {
          patch::ChordClipboard clip = clipboard_;
          int target = chord;
          changeRoll([&now, clip, target](patch::Sequencer& seq) { now = patch::pasteNotes(seq, clip, target); });
          selection_ = now;
          repaint();
          return;
        }
        if (result == 5) {
          std::vector<int> placed;
          std::vector<int> which = chords.empty() && chord >= 0 ? std::vector<int>{ chord } : chords;
          changeRoll([&placed, which](patch::Sequencer& seq) { placed = patch::duplicateChords(seq, which); });
          pickChords(placed);
          return;
        }
        std::vector<int> which = chords.empty() && chord >= 0 ? std::vector<int>{ chord } : chords;
        changeRoll([&](patch::Sequencer& seq) {
          if (result == 3 || result == 6) {
            patch::deleteNotes(seq, notes);
            now.clear();
          }
          else if (result >= 10 && result <= 15) {
            patch::Transpose how = result <= 11 ? patch::Transpose::kScaleStep : result <= 13 ? patch::Transpose::kSemitone : patch::Transpose::kOctave;
            if (!patch::transposeNotes(seq, notes, how, result % 2 == 0 ? 1 : -1, now))
              now = notes;
          }
          else if (result == 20 || result == 21) {
            patch::invertChords(seq, which, result == 20 ? 1 : -1);
            reshaped = true;
          }
          else if (result == 22) {
            patch::fitToScale(seq, notes);
            reshaped = true;
          }
          else if (result == 23) {
            patch::voiceLeadChords(seq, which);
            reshaped = true;
          }
          else if (result >= 30 && result <= 35) {
            patch::voiceChords(seq, which, static_cast<patch::Voicing>(result - 30));
            reshaped = true;
          }
          else if (result >= 40 && result <= 45) {
            patch::setChordTone(seq, which, static_cast<patch::ChordTone>(result - 40));
            reshaped = true;
          }
          else if (result >= 50 && result <= 54) {
            patch::NoteSelection added;
            patch::addInterval(seq, notes, static_cast<patch::Interval>(result - 50), added);
            now.insert(now.end(), added.begin(), added.end());
          }
          else if (result >= 60 && result < 80) {
            size_t index = static_cast<size_t>(result - 60);
            if (index < swaps.size() && chord >= 0)
              patch::applySubstitute(seq, chord, swaps[index]);
            which = { chord };
            reshaped = true;
          }
          else if (result == 80 && chord >= 0) {
            patch::makeAutomatic(seq.current().chords[static_cast<size_t>(chord)]);
            which = { chord };
            reshaped = true;
          }
          else if (result == 81 && chord >= 0) {
            seq.current().chords[static_cast<size_t>(chord)] = {};
            now.clear();
          }
          else if (result == 82) {
            seq.current().chords = {};
            now.clear();
          }
          else if (result >= 100 && result <= 108) {
            static const float kStrums[] = { 0.125f, 0.25f, 0.5f };
            patch::strumChords(seq, which, static_cast<patch::Strum>((result - 100) / 3), kStrums[(result - 100) % 3]);
          }
          else if (result >= 110 && result <= 112) {
            static const float kAmounts[] = { 0.3f, 0.6f, 1.0f };
            patch::humaniseChords(seq, which, kAmounts[result - 110], seed);
          }
          else if (result == 113)
            patch::resetTiming(seq, which);
          else if (result == 114) {
            for (auto it = which.rbegin(); it != which.rend(); ++it)
              patch::splitChord(seq, *it);
          }
          else if (result == 115)
            patch::joinChords(seq, which);
          else if (result == 116)
            patch::legatoChords(seq, which);
          else if (result == 120 || result == 121)
            patch::setNoteLevels(seq, notes, result == 120 ? 1.0f : 0.4f, result == 120 ? 0.4f : 1.0f);
          else if (result >= 122 && result <= 124) {
            static const float kLevels[] = { 1.0f, 0.75f, 0.5f };
            patch::setNoteLevels(seq, notes, kLevels[result - 122]);
          }
          else if (result >= 130 && result <= 133) {
            static const float kChances[] = { 1.0f, 0.75f, 0.5f, 0.25f };
            patch::setNoteChances(seq, notes, kChances[result - 130]);
          }
          else if (result >= 140 && result < 160)
            patch::setChordRhythm(seq, which, result - 140);
          else if (result >= 160 && result <= 164)
            patch::arpeggiateChords(seq, which, static_cast<patch::Arpeggio>(result - 160), seed);
          else if (result == 170) {
            patch::connectChords(seq, which);
            reshaped = true;
          }
          else if (result == 171) {
            patch::addBass(seq, which);
            reshaped = true;
          }
          else if (result == 172) {
            patch::addTopLine(seq, which, seed);
            reshaped = true;
          }
        });
        if (reshaped)
          pickChords(which);
        else {
          selection_ = patch::validNotes(sequencer(), now);
          repaint();
        }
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
                patch::makeAutomatic(seq.current().chords[static_cast<size_t>(start)]);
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
        // A second click always stops listening: it sets the key if enough was heard.
        listening_ = false;
        repaint();
        int key = 0;
        bool minor = false;
        if (!context_.host().detectedKey(key, minor)) {
          if (context_.report)
            context_.report("Not enough was played to tell the key: click Detect, play a phrase or some chords, then click again");
          return;
        }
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
        float along = (event.position.x - (left() + step * stepWidth())) / stepWidth();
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
      // A row of the pattern shown back to the defaults (the grid: its notes, or its chords).
      void resetRow(int row) {
        change([row](patch::Sequencer& seq) {
          patch::SequencePattern& pattern = seq.current();
          const patch::SequencePattern fresh;
          if (row == kGrid) {
            if (seq.mode == 2)
              pattern.chords = patch::defaultSequenceChords();
            else
              for (size_t i = 0; i < pattern.steps.size(); ++i)
                pattern.steps[i].notes = fresh.steps[i].notes;
            return;
          }
          pattern.row_length[static_cast<size_t>(row - 1)] = 0;
          for (size_t i = 0; i < pattern.steps.size(); ++i) {
            patch::SequenceStep& step = pattern.steps[i];
            const patch::SequenceStep& was = fresh.steps[i];
            switch (row) {
              case kOctave: step.octave = was.octave; break;
              case kVelocity: step.velocity = was.velocity; break;
              case kGate: step.gate = was.gate; break;
              case kRepeat: step.repeat = was.repeat; break;
              default: step.chance = was.chance; break;
            }
          }
        });
      }
      // A key at random: a root in the octave the root is in, and a scale.
      void randomKey() {
        std::mt19937 engine(std::random_device{}());
        const auto& scales = patch::sequenceScales();
        std::vector<int> choices;
        for (int i = 0; i < static_cast<int>(scales.size()); ++i)
          if (juce::String(scales[static_cast<size_t>(i)].name) != "Chromatic")
            choices.push_back(i);
        if (choices.empty())
          return;
        int pitch = static_cast<int>(engine() % 12u);
        int scale = choices[static_cast<size_t>(engine() % choices.size())];
        change([pitch, scale](patch::Sequencer& seq) {
          seq.root = juce::jlimit(0, 127, (seq.root / 12) * 12 + pitch);
          int old = seq.scale;
          seq.scale = scale;
          keepChords(seq, old);
        });
      }
      // A new pattern in the style chosen: a shape for its notes over the steps, rests here and
      // there, and lengths and accents; with Keep the rhythm only the notes change.
      void generate() {
        std::mt19937 engine(std::random_device{}());
        std::uniform_real_distribution<float> next(0.0f, 1.0f);
        int style = generate_style_;
        bool keep = keep_rhythm_;
        change([&](patch::Sequencer& seq) {
          patch::SequencePattern& pattern = seq.current();
          int length = std::max(1, pattern.length);
          int scale_size = static_cast<int>(patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones.size());
          float top = static_cast<float>(std::min(patch::kSequenceRows - 1, scale_size + scale_size / 2)); // an octave and a half
          for (int i = 0; i < patch::kSequenceSteps; ++i) {
            patch::SequenceStep& step = pattern.steps[static_cast<size_t>(i)];
            bool sounds = keep ? step.notes != 0 : next(engine) >= (i % 4 == 0 ? 0.05f : 0.25f);
            float along = length > 1 ? static_cast<float>(i % length) / static_cast<float>(length - 1) : 0.0f;
            float jitter = (next(engine) - 0.5f) * 2.0f;
            float place = 0.0f;
            switch (style) {
              case 1: place = along * top + jitter; break; // rising
              case 2: place = (1.0f - along) * top + jitter; break; // falling
              case 3: place = std::sin(along * juce::MathConstants<float>::pi) * top + jitter; break; // arch
              case 4: { // pedal: mostly the root, now and then the fifth or the octave
                float pick = next(engine);
                place = pick < 0.6f ? 0.0f : pick < 0.8f ? std::round(static_cast<float>(scale_size) * 4.0f / 7.0f) : static_cast<float>(scale_size);
                break;
              }
              case 5: place = i % 2 == 0 ? next(engine) * 2.0f : top - next(engine) * 3.0f; break; // leaps
              default: place = next(engine) * top; break;
            }
            int row = juce::jlimit(0, patch::kSequenceRows - 1, juce::roundToInt(place));
            step.notes = sounds ? 1u << row : 0u;
            if (!keep) {
              step.gate = next(engine) < 0.15f ? 1.5f : 0.3f + 0.6f * next(engine);
              step.velocity = (i % 4 == 0 ? 0.85f : 0.55f) + 0.15f * next(engine);
            }
          }
        });
      }
      void show(juce::PopupMenu& menu, juce::Rectangle<int> under, std::function<void(int)> chosen) {
        juce::Component::SafePointer<Notes> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(onScreen(under))),
                           [safe, chosen](int result) {
                             if (safe && result > 0)
                               chosen(result);
                           });
      }
      // What runs it, and what the keys do, in one list (Chords mode's Key section).
      void triggerMenu() {
        const patch::Sequencer& seq = sequencer();
        juce::PopupMenu menu;
        menu.addSectionHeader("Trigger");
        menu.addItem(1, "Transport", true, seq.transport);
        menu.addItem(2, "Keys", true, !seq.transport);
        menu.addSectionHeader("Keys");
        menu.addItem(11, "Transpose", true, seq.keys == 0);
        menu.addItem(12, "Fixed", true, seq.keys == 1);
        menu.addItem(13, "Latch", true, seq.keys == 2);
        show(menu, layout().at[kTriggerPill], [this](int result) {
          change([result](patch::Sequencer& next) {
            if (result <= 2)
              next.transport = result == 1;
            else
              next.keys = result - 11;
          });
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
            for (int i = 0; i < 6; ++i)
              menu.addItem(i + 1, kGenerateStyles[i], true, i == generate_style_);
            break;
        }
        show(menu, setting(which), [this, which](int result) {
          if (which == kGenerateStyle) {
            generate_style_ = result - 1;
            repaint();
            return;
          }
          change([which, result](patch::Sequencer& seq) {
            switch (which) {
              case kRate: seq.rate = result - 1; break;
              case kSteps: seq.current().length = result; break;
              case kDirection: seq.direction = result - 1; break;
              case kRoot: seq.root = result - 1; break;
              case kScale: {
                int old = seq.scale;
                seq.scale = result - 1;
                keepChords(seq, old);
                break;
              }
              default: seq.arp_style = result - 1; break;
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
        show(menu, rowArea(row).withWidth(120).withX(labelX()), [this, row](int result) {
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
      int mode_ = -1; // the row being dragged in (or 100 + a knob)
      int drag_step_ = 0;
      bool drawing_ = true;
      bool from_edge_ = false;
      float drag_start_ = 0.0f;
      int playing_ = -1;
      bool running_ = false;
      int hover_row_ = -1, hover_step_ = -1, hover_note_ = -1, hover_control_ = -1;
      int hover_chord_ = -1, hover_edge_ = -1;
      int hover_roll_note_ = std::numeric_limits<int>::min();
      juce::String shown_readout_;
      int drag_note_from_ = 0, drag_note_to_ = 0;
      bool moved_note_ = false;
      int drag_chord_ = -1;
      int move_target_ = -1; // where a chord being dragged would land
      int selected_chord_ = -1;
      // ---- The advanced roll ----
      patch::NoteSelection selection_; // the notes picked
      patch::ChordClipboard clipboard_;
      patch::Sequencer drag_before_; // the pattern as a drag began
      patch::NoteRef drag_ref_, drag_now_; // the note dragged, and where it is now
      patch::NoteSelection drag_picked_; // the notes being dragged, as they were when it began
      bool drag_resize_ = false, drag_copy_ = false, drag_moved_ = false, lane_group_ = false;
      float drag_level_ = 1.0f; // the dragged stem's value as the drag began
      juce::Point<float> press_at_;
      int press_chord_ = -1;
      juce::Rectangle<float> marquee_; // the box being drawn, in pixels
      patch::NoteSelection marquee_base_; // what was picked before it (shift held)
      bool lane_chance_ = false; // the lane under the roll shows each note's chance, not its velocity
      unsigned tool_seed_ = 1; // humanise, random arpeggios and top lines differ each time they are used
      int picked_pattern_ = -1; // the pattern the notes were picked in
      bool listening_ = false;
      int generate_style_ = 0;
      bool keep_rhythm_ = false;
      bool drawer_closed_ = false;
      int hover_level_chord_ = -1, hover_level_note_ = -1;
      std::vector<int> shown_arp_;
      int shown_offset_ = 0;
      std::unique_ptr<juce::FileChooser> chooser_;
      std::unique_ptr<juce::Component> panel_;
      std::unique_ptr<juce::Viewport> drawer_view_; // scrolls the drawer (after it: let go first)
      float left_scroll_ = 0.0f, main_scroll_ = 0.0f;
      int drag_region_ = 0;

    public:
      // Shows the panel for the chord starting at `start`, under it.
      void openPanel(int start);
      // The patch changed: the drawer follows (open on a chord that is there, in Chords mode,
      // unless it was closed).
      void syncPanel() {
        int chosen = -1;
        if (chords() && !advancedView() && !drawer_closed_) {
          for (const ChordSpan& span : chordSpans())
            if (span.start == selected_chord_)
              chosen = span.start;
          if (chosen < 0 && !chordSpans().empty())
            chosen = chordSpans().front().start;
        }
        if (chosen < 0)
          hideDrawer();
        else
          placeDrawer(chosen);
      }
      // Laid out again (large, or the window resized): the drawer goes with the right edge.
      void resized() override {
        if (drawerShown())
          placeDrawer(selected_chord_);
      }
      // Closes the drawer (until a chord is chosen); whether it was open.
      bool closePanel() {
        if (!drawerShown())
          return false;
        drawer_closed_ = true;
        hideDrawer();
        return true;
      }
      void hideDrawer() {
        if (!drawer_view_ || !drawer_view_->isVisible())
          return;
        drawer_view_->setVisible(false);
        repaint();
        if (onLayout)
          onLayout();
      }
      void placeDrawer(int start);
      // The piano roll, or the chords as tiles.
      void toggleAdvanced() {
        context_.layout().sequencer_advanced = !context_.layout().sequencer_advanced;
        syncPanel();
        if (onLayout)
          onLayout();
        repaint();
      }
      // The chosen chord's notes (for the keyboard along the foot), while the drawer shows it.
      std::vector<int> chosenNotes() const {
        if (arpeggio()) {
          bool example = false;
          std::vector<int> keys = arpKeys(example);
          return example ? std::vector<int>() : keys;
        }
        if (!drawerShown())
          return {};
        std::array<patch::ChordVoicing, patch::kSequenceSteps> voiced;
        patch::sequenceChordVoicings(sequencer(), voiced);
        const patch::ChordVoicing& voicing = voiced[static_cast<size_t>(juce::jlimit(0, patch::kSequenceSteps - 1, selected_chord_))];
        std::vector<int> out;
        for (int i = 0; i < voicing.count; ++i)
          out.push_back(sequencer().root + voicing.notes[static_cast<size_t>(i)]);
        return out;
      }
      friend class ChordDrawer;
  };

  // The chord chosen, in a drawer at the right of the rows: its place in the scale, colour,
  // inversion and length, the chords that often follow it (a click puts one after it), and
  // the key on a circle of fifths.
  class ChordDrawer : public juce::Component, public juce::SettableTooltipClient {
    public:
      static constexpr int kWidth = SequencerPage::Notes::kDrawer;
      explicit ChordDrawer(SequencerPage::Notes& notes) : notes_(notes) { }
      void setChord(int start) {
        start_ = start;
        repaint();
      }

      struct Chip {
          juce::Rectangle<int> box;
          juce::String text, sub;
          bool on = false;
          bool suggestion = false;
          std::function<void()> act;
      };
      struct Head {
          juce::String text, note;
          int y = 0;
          bool amber = false;
      };
      struct Layout {
          std::vector<Chip> chips;
          std::vector<Head> heads;
          juce::Point<float> circle;
          int height = 0;
      };
      Layout build() {
        Layout out;
        const patch::Sequencer& seq = notes_.sequencer();
        const patch::SequenceChord chord = seq.current().chords[static_cast<size_t>(start_)];
        int start = start_;
        auto set = [this, start](std::function<void(patch::SequenceChord&)> edit) {
          notes_.change([start, edit](patch::Sequencer& next) { edit(next.current().chords[static_cast<size_t>(start)]); });
          repaint();
        };
        constexpr int x0 = 14, inner = kWidth - 28;
        int y = 82;
        bool chromatic = patch::sequenceChromatic(seq);
        // Its place: one of the scale's (or, chromatic, any of the twelve notes, then a quality).
        out.heads.push_back({ chromatic ? "NOTE" : "CHORD", {}, y, false });
        y += 16;
        int places = chromatic ? 12 : 7;
        int w = (inner - 3 * 6) / 4;
        for (int i = 0; i < places; ++i) {
          patch::SequenceChord as = chord;
          as.degree = i;
          juce::Rectangle<int> box(x0 + (i % 4) * (w + 6), y + (i / 4) * 46, w, 40);
          if (chromatic)
            out.chips.push_back({ box, juce::String(patch::sequenceNoteName(seq.root + i)),
                                  juce::String::fromUTF8(patch::sequenceChordNumeral(seq, as).c_str()), chord.degree % 12 == i, false,
                                  [set, i] { set([i](patch::SequenceChord& c) { c.degree = i; patch::makeAutomatic(c); }); } });
          else
            out.chips.push_back({ box, juce::String::fromUTF8(patch::sequenceChordNumeral(seq, as).c_str()),
                                  juce::String(patch::sequenceChordName(seq, as)), chord.degree % 7 == i, false,
                                  [set, i] { set([i](patch::SequenceChord& c) { c.degree = i; patch::makeAutomatic(c); }); } });
        }
        y += ((places + 3) / 4) * 46 + 6;
        if (chromatic) {
          out.heads.push_back({ "QUALITY", {}, y, false });
          y += 16;
          static const char* const kQualities[] = { "Auto", "Major", "Minor", "Dim", "Aug" };
          int each = (inner - 4 * 5) / 5;
          for (int i = 0; i < 5; ++i) {
            int quality = i - 1;
            out.chips.push_back({ { x0 + i * (each + 5), y, each, 24 }, kQualities[i], {}, chord.quality == quality, false,
                                  [set, quality] { set([quality](patch::SequenceChord& c) { c.quality = quality; patch::makeAutomatic(c); }); } });
          }
          y += 34;
        }
        // Its colour: the sequencer's (Auto), or its own.
        out.heads.push_back({ "COLOUR", {}, y, false });
        y += 16;
        static const char* const kColours[] = { "Auto", "Triad", "7", "9", "sus2", "sus4", "add9", "6" };
        static const int kWidths[] = { 44, 48, 30, 30, 44, 44, 44, 30 };
        int x = x0;
        for (int i = 0; i < 8; ++i) {
          if (x + kWidths[i] > x0 + inner) {
            x = x0;
            y += 29;
          }
          int colour = i - 1;
          out.chips.push_back({ { x, y, kWidths[i], 24 }, kColours[i], {}, chord.colour == colour, false,
                                [set, colour] { set([colour](patch::SequenceChord& c) { c.colour = colour; patch::makeAutomatic(c); }); } });
          x += kWidths[i] + 5;
        }
        y += 34;
        // Its inversion: chosen to move least, or its own (a third only for four notes or more).
        out.heads.push_back({ "INVERSION", {}, y, false });
        y += 16;
        static const char* const kInversions[] = { "Auto", "Root", "1st", "2nd", "3rd" };
        int colour = chord.colour >= 0 ? chord.colour : seq.colour;
        int inversions = colour == 0 || colour == 3 || colour == 4 ? 4 : 5;
        int each = (inner - (inversions - 1) * 5) / inversions;
        for (int i = 0; i < inversions; ++i) {
          int inversion = i - 1;
          out.chips.push_back({ { x0 + i * (each + 5), y, each, 24 }, kInversions[i], {}, chord.inversion == inversion, false,
                                [set, inversion] { set([inversion](patch::SequenceChord& c) { c.inversion = inversion; patch::makeAutomatic(c); }); } });
        }
        y += 34;
        // Its length, as far as the next chord allows.
        out.heads.push_back({ "LENGTH", "up to the next chord", y, false });
        y += 16;
        static const int kLengths[] = { 1, 2, 3, 4, 6, 8, 12, 16 };
        int room = notes_.nextChordStart(start_) - start_;
        for (int i = 0; i < 8; ++i) {
          int length = kLengths[i];
          if (length > room)
            break;
          out.chips.push_back({ { x0 + i * 34, y, 30, 24 }, juce::String(length), {}, chord.length == length, false,
                                [set, length] { set([length](patch::SequenceChord& c) { c.length = length; }); } });
        }
        y += 34;
        // What often follows: a click puts it in the steps after this chord (in place of one
        // starting there), as long as this one, and chooses it.
        out.heads.push_back({ "NEXT", "often follows " + juce::String::fromUTF8(patch::sequenceChordNumeral(seq, chord).c_str()), y, true });
        y += 16;
        int after = start_ + std::max(1, chord.length);
        int place = 0;
        for (int degree : patch::sequenceChordSuggestions(seq, chord.degree)) {
          if (place >= 4)
            break;
          patch::SequenceChord as = chord;
          as.degree = degree;
          as.colour = -1;
          as.inversion = -1;
          as.quality = -1;
          SequencerPage::Notes* notes = &notes_;
          int length = chord.length;
          out.chips.push_back({ { x0 + place * (w + 6), y, w, 40 }, juce::String::fromUTF8(patch::sequenceChordNumeral(seq, as).c_str()),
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
        y += 50;
        // The key, on the circle of fifths.
        out.heads.push_back({ "KEY", juce::String(patch::sequenceNoteName(seq.root)) + " " +
                                         juce::String(patch::sequenceScales()[static_cast<size_t>(seq.scale)].name).toLowerCase() +
                                         " on the circle of fifths",
                              y, false });
        y += 16;
        out.circle = { kWidth / 2.0f, y + kRing + 4.0f };
        y += 2 * kRing + 18;
        out.height = y;
        return out;
      }
      int heightNow() { return build().height; }

      void paint(juce::Graphics& g) override {
        const patch::Sequencer& seq = notes_.sequencer();
        const patch::SequenceChord& chord = seq.current().chords[static_cast<size_t>(start_)];
        if (!notes_.drawerDocked()) {
          // Floating over the rows: a body of its own, and a shadow.
          juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 14, {}).drawForRectangle(g, getLocalBounds().reduced(6));
          g.setColour(skin::kBody);
          g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 4.0f);
        }
        drawSectionBox(g, getLocalBounds().toFloat());
        juce::Colour ink = accent(), amber = themed(0xffe6a030);
        int end = start_ + 1, index = 1;
        for (const auto& span : notes_.chordSpans()) {
          if (span.start == start_) {
            end = span.end;
            break;
          }
          index++;
        }
        g.setColour(colours::kText);
        g.setFont(fonts::label(10.5f));
        g.drawText("CHORD " + juce::String(index) + juce::String::fromUTF8("  \xc2\xb7  ") + "STEP" + (end - start_ > 1 ? "S " : " ") +
                       juce::String(start_ + 1) + (end - start_ > 1 ? " TO " + juce::String(end) : juce::String()),
                   juce::Rectangle<int>(14, 8, kWidth - 50, 18), juce::Justification::centredLeft);
        auto cross = closeArea().toFloat().withSizeKeepingCentre(9.0f, 9.0f);
        g.setColour(hover_close_ ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kDimText));
        g.drawLine({ cross.getTopLeft(), cross.getBottomRight() }, 1.3f);
        g.drawLine({ cross.getTopRight(), cross.getBottomLeft() }, 1.3f);
        // Its place, large, and its name.
        juce::String numeral = juce::String::fromUTF8(patch::sequenceChordNumeral(seq, chord).c_str());
        g.setColour(colours::kBrightText);
        g.setFont(fonts::light(30.0f));
        g.drawText(numeral, juce::Rectangle<int>(14, 30, 120, 40), juce::Justification::centredLeft);
        int numeral_width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(fonts::light(30.0f), numeral));
        g.setColour(ink);
        g.setFont(fonts::light(16.0f));
        g.drawText(juce::String(patch::sequenceChordName(seq, chord)), juce::Rectangle<int>(14 + numeral_width + 14, 36, 120, 32),
                   juce::Justification::centredLeft);
        g.setColour(hover_remove_ ? themed(0xffe0564a) : juce::Colour(colours::kDimText));
        g.setFont(fonts::label(11.0f));
        g.drawText("Remove", removeArea(), juce::Justification::centredRight);

        Layout lay = build();
        if (getHeight() != lay.height && onHeight)
          onHeight();
        for (const Head& head : lay.heads) {
          g.setColour(head.amber ? amber : juce::Colour(colours::kText));
          g.setFont(fonts::label(9.5f));
          g.drawText(head.text, juce::Rectangle<int>(14, head.y, 80, 13), juce::Justification::centredLeft);
          if (head.note.isNotEmpty()) {
            g.setColour(colours::kDimText);
            g.setFont(fonts::label(10.0f));
            int at = 14 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(fonts::label(9.5f), head.text)) + 10;
            g.drawFittedText(head.note, juce::Rectangle<int>(at, head.y, kWidth - 14 - at, 13), juce::Justification::centredLeft, 1, 0.8f);
          }
        }
        int index_chip = 0;
        for (const Chip& chip : lay.chips) {
          bool hovered = index_chip++ == hover_;
          auto box = chip.box.toFloat();
          if (chip.suggestion) {
            g.setColour(amber.withAlpha(hovered ? 0.24f : 0.12f));
            g.fillRoundedRectangle(box, 4.0f);
            g.setColour(amber.withAlpha(0.45f));
            g.drawRoundedRectangle(box.reduced(0.5f), 4.0f, 1.0f);
          }
          else {
            g.setColour(chip.on ? ink.withAlpha(0.24f) : themed(hovered ? 0x22bbbbbb : 0x10bbbbbb));
            g.fillRoundedRectangle(box, 4.0f);
            if (chip.on) {
              g.setColour(ink.withAlpha(0.8f));
              g.drawRoundedRectangle(box.reduced(0.5f), 4.0f, 1.0f);
            }
          }
          auto area = chip.box;
          juce::Colour text = chip.suggestion ? amber.brighter(0.2f) : chip.on ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText);
          if (chip.sub.isNotEmpty()) {
            g.setColour(text);
            g.setFont(fonts::light(14.0f));
            g.drawFittedText(chip.text, area.removeFromTop(area.getHeight() / 2 + 3).withTrimmedTop(4), juce::Justification::centred, 1, 0.6f);
            g.setColour(chip.suggestion ? amber.withAlpha(0.75f) : chip.on ? ink : juce::Colour(colours::kDimText));
            g.setFont(fonts::label(9.5f));
            g.drawFittedText(chip.sub, area.withTrimmedBottom(3), juce::Justification::centred, 1, 0.6f);
          }
          else {
            g.setColour(chip.on ? ink : text);
            g.setFont(fonts::light(12.5f));
            g.drawFittedText(chip.text, area, juce::Justification::centred, 1, 0.7f);
          }
        }
        paintCircle(g, lay.circle, chord);
      }

      // ---- the circle of fifths ----
      // The twelve major chords round the outside, their relative minors inside. A bubble is
      // ring 0 (major) or 1 (minor) and a place round it (C at the top, a fifth a step).
      static constexpr float kRing = 96.0f; // the circle's radius
      struct Bubble {
          int ring = -1, place = 0;
          bool valid() const { return ring >= 0; }
          bool operator==(const Bubble&) const = default;
      };
      static int bubblePitch(Bubble b) { return b.ring == 0 ? (b.place * 7) % 12 : (b.place * 7 + 9) % 12; }
      static juce::Rectangle<float> bubbleArea(juce::Point<float> centre, Bubble b) {
        float angle = juce::MathConstants<float>::twoPi * static_cast<float>(b.place) / 12.0f;
        // Spaced so no two bubbles touch: round each ring, and between the rings.
        float radius = b.ring == 0 ? 80.0f : 50.0f, size = b.ring == 0 ? 28.0f : 22.0f;
        return juce::Rectangle<float>(size, size).withCentre(centre.getPointOnCircumference(radius, angle));
      }
      Bubble bubbleAt(juce::Point<float> at) {
        juce::Point<float> centre = build().circle;
        for (int ring = 0; ring < 2; ++ring)
          for (int place = 0; place < 12; ++place) {
            Bubble b{ ring, place };
            auto area = bubbleArea(centre, b);
            if (area.getCentre().getDistanceFrom(at) <= area.getWidth() * 0.5f + 1.0f)
              return b;
          }
        return {};
      }
      // A chord's root as a pitch class.
      int rootOf(const patch::SequenceChord& c) const {
        const patch::Sequencer& seq = notes_.sequencer();
        int semitones = patch::sequenceChromatic(seq) ? c.degree : patch::sequenceRowSemitones(seq.scale, c.degree);
        return ((seq.root + semitones) % 12 + 12) % 12;
      }
      // The place in the scale of the key's chord a bubble is (-1: not one of the key's).
      int degreeOf(Bubble b) const {
        const patch::Sequencer& seq = notes_.sequencer();
        int pitch = bubblePitch(b);
        if (patch::sequenceChromatic(seq))
          return ((pitch - seq.root) % 12 + 12) % 12; // any of the twelve, with its quality
        int places = static_cast<int>(patch::sequenceScales()[static_cast<size_t>(seq.scale)].semitones.size());
        for (int degree = 0; degree < places; ++degree) {
          patch::SequenceChord as;
          as.degree = degree;
          as.colour = 0;
          if (rootOf(as) == pitch && patch::sequenceChordQuality(seq, as) == b.ring)
            return degree;
        }
        return -1;
      }
      static juce::String bubbleName(Bubble b) {
        static const char* const kMajors[] = { "C", "G", "D", "A", "E", "B", "F#", "Db", "Ab", "Eb", "Bb", "F" };
        static const char* const kMinors[] = { "Am", "Em", "Bm", "F#m", "C#m", "G#m", "Ebm", "Bbm", "Fm", "Cm", "Gm", "Dm" };
        return b.ring == 0 ? kMajors[b.place] : kMinors[b.place];
      }

      // The key's chords lit, the chosen one brightest, the one under the mouse ringed.
      void paintCircle(juce::Graphics& g, juce::Point<float> centre, const patch::SequenceChord& chord) {
        const patch::Sequencer& seq = notes_.sequencer();
        bool chromatic = patch::sequenceChromatic(seq);
        int chosen_root = rootOf(chord), chosen_quality = patch::sequenceChordQuality(seq, chord);
        juce::Colour ink = accent();
        g.setColour(themed(0xff2c2f35));
        g.drawEllipse(juce::Rectangle<float>(2.0f * kRing, 2.0f * kRing).withCentre(centre), 1.0f);
        // The key, in the middle.
        g.setColour(colours::kText);
        g.setFont(fonts::light(13.0f));
        g.drawText(juce::String(patch::sequenceNoteName(seq.root)), juce::Rectangle<float>(60.0f, 18.0f).withCentre(centre.translated(0.0f, -7.0f)),
                   juce::Justification::centred);
        g.setColour(colours::kDimText);
        g.setFont(fonts::label(8.5f));
        g.drawFittedText(juce::String(patch::sequenceScales()[static_cast<size_t>(seq.scale)].name).toLowerCase(),
                         juce::Rectangle<float>(52.0f, 12.0f).withCentre(centre.translated(0.0f, 7.0f)).toNearestInt(), juce::Justification::centred, 1, 0.7f);
        for (int ring = 0; ring < 2; ++ring) {
          for (int place = 0; place < 12; ++place) {
            Bubble b{ ring, place };
            int pitch = bubblePitch(b);
            bool in_key = !chromatic && degreeOf(b) >= 0;
            bool chosen = pitch == chosen_root && chosen_quality == ring;
            bool over = hover_bubble_ == b;
            auto area = bubbleArea(centre, b);
            g.setColour(chosen ? ink.interpolatedWith(juce::Colour(colours::kBrightText), 0.75f)
                        : in_key ? ink.withAlpha(over ? 0.55f : 0.38f)
                                 : themed(over ? 0xff383b41 : 0xff2a2c31));
            g.fillEllipse(area);
            if (over) {
              g.setColour(chosen ? ink : juce::Colour(colours::kBrightText).withAlpha(0.7f));
              g.drawEllipse(area.expanded(2.0f), 1.2f);
            }
            g.setColour(chosen ? juce::Colour(0xff10181a) : in_key || chromatic ? juce::Colour(colours::kBrightText) : themed(over ? 0xffa5a8ae : 0xff6d7179));
            g.setFont(fonts::label(ring == 0 ? 11.0f : 8.5f));
            g.drawText(bubbleName(b), area.expanded(6.0f, 0.0f), juce::Justification::centred);
          }
        }
      }
      // A click: the chord chosen becomes the one clicked (one of the key's, or in a chromatic
      // scale any). A double-click: the key becomes the one clicked (major or minor).
      void chooseBubble(Bubble b) {
        int degree = degreeOf(b);
        if (degree < 0)
          return;
        int start = start_, quality = b.ring;
        bool chromatic = patch::sequenceChromatic(notes_.sequencer());
        notes_.change([start, degree, quality, chromatic](patch::Sequencer& next) {
          patch::SequenceChord& c = next.current().chords[static_cast<size_t>(start)];
          c.degree = degree;
          patch::makeAutomatic(c);
          c.quality = chromatic ? quality : -1;
        });
        repaint();
      }
      void keyFromBubble(Bubble b) {
        // (The chosen chord becomes the key's first: the chord double-clicked.)
        int pitch = bubblePitch(b), scale = b.ring == 0 ? 0 : 1, start = start_; // Major, Minor
        notes_.change([pitch, scale, start](patch::Sequencer& next) {
          next.root = juce::jlimit(0, 127, (next.root / 12) * 12 + pitch);
          int old = next.scale;
          next.scale = scale;
          SequencerPage::Notes::keepChords(next, old);
          patch::SequenceChord& c = next.current().chords[static_cast<size_t>(start)];
          c.degree = 0;
          c.quality = -1;
          patch::makeAutomatic(c);
        });
        repaint();
      }

      void mouseMove(const juce::MouseEvent& event) override {
        Layout lay = build();
        int now = -1, index = 0;
        for (const Chip& chip : lay.chips) {
          if (chip.box.contains(event.getPosition()))
            now = index;
          index++;
        }
        bool remove = removeArea().contains(event.getPosition()), close = closeArea().contains(event.getPosition());
        Bubble bubble = bubbleAt(event.position);
        if (now != hover_ || remove != hover_remove_ || close != hover_close_ || !(bubble == hover_bubble_)) {
          hover_ = now;
          hover_remove_ = remove;
          hover_close_ = close;
          hover_bubble_ = bubble;
          repaint();
        }
        juce::String tip;
        if (bubble.valid()) {
          juce::String name = bubbleName(bubble);
          tip = degreeOf(bubble) >= 0 ? "Click: make this chord " + name + ". Double-click: make " + name + " the key."
                                      : name + " is not in the key. Double-click: make " + name + " the key.";
        }
        setTooltip(tip);
      }
      void mouseExit(const juce::MouseEvent&) override {
        hover_ = -1;
        hover_remove_ = hover_close_ = false;
        hover_bubble_ = {};
        repaint();
      }
      void mouseDown(const juce::MouseEvent& event) override {
        auto at = event.getPosition();
        if (closeArea().contains(at)) {
          notes_.closePanel();
          return;
        }
        if (removeArea().contains(at)) {
          int start = start_;
          notes_.change([start](patch::Sequencer& seq) { seq.current().chords[static_cast<size_t>(start)] = {}; });
          return;
        }
        Bubble bubble = bubbleAt(event.position);
        if (bubble.valid()) {
          if (event.getNumberOfClicks() >= 2)
            keyFromBubble(bubble);
          else
            chooseBubble(bubble);
          return;
        }
        Layout lay = build();
        for (const Chip& chip : lay.chips) {
          if (chip.box.contains(at)) {
            chip.act();
            return;
          }
        }
      }
      // Its height changed (a chromatic scale adds rows): the page is laid out again.
      std::function<void()> onHeight;

    private:
      juce::Rectangle<int> removeArea() const { return { kWidth - 80, 42, 66, 18 }; }
      juce::Rectangle<int> closeArea() const { return { kWidth - 32, 6, 22, 22 }; }
      SequencerPage::Notes& notes_;
      int start_ = 0;
      int hover_ = -1;
      bool hover_remove_ = false, hover_close_ = false;
      Bubble hover_bubble_;
  };

  int SequencerPage::Notes::drawerHeight() const {
    return panel_ ? static_cast<ChordDrawer*>(panel_.get())->heightNow() : 0;
  }

  void SequencerPage::Notes::placeDrawer(int start) {
    selected_chord_ = start;
    if (!panel_) {
      auto drawer = std::make_unique<ChordDrawer>(*this);
      juce::Component::SafePointer<Notes> safe(this);
      drawer->onHeight = [safe] {
        juce::MessageManager::callAsync([safe] {
          if (safe && safe->onLayout)
            safe->onLayout();
        });
      };
      panel_ = std::move(drawer);
      drawer_view_ = std::make_unique<juce::Viewport>();
      drawer_view_->setViewedComponent(panel_.get(), false);
      drawer_view_->setScrollBarsShown(true, false);
      drawer_view_->setScrollBarThickness(5);
      (drawerHost ? drawerHost() : static_cast<juce::Component*>(this))->addChildComponent(*drawer_view_);
    }
    auto* drawer = static_cast<ChordDrawer*>(panel_.get());
    drawer->setChord(start);
    bool was = drawer_view_->isVisible();
    drawer_view_->setVisible(true);
    auto region = drawerRegion();
    drawer_view_->setBounds(region);
    int height = drawer->heightNow();
    // Taller than the page: it scrolls, its bar at its right.
    drawer->setSize(height > region.getHeight() ? kDrawer - drawer_view_->getScrollBarThickness() : kDrawer, height);
    repaint();
    if (!was && onLayout)
      onLayout(); // the rows make room for it
  }

  void SequencerPage::Notes::openPanel(int start) {
    drawer_closed_ = false;
    placeDrawer(start);
  }

  SequencerPage::SequencerPage(UiContext& context) : context_(context) {
    notes_ = std::make_unique<Notes>(context_);
    notes_->onExpand = [this] { setExpanded(!expanded_); };
    notes_->onLayout = [this] { resized(); };
    notes_->onScroll = [this] { placeLanes(); };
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
    addAndMakeVisible(*notes_);
    // The lanes, over the rows' section (clicks between them reach the rows).
    lanes_box_.setInterceptsMouseClicks(false, true);
    addAndMakeVisible(lanes_box_);
    frame_ = std::make_unique<LanesFrame>();
    lanes_box_.addAndMakeVisible(*frame_);
    add_ = std::make_unique<juce::TextButton>("+ Lane");
    add_->setTooltip("Add a modulation lane");
    add_->onClick = [this] { context_.check(!context_.editor().addModulator("mod.steps").empty()); };
    lanes_box_.addAndMakeVisible(*add_);
    // Over both, the chord drawer's layer (it may float over the rows' end, and the lanes).
    drawer_host_.setInterceptsMouseClicks(false, true);
    addAndMakeVisible(drawer_host_);
    notes_->drawerHost = [this] { return &drawer_host_; };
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
        lanes_box_.addAndMakeVisible(*lane);
        lanes_.push_back(std::move(lane));
      }
      add_->toFront(false);
      resized();
    }
    add_->setEnabled(static_cast<int>(lanes_.size()) < kMaxLanes);
    frame_->empty = lanes_.empty();
    frame_->repaint();
    notes_->repaint();
    notes_->syncPanel();
    placeLanes(); // the mode may have moved the rows' foot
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
    // Large, everything is drawn bigger: laid out at a smaller size and scaled up.
    float scale = expanded_ ? juce::jlimit(1.0f, 2.0f, context_.layout().sequencer_scale) : 1.0f;
    int width = std::max(kSide + kGap + kLabels + 160, juce::roundToInt(static_cast<float>(getWidth()) / scale));
    int height = std::max(kTopBar + 100, juce::roundToInt(static_cast<float>(getHeight()) / scale));
    notes_->setTransform(juce::AffineTransform::scale(scale));
    notes_->setBounds(0, 0, width, height);
    lanes_box_.setTransform(juce::AffineTransform::scale(scale));
    drawer_host_.setTransform(juce::AffineTransform::scale(scale));
    drawer_host_.setBounds(0, 0, width, height);
    placeLanes();
  }

  // The lanes, in a section of their own under the rows, scrolled with them. (Their steps
  // line up with the rows', which end short of the chord drawer when it is open.)
  void SequencerPage::placeLanes() {
    int lanes_height = kLanesHead + std::max(1, static_cast<int>(lanes_.size())) * kLaneHeight + 8;
    notes_->lanes_height = lanes_height;
    notes_->clampScroll();
    auto region = notes_->mainRegion();
    lanes_box_.setBounds(region);
    int y = notes_->lanesTop() - juce::roundToInt(notes_->mainScroll()) - region.getY(), w = region.getWidth();
    frame_->setBounds(0, y, w, lanes_height);
    for (size_t i = 0; i < lanes_.size(); ++i)
      lanes_[i]->setBounds(0, y + kLanesHead + static_cast<int>(i) * kLaneHeight, w, kLaneHeight);
    add_->setBounds(w - 86, y + 7, 72, 22);
  }

  // The wheel over the lanes scrolls the rows' section they are in.
  void SequencerPage::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) {
    notes_->mouseWheelMove(event.getEventRelativeTo(notes_.get()), wheel);
  }

  bool SequencerPage::closePopups() { return notes_->closePanel(); }
  std::vector<int> SequencerPage::chosenNotes() const { return notes_->chosenNotes(); }
  void SequencerPage::scrollSections(float left, float centre) {
    notes_->scrollBy(Notes::kLeftRegion, left);
    notes_->scrollBy(Notes::kMainRegion, centre);
  }
  void SequencerPage::openChordPanel(int start) { notes_->openPanel(start); }
  void SequencerPage::pickRollChords(const std::vector<int>& chords, bool chance_lane) { notes_->showPicked(chords, chance_lane); }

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
  }
} // namespace modulith::ui2
