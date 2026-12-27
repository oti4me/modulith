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
    // A right-click is for the menu: it never moves the value.
    menu_click_ = event.mods.isPopupMenu();
    if (menu_click_)
      return;
    if (canEditDepth && canEditDepth(event.position, event.mods.isAltDown())) {
      editing_depth_ = true;
      last_y_ = event.position.y;
      if (depthStart)
        depthStart();
      return;
    }
    juce::Slider::mouseDown(event);
  }

  void KnobSlider::mouseDrag(const juce::MouseEvent& event) {
    if (menu_click_)
      return;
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
    if (menu_click_) {
      menu_click_ = false;
      return;
    }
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
      // Shown, dimmed, while the choice is "None": what the selector is for, not a dash.
      juce::String placeholder;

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
        if (arrows && text.equalsIgnoreCase("none")) {
          text = placeholder.isNotEmpty() ? placeholder : juce::String("Off");
          if (hover_ != 2)
            g.setColour(colours::kDimText);
        }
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

    entry_.setFont(fonts::label(12.0f));
    entry_.setJustification(juce::Justification::centred);
    entry_.setSelectAllWhenFocused(true);
    entry_.onReturnKey = [this] { commitValueEntry(); };
    entry_.onEscapeKey = [this] { entry_.setVisible(false); };
    entry_.onFocusLost = [this] { commitValueEntry(); };
    addChildComponent(entry_);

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
        // A drag from a routing's handle sets that routing's amount; Option-drag anywhere,
        // the most recent routing's.
        slider_.canEditDepth = [this](juce::Point<float> position, bool alt) {
          depth_routing_ = handleAt(position);
          if (!depth_routing_.empty() || !alt)
            return !depth_routing_.empty();
          for (const patch::Routing& routing : context_.patch().routings) {
            if (routing.target == address())
              depth_routing_ = routing.id;
          }
          return !depth_routing_.empty();
        };
        slider_.depthStart = [this] {
          depth_dragging_ = true;
          showHandleLabel(depth_routing_);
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
          showHandleLabel(depth_routing_);
          repaint();
        };
        slider_.depthEnd = [this] {
          depth_dragging_ = false;
          context_.editor().endGesture();
          handle_hover_ = slider_.isMouseOver() ? handleAt(slider_.getMouseXYRelative().toFloat()) : std::string();
          showHandleLabel(handle_hover_);
          repaint();
        };
        slider_.addMouseListener(this, false);
        addAndMakeVisible(slider_);
        break;
      case Kind::kChoice:
        selector_ = std::make_unique<Selector>();
        selector_->placeholder = label_.getText();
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

  // "LFO 1  40%" in a small dark tag, its dot in the source's colour.
  class ParamControl::HandleLabel : public juce::Component {
    public:
      HandleLabel() { setInterceptsMouseClicks(false, false); }
      juce::String text;
      juce::Colour colour;

      int preferredWidth() const {
        return juce::roundToInt(juce::GlyphArrangement::getStringWidth(fonts::label(12.0f), text)) + 30;
      }
      void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();
        g.setColour(themed(0xf01c1d21));
        g.fillRoundedRectangle(bounds, 5.0f);
        g.setColour(colour.withAlpha(0.8f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.0f);
        g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ bounds.getX() + 12.0f, bounds.getCentreY() }));
        g.setColour(colours::kText);
        g.setFont(fonts::label(12.0f));
        g.drawText(text, bounds.withTrimmedLeft(21.0f).withTrimmedRight(8.0f), juce::Justification::centredLeft, false);
      }
  };

  ParamControl::~ParamControl() {
    if (handle_label_ && handle_label_->getParentComponent())
      handle_label_->getParentComponent()->removeChildComponent(handle_label_.get());
  }

  void ParamControl::showHandleLabel(const std::string& routing_id) {
    const patch::Routing* routing = routing_id.empty() ? nullptr : context_.patch().findRouting(routing_id);
    juce::Component* top = getTopLevelComponent();
    if (!routing || !top || top == this) {
      if (handle_label_)
        handle_label_->setVisible(false);
      return;
    }
    if (!handle_label_)
      handle_label_ = std::make_unique<HandleLabel>();
    if (handle_label_->getParentComponent() != top)
      top->addChildComponent(*handle_label_);
    const patch::Module* source = context_.patch().findModule(routing->source);
    juce::String name = source ? juce::String(source->name) : juce::String(routing->source);
    int percent = juce::roundToInt(routing->amount * 100.0f);
    juce::String amount = (routing->bipolar ? juce::String::fromUTF8("\xc2\xb1") : juce::String(percent > 0 ? "+" : "")) +
                          juce::String(routing->bipolar ? std::abs(percent) : percent) + "%";
    handle_label_->text = name + "  " + amount + (routing->bypass ? "  (bypassed)" : "");
    handle_label_->colour = routing->bypass ? juce::Colour(colours::kDisabled)
                                            : source ? skin::theme(source->type).line.withAlpha(1.0f)
                                                     : juce::Colour(colours::kModulation);
    // Centred above the control, or below it where the editor's top edge is in the way.
    auto area = top->getLocalArea(this, getLocalBounds());
    int width = handle_label_->preferredWidth();
    int height = 24;
    int y = area.getY() - height - 4;
    if (y < 0)
      y = area.getBottom() + 4;
    int x = juce::jlimit(0, std::max(0, top->getWidth() - width), area.getCentreX() - width / 2);
    handle_label_->setBounds(x, y, width, height);
    handle_label_->setVisible(true);
    handle_label_->toFront(false);
    handle_label_->repaint();
  }


  void ParamControl::setValue(float value) {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (!module || paramValue(*module, spec_) == value)
      return;
    context_.check(context_.editor().setParam(module_id_, spec_.name, value));
    repaint();
  }

  void ParamControl::showValueEntry() {
    // A custom display (a formatter) may not read back, so its field takes the raw value.
    float value = static_cast<float>(slider_.getValue());
    entry_.setText(formatter_ ? juce::String(value, 3) : formatValue(spec_, value), false);
    int height = juce::jlimit(18, 24, getHeight());
    entry_.setBounds(getLocalBounds().withSizeKeepingCentre(std::max(getWidth(), 56), height));
    entry_.setVisible(true);
    entry_.toFront(true);
    entry_.grabKeyboardFocus();
    entry_.selectAll();
  }

  void ParamControl::commitValueEntry() {
    if (!entry_.isVisible())
      return;
    entry_.setVisible(false);
    juce::String text = entry_.getText();
    float value = 0.0f;
    bool parsed = false;
    if (formatter_) {
      parsed = text.containsAnyOf("0123456789");
      value = juce::jlimit(spec_.min, spec_.max, text.getFloatValue());
    } else {
      parsed = parseValue(spec_, text, value);
    }
    if (!parsed)
      return;
    if (spec_.details && spec_.details->value_scale == ValueDetails::kIndexed)
      value = std::round(value);
    setValue(value);
    refresh();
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
        case Style::kValue:
          slider_.setSliderStyle(juce::Slider::LinearBarVertical);
          // Drags from the value it has: a click alone changes nothing.
          slider_.setSliderSnapsToMousePosition(false);
          break;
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
    if (selector_)
      selector_->placeholder = label_.getText();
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
          // The label sits close under the knob, taking a sixth of the height.
          int label_height = juce::jlimit(13, 22, bounds.getHeight() * 16 / 100);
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

    // Everything here sits on the knob's own geometry, so the rings stay round the knob
    // whatever the control's shape.
    KnobGeometry knob = knobGeometry(slider_.getBounds().toFloat());
    auto params = slider_.getRotaryParameters();
    float sweep = params.endAngleRadians - params.startAngleRadians;
    float range = spec_.max - spec_.min;
    float position = range > 0.0f ? static_cast<float>((slider_.getValue() - spec_.min) / range) : 0.0f;
    auto arc = [&](float radius, float from, float to, juce::Colour colour, float thickness) {
      from = juce::jlimit(0.0f, 1.0f, from);
      to = juce::jlimit(0.0f, 1.0f, to);
      if (std::abs(to - from) < 0.002f)
        return;
      juce::Path path;
      path.addCentredArc(knob.centre.x, knob.centre.y, radius, radius, 0.0f, params.startAngleRadians + std::min(from, to) * sweep,
                         params.startAngleRadians + std::max(from, to) * sweep, true);
      g.setColour(colour);
      g.strokePath(path, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    };

    // The outer ring: how far each routing can take the value. They share the one ring
    // (thin, as the skin has it), so any number of routings stays inside the control.
    // At rest they are the modulation colour; under the mouse each takes its source's
    // colour, as the right-click menu shows them, so they can be told apart.
    std::string target = address();
    float shown = depth_dragging_ ? 1.0f : juce::jlimit(0.0f, 1.0f, hover_);
    auto routingColour = [&](const patch::Routing& routing) {
      if (routing.bypass)
        return juce::Colour(colours::kDisabled);
      juce::Colour rest = colours::kModulation.withAlpha(0.7f);
      const patch::Module* source = context_.patch().findModule(routing.source);
      if (!source)
        return rest;
      return rest.interpolatedWith(skin::theme(source->type).line.withAlpha(1.0f), shown);
    };
    for (const patch::Routing& routing : context_.patch().routings) {
      if (routing.target != target)
        continue;
      float from = routing.bipolar ? position - routing.amount * 0.5f : position;
      float to = routing.bipolar ? position + routing.amount * 0.5f : position + routing.amount;
      arc(knob.amount_radius, from, to, routingColour(routing), std::max(1.0f, 0.7f * knob.u));
    }

    // Under the mouse: a handle at the end of each routing's arc, to drag its amount.
    if (hover_ > 0.05f || depth_dragging_) {
      for (const patch::Routing& routing : context_.patch().routings) {
        if (routing.target != target)
          continue;
        float to = routing.bipolar ? position + routing.amount * 0.5f : position + routing.amount;
        float angle = params.startAngleRadians + juce::jlimit(0.0f, 1.0f, to) * sweep;
        juce::Point<float> at(knob.centre.x + knob.amount_radius * std::sin(angle),
                              knob.centre.y - knob.amount_radius * std::cos(angle));
        bool active = routing.id == handle_hover_ || (depth_dragging_ && routing.id == depth_routing_);
        float radius = std::max(2.5f, (active ? 1.9f : 1.4f) * knob.u);
        float alpha = shown;
        g.setColour(routingColour(routing).withAlpha(alpha));
        g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(at));
        if (active) {
          g.setColour(colours::kText.withMultipliedAlpha(alpha));
          g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(at), 1.0f);
        }
      }
    }

    // The inner ring: the live meter, from where the knob sits to where modulation has
    // taken the value. Left and right are drawn apart where they differ.
    if (live_valid_ && range > 0.0f) {
      float left = juce::jlimit(0.0f, 1.0f, (live_shown_ - spec_.min) / range);
      float right = juce::jlimit(0.0f, 1.0f, (live_right_ - spec_.min) / range);
      float thickness = std::max(1.5f, 1.5f * knob.u);
      // Shared travel in the meter colour; where one side goes further, its own colour.
      bool same_side = (left - position) * (right - position) >= 0.0f;
      float shared = same_side ? (std::abs(left - position) < std::abs(right - position) ? left : right) : position;
      arc(knob.meter_radius, position, shared, themed(0xffbe7012), thickness);
      arc(knob.meter_radius, shared, left, themed(0xff109999), thickness);
      arc(knob.meter_radius, shared, right, themed(0xff991025), thickness);
    }
  }

  void ParamControl::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu())
      showMenu();
  }

  std::string ParamControl::handleAt(juce::Point<float> in_slider) const {
    if (kind_ != Kind::kKnob || (style_ != Style::kKnob && style_ != Style::kBigKnob))
      return {};
    auto local = slider_.getLocalBounds().toFloat();
    KnobGeometry knob = knobGeometry(local);
    auto params = slider_.getRotaryParameters();
    float sweep = params.endAngleRadians - params.startAngleRadians;
    float range = spec_.max - spec_.min;
    float position = range > 0.0f ? static_cast<float>((slider_.getValue() - spec_.min) / range) : 0.0f;
    float reach = std::max(6.0f, 3.0f * knob.u);
    std::string found;
    float best = reach;
    for (const patch::Routing& routing : context_.patch().routings) {
      if (routing.target != address())
        continue;
      float to = routing.bipolar ? position + routing.amount * 0.5f : position + routing.amount;
      float angle = params.startAngleRadians + juce::jlimit(0.0f, 1.0f, to) * sweep;
      juce::Point<float> at(knob.centre.x + knob.amount_radius * std::sin(angle),
                            knob.centre.y - knob.amount_radius * std::cos(angle));
      float distance = at.getDistanceFrom(in_slider);
      if (distance <= best) {
        best = distance;
        found = routing.id;
      }
    }
    return found;
  }

  void ParamControl::mouseMove(const juce::MouseEvent& event) {
    std::string under = handleAt(event.getEventRelativeTo(&slider_).position);
    if (under == handle_hover_)
      return;
    handle_hover_ = under;
    slider_.setMouseCursor(under.empty() ? juce::MouseCursor::NormalCursor : juce::MouseCursor::UpDownResizeCursor);
    if (!depth_dragging_)
      showHandleLabel(under);
    repaint();
  }

  void ParamControl::mouseExit(const juce::MouseEvent&) {
    if (handle_hover_.empty())
      return;
    handle_hover_.clear();
    if (!depth_dragging_)
      showHandleLabel({});
    slider_.setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint();
  }

  namespace {
    // The menu of a control that is being modulated, drawn like the editor's other menus:
    // a row for each modulation (a knob for its amount, then bipolar, bypass and remove),
    // and the control's usual items underneath. It stays open while amounts are set.
    class ControlMenu : public juce::Component {
      public:
        using Item = std::pair<juce::String, std::function<void()>>;
        static constexpr int kRow = 42;
        static constexpr int kItem = 27;
        static constexpr int kPad = 8;
        static constexpr int kWidth = 330;
        static constexpr int kButton = 22;

        // `by_source`: the rows are what `target` (a source's id) modulates, named by destination.
        ControlMenu(UiContext& context, std::string target, std::vector<Item> items, juce::Component* owner,
                    bool by_source = false) :
            context_(context), target_(std::move(target)), items_(std::move(items)), owner_(owner), by_source_(by_source) {
          int width = kWidth;
          for (const Item& item : items_)
            width = std::max(width, juce::roundToInt(juce::GlyphArrangement::getStringWidth(fonts::light(16.0f), item.first)) + 44);
          setSize(width, 10);
          fit();
          // After the press that opened it has finished: that press is outside the menu too,
          // and would close it at once.
          juce::Component::SafePointer<ControlMenu> safe(this);
          juce::MessageManager::callAsync([safe] {
            if (safe)
              juce::Desktop::getInstance().addGlobalMouseListener(&safe->outside_);
          });
          editor_.setFont(fonts::label(12.0f));
          editor_.setJustification(juce::Justification::centredLeft);
          editor_.setInputRestrictions(8, "-.0123456789");
          editor_.onReturnKey = [this] { commitText(); };
          editor_.onEscapeKey = [this] { editor_.setVisible(false); };
          editor_.onFocusLost = [this] { commitText(); };
          addChildComponent(editor_);
        }
        ~ControlMenu() override { juce::Desktop::getInstance().removeGlobalMouseListener(&outside_); }

        // The routings into the control, in the patch's order.
        std::vector<patch::Routing> routings() const {
          std::vector<patch::Routing> list;
          for (const patch::Routing& routing : context_.patch().routings)
            if ((by_source_ ? routing.source : routing.target) == target_)
              list.push_back(routing);
          return list;
        }
        void fit() {
          int rows = static_cast<int>(routings().size());
          int height = kPad + rows * kRow + (rows > 0 ? 9 : 0) + static_cast<int>(items_.size()) * kItem + kPad;
          setSize(getWidth(), height);
        }
        int itemsTop() const {
          int rows = static_cast<int>(routings().size());
          return kPad + rows * kRow + (rows > 0 ? 9 : 0);
        }
        juce::Rectangle<int> rowArea(int row) const { return { 0, kPad + row * kRow, getWidth(), kRow }; }
        // 0 bipolar, 1 bypass, 2 remove.
        juce::Rectangle<int> buttonArea(int row, int button) const {
          return juce::Rectangle<int>(getWidth() - 14 - (3 - button) * (kButton + 6) + 6, 0, kButton, kButton)
              .withCentre({ getWidth() - 14 - (3 - button) * (kButton + 6) + 6 + kButton / 2, rowArea(row).getCentreY() });
        }
        juce::Rectangle<int> knobArea(int row) const {
          return juce::Rectangle<int>(34, 34).withCentre({ 14 + 17, rowArea(row).getCentreY() });
        }
        juce::Rectangle<int> amountArea(int row) const { return { 58, rowArea(row).getCentreY() + 1, 70, 16 }; }

        void paint(juce::Graphics& g) override {
          auto panel = getLocalBounds().toFloat().reduced(0.5f);
          g.setColour(themed(0xfa25272c).withAlpha(1.0f));
          g.fillRoundedRectangle(panel, 9.0f);
          g.setColour(themed(0xff3a3c40));
          g.drawRoundedRectangle(panel, 9.0f, 1.0f);

          std::vector<patch::Routing> list = routings();
          for (int row = 0; row < static_cast<int>(list.size()); ++row) {
            const patch::Routing& routing = list[static_cast<size_t>(row)];
            auto area = rowArea(row);
            if (hover_row_ == row || drag_row_ == row) {
              g.setColour(themed(0x18bbbbbb));
              g.fillRoundedRectangle(area.reduced(4, 1).toFloat(), 5.0f);
            }
            const patch::Module* source = context_.patch().findModule(routing.source);
            juce::Colour colour = source ? skin::theme(source->type).line.withAlpha(1.0f) : juce::Colour(colours::kModulation);
            juce::Colour off = themed(0xff6a6c70);
            drawKnob(g, knobArea(row).toFloat(), routing.amount, routing.bypass ? off : colour, routing.bypass);
            g.setColour(routing.bypass ? off : colours::kBrightText.withAlpha(0.92f));
            g.setFont(fonts::light(15.0f));
            juce::String name = source ? juce::String(source->name) : juce::String(routing.source);
            if (by_source_)
              name = destinationName(routing.target);
            g.drawFittedText(name, juce::Rectangle<int>(58, area.getY() + 4, buttonArea(row, 0).getX() - 64, 18),
                             juce::Justification::centredLeft, 1, 0.8f);
            if (!(editor_.isVisible() && edit_row_ == row)) {
              juce::String detail = juce::String(juce::roundToInt(routing.amount * 100.0f)) + "%";
              if (routing.bipolar)
                detail << "   bipolar";
              if (routing.bypass)
                detail << "   bypassed";
              g.setColour(routing.bypass ? off : themed(0xff9a9ca0));
              g.setFont(fonts::label(12.0f));
              g.drawText(detail, juce::Rectangle<int>(58, area.getCentreY() + 1, 200, 16), juce::Justification::centredLeft);
            }
            for (int button = 0; button < 3; ++button) {
              bool on = (button == 0 && routing.bipolar) || (button == 1 && routing.bypass);
              bool hover = hover_row_ == row && hover_button_ == button;
              drawButton(g, buttonArea(row, button).toFloat(), button, on, hover);
            }
          }
          int top = itemsTop();
          if (!list.empty()) {
            g.setColour(themed(0xff3a3c40));
            g.fillRect(8, top - 5, getWidth() - 16, 1);
          }
          for (int index = 0; index < static_cast<int>(items_.size()); ++index) {
            juce::Rectangle<int> area(0, top + index * kItem, getWidth(), kItem);
            if (hover_item_ == index) {
              g.setColour(themed(0x18bbbbbb));
              g.fillRoundedRectangle(area.reduced(4, 1).toFloat(), 5.0f);
            }
            g.setColour(colours::kBrightText.withAlpha(0.92f));
            g.setFont(fonts::light(16.0f));
            g.drawFittedText(items_[static_cast<size_t>(index)].first, area.reduced(14, 0), juce::Justification::centredLeft, 1, 0.85f);
          }
        }

        // Where the mouse is: a row (and one of its buttons), or an item underneath.
        void locate(juce::Point<int> at, int& row, int& button, int& item) const {
          row = button = item = -1;
          int rows = static_cast<int>(routings().size());
          if (at.y >= kPad && at.y < kPad + rows * kRow) {
            row = (at.y - kPad) / kRow;
            for (int i = 0; i < 3; ++i)
              if (buttonArea(row, i).expanded(3).contains(at))
                button = i;
          }
          else if (at.y >= itemsTop() && at.y < itemsTop() + static_cast<int>(items_.size()) * kItem)
            item = (at.y - itemsTop()) / kItem;
        }

        void mouseMove(const juce::MouseEvent& event) override {
          if (event.eventComponent != this)
            return;
          locate(event.getPosition(), hover_row_, hover_button_, hover_item_);
          repaint();
        }
        void mouseExit(const juce::MouseEvent& event) override {
          if (event.eventComponent != this)
            return;
          hover_row_ = hover_button_ = hover_item_ = -1;
          repaint();
        }
        void mouseDown(const juce::MouseEvent& event) override {
          if (event.eventComponent != this)
            return;
          int row, button, item;
          locate(event.getPosition(), row, button, item);
          std::vector<patch::Routing> list = routings();
          if (row >= 0 && row < static_cast<int>(list.size()) && button < 0) {
            drag_row_ = row;
            drag_id_ = list[static_cast<size_t>(row)].id;
            drag_start_ = list[static_cast<size_t>(row)].amount;
            context_.editor().beginGesture();
          }
        }
        void mouseDrag(const juce::MouseEvent& event) override {
          if (event.eventComponent != this || drag_row_ < 0)
            return;
          // Up for more; shift for fine steps.
          float travel = event.mods.isShiftDown() ? 900.0f : 180.0f;
          float amount = juce::jlimit(-1.0f, 1.0f, drag_start_ - event.getDistanceFromDragStartY() / travel);
          setAmount(drag_id_, amount);
        }
        void mouseUp(const juce::MouseEvent& event) override {
          if (event.eventComponent != this)
            return;
          bool dragged = drag_row_ >= 0;
          if (dragged) {
            context_.editor().endGesture();
            drag_row_ = -1;
            repaint();
          }
          if (event.mouseWasDraggedSinceMouseDown())
            return;
          int row, button, item;
          locate(event.getPosition(), row, button, item);
          std::vector<patch::Routing> list = routings();
          if (row >= 0 && row < static_cast<int>(list.size()) && button >= 0) {
            patch::Routing changed = list[static_cast<size_t>(row)];
            if (button == 2 && event.getNumberOfClicks() > 1)
              return; // a double-click's second click: the routing now in this row is another one
            if (button == 2)
              context_.check(context_.editor().removeRouting(changed.id));
            else {
              if (button == 0)
                changed.bipolar = !changed.bipolar;
              else
                changed.bypass = !changed.bypass;
              context_.check(context_.editor().setRouting(changed));
            }
            changedPatch();
            return;
          }
          if (item >= 0 && item < static_cast<int>(items_.size())) {
            std::function<void()> action = items_[static_cast<size_t>(item)].second;
            juce::Component::SafePointer<juce::Component> owner = owner_;
            close();
            if (owner && action)
              action();
          }
        }
        // Double-click a row: type its amount.
        void mouseDoubleClick(const juce::MouseEvent& event) override {
          if (event.eventComponent != this)
            return;
          int row, button, item;
          locate(event.getPosition(), row, button, item);
          std::vector<patch::Routing> list = routings();
          if (row < 0 || row >= static_cast<int>(list.size()) || button >= 0)
            return;
          edit_row_ = row;
          edit_id_ = list[static_cast<size_t>(row)].id;
          editor_.setBounds(amountArea(row).expanded(2, 2));
          editor_.setText(juce::String(juce::roundToInt(list[static_cast<size_t>(row)].amount * 100.0f)), false);
          editor_.setVisible(true);
          editor_.grabKeyboardFocus();
          editor_.selectAll();
          repaint();
        }
        void parentHierarchyChanged() override {
          if (getParentComponent() == nullptr)
            close();
        }

        void close() {
          if (closing_)
            return;
          closing_ = true;
          setVisible(false);
          juce::Component::SafePointer<ControlMenu> safe(this);
          juce::MessageManager::callAsync([safe] { delete safe.getComponent(); });
        }

      private:
        // "Osc 1  >  Level" for a routing's target.
        juce::String destinationName(const std::string& target) const {
          size_t dot = target.rfind('.');
          if (dot == std::string::npos)
            return target;
          std::string param = target.substr(dot + 1);
          const patch::Module* module = context_.patch().findModule(target.substr(0, dot));
          if (!module)
            return "Routing amount";
          const graph::ParamSpec* spec = nullptr;
          if (const graph::NodeType* type = graph::findNodeType(module->type))
            for (const graph::ParamSpec& candidate : type->params)
              if (candidate.name == param)
                spec = &candidate;
          return juce::String(module->name) + "  >  " + (spec ? paramLabel(*spec) : juce::String(param));
        }
        void setAmount(const std::string& id, float amount) {
          const patch::Routing* routing = context_.patch().findRouting(id);
          if (!routing)
            return;
          patch::Routing changed = *routing;
          changed.amount = amount;
          context_.check(context_.editor().setRouting(changed));
          changedPatch();
        }
        void commitText() {
          if (!editor_.isVisible())
            return;
          editor_.setVisible(false);
          if (editor_.getText().trim().isNotEmpty())
            setAmount(edit_id_, juce::jlimit(-1.0f, 1.0f, editor_.getText().getFloatValue() / 100.0f));
          repaint();
        }
        void changedPatch() {
          fit();
          if (owner_)
            owner_->repaint();
          repaint();
        }
        // The amount knob: zero at the top, an arc out to the amount in the source's colour.
        static void drawKnob(juce::Graphics& g, juce::Rectangle<float> area, float amount, juce::Colour colour, bool off) {
          auto centre = area.getCentre();
          float radius = area.getWidth() * 0.5f - 2.0f;
          constexpr float kSweep = 2.356f; // 135 degrees either way
          juce::Path track, arc;
          track.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, -kSweep, kSweep, true);
          g.setColour(themed(0xff3a3c40));
          g.strokePath(track, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
          g.setColour(themed(0xff2b2d32));
          g.fillEllipse(juce::Rectangle<float>(radius * 1.6f, radius * 1.6f).withCentre(centre));
          float angle = amount * kSweep;
          if (std::abs(amount) > 0.004f) {
            arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, std::min(0.0f, angle), std::max(0.0f, angle), true);
            g.setColour(colour);
            g.strokePath(arc, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
          }
          g.setColour(off ? themed(0xff77797d) : juce::Colour(colours::kBrightText));
          juce::Line<float> pointer(centre.getPointOnCircumference(radius * 0.3f, angle),
                                    centre.getPointOnCircumference(radius * 0.72f, angle));
          g.drawLine(pointer, 1.7f);
        }
        // 0: plus over minus (bipolar). 1: a struck circle (bypass). 2: an x (remove).
        static void drawButton(juce::Graphics& g, juce::Rectangle<float> area, int kind, bool on, bool hover) {
          juce::Colour amber = colours::kModulation;
          juce::Colour red = themed(0xffe0564a);
          juce::Colour ink = on ? amber.brighter(0.25f) : themed(0xff8a8c90);
          juce::Colour pad = on ? amber.withAlpha(0.2f) : themed(0x10bbbbbb);
          if (hover && kind == 2) {
            ink = red;
            pad = red.withAlpha(0.18f);
          }
          else if (hover && !on)
            ink = colours::kBrightText;
          g.setColour(pad);
          g.fillRoundedRectangle(area, 4.0f);
          g.setColour(ink);
          auto c = area.getCentre();
          float u = area.getWidth() / 18.0f;
          juce::Path path;
          if (kind == 0) {
            path.startNewSubPath(c.x, c.y - 5.5f * u);
            path.lineTo(c.x, c.y - 0.5f * u);
            path.startNewSubPath(c.x - 2.5f * u, c.y - 3.0f * u);
            path.lineTo(c.x + 2.5f * u, c.y - 3.0f * u);
            path.startNewSubPath(c.x - 2.5f * u, c.y + 3.5f * u);
            path.lineTo(c.x + 2.5f * u, c.y + 3.5f * u);
          }
          else if (kind == 1) {
            path.addEllipse(juce::Rectangle<float>(9.2f * u, 9.2f * u).withCentre(c));
            path.startNewSubPath(c.x - 4.0f * u, c.y + 4.0f * u);
            path.lineTo(c.x + 4.0f * u, c.y - 4.0f * u);
          }
          else {
            path.startNewSubPath(c.x - 3.5f * u, c.y - 3.5f * u);
            path.lineTo(c.x + 3.5f * u, c.y + 3.5f * u);
            path.startNewSubPath(c.x + 3.5f * u, c.y - 3.5f * u);
            path.lineTo(c.x - 3.5f * u, c.y + 3.5f * u);
          }
          g.strokePath(path, juce::PathStrokeType(1.4f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Hears every press on the desktop: one outside the menu closes it. (Its own listener,
        // so the menu's mouse handlers hear each of its events once, not twice.)
        struct Outside : juce::MouseListener {
            explicit Outside(ControlMenu& owner) : menu(owner) { }
            void mouseDown(const juce::MouseEvent& event) override {
              if (event.eventComponent != &menu && !menu.isParentOf(event.eventComponent))
                menu.close();
            }
            ControlMenu& menu;
        };
        Outside outside_{ *this };
        UiContext& context_;
        std::string target_;
        std::vector<Item> items_;
        juce::Component::SafePointer<juce::Component> owner_;
        bool by_source_ = false;
        juce::TextEditor editor_;
        int hover_row_ = -1, hover_button_ = -1, hover_item_ = -1;
        int drag_row_ = -1;
        std::string drag_id_;
        float drag_start_ = 0.0f;
        int edit_row_ = -1;
        std::string edit_id_;
        bool closing_ = false;
    };
  } // namespace

  void ParamControl::showMenu() {
    std::string target = address();
    const patch::Patch& patch = context_.patch();
    std::vector<ControlMenu::Item> items;
    auto add = [&](const juce::String& text, std::function<void()> action) { items.emplace_back(text, std::move(action)); };

    int assigned = -1;
    int free_slot = -1;
    for (int slot = 0; slot < patch::kNumAutomationSlots; ++slot) {
      if (patch.automation_slots[slot] == target)
        assigned = slot;
      if (free_slot < 0 && patch.automation_slots[slot].empty())
        free_slot = slot;
    }
    if (assigned >= 0)
      add("Clear Automation Slot " + juce::String(assigned + 1),
          [this, assigned] { context_.check(context_.editor().setAutomationSlot(assigned, "")); });
    else if (free_slot >= 0)
      add("Assign to Automation Slot " + juce::String(free_slot + 1),
          [this, free_slot, target] { context_.check(context_.editor().setAutomationSlot(free_slot, target)); });
    patch::EngineHost& host = context_.host();
    if (host.midiLearning() && host.midiLearnTarget() == target)
      add("Cancel MIDI Learn", [&host] { host.cancelMidiLearn(); });
    else
      add("MIDI Learn", [this, &host, target] {
        host.startMidiLearn(target);
        if (context_.report)
          context_.report("MIDI learn: move a controller for " + paramLabel(spec_).toStdString());
      });
    int cc = context_.editor().midiMappingFor(target);
    if (cc >= 0)
      add("Clear MIDI CC " + juce::String(cc), [this, target] { context_.check(context_.editor().clearMidiMapping(target)); });
    if (kind_ == Kind::kKnob)
      add("Type a Value...", [this] { showValueEntry(); });
    add("Reset to Default", [this] {
      setValue(spec_.default_value);
      refresh();
    });

    showRoutingMenu(context_, *this, target, false, std::move(items));
  }

  bool closeRoutingMenus(juce::Component& top) {
    bool any = false;
    for (int i = top.getNumChildComponents(); --i >= 0;) {
      if (auto* menu = dynamic_cast<ControlMenu*>(top.getChildComponent(i))) {
        menu->close();
        any = true;
      }
    }
    return any;
  }

  void showRoutingMenu(UiContext& context, juce::Component& anchor, const std::string& address, bool by_source,
                       std::vector<std::pair<juce::String, std::function<void()>>> items) {
    bool any = false;
    for (const patch::Routing& routing : context.patch().routings)
      any = any || (by_source ? routing.source : routing.target) == address;
    juce::Component* top = anchor.getTopLevelComponent();
    if (any && top && top != &anchor) {
      // The menu with a knob for each modulation, under the control.
      auto* menu = new ControlMenu(context, address, std::move(items), &anchor, by_source);
      auto under = top->getLocalArea(&anchor, anchor.getLocalBounds());
      int x = juce::jlimit(4, std::max(4, top->getWidth() - menu->getWidth() - 4), under.getX());
      int y = under.getBottom() + 2;
      if (y + menu->getHeight() > top->getHeight() - 4)
        y = std::max(4, under.getY() - menu->getHeight() - 2);
      menu->setTopLeftPosition(x, y);
      top->addAndMakeVisible(menu);
      menu->toFront(false);
      return;
    }

    juce::PopupMenu menu;
    for (size_t i = 0; i < items.size(); ++i)
      menu.addItem(static_cast<int>(i) + 1, items[i].first);
    juce::Component::SafePointer<juce::Component> safe(&anchor);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor), [safe, items](int result) {
      if (safe != nullptr && result > 0 && result <= static_cast<int>(items.size()))
        items[static_cast<size_t>(result - 1)].second();
    });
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
