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

#include "drag_drop_effect_order.h"

#include "skin.h"
#include "fonts.h"
#include "paths.h"
#include "synth_button.h"
#include "synth_gui_interface.h"
#include "synth_strings.h"
#include "text_look_and_feel.h"
#include "utils.h"
#include "effect_rack.h"

namespace {
  Path getPathForEffect(String effect) {
    if (effect == "compressor")
      return Paths::compressor();
    if (effect == "chorus")
      return Paths::chorus();
    if (effect == "delay")
      return Paths::delay();
    if (effect == "distortion")
      return Paths::distortion();
    if (effect == "eq")
      return Paths::equalizer();
    if (effect == "filter_fx")
      return Paths::effectsFilter();
    if (effect == "flanger")
      return Paths::flanger();
    if (effect == "phaser")
      return Paths::phaser();
    if (effect == "reverb")
      return Paths::reverb();

    return Path();
  }
}

std::string effectDisplayName(const std::string& id, modulith::constants::Effect kind) {
  static const char* kNames[] = { "Chorus", "Compressor", "Delay",  "Distortion", "EQ",
                                  "Filter", "Flanger",    "Phaser", "Reverb" };
  static_assert(sizeof(kNames) / sizeof(kNames[0]) == modulith::constants::kNumEffects);
  std::string name = kNames[kind];
  std::string prefix = modulith::EffectRack::classicPrefix(kind);
  if (id.size() > prefix.size() + 1 && id.compare(0, prefix.size() + 1, prefix + "_") == 0)
    name += " " + id.substr(prefix.size() + 1);
  return name;
}

DraggableEffect::DraggableEffect(const std::string& id, modulith::constants::Effect kind) :
    SynthSection(id), id_(id), kind_(kind), display_name_(effectDisplayName(id, kind)), hover_(false) {
  setInterceptsMouseClicks(false, true);

  icon_ = getPathForEffect(modulith::EffectRack::classicPrefix(kind));

  background_ = std::make_unique<OpenGlImageComponent>("background");
  addOpenGlComponent(background_.get());
  background_->setComponent(this);
  background_->paintEntireComponent(false);

  enable_ = std::make_unique<SynthButton>(id + "_on");
  enable_->setPowerButton();
  addButton(enable_.get());
  enable_->setButtonText("");
  enable_->getGlComponent()->setAlwaysOnTop(true);
}

void DraggableEffect::paint(Graphics& g) {
  static constexpr float kLeftPadding = 0.07f;
  static constexpr float kIconSize = 0.6f;
  static constexpr int kTextureRows = 2;
  static constexpr int kTextureColumns = 3;
  static constexpr float kTextureYStart = 0.13f;
  static constexpr float kTexturePadding = 0.45f;
  static constexpr float kTextureCircleRadiusPercent = 0.25f;

  g.setColour(getParentComponent()->findColour(Skin::kBody, true));
  int round_amount = findValue(Skin::kBodyRounding);
  g.fillRoundedRectangle(0, 0, getWidth(), getHeight(), round_amount);

  if (enable_->getToggleState())
    g.setColour(findColour(Skin::kPowerButtonOn, true));
  else
    g.setColour(findColour(Skin::kPowerButtonOff, true));
  g.drawRoundedRectangle(0.5f, 0.5f, getWidth() - 1.0f, getHeight() - 1.0f, round_amount, 1.0f);

  g.setFont(Fonts::instance()->proportional_regular().withPointHeight(size_ratio_ * 12.0f));
  float text_x = getWidth() * kLeftPadding;
  g.drawText(display_name_, text_x, 0, getWidth() - text_x, getHeight(), Justification::centredLeft, true);

  float icon_width = kIconSize * getHeight();
  float icon_x = getWidth() / 2.0f + (getWidth() / 2.0f - icon_width) / 2.0f;
  float icon_y = (getHeight() - icon_width) / 2.0f;
  Rectangle<float> icon_bounds(icon_x, icon_y, icon_width, icon_width);
  g.fillPath(icon_, icon_.getTransformToScaleToFit(icon_bounds, true));

  if (hover_) {
    g.setColour(findColour(Skin::kLightenScreen, true).withMultipliedAlpha(1.5f));

    int width = getWidth();
    int height = getHeight();
    float spacing = width * (1.0f - 2.0f * kTexturePadding) / (kTextureColumns - 1.0f);
    float radius = spacing * kTextureCircleRadiusPercent;
    float x = width * kTexturePadding;
    float y = height * kTextureYStart;
    for (int c = 0; c < kTextureColumns; ++c) {
      for (int r = 0; r < kTextureRows; ++r) {
        g.fillEllipse(x + spacing * c - radius, y + spacing * r - radius, 2.0f * radius, 2.0f * radius);
        g.fillEllipse(x + spacing * c - radius, height - y - spacing * r - radius, 2.0f * radius, 2.0f * radius);
      }
    }
  }
}

void DraggableEffect::resized() {
  int width = getTitleWidth();
  enable_->setBounds(0, 0, width, width);
  background_->redrawImage(true);
}

void DraggableEffect::buttonClicked(Button* clicked_button) {
  for (Listener* listener : listeners_)
    listener->effectEnabledChanged(this, clicked_button->getToggleState());

  background_->redrawImage(true);
  SynthSection::buttonClicked(clicked_button);
}

void DraggableEffect::hover(bool hover) {
  if (hover_ != hover) {
    hover_ = hover;
    background_->redrawImage(true);
  }
}

DragDropEffectOrder::DragDropEffectOrder(String name) : SynthSection(name) {
  currently_dragged_ = nullptr;
  currently_hovered_ = nullptr;
  drag_start_position_ = -1;
  last_dragged_position_ = -1;
  mouse_down_y_ = 0;
  dragged_starting_y_ = 0;
}

DragDropEffectOrder::~DragDropEffectOrder() { }

std::vector<SynthSection*> DragDropEffectOrder::setEffects(const std::vector<Entry>& entries) {
  std::vector<SynthSection*> created;
  if (currently_hovered_) {
    currently_hovered_->hover(false);
    currently_hovered_ = nullptr;
  }
  currently_dragged_ = nullptr;

  order_.clear();
  for (const Entry& entry : entries) {
    auto found = rows_.find(entry.id);
    if (found == rows_.end() || found->second->kind() != entry.kind) {
      if (found != rows_.end()) { // same id, other type: keep the old row as a hidden child
        retireDynamicSubSection(found->second.get());
        retired_rows_.push_back(std::move(found->second));
      }
      auto row = std::make_unique<DraggableEffect>(entry.id, entry.kind);
      row->addListener(this);
      row->setSkinOverride(static_cast<Skin::SectionOverride>(Skin::kAllEffects + 1 + entry.kind));
      addDynamicSubSection(row.get());
      created.push_back(row.get());
      found = rows_.insert_or_assign(entry.id, std::move(row)).first;
    }
    found->second->setVisible(true);
    order_.push_back(found->second.get());
  }
  for (auto& row : rows_) {
    if (std::find(order_.begin(), order_.end(), row.second.get()) == order_.end())
      row.second->setVisible(false);
  }

  for (int i = 0; i < numEffects(); ++i)
    setStationaryEffectPosition(i);
  return created;
}

void DragDropEffectOrder::resized() {
  for (int i = 0; i < numEffects(); ++i)
    setStationaryEffectPosition(i);
}

void DragDropEffectOrder::paintBackground(Graphics& g) {
  static constexpr float kConnectionWidth = 0.1f;
  g.setColour(findColour(Skin::kLightenScreen, true));
  int width = getWidth() * kConnectionWidth;
  int center = getWidth() / 2.0f + findValue(Skin::kWidgetRoundedCorner);
  int add_top = getAddSlotBounds().getY();
  int header_bottom = getHeaderBounds().getBottom();
  g.fillRect(center - width / 2, header_bottom, width, add_top - header_bottom);

  // Lane header.
  Rectangle<float> header = getHeaderBounds().toFloat().reduced(0.5f);
  g.fillRoundedRectangle(header, findValue(Skin::kBodyRounding));
  g.setColour(findColour(Skin::kBodyText, true));
  g.setFont(Fonts::instance()->proportional_regular().withPointHeight(size_ratio_ * 12.0f));
  g.drawText("Lane: " + String(lane_label_) + "  v", header, Justification::centred, false);
  g.setColour(findColour(Skin::kLightenScreen, true));

  // "+" slot after the last effect.
  Rectangle<float> add_bounds = getAddSlotBounds().toFloat().reduced(0.5f);
  float rounding = findValue(Skin::kBodyRounding);
  g.drawRoundedRectangle(add_bounds, rounding, 1.0f);
  g.setFont(Fonts::instance()->proportional_regular().withPointHeight(size_ratio_ * 12.0f));
  g.drawText("+  Add effect", add_bounds, Justification::centred, false);
}

void DragDropEffectOrder::renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) {
  SynthSection::renderOpenGlComponents(open_gl, animate);

  DraggableEffect* current = currently_dragged_;
  if (current)
    current->renderOpenGlComponents(open_gl, animate);
}

void DragDropEffectOrder::destroyOpenGlComponents(OpenGlWrapper& open_gl) {
  for (auto& row : retired_rows_) // no longer sub-sections, see retireDynamicSubSection()
    row->destroyOpenGlComponents(open_gl);
  SynthSection::destroyOpenGlComponents(open_gl);
}

void DragDropEffectOrder::mouseMove(const MouseEvent& e) {
  int row = positionFromY(e.y);
  DraggableEffect* hover = row >= 0 && row < numEffects() ? order_[row] : nullptr;
  if (hover != currently_hovered_) {
    if (currently_hovered_)
      currently_hovered_->hover(false);
    if (hover)
      hover->hover(true);
    currently_hovered_ = hover;
  }
}

PopupItems DragDropEffectOrder::addMenu() const {
  PopupItems options;
  for (int i = 0; i < modulith::constants::kNumEffects; ++i) {
    auto kind = static_cast<modulith::constants::Effect>(i);
    options.addItem(kAddBase + i, "Add " + effectDisplayName(modulith::EffectRack::classicPrefix(kind), kind));
  }
  return options;
}

void DragDropEffectOrder::handleMenu(int result, const std::string& id) {
  if (result == kDuplicate) {
    for (Listener* listener : listeners_)
      listener->effectDuplicateRequested(id);
  }
  else if (result == kRemove) {
    for (Listener* listener : listeners_)
      listener->effectRemoveRequested(id);
  }
  else if (result >= kExtraBase) {
    for (Listener* listener : listeners_)
      listener->effectMenuResult(result, id);
  }
  else if (result >= kAddBase && result < kAddBase + modulith::constants::kNumEffects) {
    for (Listener* listener : listeners_)
      listener->effectAddRequested(static_cast<modulith::constants::Effect>(result - kAddBase));
  }
}

void DragDropEffectOrder::mouseDown(const MouseEvent& e) {
  currently_dragged_ = nullptr;
  int row = positionFromY(e.y);

  if (row < 0) {
    for (Listener* listener : listeners_)
      listener->laneMenuRequested(e.getPosition());
    return;
  }

  if (row >= numEffects()) {
    if (getAddSlotBounds().contains(e.getPosition()))
      showPopupSelector(this, e.getPosition(), addMenu(), [this](int result) { handleMenu(result, ""); });
    return;
  }

  if (e.mods.isPopupMenu()) {
    std::string id = order_[row]->id();
    PopupItems options;
    options.addItem(kDuplicate, "Duplicate");
    options.addItem(kRemove, "Remove");
    for (Listener* listener : listeners_)
      listener->addEffectMenuItems(options, id);
    options.addItem(-1, "");
    for (const PopupItems& item : addMenu().items)
      options.addItem(item);
    showPopupSelector(this, e.getPosition(), options, [this, id](int result) { handleMenu(result, id); });
    return;
  }

  mouse_down_y_ = e.y;
  drag_start_position_ = row;
  last_dragged_position_ = row;
  currently_dragged_ = order_[row];
  dragged_starting_y_ = currently_dragged_->getY();
  currently_dragged_->setAlwaysOnTop(true);
}

void DragDropEffectOrder::mouseDrag(const MouseEvent& e) {
  if (currently_dragged_ == nullptr)
    return;

  int delta_y = e.y - mouse_down_y_;
  int max_y = std::max(0, getAddSlotBounds().getY() - currently_dragged_->getHeight());
  int clamped_y = modulith::utils::iclamp(dragged_starting_y_ + delta_y, 0, max_y);
  currently_dragged_->setTopLeftPosition(currently_dragged_->getX(), clamped_y);

  int next_position = modulith::utils::iclamp(positionFromY(e.y), 0, numEffects() - 1);
  if (next_position != last_dragged_position_) {
    moveEffect(last_dragged_position_, next_position);
    last_dragged_position_ = next_position;
  }
}

void DragDropEffectOrder::mouseUp(const MouseEvent& e) {
  if (currently_dragged_ == nullptr)
    return;

  DraggableEffect* dragged = currently_dragged_;
  dragged->setAlwaysOnTop(false);
  currently_dragged_ = nullptr;
  setStationaryEffectPosition(last_dragged_position_);

  if (last_dragged_position_ != drag_start_position_) {
    std::string id = dragged->id();
    int position = last_dragged_position_;
    for (Listener* listener : listeners_)
      listener->effectMoveRequested(id, position);
  }
}

void DragDropEffectOrder::mouseExit(const MouseEvent& e) {
  if (currently_hovered_) {
    currently_hovered_->hover(false);
    currently_hovered_ = nullptr;
  }
}

void DragDropEffectOrder::effectEnabledChanged(DraggableEffect* effect, bool enabled) {
  for (Listener* listener : listeners_)
    listener->effectEnabledChanged(effect->id(), enabled);
}

// Visual reorder while dragging; the rack is edited once, on mouse up.
void DragDropEffectOrder::moveEffect(int start_position, int end_position) {
  if (start_position == end_position || start_position < 0 || end_position < 0)
    return;

  DraggableEffect* moving = order_[start_position];
  order_.erase(order_.begin() + start_position);
  order_.insert(order_.begin() + end_position, moving);
  for (int i = 0; i < numEffects(); ++i) {
    if (order_[i] != currently_dragged_)
      setStationaryEffectPosition(i);
  }

  for (Listener* listener : listeners_)
    listener->orderChanged(this);
}

void DragDropEffectOrder::setStationaryEffectPosition(int position) {
  if (position < 0 || position >= numEffects())
    return;
  float padding = size_ratio_ * kEffectPadding;
  int from_y = getRowY(position + 1);
  int to_y = getRowY(position + 2);
  order_[position]->setBounds(0, from_y, getWidth(), to_y - from_y - padding);
}

Rectangle<int> DragDropEffectOrder::getAddSlotBounds() const {
  float padding = size_ratio_ * kEffectPadding;
  int from_y = getRowY(numEffects() + 1);
  int to_y = getRowY(numEffects() + 2);
  return Rectangle<int>(0, from_y, getWidth(), std::max(1, static_cast<int>(to_y - from_y - padding)));
}

Rectangle<int> DragDropEffectOrder::getHeaderBounds() const {
  float padding = size_ratio_ * kEffectPadding;
  return Rectangle<int>(0, 0, getWidth(), std::max(1, static_cast<int>(getRowY(1) - padding)));
}

int DragDropEffectOrder::getRowFromY(float y) const {
  float padding = size_ratio_ * kEffectPadding;
  int row = numRows() * (y + padding / 2.0f) / (getHeight() + padding);
  return modulith::utils::iclamp(row, 0, numRows() - 1);
}

int DragDropEffectOrder::getRowY(int row) const {
  int padding = size_ratio_ * kEffectPadding;
  return std::round((1.0f * row * (getHeight() + padding)) / numRows());
}
