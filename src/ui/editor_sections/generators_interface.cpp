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

#include "generators_interface.h"

#include "fonts.h"
#include "full_interface.h"
#include "oscillator_section.h"
#include "producers_module.h"
#include "skin.h"
#include "sound_engine.h"
#include "synth_base.h"

namespace {
  class GeneratorsContainer : public SynthSection {
    public:
      GeneratorsContainer() : SynthSection("generators container") { }
      void paintBackground(Graphics& g) override {
        g.fillAll(findColour(Skin::kBackground, true));
        paintChildrenShadows(g);
        paintChildrenBackgrounds(g);
      }
  };

  int indexOf(const std::string& id) {
    return std::atoi(id.c_str() + 4) - 1; // "osc_<n>"
  }
} // namespace

GeneratorsInterface::GeneratorsInterface(SynthBase* synth) :
    SynthSection("generators"), synth_(synth), render_lock_(nullptr) {
  container_ = std::make_unique<GeneratorsContainer>();
  addAndMakeVisible(viewport_);
  viewport_.setViewedComponent(container_.get(), false);
  viewport_.setScrollBarsShown(true, false, true, false);
  addSubSection(container_.get(), false);
  setOpaque(false);
  setSkinOverride(Skin::kOscillator);
}

GeneratorsInterface::~GeneratorsInterface() {
  panels_.clear();
  retired_panels_.clear();
}

Rectangle<int> GeneratorsInterface::listBounds() const {
  return Rectangle<int>(0, 0, getWidth() / 5, getHeight());
}

Rectangle<int> GeneratorsInterface::rowBounds(int row) const {
  static constexpr int kRows = 14;
  Rectangle<int> list = listBounds();
  int row_height = list.getHeight() / kRows;
  int padding = std::max(2, row_height / 8);
  return Rectangle<int>(list.getX(), row * row_height, list.getWidth(), row_height - padding);
}

void GeneratorsInterface::paintBackground(Graphics& g) {
  g.setColour(findColour(Skin::kBackground, true));
  g.fillRect(getLocalBounds());

  float rounding = findValue(Skin::kBodyRounding);
  g.setFont(Fonts::instance()->proportional_regular().withPointHeight(size_ratio_ * 12.0f));
  int row = 0;
  for (const Panel& panel : panels_) {
    Rectangle<float> bounds = rowBounds(row++).toFloat();
    g.setColour(findColour(Skin::kBody, true));
    g.fillRoundedRectangle(bounds, rounding);
    g.setColour(findColour(Skin::kBodyText, true));
    g.drawText("Osc " + String(indexOf(panel.id) + 1), bounds.reduced(bounds.getHeight() * 0.3f, 0.0f),
               Justification::centredLeft, false);
  }
  Rectangle<float> add = rowBounds(row).toFloat().reduced(0.5f);
  g.setColour(findColour(Skin::kLightenScreen, true));
  g.drawRoundedRectangle(add, rounding, 1.0f);
  g.drawText("+  Add oscillator", add, Justification::centred, false);

  if (panels_.empty()) {
    Rectangle<int> area = getLocalBounds().withLeft(listBounds().getRight());
    g.drawText("Oscillators added here run alongside Osc 1-3 (FM from Osc 1 and 2).", area, Justification::centred,
               true);
  }
  redoBackgroundImage();
}

void GeneratorsInterface::redoBackgroundImage() {
  int width = std::max(1, container_->getWidth());
  int height = std::max(container_->getHeight(), viewport_.getHeight());
  height = std::max(1, height);
  int mult = getPixelMultiple();
  Image image(Image::ARGB, width * mult, height * mult, true);
  Graphics graphics(image);
  graphics.addTransform(AffineTransform::scale(mult));
  graphics.fillAll(findColour(Skin::kBackground, true));
  container_->paintBackground(graphics);
  background_.setOwnImage(image);
}

void GeneratorsInterface::resized() {
  ScopedLock lock(renderLock());
  int large_padding = findValue(Skin::kLargePadding);
  int x = listBounds().getRight() + large_padding;
  viewport_.setBounds(x, 0, getWidth() - x, getHeight());
  setPanelPositions();
  SynthSection::resized();
}

void GeneratorsInterface::setPanelPositions() {
  if (getWidth() <= 0 || panels_.empty() && container_->getHeight() == 0) {
    container_->setBounds(0, 0, viewport_.getWidth(), 0);
    return;
  }
  int padding = getPadding();
  int panel_height = 2 * getKnobSectionHeight() - findValue(Skin::kWidgetMargin);
  int y = 0;
  int width = viewport_.getWidth() - viewport_.getScrollBarThickness();
  for (Panel& panel : panels_) {
    panel.section->setBounds(0, y, width, panel_height);
    panel.section->setVisible(true);
    y += panel_height + padding;
  }
  container_->setBounds(0, 0, viewport_.getWidth(), std::max(0, y - padding));
  repaintBackground();
}

void GeneratorsInterface::setAllValues(modulith::control_map& controls) {
  syncWithSynth();
  SynthSection::setAllValues(controls);
}

void GeneratorsInterface::syncWithSynth() {
  if (synth_ == nullptr)
    return;
  ScopedLock lock(renderLock());
  modulith::ProducersModule* producers = synth_->getEngine()->getProducers();
  std::vector<std::string> ids = synth_->oscillatorIds();

  std::vector<SynthSection*> retired;
  for (auto panel = panels_.begin(); panel != panels_.end();) {
    bool keep = std::find(ids.begin(), ids.end(), panel->id) != ids.end() &&
        producers->oscillatorAt(indexOf(panel->id)) == panel->module;
    if (keep) {
      ++panel;
      continue;
    }
    container_->retireDynamicSubSection(panel->section.get());
    retired.push_back(panel->section.get());
    retired_panels_.push_back(std::move(*panel));
    panel = panels_.erase(panel);
  }
  if (!retired.empty()) {
    for (Listener* listener : listeners_)
      listener->generatorSectionsRetired(retired);
  }

  std::vector<SynthSection*> added;
  modulith::output_map& mono = synth_->getEngine()->getMonoModulations();
  modulith::output_map& poly = synth_->getEngine()->getPolyModulations();
  for (const std::string& id : ids) {
    bool exists = false;
    for (const Panel& panel : panels_)
      exists = exists || panel.id == id;
    if (exists)
      continue;
    int index = indexOf(id);
    Panel panel{ id, producers->oscillatorAt(index), std::make_unique<OscillatorSection>(index, mono, poly) };
    container_->addDynamicSubSection(panel.section.get());
    panel.section->setSizeRatio(size_ratio_);
    added.push_back(panel.section.get());
    panels_.push_back(std::move(panel));
  }
  std::sort(panels_.begin(), panels_.end(),
            [](const Panel& a, const Panel& b) { return indexOf(a.id) < indexOf(b.id); });

  if (!added.empty()) {
    modulith::control_map& controls = synth_->getControls();
    for (SynthSection* section : added)
      section->setAllValues(controls);
    for (Listener* listener : listeners_)
      listener->generatorSectionsAdded(added);
  }
  setPanelPositions();
  repaintBackground();
}

void GeneratorsInterface::addOscillator() {
  if (synth_ == nullptr)
    return;
  std::string id = synth_->addOscillator();
  if (id.empty())
    return;
  synth_->valueChangedInternal(id + "_on", 1.0f); // a new oscillator starts switched on
  syncWithSynth();
}

void GeneratorsInterface::removeOscillator(const std::string& id) {
  if (synth_ && synth_->removeOscillator(id)) {
    syncWithSynth();
    if (FullInterface* full_interface = findParentComponentOfClass<FullInterface>())
      full_interface->modulationChanged();
  }
}

void GeneratorsInterface::mouseDown(const MouseEvent& e) {
  int row = 0;
  for (const Panel& panel : panels_) {
    if (rowBounds(row++).contains(e.getPosition())) {
      if (e.mods.isPopupMenu()) {
        std::string id = panel.id;
        PopupItems options;
        options.addItem(1, "Remove Osc " + std::to_string(indexOf(id) + 1));
        showPopupSelector(this, e.getPosition(), options, [this, id](int result) {
          if (result == 1)
            removeOscillator(id);
        });
      }
      return;
    }
  }
  if (rowBounds(row).contains(e.getPosition()))
    addOscillator();
}

void GeneratorsInterface::initOpenGlComponents(OpenGlWrapper& open_gl) {
  background_.init(open_gl);
  SynthSection::initOpenGlComponents(open_gl);
}

void GeneratorsInterface::renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) {
  ScopedLock lock(renderLock());
  OpenGlComponent::setViewPort(&viewport_, open_gl);

  float image_width = OpenGlImage::textureDimension(background_.getImageWidth());
  float image_height = OpenGlImage::textureDimension(background_.getImageHeight());
  int mult = getPixelMultiple();
  float width_ratio = image_width / (std::max(1, container_->getWidth()) * mult);
  float height_ratio = image_height / (std::max(1, viewport_.getHeight()) * mult);
  float y_offset = (2.0f * viewport_.getViewPositionY()) / std::max(1, viewport_.getHeight());

  background_.setTopLeft(-1.0f, 1.0f + y_offset);
  background_.setTopRight(-1.0 + 2.0f * width_ratio, 1.0f + y_offset);
  background_.setBottomLeft(-1.0f, 1.0f - 2.0f * height_ratio + y_offset);
  background_.setBottomRight(-1.0 + 2.0f * width_ratio, 1.0f - 2.0f * height_ratio + y_offset);
  background_.setColor(Colours::white);
  background_.drawImage(open_gl);
  SynthSection::renderOpenGlComponents(open_gl, animate);
}

void GeneratorsInterface::destroyOpenGlComponents(OpenGlWrapper& open_gl) {
  background_.destroy(open_gl);
  for (Panel& panel : retired_panels_)
    panel.section->destroyOpenGlComponents(open_gl);
  SynthSection::destroyOpenGlComponents(open_gl);
}
