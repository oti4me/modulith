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

// ModulationManager, part 2 of 5: connection model: the modulation connections behind the sliders, their amounts and
// settings, and the auxiliary (doubled-up) connections.
// Split from modulation_manager.cpp in S6; the class is declared in modulation_manager.h.

#include "modulation_manager_internal.h"

void ModulationManager::modulationAmountChanged(SynthSlider* slider) {
  std::string slider_name = slider->getName().toStdString();
  std::string source_name = current_modulator_->getName().toStdString();
  setModulationValues(source_name, slider_name, slider->getModulationAmount(), slider->isModulationBipolar(),
                      slider->isModulationStereo(), slider->isModulationBypassed());
  modulation_buttons_[source_name]->repaint();
}

void ModulationManager::modulationRemoved(SynthSlider* slider) {
  std::string slider_name = slider->getName().toStdString();
  std::string source_name = current_modulator_->getName().toStdString();

  removeModulation(source_name, slider_name);
  modulation_buttons_[source_name]->repaint();
}

void ModulationManager::modulationDisconnected(modulith::ModulationConnection* connection, bool last) {
  if (current_modulator_ == nullptr)
    return;

  if (meter_lookup_.count(connection->destination_name)) {
    meter_lookup_[connection->destination_name]->setModulated(!last);
    meter_lookup_[connection->destination_name]->setVisible(!last);
  }
}

bool ModulationManager::hasFreeConnection() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  modulith::ModulationConnectionBank& bank = parent->getSynth()->getModulationBank();
  for (int i = 0; i < bank.numActive(); ++i) { // wired connections only (S9)
    modulith::ModulationConnection* connection = bank.atIndex(i);
    if (connection->source_name.empty() && connection->destination_name.empty())
      return true;
  }
  return false;
}

void ModulationManager::disconnectModulation(ModulationAmountKnob* modulation_knob) {
  modulith::ModulationConnection* connection = getConnectionForModulationSlider(modulation_knob);
  while (connection && !connection->source_name.empty() && !connection->destination_name.empty()) {
    removeModulation(connection->source_name, connection->destination_name);
    connection = getConnectionForModulationSlider(modulation_knob);
  }

  setModulationAmounts();
}

void ModulationManager::setModulationSettings(ModulationAmountKnob* modulation_knob) {
  modulith::ModulationConnection* connection = getConnectionForModulationSlider(modulation_knob);
  float value = modulation_knob->getValue();
  bool bipolar = modulation_knob->isBipolar();
  bool stereo = modulation_knob->isStereo();
  bool bypass = modulation_knob->isBypass();

  int index = modulation_knob->index();
  modulation_amount_sliders_[index]->setBipolar(bipolar);
  modulation_amount_sliders_[index]->setStereo(stereo);
  modulation_amount_sliders_[index]->setBypass(bypass);
  modulation_hover_sliders_[index]->setBipolar(bipolar);
  modulation_hover_sliders_[index]->setStereo(stereo);
  modulation_hover_sliders_[index]->setBypass(bypass);
  selected_modulation_sliders_[index]->setBipolar(bipolar);
  selected_modulation_sliders_[index]->setStereo(stereo);
  selected_modulation_sliders_[index]->setBypass(bypass);

  setModulationValues(connection->source_name, connection->destination_name, value, bipolar, stereo, bypass);
}

void ModulationManager::setModulationBypass(ModulationAmountKnob* modulation_knob, bool bypass) {
  setModulationSettings(modulation_knob);
}

void ModulationManager::setModulationBipolar(ModulationAmountKnob* modulation_knob, bool bipolar) {
  setModulationSettings(modulation_knob);
}

void ModulationManager::setModulationStereo(ModulationAmountKnob* modulation_knob, bool stereo) {
  setModulationSettings(modulation_knob);
}

void ModulationManager::modulationsChanged(const std::string& destination) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  hideUnusedHoverModulations();
  SynthSlider* slider = slider_model_lookup_[destination];
  if (current_modulator_)
    makeCurrentModulatorAmountsVisible();
  else if (slider)
    makeModulationsVisible(slider, slider->isShowing());

  if (parent == nullptr)
    return;

  if (meter_lookup_.count(destination) == 0)
    return;

  int num_modulations = parent->getSynth()->getNumModulations(destination);
  meter_lookup_[destination]->setModulated(num_modulations);
  meter_lookup_[destination]->setVisible(num_modulations);
}

int ModulationManager::getModulationIndex(std::string source, std::string destination) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  std::vector<modulith::ModulationConnection*> connections = parent->getSynth()->getDestinationConnections(destination);

  for (modulith::ModulationConnection* connection : connections) {
    if (connection->source_name == source)
      return connection->modulation_processor->index();
  }

  return -1;
}

int ModulationManager::getIndexForModulationSlider(Slider* slider) {
  ModulationAmountKnob* amount_knob = dynamic_cast<ModulationAmountKnob*>(slider);
  if (amount_knob)
    return amount_knob->index();
  return -1;
}

modulith::ModulationConnection* ModulationManager::getConnectionForModulationSlider(Slider* slider) {
  int index = getIndexForModulationSlider(slider);
  if (index < 0)
    return nullptr;

  while (aux_connections_to_from_.count(index))
    index = aux_connections_to_from_[index];

  return getConnection(index);
}

modulith::ModulationConnection* ModulationManager::getConnection(int index) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr)
    return nullptr;

  return parent->getSynth()->getModulationBank().atIndex(index);
}

modulith::ModulationConnection* ModulationManager::getConnection(const std::string& source, const std::string& dest) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr)
    return nullptr;

  std::vector<modulith::ModulationConnection*> connections = parent->getSynth()->getSourceConnections(source);
  for (modulith::ModulationConnection* connection : connections) {
    if (connection->destination_name == dest)
      return connection;
  }

  return nullptr;
}

void ModulationManager::sliderValueChanged(Slider* slider) {
  ModulationAmountKnob* amount_knob = dynamic_cast<ModulationAmountKnob*>(slider);
  if (amount_knob == nullptr)
    return;

  float value = slider->getValue();
  int index = getIndexForModulationSlider(slider);
  float scale = getAuxMultiplier(index);
  float scaled_value = value * scale;
  while (aux_connections_to_from_.count(index))
    index = aux_connections_to_from_[index];

  modulith::ModulationConnection* connection = getConnection(index);
  bool bipolar = connection->modulation_processor->isBipolar();
  bool stereo = connection->modulation_processor->isStereo();
  bool bypass = connection->modulation_processor->isBypassed();

  setModulationValues(connection->source_name, connection->destination_name, scaled_value, bipolar, stereo, bypass);
  showModulationAmountOverlay(amount_knob);

  SynthSection::sliderValueChanged(modulation_amount_sliders_[index].get());
}

void ModulationManager::connectModulation(std::string source, std::string destination) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr || source.empty() || destination.empty())
    return;

  modifying_ = true;
  parent->connectModulation(source, destination);
  modifying_ = false;
}

void ModulationManager::removeModulation(std::string source, std::string destination) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr || source.empty() || destination.empty())
    return;

  modulith::ModulationConnection* connection = getConnection(source, destination);
  if (connection == nullptr) {
    positionModulationAmountSliders();
    return;
  }

  int index = connection->modulation_processor->index();
  if (aux_connections_from_to_.count(index)) {
    float current_value = connection->modulation_processor->currentBaseValue();
    int dest_index = aux_connections_from_to_[index];
    ModulationAmountKnob* modulation_amount = modulation_amount_sliders_[dest_index].get();
    removeAuxSourceConnection(index);
    float reset_value = current_value == 0.0f ? 1.0f : -current_value;
    modulation_amount->setValue(reset_value, dontSendNotification);
    modulation_amount->setValue(current_value * 2.0f, sendNotificationSync);
  }
  else
    removeAuxSourceConnection(index);

  modifying_ = true;
  parent->disconnectModulation(source, destination);
  modulationsChanged(destination);
  modifying_ = false;
  positionModulationAmountSliders();
}

void ModulationManager::setModulationSliderValue(int index, float value) {
  modulation_amount_sliders_[index]->setValue(value, dontSendNotification);
  modulation_hover_sliders_[index]->setValue(value, dontSendNotification);
  selected_modulation_sliders_[index]->setValue(value, dontSendNotification);
  modulation_amount_sliders_[index]->redoImage();
  modulation_hover_sliders_[index]->redoImage();
  selected_modulation_sliders_[index]->redoImage();
}

void ModulationManager::setModulationSliderBipolar(int index, bool bipolar) {
  modulation_amount_sliders_[index]->setBipolar(bipolar);
  modulation_hover_sliders_[index]->setBipolar(bipolar);
  selected_modulation_sliders_[index]->setBipolar(bipolar);
}

void ModulationManager::setModulationSliderValues(int index, float value) {
  setModulationSliderValue(index, value);
  float from_value = value;
  int from_index = index;
  while (aux_connections_from_to_.count(from_index)) {
    from_index = aux_connections_from_to_[from_index];
    from_value *= 2.0f;
    setModulationSliderValue(from_index, from_value);
  }

  float to_value = value;
  int to_index = index;
  while (aux_connections_to_from_.count(to_index)) {
    to_index = aux_connections_to_from_[to_index];
    to_value *= 0.5f;
    setModulationSliderValue(to_index, to_value);
  }

  setModulationSliderScale(index);
}

void ModulationManager::setModulationSliderScale(int index) {
  int end_index = index;
  float scale = 1.0f;
  while (aux_connections_from_to_.count(end_index)) {
    end_index = aux_connections_from_to_[end_index];
    scale *= 2.0f;
  }

  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr)
    return;

  modulith::ModulationConnectionBank& bank = parent->getSynth()->getModulationBank();
  modulith::ModulationConnection* connection = bank.atIndex(end_index);
  if (!connection->destination_name.empty()) {
    modulith::ValueDetails details = modulith::Parameters::getDetails(connection->destination_name);
    if (details.value_scale == modulith::ValueDetails::kLinear ||
        details.value_scale == modulith::ValueDetails::kIndexed) {
      float display_multiply = scale * (details.max - details.min);
      modulation_amount_sliders_[index]->setDisplayMultiply(display_multiply);
      modulation_hover_sliders_[index]->setDisplayMultiply(display_multiply);
      selected_modulation_sliders_[index]->setDisplayMultiply(display_multiply);
      return;
    }
  }
  modulation_amount_sliders_[index]->setDisplayMultiply(1.0f);
  modulation_hover_sliders_[index]->setDisplayMultiply(1.0f);
  selected_modulation_sliders_[index]->setDisplayMultiply(1.0f);
}

void ModulationManager::setModulationValues(std::string source, std::string destination, modulith::mono_float amount,
                                            bool bipolar, bool stereo, bool bypass) {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr || source.empty() || destination.empty())
    return;

  modifying_ = true;
  parent->setModulationValues(source, destination, amount, bipolar, stereo, bypass);
  int index = getModulationIndex(source, destination);
  parent->notifyModulationValueChanged(index);
  setModulationSliderValues(index, amount);
  setModulationSliderBipolar(index, bipolar);

  modifying_ = false;
}

void ModulationManager::initAuxConnections() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr)
    return;

  for (int i = 0; i < modulith::kMaxModulationConnections; ++i) {
    modulation_amount_sliders_[i]->removeAux();
    modulation_hover_sliders_[i]->removeAux();
    selected_modulation_sliders_[i]->removeAux();
  }

  aux_connections_from_to_.clear();
  aux_connections_to_from_.clear();

  modulith::ModulationConnectionBank& bank = parent->getSynth()->getModulationBank();
  for (int i = 0; i < bank.numActive(); ++i) { // wired connections only (S9)
    modulith::ModulationConnection* connection = bank.atIndex(i);
    int index = connection->modulation_processor->index();

    if (modulation_amount_lookup_.count(connection->destination_name)) {
      int modulation_index = modulation_amount_lookup_[connection->destination_name]->index();
      addAuxConnection(index, modulation_index);
    }
  }
}

float ModulationManager::getAuxMultiplier(int index) {
  float mult = 1.0f;
  while (aux_connections_to_from_.count(index)) {
    index = aux_connections_to_from_[index];
    mult *= 0.5f;
  }

  return mult;
}

void ModulationManager::addAuxConnection(int from_index, int to_index) {
  if (from_index == to_index)
    return;

  aux_connections_to_from_[to_index] = from_index;
  aux_connections_from_to_[from_index] = to_index;
  std::string aux_name = "modulation_" + std::to_string(from_index + 1) + "_amount";
  modulation_hover_sliders_[to_index]->setAux(aux_name);
  modulation_amount_sliders_[to_index]->setAux(aux_name);
}

void ModulationManager::removeAuxSourceConnection(int from_index) {
  if (aux_connections_from_to_.count(from_index) == 0)
    return;

  int to_index = aux_connections_from_to_[from_index];
  modulation_hover_sliders_[to_index]->removeAux();
  modulation_amount_sliders_[to_index]->removeAux();
  aux_connections_from_to_.erase(from_index);
  aux_connections_to_from_.erase(to_index);
}

void ModulationManager::removeAuxDestinationConnection(int to_index) {
  if (aux_connections_to_from_.count(to_index) == 0)
    return;

  modulation_hover_sliders_[to_index]->removeAux();
  modulation_amount_sliders_[to_index]->removeAux();
  aux_connections_from_to_.erase(aux_connections_to_from_[to_index]);
  aux_connections_to_from_.erase(to_index);
}

void ModulationManager::setModulationAmounts() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();
  if (parent == nullptr || modifying_)
    return;

  modulith::ModulationConnectionBank& bank = parent->getSynth()->getModulationBank();
  for (int i = 0; i < bank.numActive(); ++i) { // wired connections only (S9)
    modulith::ModulationConnection* connection = bank.atIndex(i);
    if (aux_connections_to_from_.count(i) == 0)
      setModulationSliderValues(i, connection->modulation_processor->currentBaseValue());

    bool bipolar = connection->modulation_processor->isBipolar();
    bool stereo = connection->modulation_processor->isStereo();
    bool bypass = connection->modulation_processor->isBypassed();
    modulation_amount_sliders_[i]->setBipolar(bipolar);
    modulation_amount_sliders_[i]->setStereo(stereo);
    modulation_amount_sliders_[i]->setBypass(bypass);

    modulation_hover_sliders_[i]->setBipolar(bipolar);
    modulation_hover_sliders_[i]->setStereo(stereo);
    modulation_hover_sliders_[i]->setBypass(bypass);
  }
}
