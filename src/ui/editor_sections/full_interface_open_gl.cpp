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

// FullInterface, part 3 of 4: OpenGL lifecycle and rendering (context creation and teardown, the
// per-frame render, background images and the MODULITH_UI_SNAPSHOT debug hook).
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

void FullInterface::paintBackground(Graphics& g) {
  g.fillAll(findColour(Skin::kBackground, true));
  paintChildrenShadows(g);

  if (effects_interface_ == nullptr)
    return;

  int padding = getPadding();
  int bar_width = 6 * padding;
  g.setColour(header_->findColour(Skin::kBody, true));
  int y = header_->getBottom();
  int height = keyboard_interface_->getY() - y;
  int x1 = extra_mod_section_->getRight() + padding;
  g.fillRect(x1, y, bar_width, height);

  if (synthesis_interface_) {
    int x2 = synthesis_interface_->getRight() + padding;
    g.fillRect(x2, y, bar_width, height);
  }

  paintKnobShadows(g);
  paintChildrenBackgrounds(g);
}

void FullInterface::repaintChildBackground(SynthSection* child) {
  if (!background_image_.isValid() || setting_all_values_)
    return;

  if (child->getParentComponent() == synthesis_interface_.get()) {
    repaintSynthesisSection();
    return;
  }

  if (effects_interface_ != nullptr && effects_interface_->isParentOf(child))
    child = effects_interface_.get();
  if (generators_interface_ != nullptr && generators_interface_->isParentOf(child))
    child = generators_interface_.get();

  background_.lock();
  Graphics g(background_image_);
  paintChildBackground(g, child);
  background_.updateBackgroundImage(background_image_);
  background_.unlock();
}

void FullInterface::repaintSynthesisSection() {
  if (synthesis_interface_ == nullptr || !synthesis_interface_->isVisible() || !background_image_.isValid())
    return;

  background_.lock();
  Graphics g(background_image_);
  int padding = findValue(Skin::kPadding);
  g.setColour(findColour(Skin::kBackground, true));
  g.fillRect(synthesis_interface_->getBounds().expanded(padding));
  paintChildShadow(g, synthesis_interface_.get());
  paintChildBackground(g, synthesis_interface_.get());

  background_.updateBackgroundImage(background_image_);
  background_.unlock();
}

void FullInterface::repaintOpenGlBackground(OpenGlComponent* component) {
  if (!background_image_.isValid())
    return;

  background_.lock();
  Graphics g(background_image_);
  paintOpenGlBackground(g, component);
  background_.updateBackgroundImage(background_image_);
  background_.unlock();
}

void FullInterface::redoBackground() {
  int width = getWidth();
  int height = getHeight();
  if (width < modulith::kMinWindowWidth || height < modulith::kMinWindowHeight)
    return;

  ScopedLock open_gl_lock(open_gl_critical_section_);

  background_.lock();
  background_image_ = Image(Image::RGB, width, height, true);
  Graphics g(background_image_);
  paintBackground(g);
  background_.updateBackgroundImage(background_image_);
  background_.unlock();
}

void FullInterface::animate(bool animate) {
  animate_ = animate;
  SynthSection::animate(animate);
  noteUiActivity();
}

// Frame pacing (S7/P2): instead of continuous repainting at the display refresh (120 Hz on
// ProMotion, ~35% of a core with the window idle), a 60 Hz timer requests frames: every
// tick while the user is interacting or voices are sounding, kIdleFps otherwise, none while
// hidden.
void FullInterface::timerCallback() {
  if (!isShowing())
    return;

  double now = Time::getMillisecondCounterHiRes();
  bool active = now - last_activity_ms_ < kActiveHoldMs || (animate_ && engineIsSounding());
  double interval = 1000.0 / (active ? kActiveFps : kIdleFps);
  if (now - last_frame_request_ms_ + 1.0 >= interval) {
    last_frame_request_ms_ = now;
    open_gl_context_.triggerRepaint();
  }
}

void FullInterface::noteUiActivity() {
  last_activity_ms_ = Time::getMillisecondCounterHiRes();
}

bool FullInterface::engineIsSounding() const {
  // Read from the message thread while the audio thread updates it: an occasional stale
  // count only shifts the frame rate for one tick.
  return synth_ != nullptr && synth_->getEngine()->getNumActiveVoices() > 0;
}

void FullInterface::newOpenGLContextCreated() {
  double version_supported = OpenGLShaderProgram::getLanguageVersion();
  unsupported_ = version_supported < kMinOpenGlVersion;
  if (unsupported_) {
    NativeMessageBox::showMessageBoxAsync(AlertWindow::WarningIcon, "Unsupported OpenGl Version",
                                          String("Modulith requires OpenGL version: ") + String(kMinOpenGlVersion) +
                                              String("\nSupported version: ") + String(version_supported));
    return;
  }

  shaders_ = std::make_unique<Shaders>(open_gl_context_);
  open_gl_.shaders = shaders_.get();
  open_gl_.display_scale = display_scale_;
  last_render_scale_ = open_gl_context_.getRenderingScale();

  background_.init(open_gl_);
  {
    ScopedLock lock(open_gl_critical_section_);
    pending_open_gl_init_.clear(); // the full initialisation below covers them
    pending_open_gl_component_init_.clear();
    initOpenGlComponents(open_gl_);
  }
}

void FullInterface::renderOpenGL() {
  if (unsupported_)
    return;

  float render_scale = open_gl_.context.getRenderingScale();
  if (render_scale != last_render_scale_) {
    last_render_scale_ = render_scale;
    MessageManager::callAsync([=] { checkShouldReposition(true); });
  }

  ScopedLock lock(open_gl_critical_section_);
  for (SynthSection* section : pending_open_gl_init_)
    section->initOpenGlComponents(open_gl_);
  pending_open_gl_init_.clear();
  for (OpenGlComponent* component : pending_open_gl_component_init_)
    component->init(open_gl_);
  pending_open_gl_component_init_.clear();

  open_gl_.display_scale = display_scale_;
  background_.render(open_gl_);
  // The section-only constructor (used by interface tests) has no modulation manager.
  if (modulation_manager_)
    modulation_manager_->renderMeters(open_gl_, animate_);
  renderOpenGlComponents(open_gl_, animate_);
  captureSnapshotIfRequested();
}

// Debug aid: with MODULITH_UI_SNAPSHOT=<file.png> set, write the rendered frame (as read
// back from the GL framebuffer) and a <file>.json with the scaling state once the UI has
// settled. Lets layout and HiDPI problems be inspected without screen-capture permission.
void FullInterface::captureSnapshotIfRequested() {
  static const char* snapshot_path = std::getenv("MODULITH_UI_SNAPSHOT");
  static const char* snapshot_tab = std::getenv("MODULITH_UI_SNAPSHOT_TAB"); // 0..3, optional
  static int frames = 0;
  constexpr int kFramesBeforeTab = 20;
  constexpr int kFramesBeforeCapture = 60;
  if (snapshot_path == nullptr)
    return;
  if (++frames == kFramesBeforeTab && snapshot_tab != nullptr) {
    int tab = String(snapshot_tab).getIntValue();
    Component::SafePointer<FullInterface> self(this);
    MessageManager::callAsync([self, tab] {
      if (self)
        self->tabSelected(tab);
    });
  }
  if (frames != kFramesBeforeCapture)
    return;

  float render_scale = open_gl_.context.getRenderingScale();
  int width = static_cast<int>(std::round(getWidth() * render_scale));
  int height = static_cast<int>(std::round(getHeight() * render_scale));
  std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
  glViewport(0, 0, width, height);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

  Image image(Image::ARGB, width, height, true);
  {
    Image::BitmapData bitmap(image, Image::BitmapData::writeOnly);
    for (int y = 0; y < height; ++y) {
      const uint8_t* row = pixels.data() + static_cast<size_t>(height - 1 - y) * width * 4;
      for (int x = 0; x < width; ++x)
        bitmap.setPixelColour(x, y, Colour(row[4 * x], row[4 * x + 1], row[4 * x + 2], row[4 * x + 3]));
    }
  }

  File file{ String(snapshot_path) };
  file.deleteFile();
  FileOutputStream stream(file);
  PNGImageFormat().writeImageToStream(image, stream);

  Component* top = getTopLevelComponent();
  Rectangle<int> on_peer = top->getLocalArea(this, getLocalBounds());
  const Displays::Display* display = Desktop::getInstance().getDisplays().getDisplayForRect(top->getScreenBounds());
  String info;
  info << "{\n  \"bounds\": \"" << getBounds().toString() << "\",\n"
       << "  \"logical_bounds\": \"" << logical_bounds_.toString() << "\",\n"
       << "  \"bounds_in_top_level\": \"" << on_peer.toString() << "\",\n"
       << "  \"parent_size\": \""
       << (getParentComponent() ? getParentComponent()->getLocalBounds().toString() : String("none")) << "\",\n"
       << "  \"top_level_size\": \"" << top->getLocalBounds().toString() << "\",\n"
       << "  \"display_scale_member\": " << display_scale_ << ",\n"
       << "  \"pixel_multiple\": " << pixel_multiple_ << ",\n"
       << "  \"render_scale\": " << render_scale << ",\n"
       << "  \"desktop_display_scale\": " << (display ? display->scale : 0.0) << ",\n"
       << "  \"global_scale_factor\": " << Desktop::getInstance().getGlobalScaleFactor() << ",\n"
       << "  \"approx_component_scale\": " << Component::getApproximateScaleFactorForComponent(this) << ",\n"
       << "  \"snapshot_size\": \"" << width << "x" << height << "\"\n}\n";
  file.withFileExtension("json").replaceWithText(info);
}

void FullInterface::openGLContextClosing() {
  if (unsupported_)
    return;

  background_.destroy(open_gl_);
  destroyOpenGlComponents(open_gl_);
  open_gl_.shaders = nullptr;
  shaders_ = nullptr;
}
