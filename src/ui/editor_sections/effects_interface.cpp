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

#include "effects_interface.h"

#include "chorus_section.h"
#include "compressor_section.h"
#include "delay_section.h"
#include "distortion_section.h"
#include "effect_rack.h"
#include "equalizer_section.h"
#include "full_interface.h"
#include "module_actions.h"
#include "filter_section.h"
#include "flanger_section.h"
#include "phaser_section.h"
#include "reverb_section.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_gui_interface.h"
#include "text_look_and_feel.h"
#include "utils.h"

// Send / gain / mute of an effect lane (S11), shown above the lane's effects.
class LaneSection : public SynthSection {
  public:
    LaneSection(const std::string& id) : SynthSection(String("LANE ") + String(id.substr(5))) {
      send_ = std::make_unique<SynthSlider>(id + "_send");
      addSlider(send_.get());
      send_->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
      gain_ = std::make_unique<SynthSlider>(id + "_gain");
      addSlider(gain_.get());
      gain_->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
      mute_ = std::make_unique<SynthButton>(id + "_mute");
      addButton(mute_.get());
      mute_->setButtonText("MUTE");
      mute_->setLookAndFeel(TextLookAndFeel::instance());
    }

    void paintBackground(Graphics& g) override {
      paintContainer(g);
      paintHeadingText(g);
      paintKnobShadows(g);
      drawLabelForComponent(g, "SEND", send_.get());
      drawLabelForComponent(g, "GAIN", gain_.get());
      paintChildrenBackgrounds(g);
    }

    void resized() override {
      int title_width = getTitleWidth();
      int widget_margin = findValue(Skin::kWidgetMargin);
      int knob_width = getHeight();
      int x = title_width + widget_margin;
      placeKnobsInArea(Rectangle<int>(x, 0, 2 * knob_width, getHeight()), { send_.get(), gain_.get() });
      int button_height = getHeight() / 3;
      mute_->setBounds(x + 2 * knob_width + widget_margin, (getHeight() - button_height) / 2, knob_width,
                       button_height);
      SynthSection::resized();
    }

  private:
    std::unique_ptr<SynthSlider> send_;
    std::unique_ptr<SynthSlider> gain_;
    std::unique_ptr<SynthButton> mute_;
};

class EffectsContainer : public SynthSection {
  public:
    EffectsContainer(String name) : SynthSection(name) { }
    void paintBackground(Graphics& g) override {
      g.fillAll(findColour(Skin::kBackground, true));
      paintChildrenShadows(g);
      paintChildrenBackgrounds(g);
    }
};

EffectsInterface::EffectsInterface(SynthBase* synth, const modulith::output_map& mono_modulations) :
    SynthSection("effects"), synth_(synth), initial_mono_modulations_(mono_modulations), render_lock_(nullptr) {
  container_ = std::make_unique<EffectsContainer>("container");

  addAndMakeVisible(viewport_);
  viewport_.setViewedComponent(container_.get());
  viewport_.addListener(this);
  viewport_.setScrollBarsShown(false, false, true, false);

  effect_order_ = std::make_unique<DragDropEffectOrder>("effect_chain_order");
  addSubSection(effect_order_.get());
  effect_order_->addListener(this);

  addSubSection(container_.get(), false);

  // Initial rack: rows first, so a row's power button wins the "<id>_on" lookup over the
  // panel's (as with the fixed nine).
  std::vector<RackEntry> rack = currentRack();
  std::vector<DragDropEffectOrder::Entry> entries;
  for (const RackEntry& entry : rack)
    entries.push_back({ entry.id, entry.kind });
  effect_order_->setEffects(entries);
  for (const RackEntry& entry : rack) {
    Panel panel{ entry.id, entry.kind, entry.module, createSection(entry.kind, entry.id, mono_modulations) };
    container_->addDynamicSubSection(panel.section.get());
    panels_.push_back(std::move(panel));
  }

  scroll_bar_ = std::make_unique<OpenGlScrollBar>();
  scroll_bar_->setShrinkLeft(true);
  addAndMakeVisible(scroll_bar_.get());
  addOpenGlComponent(scroll_bar_->getGlComponent());
  scroll_bar_->addListener(this);

  setOpaque(false);
  setSkinOverride(Skin::kAllEffects);
}

EffectsInterface::~EffectsInterface() {
  lane_panels_.clear();
  retired_lane_panels_.clear();
  panels_.clear();
  retired_panels_.clear();
  effect_order_ = nullptr;
}

std::vector<EffectsInterface::RackEntry> EffectsInterface::currentRack() const {
  std::vector<RackEntry> rack;
  if (synth_ == nullptr) {
    for (int i = 0; i < modulith::constants::kNumEffects; ++i) {
      auto kind = static_cast<modulith::constants::Effect>(i);
      rack.push_back({ modulith::EffectRack::classicPrefix(kind), kind, nullptr });
    }
    return rack;
  }

  modulith::EffectRack* effects = synth_->getEngine()->getEffectRack();
  if (current_lane_ != "master") {
    modulith::EffectRack* lane = effects->lane(current_lane_);
    if (lane) {
      for (int index : lane->order()) {
        const modulith::EffectInstance& instance = lane->instances()[index];
        rack.push_back({ instance.id, instance.kind, instance.module });
      }
      return rack;
    }
  }
  const auto& instances = effects->instances();
  if (effects->usesLegacyOrder()) {
    // Classic nine, ordered by the legacy order parameter (the rack decodes it on the audio
    // thread, which may not have run since a preset load).
    int order[modulith::constants::kNumEffects];
    float encoded = 0.0f;
    auto control = synth_->getControls().find("effect_chain_order");
    if (control != synth_->getControls().end())
      encoded = control->second->value();
    modulith::utils::decodeFloatToOrder(order, encoded, modulith::constants::kNumEffects);
    for (int i = 0; i < modulith::constants::kNumEffects; ++i) {
      auto kind = static_cast<modulith::constants::Effect>(order[i]);
      const modulith::SynthModule* module = effects->getEffect(kind);
      rack.push_back({ modulith::EffectRack::classicPrefix(kind), kind, module });
    }
    return rack;
  }

  for (int index : effects->order()) {
    const modulith::EffectInstance& instance = instances[index];
    rack.push_back({ instance.id, instance.kind, instance.module });
  }
  return rack;
}

std::vector<EffectsInterface::RackEntry> EffectsInterface::allInstances() const {
  std::vector<RackEntry> all;
  if (synth_ == nullptr)
    return currentRack();
  modulith::EffectRack* effects = synth_->getEngine()->getEffectRack();
  for (const modulith::EffectInstance& instance : effects->instances())
    all.push_back({ instance.id, instance.kind, instance.module });
  for (const std::string& lane_id : effects->laneIds()) {
    for (const modulith::EffectInstance& instance : effects->lane(lane_id)->instances())
      all.push_back({ instance.id, instance.kind, instance.module });
  }
  return all;
}

EffectsInterface::Panel* EffectsInterface::findPanel(const std::string& id) {
  for (Panel& panel : panels_) {
    if (panel.id == id)
      return &panel;
  }
  return nullptr;
}

std::unique_ptr<SynthSection> EffectsInterface::createSection(modulith::constants::Effect kind, const std::string& id,
                                                              const modulith::output_map& mono_modulations) {
  using namespace modulith::constants;
  std::string title = effectDisplayName(id, kind);
  String heading = String(title).toUpperCase();
  switch (kind) {
    case kChorus: return std::make_unique<ChorusSection>(heading, mono_modulations, id);
    case kCompressor: return std::make_unique<CompressorSection>(heading, id);
    case kDelay: return std::make_unique<DelaySection>(heading, mono_modulations, id);
    case kDistortion: return std::make_unique<DistortionSection>(heading, mono_modulations, id);
    case kEq: return std::make_unique<EqualizerSection>(heading, mono_modulations, id);
    case kFlanger: return std::make_unique<FlangerSection>(heading, mono_modulations, id);
    case kPhaser: return std::make_unique<PhaserSection>(heading, mono_modulations, id);
    case kReverb: return std::make_unique<ReverbSection>(heading, mono_modulations, id);
    case kFilterFx:
    default: {
      // FilterSection builds "filter_<suffix>_*" names: "fx" for the classic instance.
      std::string suffix = id.substr(std::string("filter_").size());
      auto section = std::make_unique<FilterSection>(suffix, mono_modulations);
      if (title != "Filter")
        section->setName(heading);
      return section;
    }
  }
}

void EffectsInterface::setAllValues(modulith::control_map& controls) {
  syncWithRack();
  SynthSection::setAllValues(controls);
}

void EffectsInterface::syncWithRack() {
  if (synth_ == nullptr)
    return;

  ScopedLock lock(renderLock());
  modulith::EffectRack* effects = synth_->getEngine()->getEffectRack();
  if (current_lane_ != "master" && effects->lane(current_lane_) == nullptr)
    current_lane_ = "master";
  std::vector<RackEntry> rack = currentRack();
  std::vector<RackEntry> everything = allInstances();

  // Retire panels whose instance left the rack or was rebuilt (new engine module): their
  // viewers and meters point into the old module. Panels of other lanes stay.
  std::vector<SynthSection*> retired;
  for (auto lane_panel = lane_panels_.begin(); lane_panel != lane_panels_.end();) {
    if (effects->lane(lane_panel->id) == lane_panel->rack) {
      ++lane_panel;
      continue;
    }
    container_->retireDynamicSubSection(lane_panel->section.get());
    retired.push_back(lane_panel->section.get());
    retired_lane_panels_.push_back(std::move(*lane_panel));
    lane_panel = lane_panels_.erase(lane_panel);
  }
  for (auto panel = panels_.begin(); panel != panels_.end();) {
    bool keep = false;
    for (const RackEntry& entry : everything)
      keep = keep || (entry.id == panel->id && entry.module == panel->module && entry.kind == panel->kind);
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
      listener->effectSectionsRetired(retired);
  }

  std::vector<DragDropEffectOrder::Entry> entries;
  for (const RackEntry& entry : rack)
    entries.push_back({ entry.id, entry.kind });
  std::vector<SynthSection*> added = effect_order_->setEffects(entries);
  effect_order_->setLaneLabel(current_lane_ == "master" ? "Master" : "Lane " + current_lane_.substr(5));

  modulith::output_map& mono_modulations = synth_->getEngine()->getMonoModulations();
  if (current_lane_ != "master") {
    bool exists = false;
    for (const LanePanel& lane_panel : lane_panels_)
      exists = exists || lane_panel.id == current_lane_;
    if (!exists) {
      LanePanel lane_panel{ current_lane_, effects->lane(current_lane_), std::make_unique<LaneSection>(current_lane_) };
      container_->addDynamicSubSection(lane_panel.section.get());
      lane_panel.section->setSizeRatio(size_ratio_);
      added.push_back(lane_panel.section.get());
      lane_panels_.push_back(std::move(lane_panel));
    }
  }
  for (const RackEntry& entry : rack) {
    if (findPanel(entry.id))
      continue;
    Panel panel{ entry.id, entry.kind, entry.module, createSection(entry.kind, entry.id, mono_modulations) };
    container_->addDynamicSubSection(panel.section.get());
    panel.section->setSizeRatio(size_ratio_);
    added.push_back(panel.section.get());
    panels_.push_back(std::move(panel));
  }

  if (!added.empty()) {
    modulith::control_map& controls = synth_->getControls();
    for (SynthSection* section : added)
      section->setAllValues(controls);
    for (Listener* listener : listeners_)
      listener->effectSectionsAdded(added);
  }

  effect_order_->resized();
  setEffectPositions();
  for (Panel& panel : panels_)
    panel.section->repaintBackground();
}

void EffectsInterface::rackEdited() {
  syncWithRack();
  FullInterface* full_interface = findParentComponentOfClass<FullInterface>();
  if (full_interface)
    full_interface->modulationChanged(); // removal disconnects modulations into the instance
}

void EffectsInterface::effectMoveRequested(const std::string& id, int position) {
  if (synth_ && synth_->moveEffect(id, position))
    rackEdited();
}

void EffectsInterface::effectAddRequested(modulith::constants::Effect kind) {
  if (synth_ == nullptr)
    return;
  std::string id = synth_->addEffect(kind, current_lane_);
  if (id.empty()) {
    effect_order_->showPopupDisplay(effect_order_.get(),
                                    "Effect limit reached (" + std::to_string(modulith::EffectRack::kMaxInstances) +
                                        " per lane)",
                                    BubbleComponent::below, true);
    return;
  }
  synth_->valueChangedInternal(id + "_on", 1.0f); // a new effect starts switched on
  rackEdited();
}

void EffectsInterface::effectDuplicateRequested(const std::string& id) {
  if (synth_ && !synth_->duplicateEffect(id).empty())
    rackEdited();
}

void EffectsInterface::effectRemoveRequested(const std::string& id) {
  if (synth_ && synth_->removeEffect(id))
    rackEdited();
}

void EffectsInterface::addEffectMenuItems(PopupItems& options, const std::string& id) {
  options.addItem(-1, "");
  ModuleActions::addMenuItems(options, DragDropEffectOrder::kExtraBase);
}

void EffectsInterface::effectMenuResult(int result, const std::string& id) {
  ModuleActions::handle(result, DragDropEffectOrder::kExtraBase, synth_, id, module_chooser_);
}

void EffectsInterface::selectLane(const std::string& lane) {
  current_lane_ = lane;
  syncWithRack();
}

void EffectsInterface::laneMenuRequested(Point<int> position) {
  if (synth_ == nullptr)
    return;
  static constexpr int kMaster = 1;
  static constexpr int kLaneBase = 10;
  static constexpr int kAddLane = 100;
  static constexpr int kRemoveLane = 101;
  std::vector<std::string> lanes = synth_->laneIds();
  PopupItems options;
  options.addItem(kMaster, "Master", current_lane_ == "master");
  for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
    options.addItem(kLaneBase + i, "Lane " + lanes[i].substr(5), lanes[i] == current_lane_);
  options.addItem(-1, "");
  if (static_cast<int>(lanes.size()) < modulith::EffectRack::kMaxLanes)
    options.addItem(kAddLane, "Add lane");
  if (current_lane_ != "master")
    options.addItem(kRemoveLane, "Remove Lane " + current_lane_.substr(5));

  effect_order_->showPopupSelector(effect_order_.get(), position, options, [this, lanes](int result) {
    if (result == kMaster)
      selectLane("master");
    else if (result >= kLaneBase && result < kLaneBase + static_cast<int>(lanes.size()))
      selectLane(lanes[result - kLaneBase]);
    else if (result == kAddLane) {
      std::string lane = synth_->addLane();
      if (!lane.empty())
        selectLane(lane);
    }
    else if (result == kRemoveLane) {
      std::string lane = current_lane_;
      current_lane_ = "master";
      synth_->removeLane(lane);
      rackEdited();
    }
  });
}

void EffectsInterface::orderChanged(DragDropEffectOrder* order) {
  ScopedLock lock(renderLock());

  setEffectPositions();
  repaintBackground();
}

void EffectsInterface::effectEnabledChanged(const std::string& id, bool enabled) {
  ScopedLock lock(renderLock());

  Panel* panel = findPanel(id);
  if (enabled && panel && panel->section->activator())
    panel->section->activator()->setToggleState(true, sendNotification);

  setEffectPositions();
  repaintBackground();
}

void EffectsInterface::setEffectPositions() {
  if (getWidth() <= 0 || getHeight() <= 0)
    return;

  int padding = getPadding();
  int large_padding = findValue(Skin::kLargePadding);
  int shadow_width = getComponentShadowWidth();
  int start_x = effect_order_->getRight() + large_padding;
  int effect_width = getWidth() - start_x - large_padding;
  int knob_section_height = getKnobSectionHeight();
  int widget_margin = findValue(Skin::kWidgetMargin);
  int effect_height = 2 * knob_section_height - widget_margin;
  int y = 0;

  Point<int> position = viewport_.getViewPosition();

  for (Panel& panel : panels_)
    panel.section->setVisible(false);
  for (LanePanel& lane_panel : lane_panels_) {
    bool current = lane_panel.id == current_lane_;
    lane_panel.section->setVisible(current);
    if (current) {
      lane_panel.section->setBounds(shadow_width, y, effect_width, knob_section_height);
      y += knob_section_height + padding;
    }
  }

  for (int i = 0; i < effect_order_->numEffects(); ++i) {
    Panel* panel = findPanel(effect_order_->getEffectId(i));
    if (panel == nullptr)
      continue;
    bool enabled = effect_order_->effectEnabled(i);
    panel->section->setVisible(enabled);
    if (enabled) {
      panel->section->setBounds(shadow_width, y, effect_width, effect_height);
      y += effect_height + padding;
    }
  }

  container_->setBounds(0, 0, viewport_.getWidth(), std::max(0, y - padding));
  viewport_.setViewPosition(position);

  for (Listener* listener : listeners_)
    listener->effectsMoved();

  container_->setScrollWheelEnabled(container_->getHeight() <= viewport_.getHeight());
  setScrollBarRange();
  repaintBackground();
}

void EffectsInterface::paintBackground(Graphics& g) {
  Colour background = findColour(Skin::kBackground, true);
  g.setColour(background);
  g.fillRect(getLocalBounds().withRight(getWidth() - findValue(Skin::kLargePadding) / 2));
  paintChildBackground(g, effect_order_.get());

  redoBackgroundImage();
}

void EffectsInterface::redoBackgroundImage() {
  Colour background = findColour(Skin::kBackground, true);

  int height = std::max(container_->getHeight(), getHeight());
  int mult = getPixelMultiple();
  Image background_image = Image(Image::ARGB, container_->getWidth() * mult, height * mult, true);

  Graphics background_graphics(background_image);
  background_graphics.addTransform(AffineTransform::scale(mult));
  background_graphics.fillAll(background);
  container_->paintBackground(background_graphics);
  background_.setOwnImage(background_image);
}

void EffectsInterface::resized() {
  static constexpr float kEffectOrderWidthPercent = 0.2f;

  ScopedLock lock(renderLock());

  int order_width = getWidth() * kEffectOrderWidthPercent;
  effect_order_->setBounds(0, 0, order_width, getHeight());
  effect_order_->setSizeRatio(size_ratio_);
  int large_padding = findValue(Skin::kLargePadding);
  int shadow_width = getComponentShadowWidth();
  int viewport_x = order_width + large_padding - shadow_width;
  int viewport_width = getWidth() - viewport_x - large_padding + 2 * shadow_width;
  viewport_.setBounds(viewport_x, 0, viewport_width, getHeight());
  setEffectPositions();

  scroll_bar_->setBounds(getWidth() - large_padding + 1, 0, large_padding - 2, getHeight());
  scroll_bar_->setColor(findColour(Skin::kLightenScreen, true));

  SynthSection::resized();
}

void EffectsInterface::initOpenGlComponents(OpenGlWrapper& open_gl) {
  background_.init(open_gl);
  SynthSection::initOpenGlComponents(open_gl);
}

void EffectsInterface::renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) {
  ScopedLock lock(renderLock());

  OpenGlComponent::setViewPort(&viewport_, open_gl);

  float image_width = OpenGlImage::textureDimension(background_.getImageWidth());
  float image_height = OpenGlImage::textureDimension(background_.getImageHeight());
  int mult = getPixelMultiple();
  float width_ratio = image_width / (container_->getWidth() * mult);
  float height_ratio = image_height / (viewport_.getHeight() * mult);
  float y_offset = (2.0f * viewport_.getViewPositionY()) / getHeight();

  background_.setTopLeft(-1.0f, 1.0f + y_offset);
  background_.setTopRight(-1.0 + 2.0f * width_ratio, 1.0f + y_offset);
  background_.setBottomLeft(-1.0f, 1.0f - 2.0f * height_ratio + y_offset);
  background_.setBottomRight(-1.0 + 2.0f * width_ratio, 1.0f - 2.0f * height_ratio + y_offset);

  background_.setColor(Colours::white);
  background_.drawImage(open_gl);
  SynthSection::renderOpenGlComponents(open_gl, animate);
}

void EffectsInterface::destroyOpenGlComponents(OpenGlWrapper& open_gl) {
  background_.destroy(open_gl);
  for (Panel& panel : retired_panels_) // no longer sub-sections, see retireDynamicSubSection()
    panel.section->destroyOpenGlComponents(open_gl);
  for (LanePanel& lane_panel : retired_lane_panels_)
    lane_panel.section->destroyOpenGlComponents(open_gl);
  SynthSection::destroyOpenGlComponents(open_gl);
}

void EffectsInterface::scrollBarMoved(ScrollBar* scroll_bar, double range_start) {
  viewport_.setViewPosition(Point<int>(0, range_start));
}

void EffectsInterface::setScrollBarRange() {
  scroll_bar_->setRangeLimits(0.0, container_->getHeight());
  scroll_bar_->setCurrentRange(scroll_bar_->getCurrentRangeStart(), viewport_.getHeight(), dontSendNotification);
}
