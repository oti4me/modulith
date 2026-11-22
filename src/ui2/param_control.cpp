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

#include "param_control.h"

#include "synth_parameters.h"

namespace modulith::ui2 {
  void KnobSlider::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isAltDown() && !event.mods.isPopupMenu() && canEditDepth && canEditDepth()) {
      editing_depth_ = true;
      last_y_ = event.position.y;
      if (depthStart)
        depthStart();
      return;
    }
    juce::Slider::mouseDown(event);
  }

  void KnobSlider::mouseDrag(const juce::MouseEvent& event) {
    if (!editing_depth_) {
      juce::Slider::mouseDrag(event);
      return;
    }
    float delta = (last_y_ - event.position.y) / 200.0f;
    last_y_ = event.position.y;
    if (depthDrag)
      depthDrag(delta);
  }

  void KnobSlider::mouseUp(const juce::MouseEvent& event) {
    if (!editing_depth_) {
      juce::Slider::mouseUp(event);
      return;
    }
    editing_depth_ = false;
    if (depthEnd)
      depthEnd();
  }

  // "<  TEXT  >": the arrows step through the choices, the text opens the list.
  class ParamControl::Selector : public juce::Component {
    public:
      std::function<int()> index;
      std::function<int()> count;
      std::function<juce::String(int)> name;
      std::function<void(int)> choose;
      bool arrows = true;
      juce::Colour colour = colours::kText;

      void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();
        float arrow = arrows ? std::min(bounds.getHeight(), bounds.getWidth() * 0.2f) : 0.0f;
        if (arrows) {
          skin::drawChevron(g, bounds.removeFromLeft(arrow), false, hover_ == 1 ? colours::kBrightText : colours::kText,
                            true);
          skin::drawChevron(g, bounds.removeFromRight(arrow), true, hover_ == 3 ? colours::kBrightText : colours::kText,
                            true);
        } else {
          g.setColour(colours::kInset.withAlpha(hover_ ? 0.6f : 0.0f));
          g.fillRoundedRectangle(bounds, 3.0f);
        }
        g.setColour(hover_ == 2 ? colours::kBrightText : colour);
        float size = arrows ? juce::jlimit(12.0f, 17.0f, bounds.getHeight() * 0.66f)
                            : juce::jlimit(11.0f, 19.0f, bounds.getHeight() * 0.42f);
        g.setFont(arrows ? fonts::label(size) : fonts::light(size));
        juce::String text = name ? name(index ? index() : 0) : juce::String();
        if (arrows && text.equalsIgnoreCase("none"))
          text = "---";
        g.drawFittedText(arrows ? text.toUpperCase() : text, bounds.toNearestInt(), juce::Justification::centred, 1, 0.7f);
      }

      void mouseMove(const juce::MouseEvent& event) override { setHover(zone(event.position.x)); }
      void mouseExit(const juce::MouseEvent&) override { setHover(0); }
      void mouseDown(const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu() || !count || !choose)
          return;
        int total = count();
        int current = index ? index() : 0;
        int where = zone(event.position.x);
        if (where == 1)
          choose((current + total - 1) % total);
        else if (where == 3)
          choose((current + 1) % total);
        else {
          juce::PopupMenu menu;
          for (int i = 0; i < total; ++i)
            menu.addItem(i + 1, name(i), true, i == current);
          juce::Component::SafePointer<Selector> safe(this);
          menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int result) {
            if (safe != nullptr && result > 0)
              safe->choose(result - 1);
          });
        }
      }

    private:
      int zone(float x) const {
        if (!arrows)
          return 2;
        float arrow = std::min(static_cast<float>(getHeight()), getWidth() * 0.2f);
        return x < arrow ? 1 : x > getWidth() - arrow ? 3 : 2;
      }
      void setHover(int zone) {
        if (zone != hover_) {
          hover_ = zone;
          repaint();
        }
      }
      int hover_ = 0;
  };

  // A word or an icon, lit in the section colour when on.
  class ParamControl::Toggle : public juce::Button {
    public:
      Toggle() : juce::Button({}) { setClickingTogglesState(true); }
      bool as_text = false;
      Icon icon = Icon::kNone;
      juce::Colour colour = colours::kAccent;

      void paintButton(juce::Graphics& g, bool highlighted, bool) override {
        auto bounds = getLocalBounds().toFloat();
        juce::Colour c = getToggleState() ? colour : colours::kDimText;
        if (highlighted)
          c = c.brighter(0.25f);
        if (as_text) {
          g.setColour(c);
          g.setFont(fonts::label(juce::jlimit(10.0f, 15.0f, bounds.getHeight() * 0.42f)));
          g.drawFittedText(getButtonText().toUpperCase(), bounds.toNearestInt(), juce::Justification::centred, 1, 0.7f);
          return;
        }
        if (icon == Icon::kNone) {
          // A small switch.
          auto box = bounds.withSizeKeepingCentre(std::min(bounds.getWidth(), bounds.getHeight() * 1.8f),
                                                  std::min(bounds.getHeight(), 16.0f));
          g.setColour(colours::kInset);
          g.fillRoundedRectangle(box, box.getHeight() * 0.5f);
          auto knob = box.reduced(2.0f).withWidth(box.getHeight() - 4.0f);
          if (getToggleState())
            knob.setX(box.getRight() - 2.0f - knob.getWidth());
          g.setColour(c);
          g.fillEllipse(knob);
          return;
        }
        auto box = bounds.withSizeKeepingCentre(std::min(bounds.getWidth(), bounds.getHeight()),
                                                std::min(bounds.getWidth(), bounds.getHeight()))
                       .reduced(bounds.getHeight() * 0.12f);
        g.setColour(c);
        float stroke = std::max(1.5f, box.getWidth() * 0.09f);
        switch (icon) {
          case Icon::kKeyboard: {
            auto keys = box.withSizeKeepingCentre(box.getWidth(), box.getHeight() * 0.7f);
            g.fillRoundedRectangle(keys, 2.0f);
            g.setColour(colours::kPanel);
            for (int i = 1; i < 4; ++i) {
              float x = keys.getX() + keys.getWidth() * i / 4.0f;
              g.drawLine(x, keys.getY() + keys.getHeight() * 0.45f, x, keys.getBottom(), stroke * 0.7f);
              g.fillRect(x - keys.getWidth() * 0.06f, keys.getY(), keys.getWidth() * 0.12f, keys.getHeight() * 0.5f);
            }
            break;
          }
          case Icon::kShuffle: {
            juce::Path p;
            p.startNewSubPath(box.getX(), box.getY() + box.getHeight() * 0.25f);
            p.cubicTo(box.getCentreX(), box.getY() + box.getHeight() * 0.25f, box.getCentreX(),
                      box.getY() + box.getHeight() * 0.75f, box.getRight(), box.getY() + box.getHeight() * 0.75f);
            p.startNewSubPath(box.getX(), box.getY() + box.getHeight() * 0.75f);
            p.cubicTo(box.getCentreX(), box.getY() + box.getHeight() * 0.75f, box.getCentreX(),
                      box.getY() + box.getHeight() * 0.25f, box.getRight(), box.getY() + box.getHeight() * 0.25f);
            g.strokePath(p, juce::PathStrokeType(stroke));
            break;
          }
          case Icon::kLoop: {
            auto loop = box.withSizeKeepingCentre(box.getWidth(), box.getHeight() * 0.6f);
            g.drawRoundedRectangle(loop, 3.0f, stroke);
            juce::Path head;
            head.addTriangle(loop.getCentreX() - stroke * 2.0f, loop.getY() - stroke * 2.0f,
                             loop.getCentreX() + stroke * 1.5f, loop.getY(), loop.getCentreX() - stroke * 2.0f,
                             loop.getY() + stroke * 2.0f);
            g.fillPath(head);
            break;
          }
          case Icon::kBounce: {
            float y = box.getCentreY();
            g.drawLine(box.getX() + stroke, y, box.getRight() - stroke, y, stroke);
            juce::Path heads;
            heads.addTriangle(box.getX(), y, box.getX() + stroke * 3.0f, y - stroke * 2.2f, box.getX() + stroke * 3.0f,
                              y + stroke * 2.2f);
            heads.addTriangle(box.getRight(), y, box.getRight() - stroke * 3.0f, y - stroke * 2.2f,
                              box.getRight() - stroke * 3.0f, y + stroke * 2.2f);
            g.fillPath(heads);
            break;
          }
          default: break;
        }
      }
  };

  ParamControl::ParamControl(UiContext& context, std::string module_id, const graph::ParamSpec& spec,
                             juce::Colour colour) :
      context_(context), module_id_(std::move(module_id)), spec_(spec), colour_(colour) {
    const ValueDetails* details = spec.details;
    bool indexed = details && details->value_scale == ValueDetails::kIndexed;
    int steps = static_cast<int>(spec.max - spec.min);
    if (indexed && details->string_lookup && steps >= 2)
      kind_ = Kind::kChoice;
    else if (indexed && steps == 1)
      kind_ = Kind::kToggle;

    juce::String name = paramLabel(spec);
    label_.setText(name.toUpperCase(), juce::dontSendNotification);
    label_.setJustificationType(juce::Justification::centred);
    label_.setFont(fonts::label(12.0f));
    label_.setColour(juce::Label::textColourId, colours::kText);
    label_.setInterceptsMouseClicks(false, false);
    label_.setMinimumHorizontalScale(0.6f);
    addAndMakeVisible(label_);

    switch (kind_) {
      case Kind::kKnob:
        slider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider_.setRange(spec.min, spec.max, indexed ? 1.0 : 0.0);
        slider_.setDoubleClickReturnValue(true, spec.default_value);
        slider_.setColour(juce::Slider::rotarySliderFillColourId, colour);
        slider_.setPopupDisplayEnabled(true, true, nullptr);
        slider_.textFromValueFunction = [this](double value) {
          return formatter_ ? formatter_(static_cast<float>(value)) : formatValue(spec_, static_cast<float>(value));
        };
        slider_.onDragStart = [this] {
          dragging_ = true;
          context_.editor().beginGesture();
        };
        slider_.onDragEnd = [this] {
          dragging_ = false;
          context_.editor().endGesture();
        };
        slider_.onValueChange = [this] { setValue(static_cast<float>(slider_.getValue())); };
        // Option-drag: the depth of the most recent routing into this parameter.
        slider_.canEditDepth = [this] {
          depth_routing_.clear();
          for (const patch::Routing& routing : context_.patch().routings) {
            if (routing.target == address())
              depth_routing_ = routing.id;
          }
          return !depth_routing_.empty();
        };
        slider_.depthStart = [this] {
          context_.editor().beginGesture();
          if (const patch::Routing* routing = context_.patch().findRouting(depth_routing_))
            depth_start_ = routing->amount;
        };
        slider_.depthDrag = [this](float delta) {
          const patch::Routing* routing = context_.patch().findRouting(depth_routing_);
          if (!routing)
            return;
          patch::Routing changed = *routing;
          changed.amount = juce::jlimit(-1.0f, 1.0f, routing->amount + delta);
          context_.check(context_.editor().setRouting(changed));
          repaint();
        };
        slider_.depthEnd = [this] { context_.editor().endGesture(); };
        slider_.addMouseListener(this, false);
        addAndMakeVisible(slider_);
        break;
      case Kind::kChoice:
        selector_ = std::make_unique<Selector>();
        selector_->count = [steps] { return steps + 1; };
        selector_->name = [details](int i) { return juce::String(details->string_lookup[i]); };
        selector_->index = [this] {
          const patch::Module* module = context_.patch().findModule(module_id_);
          return module ? juce::roundToInt(paramValue(*module, spec_) - spec_.min) : 0;
        };
        selector_->choose = [this](int i) {
          setValue(spec_.min + static_cast<float>(i));
          selector_->repaint();
        };
        selector_->addMouseListener(this, false);
        addAndMakeVisible(*selector_);
        style_ = Style::kSelector;
        break;
      case Kind::kToggle:
        toggle_ = std::make_unique<Toggle>();
        toggle_->setButtonText(name);
        toggle_->colour = colour;
        toggle_->onClick = [this] { setValue(toggle_->getToggleState() ? spec_.max : spec_.min); };
        toggle_->addMouseListener(this, false);
        addAndMakeVisible(*toggle_);
        style_ = Style::kTextToggle;
        toggle_->as_text = true;
        label_.setVisible(false);
        break;
    }
    if (const patch::Module* owner = context_.patch().findModule(module_id_)) {
      // Sources, filters and faders have light pointers; modulators and effects coloured ones.
      const std::string& type = owner->type;
      const SectionTheme& theme = skin::theme(type);
      slider_.getProperties().set("hand", juce::String::toHexString(static_cast<juce::int64>(theme.hand.getARGB())));
      slider_.getProperties().set("thumb", juce::String::toHexString(static_cast<juce::int64>(theme.thumb.getARGB())));
    }
    setTooltip(details && !details->display_name.empty() ? juce::String(details->display_name) : name);
    refresh();
  }

  ParamControl::~ParamControl() = default;

  void ParamControl::setValue(float value) {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (!module || paramValue(*module, spec_) == value)
      return;
    context_.check(context_.editor().setParam(module_id_, spec_.name, value));
    repaint();
  }

  void ParamControl::refresh() {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (!module)
      return;
    float value = paramValue(*module, spec_);
    switch (kind_) {
      case Kind::kKnob:
        if (!dragging_)
          slider_.setValue(value, juce::dontSendNotification);
        break;
      case Kind::kChoice: selector_->repaint(); break;
      case Kind::kToggle: toggle_->setToggleState(value > spec_.min, juce::dontSendNotification); break;
    }
    repaint();
  }

  void ParamControl::setStyle(Style style) {
    style_ = style;
    if (kind_ == Kind::kKnob) {
      slider_.getProperties().set("pointer", style == Style::kBigKnob || white_pointer_ ? "white" : "");
      slider_.getProperties().set("style", style == Style::kValue ? "value" : "");
      slider_.getProperties().set("bipolar", style == Style::kBigKnob ? "1" : "");
      switch (style) {
        case Style::kValue: slider_.setSliderStyle(juce::Slider::LinearBarVertical); break;
        case Style::kHSlider: slider_.setSliderStyle(juce::Slider::LinearHorizontal); break;
        case Style::kVSlider: slider_.setSliderStyle(juce::Slider::LinearVertical); break;
        default: slider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag); break;
      }
      slider_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
      label_.setVisible(style == Style::kKnob && label_.getText().isNotEmpty());
    } else if (kind_ == Kind::kChoice) {
      selector_->arrows = style != Style::kChoiceText;
      label_.setVisible(false);
    } else if (kind_ == Kind::kToggle) {
      toggle_->as_text = style == Style::kTextToggle;
    }
    resized();
    repaint();
  }

  void ParamControl::setLabel(const juce::String& text) {
    label_.setText(text.toUpperCase(), juce::dontSendNotification);
    if (toggle_)
      toggle_->setButtonText(text);
    label_.setVisible(kind_ == Kind::kKnob && style_ == Style::kKnob && text.isNotEmpty());
  }

  void ParamControl::setFormatter(std::function<juce::String(float)> formatter) {
    formatter_ = std::move(formatter);
    repaint();
  }

  void ParamControl::setIcon(Icon icon) {
    if (toggle_) {
      toggle_->icon = icon;
      toggle_->as_text = false;
      style_ = Style::kIconToggle;
      toggle_->repaint();
    }
  }

  void ParamControl::resized() {
    auto bounds = getLocalBounds();
    switch (kind_) {
      case Kind::kKnob:
        if (label_.isVisible()) {
          int label_height = juce::jlimit(15, 24, bounds.getHeight() * 2 / 9);
          label_.setFont(fonts::label(juce::jlimit(12.0f, 17.0f, label_height * 0.88f)));
          label_.setBounds(bounds.removeFromBottom(label_height));
        }
        // The knob is narrower than its label (the reference leaves air between knobs).
        if (style_ == Style::kKnob)
          slider_.setBounds(bounds.withSizeKeepingCentre(juce::roundToInt(bounds.getWidth() * 0.8f), bounds.getHeight()));
        else
          slider_.setBounds(bounds);
        break;
      case Kind::kChoice: selector_->setBounds(bounds); break;
      case Kind::kToggle: toggle_->setBounds(bounds); break;
    }
  }

  void ParamControl::animate() {
    if (kind_ != Kind::kKnob)
      return;
    // The arc's hover thickening eases in and out (0.4 a frame at 60 Hz, so 0.64 here).
    if (style_ == Style::kKnob || style_ == Style::kBigKnob) {
      float target = slider_.isMouseOverOrDragging() ? 1.0f : 0.0f;
      if (std::abs(target - hover_) > 0.01f) {
        hover_ += 0.64f * (target - hover_);
        if (std::abs(target - hover_) <= 0.01f)
          hover_ = target;
        slider_.getProperties().set("hover", hover_);
        slider_.repaint();
      }
    }
    float live = 0.0f, right = 0.0f;
    bool valid = context_.liveParam(module_id_, spec_.name, live) && context_.liveParam(module_id_, spec_.name, right, 1);
    float range = std::max(1e-6f, spec_.max - spec_.min);
    if (valid == live_valid_ &&
        (!valid || (std::abs(live - live_shown_) < range * 0.002f && std::abs(right - live_right_) < range * 0.002f)))
      return;
    live_valid_ = valid;
    live_shown_ = live;
    live_right_ = right;
    repaint();
  }

  void ParamControl::paintOverChildren(juce::Graphics& g) {
    if (drag_hover_) {
      g.setColour(colours::kModulation.withAlpha(0.25f));
      g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
    }
    if (kind_ != Kind::kKnob)
      return;
    if (style_ != Style::kKnob && style_ != Style::kBigKnob) {
      // Bars and values: a modulation mark along the bottom edge.
      bool modulated = false;
      for (const patch::Routing& routing : context_.patch().routings)
        modulated = modulated || routing.target == address();
      if (modulated) {
        g.setColour(colours::kModulation.withAlpha(0.7f));
        auto mark = getLocalBounds().toFloat().removeFromBottom(2.0f);
        g.fillEllipse(mark.withSizeKeepingCentre(4.0f, 4.0f).translated(0.0f, -1.0f));
      }
      // Bars: a bright marker where modulation has taken the value.
      if (live_valid_ && (style_ == Style::kHSlider || style_ == Style::kVSlider)) {
        float t = juce::jlimit(0.0f, 1.0f, (live_shown_ - spec_.min) / std::max(1e-6f, spec_.max - spec_.min));
        auto bar = slider_.getBounds().toFloat();
        g.setColour(colours::kModulation);
        if (style_ == Style::kHSlider)
          g.fillRoundedRectangle(bar.getX() + t * (bar.getWidth() - 3.0f), bar.getY() - 1.0f, 3.0f, bar.getHeight() + 2.0f, 1.5f);
        else
          g.fillRoundedRectangle(bar.getX() - 1.0f, bar.getBottom() - 3.0f - t * (bar.getHeight() - 3.0f), bar.getWidth() + 2.0f,
                                 3.0f, 1.5f);
      }
      return;
    }

    // One arc per routing into this parameter, outside the knob's own arc.
    auto knob = slider_.getBounds().toFloat().reduced(2.0f);
    float radius = std::min(knob.getWidth(), knob.getHeight()) * 0.5f + 2.0f;
    auto centre = knob.getCentre();
    auto params = slider_.getRotaryParameters();
    float range = spec_.max - spec_.min;
    float position = range > 0.0f ? static_cast<float>((slider_.getValue() - spec_.min) / range) : 0.0f;
    std::string target = address();
    for (const patch::Routing& routing : context_.patch().routings) {
      if (routing.target != target)
        continue;
      float from = position;
      float to = position + routing.amount;
      if (routing.bipolar) {
        from = position - routing.amount * 0.5f;
        to = position + routing.amount * 0.5f;
      }
      from = juce::jlimit(0.0f, 1.0f, from);
      to = juce::jlimit(0.0f, 1.0f, to);
      float a = params.startAngleRadians + std::min(from, to) * (params.endAngleRadians - params.startAngleRadians);
      float b = params.startAngleRadians + std::max(from, to) * (params.endAngleRadians - params.startAngleRadians);
      juce::Path arc;
      arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, a, b, true);
      g.setColour(routing.bypass ? colours::kDisabled : colours::kModulation);
      g.strokePath(arc, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      radius += 3.0f;
    }

    // The live meter: a ring just outside the knob's arc (skin: meter arc 45 to the knob
    // arc's 40, thickness 3 to its 2), from where the knob sits to where modulation has taken
    // the value. Left and right are drawn apart where they differ.
    if (live_valid_ && range > 0.0f) {
      auto ring = slider_.getBounds().toFloat().reduced(1.0f);
      // The same geometry the knob is drawn with (LookAndFeel::drawRotarySlider).
      float u = std::min(ring.getWidth(), ring.getHeight() / 1.26f) / 40.0f;
      float ring_radius = 19.3f * u * 45.0f / 40.0f;
      juce::Point<float> ring_centre(ring.getCentreX(), ring.getY() + 20.0f * u + 1.0f);
      float sweep = params.endAngleRadians - params.startAngleRadians;
      float left = juce::jlimit(0.0f, 1.0f, (live_shown_ - spec_.min) / range);
      float right = juce::jlimit(0.0f, 1.0f, (live_right_ - spec_.min) / range);
      auto span = [&](float from, float to, juce::Colour colour) {
        if (std::abs(to - from) < 0.002f)
          return;
        juce::Path meter;
        meter.addCentredArc(ring_centre.x, ring_centre.y, ring_radius, ring_radius, 0.0f,
                            params.startAngleRadians + std::min(from, to) * sweep,
                            params.startAngleRadians + std::max(from, to) * sweep, true);
        g.setColour(colour);
        g.strokePath(meter, juce::PathStrokeType(std::max(1.6f, 2.1f * u)));
      };
      // Shared travel in the meter colour; where one side goes further, its own colour.
      bool same_side = (left - position) * (right - position) >= 0.0f;
      float shared = same_side ? (std::abs(left - position) < std::abs(right - position) ? left : right) : position;
      span(position, shared, juce::Colour(0xbbbb7520));
      span(shared, left, juce::Colour(0xff109999));
      span(shared, right, juce::Colour(0xff991025));
    }
  }

  void ParamControl::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu())
      showMenu();
  }

  void ParamControl::showMenu() {
    juce::PopupMenu menu;
    std::string target = address();
    const patch::Patch& patch = context_.patch();
    int item = 1;
    std::map<int, std::function<void()>> actions;
    auto add = [&](juce::PopupMenu& to, const juce::String& text, std::function<void()> action, bool ticked = false) {
      actions[item] = std::move(action);
      to.addItem(item++, text, true, ticked);
    };

    for (const patch::Routing& routing : patch.routings) {
      if (routing.target != target)
        continue;
      const patch::Module* source = patch.findModule(routing.source);
      juce::String source_name = source ? juce::String(source->name) : juce::String(routing.source);
      juce::PopupMenu sub;
      for (float amount : { 1.0f, 0.75f, 0.5f, 0.25f, 0.1f, -0.1f, -0.25f, -0.5f, -0.75f, -1.0f }) {
        add(
            sub, juce::String(juce::roundToInt(amount * 100.0f)) + "%",
            [this, routing, amount] {
              patch::Routing changed = routing;
              changed.amount = amount;
              context_.check(context_.editor().setRouting(changed));
              repaint();
            },
            std::abs(routing.amount - amount) < 1e-4f);
      }
      sub.addSeparator();
      add(sub, "Edit Amount...", [this, id = routing.id] { editAmount(id); });
      add(
          sub, "Bipolar",
          [this, routing] {
            patch::Routing changed = routing;
            changed.bipolar = !changed.bipolar;
            context_.check(context_.editor().setRouting(changed));
            repaint();
          },
          routing.bipolar);
      add(
          sub, "Bypass",
          [this, routing] {
            patch::Routing changed = routing;
            changed.bypass = !changed.bypass;
            context_.check(context_.editor().setRouting(changed));
            repaint();
          },
          routing.bypass);
      add(sub, "Remove", [this, id = routing.id] { context_.check(context_.editor().removeRouting(id)); });
      menu.addSubMenu("From " + source_name + " (" + juce::String(juce::roundToInt(routing.amount * 100.0f)) + "%)",
                      sub);
    }
    if (menu.getNumItems() > 0)
      menu.addSeparator();

    int assigned = -1;
    int free_slot = -1;
    for (int slot = 0; slot < patch::kNumAutomationSlots; ++slot) {
      if (patch.automation_slots[slot] == target)
        assigned = slot;
      if (free_slot < 0 && patch.automation_slots[slot].empty())
        free_slot = slot;
    }
    if (assigned >= 0)
      add(menu, "Clear Automation Slot " + juce::String(assigned + 1),
          [this, assigned] { context_.check(context_.editor().setAutomationSlot(assigned, "")); });
    else if (free_slot >= 0)
      add(menu, "Assign to Automation Slot " + juce::String(free_slot + 1),
          [this, free_slot, target] { context_.check(context_.editor().setAutomationSlot(free_slot, target)); });
    patch::EngineHost& host = context_.host();
    if (host.midiLearning() && host.midiLearnTarget() == target)
      add(menu, "Cancel MIDI Learn", [&host] { host.cancelMidiLearn(); });
    else
      add(menu, "MIDI Learn", [this, &host, target] {
        host.startMidiLearn(target);
        if (context_.report)
          context_.report("MIDI learn: move a controller for " + paramLabel(spec_).toStdString());
      });
    int cc = context_.editor().midiMappingFor(target);
    if (cc >= 0)
      add(menu, "Clear MIDI CC " + juce::String(cc),
          [this, target] { context_.check(context_.editor().clearMidiMapping(target)); });
    add(menu, "Reset to Default", [this] {
      setValue(spec_.default_value);
      refresh();
    });

    juce::Component::SafePointer<ParamControl> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe, actions](int result) {
      if (safe == nullptr)
        return;
      auto found = actions.find(result);
      if (found != actions.end())
        found->second();
    });
  }

  // A slider for one routing's amount, shown in a call-out.
  class AmountEditor : public juce::Component {
    public:
      AmountEditor(UiContext& context, std::string routing_id) : context_(context), routing_id_(std::move(routing_id)) {
        slider_.setSliderStyle(juce::Slider::LinearHorizontal);
        slider_.setRange(-100.0, 100.0, 0.1);
        slider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 60, 22);
        slider_.setTextValueSuffix("%");
        slider_.setDoubleClickReturnValue(true, 0.0);
        slider_.setColour(juce::Slider::trackColourId, colours::kModulation);
        if (const patch::Routing* routing = context.patch().findRouting(routing_id_))
          slider_.setValue(routing->amount * 100.0, juce::dontSendNotification);
        slider_.onDragStart = [this] { context_.editor().beginGesture(); };
        slider_.onDragEnd = [this] { context_.editor().endGesture(); };
        slider_.onValueChange = [this] {
          const patch::Routing* routing = context_.patch().findRouting(routing_id_);
          if (!routing)
            return;
          patch::Routing changed = *routing;
          changed.amount = static_cast<float>(slider_.getValue() / 100.0);
          context_.check(context_.editor().setRouting(changed));
        };
        addAndMakeVisible(slider_);
        setSize(280, 40);
      }
      void resized() override { slider_.setBounds(getLocalBounds().reduced(6)); }

    private:
      UiContext& context_;
      std::string routing_id_;
      juce::Slider slider_;
  };

  void ParamControl::editAmount(const std::string& routing_id) {
    if (context_.callOut)
      context_.callOut(std::make_unique<AmountEditor>(context_, routing_id), *this);
  }

  bool ParamControl::isInterestedInDragSource(const SourceDetails& details) {
    return isDragSource(details.description);
  }

  void ParamControl::itemDragEnter(const SourceDetails&) {
    drag_hover_ = true;
    repaint();
  }

  void ParamControl::itemDragExit(const SourceDetails&) {
    drag_hover_ = false;
    repaint();
  }

  void ParamControl::itemDropped(const SourceDetails& details) {
    drag_hover_ = false;
    std::string source = dragSourceId(details.description);
    if (source == module_id_)
      return;
    context_.check(!context_.editor().addRouting(source, address(), 0.5f).empty());
    repaint();
  }
} // namespace modulith::ui2
