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

// ModulationManager, part 5 of 5: slider registry and layout: the per-destination modulation amount sliders, which
// are shown, and where they are placed (inside the destination or in a callout).
// Split from modulation_manager.cpp in S6; the class is declared in modulation_manager.h.

#include "modulation_manager_internal.h"

void ModulationManager::createModulationSlider(std::string name, SynthSlider* slider, bool poly) {
  std::unique_ptr<ModulationDestination> destination = std::make_unique<ModulationDestination>(slider);
  modulation_destinations_->addAndMakeVisible(destination.get());
  destination->setRectangle(slider->isTextOrCurve());
  destination->setRotary(slider->isRotary());
  destination->setSizeMultiple(slider->getKnobSizeScale());

  destination_lookup_[name] = destination.get();
  all_destinations_.push_back(std::move(destination));
}

void ModulationManager::addModulationDestinations(const std::map<std::string, SynthSlider*>& sliders,
                                                  const modulith::output_map& mono_modulations,
                                                  const modulith::output_map& poly_modulations) {
  for (const auto& entry : sliders) {
    const std::string& name = entry.first;
    SynthSlider* slider = entry.second;
    auto mono = mono_modulations.find(name);
    if (mono == mono_modulations.end() || mono->second == nullptr || meter_lookup_.count(name))
      continue;

    bool rotary = slider->isRotary() && !slider->isTextOrCurve();
    Viewport* viewport = slider->findParentComponentOfClass<Viewport>();
    auto& groups = rotary ? rotary_meters_ : linear_meters_;
    auto group = groups.find(viewport);
    if (group == groups.end())
      continue; // viewport without headroom: no meter or drag target for this slider
    OpenGlMultiQuad* quads = group->second.get();

    int index = -1;
    std::vector<int>& free_indices = free_meter_indices_[quads];
    if (!free_indices.empty()) {
      index = free_indices.back();
      free_indices.pop_back();
    }
    else if (meter_counts_[quads] < quads->getMaxQuads()) {
      index = meter_counts_[quads]++;
      quads->setNumQuads(meter_counts_[quads]);
    }
    if (index < 0)
      continue; // headroom used up

    auto poly = poly_modulations.find(name);
    const modulith::Output* poly_total = poly == poly_modulations.end() ? nullptr : poly->second;
    slider_model_lookup_[name] = slider;
    createModulationMeter(mono->second, poly_total, slider, quads, index);
    slider->addSliderListener(this);
    createModulationSlider(name, slider, poly_total != nullptr);
  }
  updateModulationMeterLocations();
}

void ModulationManager::removeModulationDestinations(const std::map<std::string, SynthSlider*>& sliders) {
  for (const auto& entry : sliders) {
    const std::string& name = entry.first;
    auto model = slider_model_lookup_.find(name);
    if (model == slider_model_lookup_.end() || model->second != entry.second)
      continue;

    auto slot = meter_slots_.find(name);
    if (slot != meter_slots_.end()) {
      OpenGlMultiQuad* quads = slot->second.first;
      int index = slot->second.second;
      quads->setQuad(index, -2.0f, -2.0f, 0.0f, 0.0f);
      quads->setCoordinates(index, -1.0f, -1.0f, 2.0f, 2.0f);
      free_meter_indices_[quads].push_back(index);
      meter_slots_.erase(slot);
    }
    meter_lookup_.erase(name);

    auto destination = destination_lookup_.find(name);
    if (destination != destination_lookup_.end()) {
      ModulationDestination* removed = destination->second;
      if (temporarily_set_destination_ == removed)
        temporarily_set_destination_ = nullptr;
      destination_lookup_.erase(destination);
      all_destinations_.erase(
          std::remove_if(all_destinations_.begin(), all_destinations_.end(),
                         [removed](const std::unique_ptr<ModulationDestination>& d) { return d.get() == removed; }),
          all_destinations_.end());
    }
    if (temporarily_set_synth_slider_ == entry.second)
      temporarily_set_synth_slider_ = nullptr;
    slider_model_lookup_.erase(model);
  }
}

OpenGlComponent* ModulationManager::addModulationSource(ModulationButton* button,
                                                        const modulith::StatusOutput* readout) {
  std::string name = button->getName().toStdString();
  if (modulation_buttons_.count(name) && modulation_buttons_[name] == button)
    return nullptr;

  modulation_buttons_[name] = button;
  button->addListener(this);

  auto callout = std::make_unique<ExpandModulationButton>();
  addChildComponent(callout.get());
  addOpenGlComponent(callout->getGlComponent());
  callout->addListener(this);
  OpenGlComponent* gl_component = callout->getGlComponent();
  if (modulation_callout_buttons_.count(name))
    retired_callout_buttons_.push_back(std::move(modulation_callout_buttons_[name]));
  modulation_callout_buttons_[name] = std::move(callout);

  if (readout) {
    modulation_source_readouts_[name] = readout;
    smooth_mod_values_[name] = 0.0f;
    active_mod_values_[name] = false;
  }
  int capacity = static_cast<int>(modulation_buttons_.size());
  modulation_source_meters_->setNumPoints(std::min(capacity, static_cast<int>(modulation_source_readouts_.size())));
  return gl_component;
}

void ModulationManager::removeModulationSource(const std::string& name) {
  if (modulation_buttons_.count(name) == 0)
    return;
  if (current_source_ == modulation_buttons_[name])
    clearModulationSource();
  if (current_modulator_ == modulation_buttons_[name])
    current_modulator_ = nullptr;
  modulation_buttons_.erase(name);
  modulation_source_readouts_.erase(name);
  smooth_mod_values_.erase(name);
  active_mod_values_.erase(name);
  auto callout = modulation_callout_buttons_.find(name);
  if (callout != modulation_callout_buttons_.end()) {
    callout->second->setVisible(false);
    retired_callout_buttons_.push_back(std::move(callout->second));
    modulation_callout_buttons_.erase(callout);
  }
  modulation_source_meters_->setNumPoints(static_cast<int>(modulation_source_readouts_.size()));
}

void ModulationManager::hideUnusedHoverModulations() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr || changing_hover_modulation_)
    return;

  modulith::ModulationConnectionBank& bank = parent->getSynth()->getModulationBank();
  for (int i = 0; i < bank.numActive(); ++i) { // wired connections only (S9)
    modulith::ModulationConnection* connection = bank.atIndex(i);
    int index = connection->modulation_processor->index();
    if (connection->source_name.empty() || connection->destination_name.empty())
      modulation_hover_sliders_[index]->hideImmediately();
    else {
      SynthSlider* slider = slider_model_lookup_[connection->destination_name];
      if (slider == nullptr || !slider->isShowing())
        modulation_hover_sliders_[index]->hideImmediately();
    }
  }
}

void ModulationManager::makeCurrentModulatorAmountsVisible() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (current_modulator_ == nullptr || parent == nullptr)
    return;

  std::string source_name = current_modulator_->getName().toStdString();
  std::vector<modulith::ModulationConnection*> connections = parent->getSynth()->getSourceConnections(source_name);
  std::set<ModulationAmountKnob*> selected_modulation_sliders;

  int width = size_ratio_ * 24.0f;
  for (modulith::ModulationConnection* connection : connections) {
    int index = connection->modulation_processor->index();
    ModulationAmountKnob* selected_slider = selected_modulation_sliders_[index].get();
    selected_slider->setCurrentModulator(true);
    selected_modulation_sliders.insert(selected_slider);
    if (!selected_slider->hasAux()) {
      selected_slider->setValue(connection->modulation_processor->currentBaseValue(), dontSendNotification);
      selected_slider->redoImage();
    }
    selected_slider->setSource(connection->source_name);
    selected_slider->setCurrentModulator(connection->source_name == source_name);
    selected_slider->setBipolar(connection->modulation_processor->isBipolar());
    selected_slider->setStereo(connection->modulation_processor->isStereo());
    selected_slider->setBypass(connection->modulation_processor->isBypassed());

    if (slider_model_lookup_.count(connection->destination_name) == 0)
      continue;

    SynthSlider* destination_slider = slider_model_lookup_[connection->destination_name];
    if (slider_model_lookup_[connection->destination_name] == nullptr)
      return;
    Rectangle<int> destination_bounds = getLocalArea(destination_slider, destination_slider->getLocalBounds());

    int center_x = destination_bounds.getCentreX();
    int left = destination_bounds.getX();
    int right = destination_bounds.getRight();

    int bottom = destination_bounds.getBottom();
    int top = destination_bounds.getY();
    int center_y = destination_bounds.getCentreY();

    BubbleComponent::BubblePlacement placement = destination_slider->getModulationPlacement();
    selected_slider->setPopupPlacement(placement);
    if (placement == BubbleComponent::below)
      selected_slider->setBounds(center_x - width / 2, bottom, width, width);
    else if (placement == BubbleComponent::above)
      selected_slider->setBounds(center_x - width / 2, top - width, width, width);
    else if (placement == BubbleComponent::left)
      selected_slider->setBounds(left - width, center_y - width / 2, width, width);
    else
      selected_slider->setBounds(right, center_y - width / 2, width, width);

    selected_slider->makeVisible(destination_slider->isShowing());
  }

  for (auto& selected_slider : selected_modulation_sliders_) {
    if (selected_modulation_sliders.count(selected_slider.get()) == 0)
      selected_slider->makeVisible(false);
  }
}

void ModulationManager::makeModulationsVisible(SynthSlider* destination, bool visible) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (destination == nullptr || parent == nullptr || changing_hover_modulation_)
    return;

  std::string name = destination->getName().toStdString();
  if (slider_model_lookup_[name] != destination)
    return;

  std::vector<modulith::ModulationConnection*> connections = parent->getSynth()->getDestinationConnections(name);
  std::vector<ModulationAmountKnob*> modulation_hover_sliders;

  bool current_modulation_showing = false;
  for (modulith::ModulationConnection* connection : connections) {
    int index = connection->modulation_processor->index();
    ModulationAmountKnob* hover_slider = modulation_hover_sliders_[index].get();
    if (current_modulator_ && current_modulator_->getName() == String(connection->source_name))
      current_modulation_showing = true;
    else
      modulation_hover_sliders.push_back(hover_slider);
    if (!hover_slider->hasAux()) {
      hover_slider->setValue(connection->modulation_processor->currentBaseValue(), dontSendNotification);
      hover_slider->redoImage();
    }
    hover_slider->setSource(connection->source_name);
    hover_slider->setBipolar(connection->modulation_processor->isBipolar());
    hover_slider->setStereo(connection->modulation_processor->isStereo());
    hover_slider->setBypass(connection->modulation_processor->isBypassed());
  }

  int hover_slider_width = size_ratio_ * 24.0f;
  if (current_modulation_showing) {
    auto position = modulation_hover_sliders.begin() + (modulation_hover_sliders.size() + 1) / 2;
    modulation_hover_sliders.insert(position, nullptr);
    if (modulation_hover_sliders.size() % 2 == 0)
      modulation_hover_sliders.insert(modulation_hover_sliders.end(), nullptr);
  }
  int num_sliders = (int)modulation_hover_sliders.size();

  Rectangle<int> destination_bounds = getLocalArea(destination, destination->getLocalBounds());
  int x = destination_bounds.getRight();
  int y = destination_bounds.getBottom();
  int beginning_offset = hover_slider_width * num_sliders / 2;
  int delta_x = 0;
  int delta_y = 0;

  BubbleComponent::BubblePlacement placement = destination->getModulationPlacement();
  if (placement == BubbleComponent::below) {
    x = destination_bounds.getCentreX() - beginning_offset;
    delta_x = hover_slider_width;
  }
  else if (placement == BubbleComponent::above) {
    x = destination_bounds.getCentreX() - beginning_offset;
    y = destination_bounds.getY() - hover_slider_width;
    delta_x = hover_slider_width;
  }
  else if (placement == BubbleComponent::left) {
    x = destination_bounds.getX() - hover_slider_width;
    y = destination_bounds.getCentreY() - beginning_offset;
    delta_y = hover_slider_width;
  }
  else {
    y = destination_bounds.getCentreY() - beginning_offset;
    delta_y = hover_slider_width;
  }

  std::unordered_set<ModulationAmountKnob*> lookup(modulation_hover_sliders.begin(), modulation_hover_sliders.end());
  for (auto& hover_slider : modulation_hover_sliders_) {
    if (lookup.count(hover_slider.get()) == 0)
      hover_slider->makeVisible(false);
  }

  for (ModulationAmountKnob* hover_slider : modulation_hover_sliders) {
    if (hover_slider) {
      hover_slider->setPopupPlacement(placement);
      hover_slider->setBounds(x, y, hover_slider_width, hover_slider_width);
      hover_slider->makeVisible(visible);
      hover_slider->redoImage();
    }
    x += delta_x;
    y += delta_y;
  }
}

void ModulationManager::positionModulationAmountSlidersInside(
    const std::string& source, std::vector<modulith::ModulationConnection*> connections) {
  static constexpr float kRightPopupPositionX = 150;
  int total_connections = static_cast<int>(connections.size());
  ModulationButton* modulation_button = modulation_buttons_[source];
  ExpandModulationButton* expand_button = modulation_callout_buttons_[source].get();
  expand_button->setVisible(false);

  if (expand_button == current_expanded_modulation_)
    hideModulationAmountCallout();

  for (int i = 0; i < total_connections; ++i) {
    modulith::ModulationConnection* connection = connections[i];
    int index = connection->modulation_processor->index();
    ModulationAmountKnob* slider = modulation_amount_sliders_[index].get();
    slider->setVisible(showingInParents(modulation_button));
    Point<int> point = getLocalPoint(modulation_button, Point<int>(0, 0));
    slider->setBounds(modulation_button->getModulationAmountBounds(i, total_connections) + point);

    BubbleComponent::BubblePlacement popup_position = BubbleComponent::below;
    if (slider->getX() < kRightPopupPositionX)
      popup_position = BubbleComponent::right;
    if (getWidth() - slider->getRight() < kRightPopupPositionX)
      popup_position = BubbleComponent::left;
    slider->setPopupPlacement(popup_position);

    std::string name = connection->destination_name;
    if (slider_model_lookup_.count(name))
      slider->setDestinationComponent(slider_model_lookup_[name], name);
    else
      slider->setDestinationComponent(nullptr, name);

    slider->setMouseClickGrabsKeyboardFocus(true);
    slider->redoImage();
  }
}

void ModulationManager::positionModulationAmountSlidersCallout(
    const std::string& source, std::vector<modulith::ModulationConnection*> connections) {
  ModulationButton* modulation_button = modulation_buttons_[source];
  ExpandModulationButton* expand_button = modulation_callout_buttons_[source].get();
  expand_button->setBounds(getLocalArea(modulation_button, modulation_button->getModulationAreaBounds()));
  expand_button->setVisible(showingInParents(modulation_button));

  std::vector<ModulationAmountKnob*> amount_controls;
  for (modulith::ModulationConnection* connection : connections) {
    int index = connection->modulation_processor->index();
    amount_controls.push_back(modulation_amount_sliders_[index].get());
    ModulationAmountKnob* slider = modulation_amount_sliders_[index].get();

    std::string name = connection->destination_name;
    if (slider_model_lookup_.count(name))
      slider->setDestinationComponent(slider_model_lookup_[name], name);
    else
      slider->setDestinationComponent(nullptr, name);

    slider->setVisible(false);
  }

  expand_button->setSliders(amount_controls);
  if (expand_button == current_expanded_modulation_)
    showModulationAmountCallout(source);
}

void ModulationManager::showModulationAmountCallout(const std::string& source) {
  static constexpr int kSliderWidth = 30;
  static constexpr int kPadding = 5;

  ModulationButton* modulation_button = modulation_buttons_[source];
  current_expanded_modulation_ = modulation_callout_buttons_[source].get();
  std::vector<ModulationAmountKnob*> amount_controls = current_expanded_modulation_->getSliders();

  int num_sliders = static_cast<int>(amount_controls.size());
  int columns = current_expanded_modulation_->getNumColumns(num_sliders);
  int rows = (num_sliders + columns - 1) / columns;
  int width = kSliderWidth * columns + 2 * kPadding;
  int height = kSliderWidth * rows + 2 * kPadding;
  Rectangle<int> top_level_modulation_bounds = getLocalArea(modulation_button, modulation_button->getLocalBounds());
  int start_x = top_level_modulation_bounds.getX() + (modulation_button->getWidth() - width) / 2;
  start_x = std::min(getWidth() - width, std::max(0, start_x));
  int start_y = top_level_modulation_bounds.getBottom();
  start_y = std::min(getHeight() - height, start_y);

  modulation_expansion_box_.setVisible(true);
  modulation_expansion_box_.setAmountControls(amount_controls);
  modulation_expansion_box_.setBounds(start_x, start_y, width, height);
  modulation_expansion_box_.setRounding(findValue(Skin::kBodyRounding));
  modulation_expansion_box_.grabKeyboardFocus();

  int row = 0;
  int column = 0;
  for (ModulationAmountKnob* slider : amount_controls) {
    int x = column * kSliderWidth + kPadding;
    int y = height - (row + 1) * kSliderWidth - kPadding;
    slider->setBounds(start_x + x, start_y + y, kSliderWidth, kSliderWidth);
    slider->setVisible(true);
    slider->setMouseClickGrabsKeyboardFocus(false);
    slider->redoImage();
    slider->getQuadComponent()->setAlwaysOnTop(true);

    column++;
    if (column >= columns) {
      column = 0;
      row++;
    }
  }
}

void ModulationManager::hideModulationAmountCallout() {
  if (current_expanded_modulation_ == nullptr)
    return;

  std::vector<ModulationAmountKnob*> amount_controls = current_expanded_modulation_->getSliders();
  for (ModulationAmountKnob* slider : amount_controls) {
    slider->setVisible(false);
    slider->getQuadComponent()->setAlwaysOnTop(false);
  }

  modulation_expansion_box_.setVisible(false);
  current_expanded_modulation_ = nullptr;
}

void ModulationManager::positionModulationAmountSliders(const std::string& source) {
  static constexpr int kMaxModulationsAcross = 3;
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr)
    return;

  ModulationButton* modulation_button = modulation_buttons_[source];
  Rectangle<int> modulation_area = modulation_button->getModulationAreaBounds();
  int area_width = std::max(1, modulation_area.getWidth());
  int max_modulation_height = (kMaxModulationsAcross * modulation_area.getHeight()) / area_width;
  int max_modulations_inside = kMaxModulationsAcross * max_modulation_height;

  std::vector<modulith::ModulationConnection*> connections = parent->getSynth()->getSourceConnections(source);
  int total_connections = static_cast<int>(connections.size());
  if (total_connections) {
    if (total_connections && total_connections > max_modulations_inside)
      positionModulationAmountSlidersCallout(source, connections);
    else
      positionModulationAmountSlidersInside(source, connections);
  }
  else
    modulation_callout_buttons_[source]->setVisible(false);
}

void ModulationManager::positionModulationAmountSliders() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr)
    return;

  for (auto& modulation_slider : modulation_amount_sliders_)
    modulation_slider->setVisible(false);

  for (auto& modulation_button : modulation_buttons_) {
    std::string name = modulation_button.second->getName().toStdString();
    positionModulationAmountSliders(name);
  }
}
