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

// ModulationManager, part 4 of 5: meters and rendering: modulation meters on destinations, source meters and the
// OpenGL drawing of destinations and the dragged modulation.
// Split from modulation_manager.cpp in S6; the class is declared in modulation_manager.h.

#include "modulation_manager_internal.h"

void ModulationManager::createModulationMeter(const modulith::Output* mono_total, const modulith::Output* poly_total,
                                              SynthSlider* slider, OpenGlMultiQuad* quads, int index) {
  std::string name = slider->getName().toStdString();
  std::unique_ptr<ModulationMeter> meter =
      std::make_unique<ModulationMeter>(mono_total, poly_total, slider, quads, index);
  addChildComponent(meter.get());
  meter->setName(name);
  meter->setBounds(getLocalArea(slider, slider->getLocalBounds()));
  meter_lookup_[name] = std::move(meter);
  meter_slots_[name] = { quads, index };
}

void ModulationManager::updateModulationMeterLocations() {
  SynthGuiInterface* parent = findParentComponentOfClass<SynthGuiInterface>();

  for (auto& meter : meter_lookup_) {
    SynthSlider* model = slider_model_lookup_[meter.first];
    if (model)
      meter.second->setBounds(getLocalArea(model, model->getModulationMeterBounds()));

    if (parent) {
      int num_modulations = parent->getSynth()->getNumModulations(meter.first);
      meter.second->setModulated(num_modulations);
      meter.second->setVisible(num_modulations);
    }
  }
}

void ModulationManager::initOpenGlComponents(OpenGlWrapper& open_gl) {
  drag_quad_.init(open_gl);
  modulation_expansion_box_.init(open_gl);
  modulation_source_meters_->init(open_gl);
  for (auto& rotary_destination_group : rotary_destinations_)
    rotary_destination_group.second->init(open_gl);

  for (auto& linear_destination_group : linear_destinations_)
    linear_destination_group.second->init(open_gl);

  for (auto& rotary_meter_group : rotary_meters_)
    rotary_meter_group.second->init(open_gl);

  for (auto& linear_meter_group : linear_meters_)
    linear_meter_group.second->init(open_gl);

  SynthSection::initOpenGlComponents(open_gl);
}

void ModulationManager::drawModulationDestinations(OpenGlWrapper& open_gl) {
  for (auto& rotary_destination_group : rotary_destinations_)
    rotary_destination_group.second->render(open_gl, true);

  for (auto& linear_destination_group : linear_destinations_)
    linear_destination_group.second->render(open_gl, true);
}

void ModulationManager::drawCurrentModulator(OpenGlWrapper& open_gl) {
  Component* component = current_modulator_;
  if (component) {
    current_modulator_quad_.setTargetComponent(component);
    current_modulator_quad_.setAlpha(1.0f);
  }
  else
    current_modulator_quad_.setAlpha(0.0f);

  current_modulator_quad_.setThickness(dragging_ ? 2.6f : 1.0f);
  current_modulator_quad_.render(open_gl, true);
}

void ModulationManager::drawDraggingModulation(OpenGlWrapper& open_gl) {
  static constexpr float kRadiusWidthRatio = 0.022f;
  static constexpr float kThicknessWidthRatio = 0.003f;
  if (current_source_ == nullptr || temporarily_set_destination_ || temporarily_set_hover_slider_)
    return;

  modulith::poly_float mod_percent = modulation_source_readouts_[current_source_->getName().toStdString()]->value();
  float draw_radius = kRadiusWidthRatio * getWidth();
  float radius_x = draw_radius / getWidth();
  float radius_y = draw_radius / getHeight();
  float x = mouse_drag_position_.x * 2.0f / getWidth() - 1.0f;
  float y = -mouse_drag_position_.y * 2.0f / getHeight() + 1.0f;

  Colour widget_background = findColour(Skin::kWidgetBackground, true);
  Colour control = findColour(Skin::kModulationMeterControl, true);
  drag_quad_.setAltColor(widget_background.interpolatedWith(control, mod_percent[0]));
  drag_quad_.setQuad(0, x - radius_x, y - radius_y, 2.0f * radius_x, 2.0f * radius_y);
  drag_quad_.setThickness(getWidth() * kThicknessWidthRatio);
  drag_quad_.render(open_gl, true);
}

void ModulationManager::renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) {
  if (!animate)
    return;

  drawCurrentModulator(open_gl);
  for (auto& callout_button : modulation_callout_buttons_) {
    if (callout_button.second->isVisible())
      callout_button.second->renderSliderQuads(open_gl, animate);
  }

  OpenGlComponent::setViewPort(this, open_gl);
  drawModulationDestinations(open_gl);

  Colour first_color = findColour(Skin::kWidgetPrimary1, true);
  Colour second_color = findColour(Skin::kWidgetPrimary2, true);

  modulation_source_meters_->setAdditiveBlending(second_color.getBrightness() > 0.5f);
  modulation_source_meters_->setColor(second_color);
  renderSourceMeters(open_gl, 1);
  modulation_source_meters_->setAdditiveBlending(first_color.getBrightness() > 0.5f);
  modulation_source_meters_->setColor(first_color);
  renderSourceMeters(open_gl, 0);
  updateSmoothModValues();

  editing_rotary_amount_quad_.render(open_gl, animate);
  editing_linear_amount_quad_.render(open_gl, animate);

  SynthSection::renderOpenGlComponents(open_gl, animate);

  drawDraggingModulation(open_gl);
}

void ModulationManager::renderMeters(OpenGlWrapper& open_gl, bool animate) {
  if (!animate)
    return;

  int num_voices = 1;
  if (num_voices_readout_)
    num_voices = std::max<float>(0.0f, num_voices_readout_->value()[0]);
  for (auto& meter : meter_lookup_) {
    SynthSlider* slider = slider_model_lookup_[meter.first];
    bool show = meter.second->isModulated() && showingInParents(slider) && slider->isActive();
    meter.second->setActive(show);
    if (show)
      meter.second->updateDrawing(num_voices);
  }

  OpenGlComponent::setViewPort(this, open_gl);
  for (auto& rotary_meter_group : rotary_meters_)
    rotary_meter_group.second->render(open_gl, animate);

  for (auto& linear_meter_group : linear_meters_)
    linear_meter_group.second->render(open_gl, animate);
}

void ModulationManager::renderSourceMeters(OpenGlWrapper& open_gl, int index) {
  int i = 0;
  float width = getWidth();
  float height = getHeight();
  for (auto& mod_readout : modulation_source_readouts_) {
    ModulationButton* button = modulation_buttons_[mod_readout.first];
    float readout_value = mod_readout.second->value()[index];

    float clamped_value = modulith::utils::clamp(readout_value, 0.0f, 1.0f);
    if (!active_mod_values_[mod_readout.first] && !mod_readout.second->isClearValue(readout_value))
      smooth_mod_values_[mod_readout.first].set(index, clamped_value);
    float smooth_value = smooth_mod_values_[mod_readout.first][index];

    Rectangle<int> bounds = getLocalArea(button, button->getMeterBounds());
    float left = 2.0f * ((bounds.getX() - 1.0f) / width) - 1.0f + kModSourceMeterBuffer;
    float w = 2.0f * bounds.getWidth() / width - 2.0f * kModSourceMeterBuffer;
    float h = 2.0f * bounds.getHeight() / height - 2.0f * kModSourceMeterBuffer;
    float y = 1.0f - 2.0f * bounds.getY() / height - kModSourceMeterBuffer;
    float y_center = y - h * (1.0f - clamped_value);
    float smooth_y_center = y - h * (1.0f - smooth_value);

    float top = std::min(y_center, smooth_y_center) - kModSourceMinRadius;
    float bottom = std::max(y_center, smooth_y_center) + kModSourceMinRadius;

    bool active = button->isActiveModulation() || button->hasAnyModulation();
    if (w <= 0.0f || mod_readout.second->isClearValue(readout_value) || !showingInParents(button) || !active) {
      left = -2.0f;
      top = -2.0f;
      bottom = -2.0f;
    }

    modulation_source_meters_->positionBar(i, left, top, w, bottom - top);

    i++;
  }

  modulation_source_meters_->render(open_gl, true);
}

void ModulationManager::updateSmoothModValues() {
  static constexpr float kTimeDecayScale = 60.0f;
  long long current_milliseconds = Time::currentTimeMillis();
  long long delta_milliseconds = current_milliseconds - last_milliseconds_;
  last_milliseconds_ = current_milliseconds;

  float seconds = delta_milliseconds / 1000.0f;
  float decay = std::max(std::min(kModSmoothDecay * seconds * kTimeDecayScale, 1.0f), 0.0f);

  for (auto& mod_readout : modulation_source_readouts_) {
    modulith::poly_float readout_value = mod_readout.second->value();
    modulith::poly_float clamped_value = modulith::utils::clamp(readout_value, 0.0f, 1.0f);
    modulith::poly_float smooth_value = smooth_mod_values_[mod_readout.first];
    bool active = !mod_readout.second->isClearValue(readout_value);
    active_mod_values_[mod_readout.first] = active;
    if (active)
      smooth_mod_values_[mod_readout.first] = modulith::utils::interpolate(smooth_value, clamped_value, decay);
  }
}

void ModulationManager::destroyOpenGlComponents(OpenGlWrapper& open_gl) {
  SynthSection::destroyOpenGlComponents(open_gl);

  drag_quad_.destroy(open_gl);
  modulation_expansion_box_.destroy(open_gl);
  modulation_source_meters_->destroy(open_gl);
  for (auto& rotary_destination_group : rotary_destinations_)
    rotary_destination_group.second->destroy(open_gl);

  for (auto& linear_destination_group : linear_destinations_)
    linear_destination_group.second->destroy(open_gl);

  for (auto& rotary_meter_group : rotary_meters_)
    rotary_meter_group.second->destroy(open_gl);

  for (auto& linear_meter_group : linear_meters_)
    linear_meter_group.second->destroy(open_gl);
}

void ModulationManager::setVisibleMeterBounds() {
  for (auto& meter : meter_lookup_) {
    SynthSlider* slider = slider_model_lookup_[meter.first];
    if (slider && slider->isShowing()) {
      Rectangle<int> local_bounds = getLocalArea(slider, slider->getModulationMeterBounds());
      meter.second->setBounds(local_bounds);
    }
  }
}
