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

#include "envelope_section.h"
#include "fonts.h"
#include "full_interface.h"
#include "lfo_section.h"
#include "modulation_button.h"
#include "module_actions.h"
#include "oscillator_section.h"
#include "random_section.h"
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
    return std::atoi(id.c_str() + id.find('_') + 1) - 1; // "<kind>_<n>"
  }

  std::string kindOf(const std::string& id) {
    return id.substr(0, id.find('_'));
  }

  std::string displayName(const std::string& id) {
    std::string kind = kindOf(id);
    std::string number = std::to_string(indexOf(id) + 1);
    if (kind == "osc")
      return "Osc " + number;
    if (kind == "lfo")
      return "LFO " + number;
    if (kind == "env")
      return "Envelope " + number;
    return "Random " + number;
  }

  int rank(const std::string& id) {
    std::string kind = kindOf(id);
    int group = kind == "osc" ? 0 : (kind == "lfo" ? 1 : (kind == "env" ? 2 : 3));
    return group * 1000 + indexOf(id);
  }

  // A modulator panel: the modulator's section with a drag-to-modulate button in front.
  class ModulatorPanel : public SynthSection {
    public:
      ModulatorPanel(const std::string& id, std::unique_ptr<SynthSection> inner) :
          SynthSection(id), inner_(std::move(inner)) {
        button_ = std::make_unique<ModulationButton>(id);
        addModulationButton(button_.get(), true); // also registers its OpenGL component
        addSubSection(inner_.get());
      }

      void resized() override {
        int button_width = std::max(1, getWidth() / 8);
        button_->setBounds(0, 0, button_width, getHeight());
        button_->setFontSize(size_ratio_ * 12.0f);
        inner_->setBounds(button_width + getPadding(), 0, getWidth() - button_width - getPadding(), getHeight());
        SynthSection::resized();
      }

      void paintBackground(Graphics& g) override { paintChildrenBackgrounds(g); }
      ModulationButton* button() { return button_.get(); }

    private:
      std::unique_ptr<ModulationButton> button_;
      std::unique_ptr<SynthSection> inner_;
  };

  const char* const kAddLabels[] = { "+  Add oscillator", "+  Add LFO", "+  Add envelope", "+  Add random" };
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
    g.drawText(displayName(panel.id), bounds.reduced(bounds.getHeight() * 0.3f, 0.0f), Justification::centredLeft,
               false);
  }
  g.setColour(findColour(Skin::kLightenScreen, true));
  for (int action = 0; action < kNumAddActions; ++action) {
    Rectangle<float> add = rowBounds(row++).toFloat().reduced(0.5f);
    g.drawRoundedRectangle(add, rounding, 1.0f);
    g.drawText(kAddLabels[action], add, Justification::centred, false);
  }

  if (panels_.empty()) {
    Rectangle<int> area = getLocalBounds().withLeft(listBounds().getRight());
    g.drawText("Add oscillators (FM from Osc 1 and 2) and LFOs, envelopes or randoms beyond the classic patch.", area,
               Justification::centred, true);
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
  std::vector<std::string> ids = currentIds();

  std::vector<SynthSection*> retired;
  std::vector<std::string> removed_sources;
  for (auto panel = panels_.begin(); panel != panels_.end();) {
    bool keep = std::find(ids.begin(), ids.end(), panel->id) != ids.end() && moduleFor(panel->id) == panel->module;
    if (keep) {
      ++panel;
      continue;
    }
    container_->retireDynamicSubSection(panel->section.get());
    retired.push_back(panel->section.get());
    if (panel->button)
      removed_sources.push_back(panel->id);
    retired_panels_.push_back(std::move(*panel));
    panel = panels_.erase(panel);
  }
  if (!retired.empty()) {
    for (Listener* listener : listeners_) {
      listener->generatorSectionsRetired(retired);
      if (!removed_sources.empty())
        listener->modulationSourcesRemoved(removed_sources);
    }
  }

  std::vector<SynthSection*> added;
  std::vector<ModulationButton*> added_sources;
  for (const std::string& id : ids) {
    bool exists = false;
    for (const Panel& panel : panels_)
      exists = exists || panel.id == id;
    if (exists)
      continue;
    Panel panel;
    panel.id = id;
    panel.module = moduleFor(id);
    panel.section = createPanel(id, panel.button);
    container_->addDynamicSubSection(panel.section.get());
    panel.section->setSizeRatio(size_ratio_);
    added.push_back(panel.section.get());
    if (panel.button)
      added_sources.push_back(panel.button);
    panels_.push_back(std::move(panel));
  }
  std::sort(panels_.begin(), panels_.end(), [](const Panel& a, const Panel& b) { return rank(a.id) < rank(b.id); });

  if (!added.empty()) {
    modulith::control_map& controls = synth_->getControls();
    for (SynthSection* section : added)
      section->setAllValues(controls);
    for (Listener* listener : listeners_) {
      listener->generatorSectionsAdded(added);
      if (!added_sources.empty())
        listener->modulationSourcesAdded(added_sources);
    }
  }
  setPanelPositions();
  repaintBackground();
}

std::vector<std::string> GeneratorsInterface::currentIds() const {
  std::vector<std::string> ids = synth_->oscillatorIds();
  for (const std::string& id : synth_->modulatorIds())
    ids.push_back(id);
  return ids;
}

const modulith::SynthModule* GeneratorsInterface::moduleFor(const std::string& id) const {
  if (kindOf(id) == "osc")
    return synth_->getEngine()->getProducers()->oscillatorAt(indexOf(id));
  return synth_->getEngine()->modulatorModule(id);
}

std::unique_ptr<SynthSection> GeneratorsInterface::createPanel(const std::string& id, ModulationButton*& button) {
  modulith::output_map& mono = synth_->getEngine()->getMonoModulations();
  modulith::output_map& poly = synth_->getEngine()->getPolyModulations();
  std::string kind = kindOf(id);
  button = nullptr;
  if (kind == "osc")
    return std::make_unique<OscillatorSection>(indexOf(id), mono, poly);

  String title = String(displayName(id)).toUpperCase();
  std::unique_ptr<SynthSection> inner;
  if (kind == "lfo")
    inner = std::make_unique<LfoSection>(title, id, synth_->getLfoSource(indexOf(id)), mono, poly);
  else if (kind == "env")
    inner = std::make_unique<EnvelopeSection>(title, id, mono, poly);
  else
    inner = std::make_unique<RandomSection>(title, id, mono, poly);
  auto panel = std::make_unique<ModulatorPanel>(id, std::move(inner));
  button = panel->button();
  return panel;
}

void GeneratorsInterface::add(AddAction action) {
  if (synth_ == nullptr)
    return;
  if (action == kAddOscillator) {
    std::string id = synth_->addOscillator();
    if (id.empty()) {
      showPopupDisplay(this, "Oscillator limit reached", BubbleComponent::below, true);
      return;
    }
    synth_->valueChangedInternal(id + "_on", 1.0f); // a new oscillator starts switched on
  }
  else {
    const char* kinds[] = { "", "lfo", "env", "random" };
    if (synth_->addModulator(kinds[action]).empty()) {
      showPopupDisplay(this, "Limit reached for this modulator type", BubbleComponent::below, true);
      return;
    }
  }
  syncWithSynth();
}

void GeneratorsInterface::remove(const std::string& id) {
  bool removed = kindOf(id) == "osc" ? synth_->removeOscillator(id) : synth_->removeModulator(id);
  if (synth_ && removed) {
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
        static constexpr int kActionBase = 10;
        PopupItems options;
        options.addItem(1, "Remove " + displayName(id));
        options.addItem(-1, "");
        ModuleActions::addMenuItems(options, kActionBase);
        showPopupSelector(this, e.getPosition(), options, [this, id](int result) {
          if (result == 1)
            remove(id);
          else
            ModuleActions::handle(result, kActionBase, synth_, id, module_chooser_);
        });
      }
      return;
    }
  }
  for (int action = 0; action < kNumAddActions; ++action) {
    if (rowBounds(row++).contains(e.getPosition())) {
      add(static_cast<AddAction>(action));
      return;
    }
  }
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
