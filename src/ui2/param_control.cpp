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

  ParamControl::ParamControl(UiContext& context, std::string module_id, const graph::ParamSpec& spec,
                             juce::Colour colour) : context_(context), module_id_(std::move(module_id)), spec_(spec) {
    const ValueDetails* details = spec.details;
    bool indexed = details && details->value_scale == ValueDetails::kIndexed;
    int steps = static_cast<int>(spec.max - spec.min);
    if (indexed && details->string_lookup && steps >= 2)
      kind_ = Kind::kChoice;
    else if (indexed && steps == 1)
      kind_ = Kind::kToggle;

    juce::String name = paramLabel(spec);
    label_.setText(name, juce::dontSendNotification);
    label_.setJustificationType(juce::Justification::centred);
    label_.setFont(juce::Font(juce::FontOptions(11.0f)));
    label_.setColour(juce::Label::textColourId, colours::kDimText);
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
        slider_.textFromValueFunction = [this](double value) { return formatValue(spec_, static_cast<float>(value)); };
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
        for (int i = 0; i <= steps; ++i)
          choice_.addItem(details->string_lookup[i], i + 1);
        choice_.onChange = [this] { setValue(spec_.min + choice_.getSelectedItemIndex()); };
        choice_.addMouseListener(this, false);
        addAndMakeVisible(choice_);
        break;
      case Kind::kToggle:
        toggle_.setButtonText(name);
        toggle_.onClick = [this] { setValue(toggle_.getToggleState() ? spec_.max : spec_.min); };
        toggle_.addMouseListener(this, false);
        addAndMakeVisible(toggle_);
        label_.setVisible(false);
        break;
    }
    setTooltip(details && !details->display_name.empty() ? juce::String(details->display_name) : name);
    refresh();
  }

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
      case Kind::kChoice:
        choice_.setSelectedItemIndex(juce::roundToInt(value - spec_.min), juce::dontSendNotification);
        break;
      case Kind::kToggle: toggle_.setToggleState(value > spec_.min, juce::dontSendNotification); break;
    }
    repaint();
  }

  void ParamControl::resized() {
    auto bounds = getLocalBounds();
    switch (kind_) {
      case Kind::kKnob:
        label_.setBounds(bounds.removeFromBottom(16));
        slider_.setBounds(bounds);
        break;
      case Kind::kChoice:
        label_.setBounds(bounds.removeFromBottom(16));
        choice_.setBounds(bounds.withSizeKeepingCentre(bounds.getWidth() - 4, 24));
        break;
      case Kind::kToggle: toggle_.setBounds(bounds.withSizeKeepingCentre(bounds.getWidth(), 28)); break;
    }
  }

  void ParamControl::paintOverChildren(juce::Graphics& g) {
    if (drag_hover_) {
      g.setColour(colours::kModulation.withAlpha(0.25f));
      g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
    }
    if (kind_ != Kind::kKnob)
      return;

    // One arc per routing into this parameter, outside the knob's own arc.
    auto knob = slider_.getBounds().toFloat().reduced(6.0f);
    float radius = std::min(knob.getWidth(), knob.getHeight()) * 0.5f + 3.0f;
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
