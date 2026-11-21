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

// ModulationManager, part 3 of 5: interaction: selecting a source, dragging it onto destinations, hover and wheel
// edits, and the slider mouse callbacks.
// Split from modulation_manager.cpp in S6; the class is declared in modulation_manager.h.

#include "modulation_manager_internal.h"

void ModulationManager::modulationSelected(ModulationButton* source) {
  for (auto& button : modulation_buttons_)
    button.second->setActiveModulation(button.second == source);

  current_modulator_ = source;
  for (auto& hover_slider : modulation_hover_sliders_)
    hover_slider->makeVisible(false);
  makeCurrentModulatorAmountsVisible();
  setModulationAmounts();
  positionModulationAmountSliders();
}

void ModulationManager::modulationClicked(ModulationButton* source) {
  hideUnusedHoverModulations();
  positionModulationAmountSliders();
}

void ModulationManager::modulationCleared() {
  makeCurrentModulatorAmountsVisible();
}

void ModulationManager::startModulationMap(ModulationButton* source, const MouseEvent& e) {
  if (!hasFreeConnection())
    return;

  mouse_drag_position_ = getLocalPoint(source, e.getPosition());
  current_source_ = source;
  dragging_ = true;
  Rectangle<int> global_bounds = getLocalArea(current_source_, current_source_->getLocalBounds());
  Point<int> global_start = global_bounds.getCentre();
  mouse_drag_start_ = global_start;
  modulation_destinations_->setVisible(true);
  int widget_margin = findValue(Skin::kWidgetMargin);

  std::map<Viewport*, int> rotary_indices;
  std::map<Viewport*, int> linear_indices;
  for (auto& rotary_destination_group : rotary_destinations_)
    rotary_indices[rotary_destination_group.first] = 0;

  for (auto& linear_destination_group : linear_destinations_)
    linear_indices[linear_destination_group.first] = 0;

  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  std::string source_name = source->getName().toStdString();
  std::set<std::string> active_destinations;
  std::vector<modulith::ModulationConnection*> connections = parent->getSynth()->getSourceConnections(source_name);
  for (modulith::ModulationConnection* connection : connections)
    active_destinations.insert(connection->destination_name);

  for (auto& destination : destination_lookup_) {
    SynthSlider* model = slider_model_lookup_[destination.first];
    bool should_show = model->isShowing() && model->getSectionParent()->isActive() &&
        current_source_->getName() != String(destination.first);
    Viewport* viewport = model->findParentComponentOfClass<Viewport>();
    destination.second->setVisible(should_show);
    destination.second->setActive(active_destinations.count(destination.first));
    destination.second->setMargin(widget_margin);

    Point<int> position = getLocalPoint(model, Point<int>(0, 0));
    Rectangle<int> slider_bounds = model->getLocalBounds() + position;
    destination.second->setBounds(slider_bounds);

    Component* extra_target = model->getExtraModulationTarget();
    if (extra_target) {
      Rectangle<int> bounds = destination.second->getFillBounds().toNearestInt() + position;

      Point<int> top_left = getLocalPoint(extra_target, Point<int>(0, 0));
      Rectangle<int> extra_bounds(top_left.x, top_left.y, extra_target->getWidth(), extra_target->getHeight());
      bounds = bounds.getUnion(extra_bounds);
      destination.second->setBounds(bounds);
    }

    if (should_show) {
      if (destination.second->isRotary()) {
        destination.second->setIndex(rotary_indices[viewport]);
        rotary_indices[viewport] = rotary_indices[viewport] + 1;
      }
      else {
        destination.second->setIndex(linear_indices[viewport]);
        linear_indices[viewport] = linear_indices[viewport] + 1;
      }
      setDestinationQuadBounds(destination.second);
    }
  }

  for (auto& index_count : rotary_indices) {
    rotary_destinations_[index_count.first]->setNumQuads(index_count.second);
    rotary_destinations_[index_count.first]->setAlpha(index_count.second > 0 ? 1.0f : 0.0f);
  }

  for (auto& index_count : linear_indices) {
    linear_destinations_[index_count.first]->setNumQuads(index_count.second);
    linear_destinations_[index_count.first]->setAlpha(index_count.second > 0 ? 1.0f : 0.0f);
  }
}

void ModulationManager::setDestinationQuadBounds(ModulationDestination* destination) {
  Point<float> top_left = destination->getBounds().getTopLeft().toFloat();
  Rectangle<float> draw_bounds = destination->getLocalBounds().toFloat() + top_left;
  if (!destination->hasExtraModulationTarget())
    draw_bounds = destination->getFillBounds() + top_left;
  float global_width = getWidth();
  float global_height = getHeight();
  float x = 2.0f * draw_bounds.getX() / global_width - 1.0f;
  float y = 1.0f - 2.0f * draw_bounds.getBottom() / global_height;
  float width = 2.0f * draw_bounds.getWidth() / global_width;
  float height = 2.0f * draw_bounds.getHeight() / global_height;

  float offset = destination->isActive() ? -2.0f : 0.0f;

  Viewport* viewport = destination->getDestinationSlider()->findParentComponentOfClass<Viewport>();
  if (destination->isRotary())
    rotary_destinations_[viewport]->setQuad(destination->getIndex(), x + offset, y, width, height);
  else
    linear_destinations_[viewport]->setQuad(destination->getIndex(), x + offset, y, width, height);
}

void ModulationManager::modulationDraggedToHoverSlider(ModulationAmountKnob* hover_slider) {
  if (hover_slider->isCurrentModulator() || hover_slider->hasAux() || current_modulator_ == nullptr)
    return;

  std::string name = hover_slider->getOriginalName().toStdString();
  std::string source_name = current_modulator_->getName().toStdString();
  modulith::ModulationConnection* connection = getConnection(source_name, name);
  if (connection == nullptr) {
    float value = hover_slider->getValue() * 0.5f;
    hover_slider->setValue(0.0f, sendNotificationSync);
    temporarily_set_hover_slider_ = hover_slider;

    connectModulation(source_name, name);
    setModulationValues(source_name, name, value, false, false, false);
    connection = getConnection(source_name, name);

    int new_index = connection->modulation_processor->index();
    addAuxConnection(new_index, hover_slider->index());
    setModulationSliderValues(new_index, value);
  }
}

void ModulationManager::modulationDraggedToComponent(Component* component, bool bipolar) {
  if (component && current_modulator_ && destination_lookup_.count(component->getName().toStdString())) {
    std::string name = component->getName().toStdString();

    if (getConnection(current_modulator_->getName().toStdString(), name) == nullptr) {
      ModulationDestination* destination = destination_lookup_[name];
      SynthSlider* slider = destination->getDestinationSlider();

      float percent = slider->valueToProportionOfLength(slider->getValue());
      float modulation_amount = 1.0f - percent;
      if (bipolar)
        modulation_amount = std::min(modulation_amount, percent) * 2.0f;
      modulation_amount = std::max(modulation_amount, kDefaultModulationRatio);

      temporarily_set_destination_ = destination;
      temporarily_set_synth_slider_ = slider_model_lookup_[name];

      std::string source_name = current_modulator_->getName().toStdString();
      connectModulation(source_name, name);
      setModulationValues(source_name, name, modulation_amount, bipolar, false, false);
      destination->setActive(true);
      setDestinationQuadBounds(destination);

      SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
      std::vector<modulith::ModulationConnection*> connections = parent->getSynth()->getDestinationConnections(name);

      for (modulith::ModulationConnection* connection : connections) {
        if (connection->source_name == source_name && connection->destination_name == name) {
          int index = connection->modulation_processor->index();
          showModulationAmountOverlay(selected_modulation_sliders_[index].get());
        }
      }

      setVisibleMeterBounds();
      makeModulationsVisible(slider, true);
    }
    else
      modulationsChanged(name);
  }
}

void ModulationManager::setTemporaryModulationBipolar(Component* component, bool bipolar) {
  if (current_modulator_ == nullptr || component != temporarily_set_destination_ || component == nullptr)
    return;

  std::string source_name = current_modulator_->getName().toStdString();
  std::string name = component->getName().toStdString();
  ModulationDestination* destination = destination_lookup_[name];
  SynthSlider* slider = destination->getDestinationSlider();

  float percent = slider->valueToProportionOfLength(slider->getValue());
  float modulation_amount = 1.0f - percent;
  if (bipolar)
    modulation_amount = std::min(modulation_amount, percent) * 2.0f;
  modulation_amount = std::max(modulation_amount, kDefaultModulationRatio);

  int index = getModulationIndex(source_name, name);
  setModulationValues(source_name, name, modulation_amount, bipolar, false, false);
  temporarily_set_bipolar_ = bipolar;
  showModulationAmountOverlay(selected_modulation_sliders_[index].get());
}

void ModulationManager::clearTemporaryModulation() {
  if (temporarily_set_destination_ && current_modulator_) {
    temporarily_set_destination_->setActive(false);
    setDestinationQuadBounds(temporarily_set_destination_);
    temporarily_set_destination_ = nullptr;
    std::string source_name = current_modulator_->getName().toStdString();
    removeModulation(source_name, temporarily_set_synth_slider_->getName().toStdString());
    temporarily_set_synth_slider_ = nullptr;

    hideModulationAmountOverlay();
  }
}

void ModulationManager::clearTemporaryHoverModulation() {
  if (temporarily_set_hover_slider_ && current_modulator_) {
    std::string name = temporarily_set_hover_slider_->getOriginalName().toStdString();

    std::string source_name = current_modulator_->getName().toStdString();
    removeModulation(source_name, temporarily_set_hover_slider_->getOriginalName().toStdString());
    temporarily_set_hover_slider_ = nullptr;
  }
}

void ModulationManager::modulationDragged(const MouseEvent& e) {
  if (!dragging_)
    return;

  mouse_drag_position_ = getLocalPoint(current_source_, e.getPosition());
  Component* component = getComponentAt(mouse_drag_position_.x, mouse_drag_position_.y);
  ModulationAmountKnob* hover_knob = nullptr;
  for (int i = 0; i < modulith::kMaxModulationConnections; ++i) {
    if (modulation_amount_sliders_[i].get() == component)
      hover_knob = modulation_amount_sliders_[i].get();
    else if (modulation_hover_sliders_[i].get() == component)
      hover_knob = modulation_hover_sliders_[i].get();
    else if (selected_modulation_sliders_[i].get() == component)
      hover_knob = selected_modulation_sliders_[i].get();
  }

  if (hover_knob && hover_knob->isCurrentModulator())
    return;

  bool bipolar = e.mods.isAnyModifierKeyDown();
  if (temporarily_set_destination_ && temporarily_set_destination_ != component)
    clearTemporaryModulation();
  if (temporarily_set_hover_slider_ && temporarily_set_hover_slider_ != component)
    clearTemporaryHoverModulation();

  else if (temporarily_set_synth_slider_ && temporarily_set_bipolar_ != bipolar)
    setTemporaryModulationBipolar(component, bipolar);

  if (hover_knob)
    modulationDraggedToHoverSlider(hover_knob);
  else
    modulationDraggedToComponent(component, bipolar);
}

void ModulationManager::modulationWheelMoved(const MouseEvent& e, const MouseWheelDetails& wheel) {
  if (!dragging_ || current_modulator_ == nullptr || temporarily_set_destination_ == nullptr)
    return;

  MouseEvent new_event(e.source, e.position, ModifierKeys(), e.pressure, e.orientation, e.rotation, e.tiltX, e.tiltY,
                       e.eventComponent, e.originalComponent, e.eventTime, e.mouseDownPosition, e.mouseDownTime,
                       e.getNumberOfClicks(), e.mouseWasDraggedSinceMouseDown());
  std::string source_name = current_modulator_->getName().toStdString();
  std::string destination_name = temporarily_set_destination_->getName().toStdString();
  int index = getModulationIndex(source_name, destination_name);
  if (index >= 0)
    selected_modulation_sliders_[index]->mouseWheelMove(new_event, wheel);
}

void ModulationManager::endModulationMap() {
  temporarily_set_destination_ = nullptr;
  temporarily_set_synth_slider_ = nullptr;
  temporarily_set_hover_slider_ = nullptr;
  dragging_ = false;

  setModulationAmounts();
  positionModulationAmountSliders();
  current_source_ = nullptr;
  for (auto& rotary_destination_group : rotary_destinations_)
    rotary_destination_group.second->setAlpha(0.0f);

  for (auto& linear_destination_group : linear_destinations_)
    linear_destination_group.second->setAlpha(0.0f);

  modulation_destinations_->setVisible(false);
  drag_quad_.setThickness(0.0f, true);
  hideModulationAmountOverlay();
}

void ModulationManager::modulationLostFocus(ModulationButton* source) {
  source->setActiveModulation(false);
  clearModulationSource();
}

void ModulationManager::clearModulationSource() {
  if (current_modulator_) {
    for (auto& selected_slider : selected_modulation_sliders_)
      selected_slider->makeVisible(false);
  }
  current_modulator_ = nullptr;
  setModulationAmounts();
}

void ModulationManager::showModulationAmountOverlay(ModulationAmountKnob* slider) {
  modulith::ModulationConnection* connection = getConnection(slider->index());
  if (connection == nullptr || meter_lookup_.count(connection->destination_name) == 0)
    return;

  ModulationMeter* meter = meter_lookup_[connection->destination_name].get();
  if (!meter->destination()->isShowing())
    return;

  if (meter->isRotary()) {
    editing_rotary_amount_quad_.setTargetComponent(meter);
    editing_rotary_amount_quad_.setAdditive(false);
    meter->setAmountQuadVertices(editing_rotary_amount_quad_);
    meter->setModulationAmountQuad(editing_rotary_amount_quad_, slider->getValue(), slider->isBipolar());

    editing_rotary_amount_quad_.setThickness(2.0f);
    editing_rotary_amount_quad_.setAlpha(1.0f);
    editing_rotary_amount_quad_.setActive(true);
  }
  else {
    editing_linear_amount_quad_.setTargetComponent(meter);
    editing_linear_amount_quad_.setAdditive(false);
    meter->setAmountQuadVertices(editing_linear_amount_quad_);
    meter->setModulationAmountQuad(editing_linear_amount_quad_, slider->getValue(), slider->isBipolar());

    editing_linear_amount_quad_.setAlpha(1.0f);
    editing_linear_amount_quad_.setActive(true);
  }
}

void ModulationManager::hideModulationAmountOverlay() {
  if (changing_hover_modulation_)
    return;

  editing_rotary_amount_quad_.setAlpha(0.0f);
  editing_linear_amount_quad_.setAlpha(0.0f);
}

void ModulationManager::hoverStarted(SynthSlider* slider) {
  if (changing_hover_modulation_)
    return;

  if (!enteringHoverValue())
    makeModulationsVisible(slider, true);

  ModulationAmountKnob* amount_knob = dynamic_cast<ModulationAmountKnob*>(slider);
  if (amount_knob)
    showModulationAmountOverlay(amount_knob);
  else
    hideModulationAmountOverlay();
}

void ModulationManager::hoverEnded(SynthSlider* slider) {
  hideModulationAmountOverlay();
}

void ModulationManager::menuFinished(SynthSlider* slider) {
  if (current_modulator_ && current_modulator_->isVisible())
    current_modulator_->grabKeyboardFocus();
}

void ModulationManager::mouseDown(SynthSlider* slider) {
  for (auto& amount_knob : modulation_hover_sliders_) {
    if (slider == amount_knob.get())
      return;
  }

  if (modulation_expansion_box_.isVisible())
    return;

  modulith::ModulationConnection* connection = getConnectionForModulationSlider(slider);
  if (connection && !connection->source_name.empty() && !connection->destination_name.empty())
    modulationSelected(modulation_buttons_[connection->source_name]);
  else {
    clearModulationSource();
    hideModulationAmountOverlay();
    makeModulationsVisible(slider, true);
  }
}

void ModulationManager::mouseUp(SynthSlider* slider) {
  if (current_modulator_ && current_modulator_->isVisible())
    current_modulator_->grabKeyboardFocus();
}

void ModulationManager::doubleClick(SynthSlider* slider) {
  changing_hover_modulation_ = false;
  modulith::ModulationConnection* connection = getConnectionForModulationSlider(slider);
  if (connection)
    removeModulation(connection->source_name, connection->destination_name);
  setModulationAmounts();

  if (current_modulator_ && current_modulator_->isVisible())
    current_modulator_->grabKeyboardFocus();
}

void ModulationManager::beginModulationEdit(SynthSlider* slider) {
  changing_hover_modulation_ = true;
}

void ModulationManager::endModulationEdit(SynthSlider* slider) {
  changing_hover_modulation_ = false;
}

void ModulationManager::buttonClicked(Button* button) {
  for (auto& callout_button : modulation_callout_buttons_) {
    if (button == callout_button.second.get()) {
      bool new_button = button != current_expanded_modulation_;
      hideModulationAmountCallout();
      if (new_button)
        showModulationAmountCallout(callout_button.first);
      return;
    }
  }

  SynthSection::buttonClicked(button);
}

bool ModulationManager::enteringHoverValue() {
  for (int i = 0; i < modulith::kMaxModulationConnections; ++i) {
    if (modulation_amount_sliders_[i] && modulation_amount_sliders_[i]->enteringValue())
      return true;
    if (modulation_hover_sliders_[i] && modulation_hover_sliders_[i]->enteringValue())
      return true;
    if (selected_modulation_sliders_[i] && selected_modulation_sliders_[i]->enteringValue())
      return true;
  }
  return false;
}
