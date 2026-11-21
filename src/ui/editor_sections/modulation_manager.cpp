/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

// ModulationAmountKnob, and ModulationManager part 1 of 5: construction, layout and reset.
// The other parts are modulation_manager_{connections,interaction,meters,sliders}.cpp.

#include "modulation_manager_internal.h"


ModulationAmountKnob::ModulationAmountKnob(String name, int index) :
    SynthSlider(name), color_component_(nullptr), index_(index) {
  setModulationKnob();
  bypass_ = false;
  stereo_ = false;
  bipolar_ = false;
  draw_background_ = false;
  name_ = name;
  editing_ = false;

  setShowPopupOnHover(true);
  setTextEntrySizePercent(2.0f, 1.0f);
  setDoubleClickReturnValue(false, 0.0f);
  setWantsKeyboardFocus(false);
  showing_ = true;
  hovering_ = false;
  current_modulator_ = false;
}

void ModulationAmountKnob::mouseDown(const MouseEvent& e) {
  if (e.mods.isMiddleButtonDown())
    toggleBypass();

  if (e.mods.isPopupMenu()) {
    SynthSlider::mouseExit(e);

    PopupItems options;
    options.addItem(kDisconnect, "Remove");
    options.addItem(kToggleBypass, bypass_ ? "Unbypass" : "Bypass");
    options.addItem(kToggleBipolar, bipolar_ ? "Make Unipolar" : "Make Bipolar");
    options.addItem(kToggleStereo, stereo_ ? "Make Mono" : "Make Stereo");
    options.addItem(-1, "");

    if (has_parameter_assignment_)
      options.addItem(kArmMidiLearn, "Learn MIDI Assignment");

    if (has_parameter_assignment_ && synth_interface_->getSynth()->isMidiMapped(getName().toStdString()))
      options.addItem(kClearMidiLearn, "Clear MIDI Assignment");

    options.addItem(kManualEntry, "Enter Value");

    hovering_ = false;
    redoImage();

    auto callback = [=](int selection) { handleModulationMenuCallback(selection); };
    auto cancel = [=]() {
      for (SliderListener* listener : slider_listeners_)
        listener->menuFinished(this);
    };
    parent_->showPopupSelector(this, e.getPosition(), options, callback, cancel);

    for (SliderListener* listener : slider_listeners_)
      listener->mouseDown(this);
  }
  else {
    SynthSlider::mouseDown(e);
    MouseInputSource source = e.source;

    if (source.isMouse() && source.canDoUnboundedMovement()) {
      editing_ = true;
      source.hideCursor();
      source.enableUnboundedMouseMovement(true);
      mouse_down_position_ = e.getScreenPosition();
      for (SliderListener* listener : slider_listeners_)
        listener->beginModulationEdit(this);
    }
  }
}

void ModulationAmountKnob::mouseUp(const MouseEvent& e) {
  if (!e.mods.isPopupMenu()) {
    SynthSlider::mouseUp(e);

    MouseInputSource source = e.source;
    if (source.isMouse() && source.canDoUnboundedMovement()) {
      source.showMouseCursor(MouseCursor::NormalCursor);
      source.enableUnboundedMouseMovement(false);
      if (getScreenBounds().contains(e.getScreenPosition()))
        editing_ = false;
      source.setScreenPosition(mouse_down_position_.toFloat());
    }
  }
}

void ModulationAmountKnob::mouseExit(const MouseEvent& e) {
  if (!editing_) {
    for (SliderListener* listener : slider_listeners_)
      listener->endModulationEdit(this);
  }
  editing_ = false;
  SynthSlider::mouseExit(e);
}

void ModulationAmountKnob::toggleBypass() {
  bypass_ = !bypass_;
  for (Listener* listener : listeners_)
    listener->setModulationBypass(this, bypass_);
  setColors();
}

void ModulationAmountKnob::handleModulationMenuCallback(int result) {
  if (result == kDisconnect) {
    for (Listener* listener : listeners_)
      listener->disconnectModulation(this);
  }
  else if (result == kToggleBypass)
    toggleBypass();
  else if (result == kToggleBipolar) {
    bipolar_ = !bipolar_;
    for (Listener* listener : listeners_)
      listener->setModulationBipolar(this, bipolar_);
  }
  else if (result == kToggleStereo) {
    stereo_ = !stereo_;
    for (Listener* listener : listeners_)
      listener->setModulationStereo(this, stereo_);
  }
  else
    handlePopupResult(result);

  if (result != kManualEntry) {
    for (SliderListener* listener : slider_listeners_)
      listener->menuFinished(this);
  }
}

void ModulationAmountKnob::makeVisible(bool visible) {
  if (visible == showing_)
    return;

  showing_ = visible;
  setVisible(visible);
  setAlpha((showing_ || hovering_) ? 1.0f : 0.0f);
}

void ModulationAmountKnob::hideImmediately() {
  setAlpha(0.0f, true);
  showing_ = false;
  hovering_ = false;
  setVisible(false);
}

void ModulationAmountKnob::setCurrentModulator(bool current) {
  if (current_modulator_ == current)
    return;

  setColour(Skin::kRotaryArc, findColour(Skin::kModulationMeterControl, true));
  current_modulator_ = current;
}

void ModulationAmountKnob::setDestinationComponent(Component* component, const std::string& name) {
  color_component_ = component;
  setPopupPrefix(modulith::Parameters::getDisplayName(name) + ": ");

  if (color_component_)
    setColour(Skin::kRotaryArc, color_component_->findColour(Skin::kRotaryArc, true));
}

Colour ModulationAmountKnob::getInternalColor() {
  if (color_component_)
    return color_component_->findColour(Skin::kRotaryArc, true);
  return findColour(Skin::kModulationMeterControl, true);
}

void ModulationAmountKnob::setSource(const std::string& name) {
  setPopupPrefix(ModulationMatrix::getMenuSourceDisplayName(name) + ": ");
  repaint();
}

ModulationManager::ModulationManager(std::map<std::string, ModulationButton*> modulation_buttons,
                                     std::map<std::string, SynthSlider*> sliders, modulith::output_map mono_modulations,
                                     modulith::output_map poly_modulations,
                                     std::map<Viewport*, int> extra_meter_capacity) :
    SynthSection("modulation_manager"), drag_quad_(Shaders::kRingFragment),
    current_modulator_quad_(Shaders::kRoundedRectangleBorderFragment),
    editing_rotary_amount_quad_(Shaders::kRotaryModulationFragment),
    editing_linear_amount_quad_(Shaders::kLinearModulationFragment), modifying_(false), dragging_(false),
    changing_hover_modulation_(false), current_modulator_(nullptr) {
  current_modulator_quad_.setQuad(0, -1.0f, -1.0f, 2.0f, 2.0f);
  drag_quad_.setTargetComponent(this);
  editing_rotary_amount_quad_.setTargetComponent(this);
  editing_rotary_amount_quad_.setActive(false);
  editing_rotary_amount_quad_.setQuad(0, -1.0f, -1.0f, 2.0f, 2.0f);
  editing_linear_amount_quad_.setTargetComponent(this);
  editing_linear_amount_quad_.setActive(false);
  editing_linear_amount_quad_.setQuad(0, -1.0f, -1.0f, 2.0f, 2.0f);
  addOpenGlComponent(&modulation_expansion_box_);
  modulation_expansion_box_.setVisible(false);
  modulation_expansion_box_.setWantsKeyboardFocus(true);
  modulation_expansion_box_.addListener(this);
  modulation_expansion_box_.setAlwaysOnTop(true);

  setSkinOverride(Skin::kModulationDragDrop);

  last_milliseconds_ = Time::currentTimeMillis();
  current_source_ = nullptr;
  current_expanded_modulation_ = nullptr;
  temporarily_set_destination_ = nullptr;
  temporarily_set_synth_slider_ = nullptr;
  temporarily_set_hover_slider_ = nullptr;
  temporarily_set_bipolar_ = false;
  num_voices_readout_ = nullptr;

  modulation_buttons_ = modulation_buttons;
  for (auto& modulation_button : modulation_buttons_) {
    modulation_button.second->addListener(this);

    modulation_callout_buttons_[modulation_button.first] = std::make_unique<ExpandModulationButton>();
    addChildComponent(modulation_callout_buttons_[modulation_button.first].get());
    addOpenGlComponent(modulation_callout_buttons_[modulation_button.first]->getGlComponent());
    modulation_callout_buttons_[modulation_button.first]->addListener(this);
  }

  modulation_source_meters_ =
      std::make_unique<BarRenderer>(static_cast<int>(modulation_buttons.size()) + kExtraModulationSources);
  modulation_source_meters_->setNumPoints(static_cast<int>(modulation_buttons.size()));
  modulation_source_meters_->setBarWidth(0.0f);
  addAndMakeVisible(modulation_source_meters_.get());
  modulation_source_meters_->setInterceptsMouseClicks(false, false);

  setInterceptsMouseClicks(false, true);

  modulation_destinations_ = std::make_unique<Component>();
  modulation_destinations_->setInterceptsMouseClicks(false, true);

  slider_model_lookup_ = sliders;
  std::map<Viewport*, int> num_rotary_meters;
  std::map<Viewport*, int> num_linear_meters;
  for (auto& slider : slider_model_lookup_) {
    if (mono_modulations[slider.first]) {
      bool rotary = slider.second->isRotary() && !slider.second->isTextOrCurve();
      Viewport* viewport = slider.second->findParentComponentOfClass<Viewport>();
      if (rotary)
        num_rotary_meters[viewport] = num_rotary_meters[viewport] + 1;
      else
        num_linear_meters[viewport] = num_linear_meters[viewport] + 1;
    }
  }

  for (auto& extra : extra_meter_capacity) {
    num_rotary_meters[extra.first] += 0; // make sure both groups exist for dynamic viewports
    num_linear_meters[extra.first] += 0;
  }
  std::map<Viewport*, int> rotary_totals = num_rotary_meters;
  std::map<Viewport*, int> linear_totals = num_linear_meters;

  for (auto& rotary_meters : num_rotary_meters) {
    int capacity = rotary_meters.second + extra_meter_capacity[rotary_meters.first];
    rotary_destinations_[rotary_meters.first] = std::make_unique<OpenGlMultiQuad>(capacity, Shaders::kCircleFragment);
    rotary_destinations_[rotary_meters.first]->setTargetComponent(this);
    rotary_destinations_[rotary_meters.first]->setScissorComponent(rotary_meters.first);
    rotary_destinations_[rotary_meters.first]->setAlpha(0.0f, true);

    rotary_meters_[rotary_meters.first] =
        std::make_unique<OpenGlMultiQuad>(capacity, Shaders::kRotaryModulationFragment);
    rotary_meters_[rotary_meters.first]->setTargetComponent(this);
    rotary_meters_[rotary_meters.first]->setScissorComponent(rotary_meters.first);
  }
  for (auto& linear_meters : num_linear_meters) {
    int capacity = linear_meters.second + extra_meter_capacity[linear_meters.first];
    linear_destinations_[linear_meters.first] =
        std::make_unique<OpenGlMultiQuad>(capacity, Shaders::kRoundedRectangleFragment);
    linear_destinations_[linear_meters.first]->setTargetComponent(this);
    linear_destinations_[linear_meters.first]->setScissorComponent(linear_meters.first);
    linear_destinations_[linear_meters.first]->setAlpha(0.0f, true);

    linear_meters_[linear_meters.first] =
        std::make_unique<OpenGlMultiQuad>(capacity, Shaders::kLinearModulationFragment);
    linear_meters_[linear_meters.first]->setTargetComponent(this);
    linear_meters_[linear_meters.first]->setScissorComponent(linear_meters.first);
  }

  for (auto& slider : slider_model_lookup_) {
    std::string name = slider.first;
    const modulith::Output* mono_total = mono_modulations[name];

    if (mono_total == nullptr)
      continue;

    bool rotary = slider.second->isRotary() && !slider.second->isTextOrCurve();
    Viewport* viewport = slider.second->findParentComponentOfClass<Viewport>();
    const modulith::Output* poly_total = poly_modulations[name];

    if (rotary) {
      int index = num_rotary_meters[viewport] - 1;
      num_rotary_meters[viewport] = index;
      createModulationMeter(mono_total, poly_total, slider.second, rotary_meters_[viewport].get(), index);
    }
    else {
      int index = num_linear_meters[viewport] - 1;
      num_linear_meters[viewport] = index;
      createModulationMeter(mono_total, poly_total, slider.second, linear_meters_[viewport].get(), index);
    }

    slider.second->addSliderListener(this);
    createModulationSlider(name, slider.second, poly_total != nullptr);
  }

  for (auto& total : rotary_totals) {
    meter_counts_[rotary_meters_[total.first].get()] = total.second;
    rotary_meters_[total.first]->setNumQuads(total.second);
  }
  for (auto& total : linear_totals) {
    meter_counts_[linear_meters_[total.first].get()] = total.second;
    linear_meters_[total.first]->setNumQuads(total.second);
  }

  addChildComponent(modulation_destinations_.get());

  for (int i = 0; i < modulith::kMaxModulationConnections; ++i) {
    std::string name = "modulation_" + std::to_string(i + 1) + "_amount";
    modulation_amount_sliders_[i] = std::make_unique<ModulationAmountKnob>(name, i);
    modulation_amount_sliders_[i]->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
    addSlider(modulation_amount_sliders_[i].get());
    modulation_amount_sliders_[i]->addSliderListener(this);
    modulation_amount_sliders_[i]->addModulationAmountListener(this);
    modulation_amount_lookup_[name] = modulation_amount_sliders_[i].get();

    modulation_hover_sliders_[i] = std::make_unique<ModulationAmountKnob>(name, i);
    modulation_hover_sliders_[i]->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
    addSlider(modulation_hover_sliders_[i].get());
    modulation_hover_sliders_[i]->setAlpha(0.0f, true);
    modulation_hover_sliders_[i]->addSliderListener(this);
    modulation_hover_sliders_[i]->addModulationAmountListener(this);
    modulation_hover_sliders_[i]->setDrawWhenNotVisible(true);

    selected_modulation_sliders_[i] = std::make_unique<ModulationAmountKnob>(name, i);
    selected_modulation_sliders_[i]->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
    addSlider(selected_modulation_sliders_[i].get());
    selected_modulation_sliders_[i]->setAlpha(0.0f, true);
    selected_modulation_sliders_[i]->addSliderListener(this);
    selected_modulation_sliders_[i]->addModulationAmountListener(this);
    selected_modulation_sliders_[i]->setDrawWhenNotVisible(true);
  }
}

ModulationManager::~ModulationManager() { }

void ModulationManager::resized() {
  float meter_thickness = findValue(Skin::kKnobModMeterArcThickness);
  Colour meter_center_color = findColour(Skin::kModulationMeter, true);
  Colour meter_left_color = findColour(Skin::kModulationMeterLeft, true);
  Colour meter_right_color = findColour(Skin::kModulationMeterRight, true);

  editing_rotary_amount_quad_.setColor(meter_center_color);
  editing_rotary_amount_quad_.setAltColor(meter_center_color);
  editing_rotary_amount_quad_.setModColor(meter_center_color);
  editing_linear_amount_quad_.setColor(meter_center_color);
  editing_linear_amount_quad_.setAltColor(meter_center_color);
  editing_linear_amount_quad_.setModColor(meter_center_color);

  for (auto& rotary_meter_group : rotary_meters_) {
    rotary_meter_group.second->setThickness(meter_thickness);
    rotary_meter_group.second->setModColor(meter_center_color);
    rotary_meter_group.second->setColor(meter_left_color);
    rotary_meter_group.second->setAltColor(meter_right_color);
  }

  for (auto& linear_meter_group : linear_meters_) {
    linear_meter_group.second->setModColor(meter_center_color);
    linear_meter_group.second->setColor(meter_left_color);
    linear_meter_group.second->setAltColor(meter_right_color);
  }

  modulation_destinations_->setBounds(getLocalBounds());
  modulation_source_meters_->setBounds(getLocalBounds());

  updateModulationMeterLocations();

  Colour meter_control = findColour(Skin::kModulationMeterControl, true);
  current_modulator_quad_.setColor(meter_control);
  drag_quad_.setColor(meter_control);
  drag_quad_.setAltColor(findColour(Skin::kWidgetBackground, true));

  modulation_expansion_box_.setColor(findColour(Skin::kBody, true));

  Colour lighten_screen = findColour(Skin::kLightenScreen, true);
  float rounding = parent_->findValue(Skin::kLabelBackgroundRounding);

  for (auto& rotary_destination_group : rotary_destinations_)
    rotary_destination_group.second->setColor(lighten_screen);

  for (auto& linear_destination_group : linear_destinations_) {
    linear_destination_group.second->setColor(lighten_screen);
    linear_destination_group.second->setRounding(rounding);
  }

  SynthSection::resized();
  clearModulationSource();
  positionModulationAmountSliders();
}

void ModulationManager::parentHierarchyChanged() {
  SynthSection::parentHierarchyChanged();
  if (!modulation_source_readouts_.empty())
    return;

  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr)
    return;

  for (auto& mod_button : modulation_buttons_) {
    modulation_source_readouts_[mod_button.first] = parent->getSynth()->getStatusOutput(mod_button.first);
    smooth_mod_values_[mod_button.first] = 0.0f;
    active_mod_values_[mod_button.first] = false;
  }

  num_voices_readout_ = parent->getSynth()->getStatusOutput("num_voices");
}

void ModulationManager::reset() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr || modifying_)
    return;

  for (auto& meter : meter_lookup_) {
    int num_modulations = parent->getSynth()->getNumModulations(meter.first);
    meter.second->setModulated(num_modulations);
    meter.second->setVisible(num_modulations);
  }

  for (auto& button : modulation_buttons_)
    button.second->setActiveModulation(button.second->isActiveModulation());

  setModulationAmounts();
  if (getWidth() > 0)
    positionModulationAmountSliders();
  initAuxConnections();
}
