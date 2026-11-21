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

#pragma once

// Shared by modulation_manager*.cpp only: constants, helpers and the local
// ExpandModulationButton / ModulationDestination classes. Not part of the public UI API.

#include "modulation_manager.h"
#include "bar_renderer.h"
#include "skin.h"
#include "modulation_connection_processor.h"
#include "modulation_matrix.h"
#include "modulation_meter.h"
#include "shaders.h"
#include "synth_gui_interface.h"

namespace { // internal to the modulation_manager*.cpp files
  constexpr float kDefaultModulationRatio = 0.25f;
  constexpr float kModSourceMeterWidth = 0.0018f;
  constexpr float kModSourceMeterBuffer = 0.002f;
  constexpr float kModSourceMinRadius = 0.005f;
  constexpr float kModSmoothDecay = 0.25f;

  bool showingInParents(Component* component) {
    if (component == nullptr || component->getParentComponent() == nullptr)
      return true;

    return component->isVisible() && showingInParents(component->getParentComponent());
  }
}

class ExpandModulationButton : public OpenGlToggleButton {
  public:
    ExpandModulationButton() :
        OpenGlToggleButton("expand modulation"), num_sliders_(0), amount_quad_(Shaders::kRingFragment) {
      setLightenButton();
      setTriggeredOnMouseDown(true);
      setMouseClickGrabsKeyboardFocus(false);
      amount_quad_.setTargetComponent(this);
      amount_quad_.setThickness(2.0f);
    }

    int getNumColumns(int num_sliders) {
      float height_width_ratio = getHeight() * 1.0f / getWidth();

      int columns = 1;
      while (columns * (int)(height_width_ratio * columns) < num_sliders)
        columns++;
      return columns;
    }

    void setSliders(std::vector<ModulationAmountKnob*> sliders) {
      sliders_ = sliders;
      for (int i = 0; i < sliders.size(); ++i)
        colors_[i] = sliders_[i]->findColour(Skin::kRotaryArc, true);
      num_sliders_ = static_cast<int>(sliders_.size());
    }

    std::vector<ModulationAmountKnob*> getSliders() { return sliders_; }

    void renderSliderQuads(OpenGlWrapper& open_gl, bool animate) {
      int num_sliders = num_sliders_;

      float width = getWidth();
      float height = getHeight();

      int columns = getNumColumns(num_sliders);
      float cell_width = width / columns;
      int rows = (num_sliders + columns - 1) / columns;
      int y_offset = (height - (rows * cell_width)) / 2;
      float gl_width = 2.0f * cell_width / width;
      float gl_height = 2.0f * cell_width / height;

      int row = 0;
      int column = 0;
      for (int i = 0; i < num_sliders; ++i) {
        float x = column * cell_width;
        float y = height - y_offset - (row + 1) * cell_width;

        amount_quad_.setColor(colors_[i]);
        amount_quad_.setAltColor(colors_[i].withMultipliedAlpha(0.5f));
        amount_quad_.setQuad(0, 2.0f * x / width - 1.0f, 1.0f - 2.0f * y / height - gl_height, gl_width, gl_height);
        amount_quad_.render(open_gl, animate);

        column++;
        if (column >= columns) {
          row++;
          column = 0;
        }
      }
    }

  private:
    std::vector<ModulationAmountKnob*> sliders_;
    int num_sliders_;
    Colour colors_[modulith::kMaxModulationConnections];

    OpenGlQuad amount_quad_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExpandModulationButton)
};

class ModulationDestination : public Component {
  public:
    ModulationDestination(SynthSlider* source) :
        destination_slider_(source), margin_(0), index_(0), size_multiple_(1.0f), active_(false), rectangle_(false),
        rotary_(true) {
      setName(source->getName());
    }
    ModulationDestination() = delete;

    virtual ~ModulationDestination() { }

    SynthSlider* getDestinationSlider() { return destination_slider_; }
    void setActive(bool active) { active_ = active; }

    void setSizeMultiple(float multiple) {
      size_multiple_ = multiple;
      repaint();
    }

    Rectangle<float> getFillBounds() {
      static constexpr float kBufferPercent = 0.4f;

      float width = getWidth();
      float height = getHeight();

      if (!rectangle_ && rotary_) {
        float offset = destination_slider_->findValue(Skin::kKnobOffset);
        float rotary_width = size_multiple_ * destination_slider_->findValue(Skin::kKnobModMeterArcSize);
        float x = (width - rotary_width) / 2.0f;
        float y = offset + (height - rotary_width) / 2.0f;
        return Rectangle<float>(x, y, rotary_width, rotary_width);
      }

      if (rectangle_)
        return getLocalBounds().toFloat();

      if (destination_slider_->getSliderStyle() == Slider::LinearBar) {
        float y = height * 0.5f * (1.0f - SynthSlider::kLinearWidthPercent);
        float glow_height = height * SynthSlider::kLinearWidthPercent;
        y -= 2.0f * glow_height * kBufferPercent;
        glow_height += 4.0f * kBufferPercent * glow_height;

        return Rectangle<float>(margin_, y, width - 2 * margin_, glow_height);
      }

      float x = width * 0.5f * (1.0f - SynthSlider::kLinearWidthPercent);
      float glow_width = width * SynthSlider::kLinearWidthPercent;
      x -= 2.0f * glow_width * kBufferPercent;
      glow_width += 4.0f * kBufferPercent * glow_width;
      return Rectangle<float>(x, margin_, glow_width, height - 2 * margin_);
    }

    void setRectangle(bool rectangle) { rectangle_ = rectangle; }
    void setRotary(bool rotary) { rotary_ = rotary; }
    void setMargin(int margin) { margin_ = margin; }
    void setIndex(int index) { index_ = index; }

    bool hasExtraModulationTarget() { return destination_slider_->getExtraModulationTarget() != nullptr; }
    bool isRotary() { return !rectangle_ && rotary_; }
    bool isActive() { return active_; }
    int getIndex() { return index_; }

  private:
    Component* viewport_container_;
    SynthSlider* destination_slider_;
    int margin_;
    int index_;
    float size_multiple_;
    bool active_;
    bool rectangle_;
    bool rotary_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulationDestination)
};
