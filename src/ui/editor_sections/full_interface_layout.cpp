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

// FullInterface, part 2 of 4: layout and HiDPI scaling (logical vs physical bounds, the 1 / display-scale
// transform) and placing every section.
// Split from full_interface.cpp in S6; the class is declared in full_interface.h.

#include "full_interface.h"
#include "about_section.h"
#include "bank_exporter.h"
#include "bend_section.h"
#include "delete_section.h"
#include "extra_mod_section.h"
#include "skin.h"
#include "effects_interface.h"
#include "fonts.h"
#include "sound_engine.h"
#include "keyboard_interface.h"
#include "user_paths.h"
#include "master_controls_interface.h"
#include "modulation_interface.h"
#include "modulation_manager.h"
#include "modulation_matrix.h"
#include "modulation_meter.h"
#include "wavetable_edit_section.h"
#include "overlay.h"
#include "portamento_section.h"
#include "preset_browser.h"
#include "synthesis_interface.h"
#include "synth_gui_interface.h"
#include "text_look_and_feel.h"
#include "voice_section.h"

float FullInterface::computeDisplayScale() const {
  // Scale of the screen we are on, times any scaling applied above us (e.g. a host
  // scaling the plugin editor). Measured on the parent because this component carries
  // its own 1 / scale transform.
  Component* parent = getParentComponent();
  if (parent == nullptr || parent->getWidth() <= 0)
    return display_scale_;

  Component* top_level = getTopLevelComponent();
  Rectangle<int> global_bounds = top_level->getLocalArea(parent, parent->getLocalBounds());
  const Displays::Display* display =
      Desktop::getInstance().getDisplays().getDisplayForRect(top_level->getScreenBounds());
  float desktop_scale = display ? (float)display->scale : 1.0f;
  return desktop_scale * (1.0f * global_bounds.getWidth()) / parent->getWidth();
}

void FullInterface::setLogicalBounds(Rectangle<int> logical_bounds) {
  logical_bounds_ = logical_bounds;
  applyLogicalBounds();
}

void FullInterface::applyLogicalBounds() {
  if (applying_logical_bounds_)
    return;

  applying_logical_bounds_ = true;
  display_scale_ = computeDisplayScale();
  pixel_multiple_ = std::max<int>(1, display_scale_);

  float scale = display_scale_;
  Rectangle<int> physical(std::round(logical_bounds_.getX() * scale), std::round(logical_bounds_.getY() * scale),
                          std::ceil(logical_bounds_.getWidth() * scale),
                          std::ceil(logical_bounds_.getHeight() * scale));
  if (scale == 1.0f)
    setTransform({});
  else
    setTransform(AffineTransform::scale(1.0f / scale));

  if (getBounds() == physical)
    resized();
  else
    setBounds(physical);
  applying_logical_bounds_ = false;
}

void FullInterface::checkShouldReposition(bool resize) {
  float old_scale = display_scale_;
  int old_pixel_multiple = pixel_multiple_;
  float new_scale = computeDisplayScale();

  if (new_scale == old_scale && std::max<int>(1, new_scale) == old_pixel_multiple)
    return;

  if (resize && !logical_bounds_.isEmpty())
    applyLogicalBounds();
  else {
    display_scale_ = new_scale;
    pixel_multiple_ = std::max<int>(1, display_scale_);
  }
}

void FullInterface::resized() {
  if (!applying_logical_bounds_) {
    // Sized directly with setBounds() (e.g. by a test harness): treat it as logical.
    if (logical_bounds_.isEmpty() && !getBounds().isEmpty()) {
      setLogicalBounds(getBounds());
      return;
    }
    checkShouldReposition(true);
    if (applying_logical_bounds_)
      return;
  }

  width_ = getWidth();
  if (!enable_redo_background_)
    return;

  resized_width_ = width_;

  ScopedLock lock(open_gl_critical_section_);
  static constexpr int kTopHeight = 48;

  if (effects_interface_ == nullptr)
    return;

  int left = 0;
  int top = 0;
  // Children are laid out in physical pixels; getWidth()/getHeight() are physical.
  int width = getWidth();
  int height = getHeight();
  Rectangle<int> bounds(0, 0, width, height);

  float logical_width = getWidth() / display_scale_;
  float logical_height = getHeight() / display_scale_;
  float width_ratio = logical_width / modulith::kDefaultWindowWidth;
  float ratio = width_ratio * display_scale_;
  float height_ratio = logical_height / modulith::kDefaultWindowHeight;
  // Letterboxing when the window aspect ratio doesn't match the default. Upstream mixed
  // logical and physical units here (ratio without display scale, centering against the
  // logical width); everything is in physical pixels now.
  if (width_ratio > height_ratio + 1.0f / modulith::kDefaultWindowHeight) {
    ratio = height_ratio * display_scale_;
    width = height_ratio * modulith::kDefaultWindowWidth * display_scale_;
    left = (getWidth() - width) / 2;
  }
  if (height_ratio > width_ratio + 1.0f / modulith::kDefaultWindowHeight) {
    ratio = width_ratio * display_scale_;
    height = width_ratio * modulith::kDefaultWindowHeight * display_scale_;
    top = (getHeight() - height) / 2;
  }

  setSizeRatio(ratio);

  popup_browser_->setBounds(bounds);

  int padding = getPadding();
  int voice_padding = findValue(Skin::kLargePadding);
  int extra_mod_width = findValue(Skin::kModulationButtonWidth);
  int main_x = left + extra_mod_width + 2 * voice_padding;
  int top_height = kTopHeight * ratio;

  int knob_section_height = getKnobSectionHeight();
  int keyboard_section_height = knob_section_height * 0.7f;
  int voice_height = height - top_height - keyboard_section_height;

  int section_one_width = 350 * ratio;
  int section_two_width = section_one_width;
  int audio_width = section_one_width + section_two_width + padding;
  int modulation_width = width - audio_width - extra_mod_width - 4 * voice_padding;

  header_->setTabOffset(extra_mod_width + 2 * voice_padding);
  header_->setBounds(left, top, width, top_height);
  Rectangle<int> main_bounds(main_x, top + top_height, audio_width, voice_height);

  if (synthesis_interface_)
    synthesis_interface_->setBounds(main_bounds);
  effects_interface_->setBounds(main_bounds.withRight(main_bounds.getRight() + voice_padding));
  if (generators_interface_)
    generators_interface_->setBounds(main_bounds);
  modulation_matrix_->setBounds(main_bounds);
  int modulation_height = voice_height - knob_section_height - padding;
  modulation_interface_->setBounds(main_bounds.getRight() + voice_padding, main_bounds.getY(), modulation_width,
                                   modulation_height);

  int voice_y = top + height - knob_section_height - keyboard_section_height;

  int portamento_width = 4 * (int)findValue(Skin::kModulationButtonWidth);
  int portamento_x = modulation_interface_->getRight() - portamento_width;
  portamento_section_->setBounds(portamento_x, voice_y, portamento_width, knob_section_height);

  int voice_width = modulation_interface_->getWidth() - portamento_width - padding;
  voice_section_->setBounds(modulation_interface_->getX(), voice_y, voice_width, knob_section_height);

  bend_section_->setBounds(left + voice_padding, top + height - knob_section_height - padding, extra_mod_width,
                           knob_section_height);

  int extra_mod_height = height - top_height - knob_section_height - padding - 1;
  extra_mod_section_->setBounds(left + voice_padding, top + top_height, extra_mod_width, extra_mod_height);

  int keyboard_height = keyboard_section_height - voice_padding - padding;
  int keyboard_x = extra_mod_section_->getRight() + voice_padding;
  int keyboard_width = modulation_interface_->getRight() - keyboard_x;
  keyboard_interface_->setBounds(keyboard_x, top + height - keyboard_height - padding, keyboard_width, keyboard_height);

  about_section_->setBounds(bounds);
  save_section_->setBounds(bounds);
  delete_section_->setBounds(bounds);

  Rectangle<int> browse_bounds(main_bounds.getX(), main_bounds.getY(), width - main_bounds.getX(),
                               main_bounds.getHeight());
  preset_browser_->setBounds(browse_bounds);
  bank_exporter_->setBounds(browse_bounds);
  SynthSection::resized();

  modulation_manager_->setBounds(bounds);

  for (int i = 0; i < modulith::kNumOscillators; ++i) {
    if (wavetable_edits_[i])
      wavetable_edits_[i]->setBounds(left, 0, width, height);
  }

  if (synthesis_interface_) {
    for (int i = 0; i < modulith::kNumOscillators; ++i)
      master_controls_interface_->setOscillatorBounds(i, synthesis_interface_->getOscillatorBounds(i));
  }
  master_controls_interface_->setBounds(main_bounds);

  if (full_screen_section_) {
    Rectangle<float> relative = synthesis_interface_->getOscillatorSection(0)->getWavetableRelativeBounds();
    int total_width = getWidth() / relative.getWidth();
    full_screen_section_->setBounds(-total_width * relative.getX(), 0, total_width, getHeight());
  }

  if (getWidth() && getHeight())
    redoBackground();
}
