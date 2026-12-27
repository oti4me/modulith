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

#include "side_panels.h"
#include "module_face.h"
#include "sequencer_page.h"

#include "tuning.h"

namespace modulith::ui2 {
  namespace {
    const Themed kLine{ 0xff161614 };
    const Themed kIcon{ 0xff9a9ca0 };
    const Themed kConnectedCell{ 0xff4a3a1f };
    const Themed kConnectedInk{ 0xffd28a24 };
    const Themed kIdleCell{ 0xff2a2c30 };
    const Themed kIdleInk{ 0xff6a6c70 };

    const graph::ParamSpec* specOf(const std::string& type, const std::string& name) {
      const graph::NodeType* node_type = graph::findNodeType(type);
      if (!node_type)
        return nullptr;
      for (const graph::ParamSpec& spec : node_type->params) {
        if (spec.name == name)
          return &spec;
      }
      return nullptr;
    }

    // A word that lights up when on.
    class TextToggle : public juce::Button {
      public:
        explicit TextToggle(const juce::String& text) : juce::Button(text) { setClickingTogglesState(true); }
        void paintButton(juce::Graphics& g, bool highlighted, bool) override {
          juce::Colour colour = getToggleState() ? themed(0xffbe7c14) : colours::kDimText;
          g.setColour(highlighted ? colour.brighter(0.25f) : colour);
          g.setFont(fonts::label(10.5f));
          g.drawFittedText(getName().toUpperCase(), getLocalBounds(), juce::Justification::centred, 1, 0.8f);
        }
    };

    // Light text that opens a menu (tuning, quality).
    class TextValue : public juce::Button {
      public:
        TextValue() : juce::Button({}) { }
        juce::String text;
        void paintButton(juce::Graphics& g, bool highlighted, bool) override {
          g.setColour(highlighted ? colours::kBrightText : skin::kValueText);
          g.setFont(fonts::light(14.0f));
          g.drawFittedText(text, getLocalBounds(), juce::Justification::centred, 1, 0.7f);
        }
    };
  } // namespace

  juce::String shortModuleName(const juce::String& name) {
    juce::String result = name;
    result = result.replace("Oscillator", "Osc").replace("Envelope", "Env").replace("Sampler", "Smp");
    result = result.replace("Global LFO", "LFO").replace("Global Random", "Rand").replace("Random", "Rand");
    return result.toUpperCase();
  }

  void drawSectionBox(juce::Graphics& g, juce::Rectangle<float> bounds) {
    auto box = bounds.reduced(1.5f);
    g.setColour(themed(0x12bb7500));
    g.drawRoundedRectangle(box.expanded(1.0f), 4.0f, 1.0f);
    g.setColour(kLine);
    g.drawRoundedRectangle(box, 3.0f, 1.0f);
  }

  void drawModulationPie(juce::Graphics& g, juce::Rectangle<float> area, bool connected) {
    float size = std::min(area.getWidth(), area.getHeight());
    auto ring = area.withSizeKeepingCentre(size, size).reduced(1.0f);
    juce::Colour colour = themedAccent(0xff996920, "modulation");
    g.setColour(colour);
    g.drawEllipse(ring, 1.3f);
    if (connected) {
      juce::Path wedge;
      wedge.addPieSegment(ring, 0.0f, juce::MathConstants<float>::halfPi, 0.0f);
      g.fillPath(wedge);
    }
  }

  void startModulationDrag(juce::Component& from, const std::string& id) {
    auto* container = juce::DragAndDropContainer::findParentDragContainerFor(&from);
    if (!container || container->isDragAndDropActive())
      return;
    constexpr int kSize = 22;
    juce::Image image(juce::Image::ARGB, kSize * 2, kSize * 2, true);
    {
      juce::Graphics g(image);
      g.addTransform(juce::AffineTransform::scale(2.0f));
      drawModulationPie(g, juce::Rectangle<float>(kSize, kSize).reduced(3.0f), true);
    }
    juce::Point<int> offset(-kSize / 2, -kSize / 2);
    container->startDragging(dragSource(id), &from, juce::ScaledImage(image, 2.0), false, &offset);
  }

  void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool) {
    auto bounds = getLocalBounds().toFloat();
    float size = std::min(bounds.getWidth(), bounds.getHeight());
    auto box = bounds.withSizeKeepingCentre(size, size).reduced(size * 0.12f);
    if (kind_ == Kind::kRemove) {
      // Quiet until the mouse is on it, then plainly a delete.
      juce::Colour red = themed(0xffe0564a);
      if (highlighted && isEnabled()) {
        g.setColour(red.withAlpha(0.18f));
        g.fillRoundedRectangle(bounds.withSizeKeepingCentre(size, size), 3.0f);
      }
      g.setColour(highlighted && isEnabled() ? red : themed(0xff6a6c70));
      auto cross = bounds.withSizeKeepingCentre(size, size).reduced(size * 0.3f);
      juce::Path lines;
      lines.startNewSubPath(cross.getTopLeft());
      lines.lineTo(cross.getBottomRight());
      lines.startNewSubPath(cross.getTopRight());
      lines.lineTo(cross.getBottomLeft());
      g.strokePath(lines, juce::PathStrokeType(std::max(1.3f, size * 0.08f), juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
      return;
    }
    if (padded) {
      g.setColour(colour.isTransparent() ? themed(0x18bbbbbb) : colour.withAlpha(0.16f));
      g.fillRoundedRectangle(bounds, 3.0f);
    }
    juce::Colour base = colour.isTransparent() ? kIcon : colour;
    g.setColour(!isEnabled() ? themed(0xff55585e) : highlighted ? base.brighter(0.35f) : base);
    if (colour.isTransparent() && highlighted && isEnabled())
      g.setColour(colours::kBrightText);
    float stroke = std::max(1.2f, size * 0.1f);
    juce::PathStrokeType type(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path path;
    float x = box.getX(), y = box.getY(), w = box.getWidth(), h = box.getHeight();
    switch (kind_) {
      case Kind::kCollapse:
        path.startNewSubPath(x, y + h * 0.25f);
        path.lineTo(x + w * 0.28f, y + h * 0.5f);
        path.lineTo(x, y + h * 0.75f);
        path.startNewSubPath(x + w, y + h * 0.25f);
        path.lineTo(x + w * 0.72f, y + h * 0.5f);
        path.lineTo(x + w, y + h * 0.75f);
        break;
      case Kind::kExpand:
        path.startNewSubPath(x + w * 0.3f, y + h * 0.25f);
        path.lineTo(x + w * 0.02f, y + h * 0.5f);
        path.lineTo(x + w * 0.3f, y + h * 0.75f);
        path.startNewSubPath(x + w * 0.7f, y + h * 0.25f);
        path.lineTo(x + w * 0.98f, y + h * 0.5f);
        path.lineTo(x + w * 0.7f, y + h * 0.75f);
        break;
      case Kind::kPanel:
        path.addRoundedRectangle(x, y + h * 0.1f, w, h * 0.8f, 2.0f);
        path.startNewSubPath(x + w * 0.68f, y + h * 0.1f);
        path.lineTo(x + w * 0.68f, y + h * 0.9f);
        break;
      case Kind::kDots:
        for (int i = 0; i < 3; ++i)
          g.fillEllipse(x + w * (0.12f + 0.32f * i), y + h * 0.42f, w * 0.14f, w * 0.14f);
        return;
      case Kind::kFold:
        path.startNewSubPath(x + w * 0.15f, y + h * 0.65f);
        path.lineTo(x + w * 0.5f, y + h * 0.3f);
        path.lineTo(x + w * 0.85f, y + h * 0.65f);
        break;
      case Kind::kUnfold:
        path.startNewSubPath(x + w * 0.15f, y + h * 0.35f);
        path.lineTo(x + w * 0.5f, y + h * 0.7f);
        path.lineTo(x + w * 0.85f, y + h * 0.35f);
        break;
      case Kind::kSave:
        path.startNewSubPath(x + w * 0.5f, y + h * 0.08f);
        path.lineTo(x + w * 0.5f, y + h * 0.58f);
        path.startNewSubPath(x + w * 0.28f, y + h * 0.38f);
        path.lineTo(x + w * 0.5f, y + h * 0.6f);
        path.lineTo(x + w * 0.72f, y + h * 0.38f);
        path.startNewSubPath(x + w * 0.06f, y + h * 0.62f);
        path.lineTo(x + w * 0.06f, y + h * 0.9f);
        path.lineTo(x + w * 0.94f, y + h * 0.9f);
        path.lineTo(x + w * 0.94f, y + h * 0.62f);
        break;
      case Kind::kMenu:
        for (float at : { 0.22f, 0.5f, 0.78f }) {
          path.startNewSubPath(x + w * 0.06f, y + h * at);
          path.lineTo(x + w * 0.94f, y + h * at);
        }
        break;
      case Kind::kUndo:
      case Kind::kRedo: {
        // An arrow head on a line that curls back underneath.
        bool redo = kind_ == Kind::kRedo;
        auto px = [&](float t) { return redo ? x + w * (1.0f - t) : x + w * t; };
        path.startNewSubPath(px(0.3f), y + h * 0.1f);
        path.lineTo(px(0.06f), y + h * 0.34f);
        path.lineTo(px(0.3f), y + h * 0.58f);
        path.startNewSubPath(px(0.06f), y + h * 0.34f);
        path.lineTo(px(0.62f), y + h * 0.34f);
        path.quadraticTo(px(0.96f), y + h * 0.34f, px(0.96f), y + h * 0.62f);
        path.quadraticTo(px(0.96f), y + h * 0.9f, px(0.62f), y + h * 0.9f);
        path.lineTo(px(0.36f), y + h * 0.9f);
        break;
      }
      case Kind::kEnvelope:
        path.startNewSubPath(x, y + h * 0.9f);
        path.lineTo(x + w * 0.25f, y + h * 0.12f);
        path.lineTo(x + w * 0.46f, y + h * 0.5f);
        path.lineTo(x + w * 0.72f, y + h * 0.5f);
        path.lineTo(x + w, y + h * 0.9f);
        break;
      case Kind::kPlus:
        path.startNewSubPath(x + w * 0.5f, y + h * 0.15f);
        path.lineTo(x + w * 0.5f, y + h * 0.85f);
        path.startNewSubPath(x + w * 0.15f, y + h * 0.5f);
        path.lineTo(x + w * 0.85f, y + h * 0.5f);
        break;
      case Kind::kRemove: break; // drawn above
    }
    g.strokePath(path, type);
  }

  // ---------------------------------------------------------------- macro cell

  MacroCell::MacroCell(UiContext& context, int index) :
      context_(context), index_(index), id_(context.patch().macros[index].id) {
    if (const graph::ParamSpec* spec = specOf("mod.macro", "value")) {
      knob_ = std::make_unique<ParamControl>(context, id_, *spec, skin::theme("mod.macro").arc);
      knob_->setLabel({});
      addAndMakeVisible(*knob_);
    }
    setTooltip("Drag the handle onto a control to drive it with this macro. Right-click to see what it drives.");
  }

  MacroCell::~MacroCell() = default;

  int MacroCell::count() const {
    int total = 0;
    for (const patch::Routing& routing : context_.patch().routings)
      total += routing.source == id_;
    return total;
  }

  // Stacked, so the strip can be narrow: the knob, the handle under it, the name at the foot.
  // The handle: its move icon with the same room, 6 pixels, on every side (not stretched
  // across the cell), centred over the name.
  static constexpr int kHandlePad = 6, kNameRow = 13, kMoveIcon = 12, kHandle = kMoveIcon + 2 * kHandlePad;
  juce::Rectangle<int> MacroCell::handleCell() const {
    return { (getWidth() - kHandle) / 2, getHeight() - 5 - kNameRow - 4 - kHandle, kHandle, kHandle };
  }

  void MacroCell::refresh() {
    if (knob_)
      knob_->refresh();
    repaint();
  }

  void MacroCell::resized() {
    if (knob_)
      knob_->setBounds(3, 3, getWidth() - 6, std::max(10, handleCell().getY() - 4));
  }

  void MacroCell::paint(juce::Graphics& g) {
    int total = count();
    auto cell = handleCell().toFloat();
    g.setColour(total > 0 ? kConnectedCell : kIdleCell);
    g.fillRoundedRectangle(cell, 3.0f);
    juce::Colour ink = total > 0 ? kConnectedInk : kIdleInk;
    g.setColour(ink);

    // Move icon: a cross with arrow heads.
    auto icon = cell.withSizeKeepingCentre(static_cast<float>(kMoveIcon), static_cast<float>(kMoveIcon));
    juce::Path move;
    float cx = icon.getCentreX(), cy = icon.getCentreY(), r = 6.0f, a = 2.0f;
    move.startNewSubPath(cx, cy - r);
    move.lineTo(cx, cy + r);
    move.startNewSubPath(cx - r, cy);
    move.lineTo(cx + r, cy);
    // Arrow heads: up, down, left, right.
    move.startNewSubPath(cx - a, cy - r + a);
    move.lineTo(cx, cy - r);
    move.lineTo(cx + a, cy - r + a);
    move.startNewSubPath(cx - a, cy + r - a);
    move.lineTo(cx, cy + r);
    move.lineTo(cx + a, cy + r - a);
    move.startNewSubPath(cx - r + a, cy - a);
    move.lineTo(cx - r, cy);
    move.lineTo(cx - r + a, cy + a);
    move.startNewSubPath(cx + r - a, cy - a);
    move.lineTo(cx + r, cy);
    move.lineTo(cx + r - a, cy + a);
    g.strokePath(move, juce::PathStrokeType(1.2f));

    // The name, short ("M1" for "Macro 1"), and beside it how many controls the macro drives:
    // a small ring with the number in it, or (where the ring will not fit) the number in
    // brackets in its colour, "M1 (3)".
    juce::String name = context_.patch().macros[index_].name;
    juce::String shown = name.trim().equalsIgnoreCase("Macro " + juce::String(index_ + 1)) ? "M" + juce::String(index_ + 1) : name;
    juce::Font font = fonts::label(11.0f);
    auto row = juce::Rectangle<float>(3.0f, static_cast<float>(getHeight() - 5 - kNameRow), getWidth() - 6.0f, static_cast<float>(kNameRow));
    float name_width = juce::GlyphArrangement::getStringWidth(font, shown);
    constexpr float kRing = 12.0f, kGap = 4.0f; // the ring about as tall as the name
    bool ring = name_width + kGap + kRing <= row.getWidth();
    juce::String bracket = !ring && total > 0 ? " (" + juce::String(total) + ")" : juce::String();
    float bracket_width = juce::GlyphArrangement::getStringWidth(font, bracket);
    float whole = name_width + (ring ? kGap + kRing : bracket_width);
    float x = row.getX() + std::max(0.0f, (row.getWidth() - whole) / 2.0f);
    float room = row.getRight() - x - (ring ? kGap + kRing : bracket_width);
    g.setFont(font);
    g.setColour(skin::kBodyText);
    g.drawFittedText(shown, juce::Rectangle<float>(x, row.getY(), std::max(8.0f, std::min(name_width + 1.0f, room)), row.getHeight()).toNearestInt(),
                     juce::Justification::centredLeft, 1, 0.7f);
    float after = x + std::min(name_width, room);
    if (ring) {
      auto circle = juce::Rectangle<float>(kRing, kRing).withCentre({ after + kGap + kRing / 2.0f, row.getCentreY() });
      juce::Path arc;
      arc.addCentredArc(circle.getCentreX(), circle.getCentreY(), kRing / 2.0f - 1.0f, kRing / 2.0f - 1.0f, 0.0f, -2.356f, 2.356f, true);
      g.setColour(ink);
      g.strokePath(arc, juce::PathStrokeType(1.2f));
      if (total > 0) {
        g.setFont(fonts::label(8.0f));
        g.drawText(juce::String(total), circle.translated(0.0f, 0.5f), juce::Justification::centred);
      }
    }
    else if (total > 0) {
      g.setColour(kConnectedInk);
      g.drawText(bracket, juce::Rectangle<float>(after, row.getY(), bracket_width + 2.0f, row.getHeight()), juce::Justification::centredLeft);
    }
  }

  void MacroCell::paintOverChildren(juce::Graphics& g) {
    if (framed)
      drawSectionBox(g, getLocalBounds().toFloat());
  }

  void MacroCell::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu())
      showMenu();
  }

  void MacroCell::mouseDrag(const juce::MouseEvent& event) {
    if (!handleCell().contains(event.getMouseDownPosition()))
      return;
    startModulationDrag(*this, id_);
  }

  void MacroCell::mouseDoubleClick(const juce::MouseEvent& event) {
    if (event.position.y > getHeight() - 5 - kNameRow - 2)
      rename();
  }

  void MacroCell::rename() {
    auto* window = new juce::AlertWindow("Rename Macro", "", juce::MessageBoxIconType::NoIcon, this);
    window->setLookAndFeel(&getLookAndFeel()); // ours, not the default a window would take
    window->addTextEditor("name", context_.patch().macros[index_].name);
    window->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MacroCell> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int ok) {
                              juce::String name = window->getTextEditorContents("name").trim();
                              if (safe != nullptr && ok == 1 && name.isNotEmpty())
                                safe->context_.check(
                                    safe->context_.editor().setMacroName(safe->index_, name.toStdString()));
                            }),
                            true);
  }

  std::vector<std::pair<juce::String, std::function<void()>>> sourceMenuItems(UiContext& context, const std::string& source) {
    std::vector<std::pair<juce::String, std::function<void()>>> items;
    auto all = [&context, source] {
      std::vector<std::string> ids;
      for (const patch::Routing& routing : context.patch().routings)
        if (routing.source == source)
          ids.push_back(routing.id);
      return ids;
    };
    if (all().empty())
      return items;
    items.emplace_back("Bypass All Destinations", [&context, all] {
      context.editor().beginGesture();
      for (const std::string& id : all()) {
        if (const patch::Routing* current = context.patch().findRouting(id)) {
          patch::Routing changed = *current;
          changed.bypass = true;
          context.editor().setRouting(changed);
        }
      }
      context.editor().endGesture();
    });
    items.emplace_back("Remove All Destinations", [&context, all] {
      context.editor().beginGesture();
      for (const std::string& id : all())
        context.check(context.editor().removeRouting(id));
      context.editor().endGesture();
    });
    return items;
  }

  void MacroCell::showMenu() {
    // What the macro modulates, each with its amount, then the macro's own items.
    auto items = sourceMenuItems(context_, id_);
    UiContext& context = context_;
    juce::Component::SafePointer<MacroCell> safe(this);
    items.emplace_back("Rename...", [safe] {
      if (safe != nullptr)
        safe->rename();
    });
    std::string target = id_ + ".value";
    items.emplace_back("MIDI Learn", [&context, target] {
      context.host().startMidiLearn(target);
      if (context.report)
        context.report("MIDI learn: move a controller for the macro");
    });
    showRoutingMenu(context_, *this, id_, true, std::move(items));
  }

  // ---------------------------------------------------------------- voice bar

  class VoiceBar::Content : public juce::Component {
    public:
      explicit Content(UiContext& context) : context_(context) {
        voices_.setSliderStyle(juce::Slider::LinearBarVertical);
        voices_.setSliderSnapsToMousePosition(false); // a click alone changes nothing
        voices_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        voices_.getProperties().set("style", "value");
        voices_.setRange(1, kMaxActivePolyphony, 1);
        voices_.onValueChange = [this] {
          patch::VoiceSettings voice = context_.patch().voice;
          int value = static_cast<int>(voices_.getValue());
          if (voice.polyphony == value)
            return;
          voice.polyphony = value;
          context_.check(context_.editor().setVoice(voice));
        };
        add(voices_, 22, "Voices");

        // How much velocity sets loudness, -100% to 100%.
        velocity_.setSliderStyle(juce::Slider::LinearBarVertical);
        velocity_.setSliderSnapsToMousePosition(false);
        velocity_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        velocity_.getProperties().set("style", "value");
        velocity_.setRange(-100.0, 100.0, 1.0);
        velocity_.setDoubleClickReturnValue(true, 0.0);
        velocity_.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value)) + "%"; };
        velocity_.setTooltip("How much a note's velocity sets its loudness");
        velocity_.onValueChange = [this] {
          patch::VoiceSettings voice = context_.patch().voice;
          float value = static_cast<float>(velocity_.getValue() / 100.0);
          if (std::abs(voice.velocity_track - value) < 0.0005f)
            return;
          voice.velocity_track = value;
          context_.check(context_.editor().setVoice(voice));
        };
        add(velocity_, 22, "Vel Trk");

        addParam("pitch_bend_range", ParamControl::Style::kValue, 22, "Bend");
        addParam("portamento_time", ParamControl::Style::kKnob, 64, "", "Glide");
        addParam("portamento_slope", ParamControl::Style::kKnob, 64, "", "Slope");
        addParam("portamento_force", ParamControl::Style::kTextToggle, 16, "", "Always Glide");
        addParam("portamento_scale", ParamControl::Style::kTextToggle, 16, "", "Octave Scale");

        legato_.onClick = [this] {
          patch::VoiceSettings voice = context_.patch().voice;
          voice.legato = legato_.getToggleState();
          context_.check(context_.editor().setVoice(voice));
        };
        add(legato_, 16, "");
        mpe_.setTooltip("MIDI Polyphonic Expression: channel 1 is the master, 2-16 carry one note each");
        mpe_.onClick = [this] {
          patch::VoiceSettings voice = context_.patch().voice;
          voice.mpe = mpe_.getToggleState();
          context_.check(context_.editor().setVoice(voice));
        };
        add(mpe_, 16, "");

        addParam("voice_transpose", ParamControl::Style::kValue, 22, "Transpose");
        addParam("voice_tune", ParamControl::Style::kValue, 22, "Tune");

        tuning_.setTooltip("Microtuning: load a Scala (.scl), keyboard map (.kbm) or .tun file");
        tuning_.onClick = [this] { showTuningMenu(); };
        add(tuning_, 20, "Tuning");
        quality_.setTooltip("Oversampling");
        quality_.onClick = [this] {
          juce::PopupMenu menu;
          int current = context_.patch().voice.oversampling;
          for (int oversample : { 1, 2, 4, 8 })
            menu.addItem(juce::String(oversample) + "x", true, oversample == current,
                         [this, oversample] { context_.setOversampling(oversample); });
          menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&quality_));
        };
        add(quality_, 20, "Quality");
        refresh();
      }

      int layout(int width) {
        int y = 30; // below the heading
        for (Row& row : rows_) {
          row.component->setBounds(2, y, width - 4, row.height);
          y += row.height;
          row.caption_y = y + 3;
          if (row.caption.isNotEmpty())
            y += 17;
          y += row.tight ? 4 : 14;
        }
        return y + 4;
      }

      void paint(juce::Graphics& g) override {
        // Lifted a little on a dark panel; on a light one that would wash it out.
        g.setColour(activeTheme().dark ? colours::kDimText.brighter(0.2f) : juce::Colour(colours::kDimText));
        g.setFont(fonts::label(11.0f));
        g.drawText("VOICE", 0, 7, getWidth(), 14, juce::Justification::centred);
        g.setColour(skin::kBodyText);
        g.setFont(fonts::label(11.5f));
        for (const Row& row : rows_) {
          if (row.caption.isNotEmpty())
            g.drawFittedText(row.caption.toUpperCase(), 0, row.caption_y, getWidth(), 14, juce::Justification::centred, 1,
                             0.7f);
        }
      }

      void refresh() {
        const patch::Patch& patch = context_.patch();
        voices_.setValue(patch.voice.polyphony, juce::dontSendNotification);
        velocity_.setValue(std::round(patch.voice.velocity_track * 100.0f), juce::dontSendNotification);
        legato_.setToggleState(patch.voice.legato, juce::dontSendNotification);
        mpe_.setToggleState(patch.voice.mpe, juce::dontSendNotification);
        juce::String name = tuningName();
        tuning_.text = name.isEmpty() ? juce::String("12-TET") : name;
        quality_.text = juce::String(patch.voice.oversampling) + "x";
        for (auto& control : params_)
          control->refresh();
        repaint();
      }

    private:
      struct Row {
          juce::Component* component;
          int height;
          juce::String caption;
          bool tight = false;
          int caption_y = 0;
      };

      void add(juce::Component& component, int height, const juce::String& caption) {
        addAndMakeVisible(component);
        rows_.push_back({ &component, height, caption, height <= 16 });
      }

      void addParam(const char* name, ParamControl::Style style, int height, const juce::String& caption,
                    const juce::String& label = {}) {
        const graph::ParamSpec* spec = specOf("voice.pitch", name);
        if (!spec)
          return;
        // A toggle lights in the same orange as Legato and MPE; the grey of the knob arcs is
        // too close to the dim "off" text to tell the two states apart.
        juce::Colour colour =
            style == ParamControl::Style::kTextToggle ? themed(0xffbe7c14) : themed(0x99bbbbbb);
        auto control = std::make_unique<ParamControl>(context_, patch::kVoiceId, *spec, colour);
        control->setStyle(style);
        if (style == ParamControl::Style::kValue)
          control->setFormatter([](float value) { return juce::String(juce::roundToInt(value)); });
        if (label.isNotEmpty())
          control->setLabel(label);
        add(*control, height, caption);
        params_.push_back(std::move(control));
      }

      juce::String tuningName() const {
        const json& tuning = context_.patch().voice.tuning;
        if (tuning.is_null())
          return {};
        Tuning table;
        try {
          table.jsonToState(tuning);
        } catch (const std::exception&) {
          return {};
        }
        return table.isDefault() ? juce::String() : juce::String(table.getName());
      }

      void setTuning(json state) {
        patch::VoiceSettings voice = context_.patch().voice;
        voice.tuning = std::move(state);
        context_.check(context_.editor().setVoice(voice));
      }

      void showTuningMenu() {
        juce::PopupMenu menu;
        juce::String name = tuningName();
        menu.addSectionHeader(name.isEmpty() ? juce::String("12-TET (default)") : name);
        menu.addItem("Load Tuning File...", [this] {
          chooser_ = std::make_unique<juce::FileChooser>("Load a tuning file", juce::File(), Tuning::allFileExtensions());
          chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                [this](const juce::FileChooser& chooser) {
                                  juce::File file = chooser.getResult();
                                  if (file == juce::File())
                                    return;
                                  // A keyboard map applies to the current scale.
                                  Tuning tuning;
                                  const json& current = context_.patch().voice.tuning;
                                  if (file.hasFileExtension("kbm") && !current.is_null())
                                    tuning.jsonToState(current);
                                  tuning.loadFile(file);
                                  if (tuning.isDefault()) {
                                    if (context_.report)
                                      context_.report("Not a tuning file: " + file.getFileName().toStdString());
                                  } else
                                    setTuning(tuning.stateToJson());
                                });
        });
        menu.addItem("Default (12-TET)", !name.isEmpty(), false, [this] { setTuning(json()); });
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tuning_));
      }

      UiContext& context_;
      std::vector<Row> rows_;
      KnobSlider voices_;
      KnobSlider velocity_;
      TextToggle legato_{ "Legato" };
      TextToggle mpe_{ "MPE" };
      TextValue tuning_;
      TextValue quality_;
      std::vector<std::unique_ptr<ParamControl>> params_;
      std::unique_ptr<juce::FileChooser> chooser_;
  };

  VoiceBar::VoiceBar(UiContext& context) : context_(context) {
    content_ = std::make_unique<Content>(context);
    view_.setViewedComponent(content_.get(), false);
    view_.setScrollBarsShown(true, false);
    view_.setScrollBarThickness(4);
    addAndMakeVisible(view_);
    toggle_.setTooltip("Collapse or expand the voice settings");
    toggle_.onClick = [this] {
      collapsed_ = !collapsed_;
      if (onCollapseChanged)
        onCollapseChanged();
    };
    addAndMakeVisible(toggle_);
  }

  VoiceBar::~VoiceBar() = default;

  void VoiceBar::refresh() {
    content_->refresh();
  }

  void VoiceBar::resized() {
    view_.setVisible(!collapsed_);
    if (collapsed_) {
      toggle_.setBounds(getLocalBounds().removeFromTop(26).withSizeKeepingCentre(12, 12));
      return;
    }
    auto bounds = getLocalBounds().reduced(3);
    view_.setBounds(bounds);
    int width = view_.getMaximumVisibleWidth() - 5;
    content_->setSize(width, content_->layout(width));
    toggle_.setBounds(getWidth() - 22, 9, 11, 11);
  }

  // The modulator section's right end, as its strip is its left: a lighter end against the
  // section's own frame (top, right and bottom), with one line down its left edge.
  void VoiceBar::paint(juce::Graphics& g) {
    // Square: the section is flush with the window's right edge.
    auto end = getLocalBounds().toFloat();
    g.setColour(themed(0x0ebbbbbb));
    g.fillRect(end);
    g.setColour(kLine);
    g.fillRect(end.getX(), end.getY(), 1.0f, end.getHeight());
    if (header_line_ >= 0) {
      g.setColour(themed(0xff1c1d20)); // the header's line, as the editor draws it
      g.fillRect(end.getX(), static_cast<float>(header_line_), end.getWidth(), 1.0f);
    }
  }

  void VoiceBar::paintOverChildren(juce::Graphics&) { }

  // ---------------------------------------------------------------- collapsed panel

  // The expanded panel's side strip on its own: the on/off dot, a modulator's drag handle,
  // the name up the strip in the module's colour, and the button to remove it. It opens with a
  // double-click (or its menu): no button for that.
  CollapsedPanel::CollapsedPanel(UiContext& context, const patch::Module& module) :
      context_(context), id_(module.id), type_(module.type), modulates_(module.type.rfind("mod.", 0) == 0) {
    remove_.setTooltip("Remove");
    remove_.onClick = [this] {
      // Removing rebuilds the editor, this strip included: after the click has returned.
      juce::Component::SafePointer<CollapsedPanel> safe(this);
      juce::MessageManager::callAsync([safe] {
        if (safe)
          safe->context_.check(safe->context_.editor().removeModule(safe->id_));
      });
    };
    addAndMakeVisible(remove_);
    // A sequencer lane keeps the colour it has on its page; a modulator's dot takes its line
    // colour, an insert's its power colour (as on their open panels).
    power_.colour = module.type == "mod.steps" ? sequencerLaneColour(context.patch(), module.id)
                    : modulates_              ? skin::theme(module.type).line
                                              : skin::theme(module.type).power;
    power_.setToggleState(module.enabled, juce::dontSendNotification);
    power_.setTooltip(modulates_ ? "On / off: while off it modulates nothing" : "On / off: while off the sound passes through");
    power_.onClick = [this] { context_.check(context_.editor().setEnabled(id_, power_.getToggleState())); };
    addAndMakeVisible(power_);
    setTooltip(modulates_ ? "Drag onto a control to modulate it" : "Double-click to expand; drag to move");
    if (!module.enabled)
      setComponentEffect(greyEffect()); // switched off: no colour
  }

  int CollapsedPanel::preferredWidth(int height) const {
    return modulates_ ? juce::roundToInt(ModulatorStrip(height).width()) : kWidth;
  }

  void CollapsedPanel::resized() {
    if (modulates_) {
      // Where the open panel's strip has them.
      ModulatorStrip strip(getHeight());
      power_.setBounds(strip.power().toNearestInt());
      remove_.setBounds(ModulatorStrip::remove(static_cast<float>(getWidth()), getHeight()));
      return;
    }
    power_.setBounds(getWidth() / 2 - 7, 10, 14, 14);
    remove_.setBounds(getWidth() / 2 - 9, getHeight() - 26, 18, 18);
  }

  void CollapsedPanel::paint(juce::Graphics& g) {
    const patch::Module* module = context_.patch().findModule(id_);
    bool enabled = !module || module->enabled;
    if (modulates_) {
      bool connected = false;
      for (const patch::Routing& routing : context_.patch().routings)
        connected = connected || routing.source == id_;
      drawModulationPie(g, ModulatorStrip(getHeight()).handle().withSizeKeepingCentre(16.0f, 16.0f), connected);
    }

    juce::String name = shortModuleName(module ? juce::String(module->name) : juce::String()).toUpperCase();
    // A modulator's name sits where its open panel's does.
    auto text = modulates_ ? getLocalBounds()
                                 .toFloat()
                                 .withTrimmedTop(ModulatorStrip(getHeight()).titleTop())
                                 .withTrimmedBottom(ModulatorStrip::kTitleFoot + ModulatorStrip::kRemoveFoot)
                           : getLocalBounds().toFloat().withTrimmedTop(34.0f).withTrimmedBottom(58.0f);
    float size = juce::jlimit(9.0f, 22.0f, getWidth() * 0.5f);
    juce::Font font = fonts::light(size);
    float width = juce::GlyphArrangement::getStringWidth(font, name);
    if (width > text.getHeight() && width > 0.0f)
      font = fonts::light(std::max(8.0f, size * text.getHeight() / width));
    juce::Colour line = type_ == "mod.steps" ? sequencerLaneColour(context_.patch(), id_) : skin::theme(type_).line.withAlpha(1.0f);
    skin::drawVerticalText(g, name, text, font, enabled ? line : juce::Colour(colours::kDisabled));
    if (framed)
      drawSectionBox(g, getLocalBounds().toFloat());
  }

  void CollapsedPanel::paintOverChildren(juce::Graphics& g) {
    if (!drop_hover_)
      return;
    g.setColour(colours::kAccent);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 4.0f, 2.0f);
  }

  void CollapsedPanel::mouseDown(const juce::MouseEvent& event) {
    if (!event.mods.isPopupMenu())
      return;
    const patch::Module* module = context_.patch().findModule(id_);
    bool enabled = !module || module->enabled;
    juce::Component::SafePointer<CollapsedPanel> safe(this);
    if (!modulates_) {
      juce::PopupMenu menu;
      menu.addItem(1, "Expand");
      menu.addItem(2, enabled ? "Disable" : "Enable");
      menu.addSeparator();
      menu.addItem(3, "Remove");
      menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, enabled](int result) {
        if (!safe)
          return;
        if (result == 1 && safe->onExpand)
          safe->onExpand();
        else if (result == 2)
          safe->context_.check(safe->context_.editor().setEnabled(safe->id_, !enabled));
        else if (result == 3)
          safe->context_.check(safe->context_.editor().removeModule(safe->id_));
      });
      return;
    }
    // What it modulates, each with its amount, then the strip's own items.
    auto items = sourceMenuItems(context_, id_);
    items.emplace_back("Expand", [safe] {
      if (safe && safe->onExpand)
        safe->onExpand();
    });
    items.emplace_back(enabled ? "Disable" : "Enable", [safe, enabled] {
      if (safe)
        safe->context_.check(safe->context_.editor().setEnabled(safe->id_, !enabled));
    });
    showRoutingMenu(context_, *this, id_, true, std::move(items));
  }

  void CollapsedPanel::mouseDoubleClick(const juce::MouseEvent& event) {
    if (!event.mods.isPopupMenu() && onExpand)
      onExpand();
  }

  void CollapsedPanel::mouseDrag(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu())
      return; // a right-click opens the menu; it does not start a drag
    if (modulates_) {
      startModulationDrag(*this, id_);
      return;
    }
    if (event.getDistanceFromDragStart() < 8)
      return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
      if (!container->isDragAndDropActive())
        container->startDragging("module:" + juce::String(id_), this);
  }

  namespace {
    // The chain holding insert `id`, and its place there.
    bool locateInsert(const patch::Patch& patch, const std::string& id, std::string& chain_id, int& index) {
      for (const patch::Chain& chain : patch.chains)
        for (size_t i = 0; i < chain.inserts.size(); ++i)
          if (chain.inserts[i].id == id) {
            chain_id = chain.id;
            index = static_cast<int>(i);
            return true;
          }
      return false;
    }
  } // namespace

  bool CollapsedPanel::isInterestedInDragSource(const SourceDetails& details) {
    juce::String description = details.description.toString();
    if (modulates_ || !description.startsWith("module:"))
      return false;
    std::string chain_id;
    int index = 0;
    return description.fromFirstOccurrenceOf("module:", false, false).toStdString() != id_ &&
        locateInsert(context_.patch(), id_, chain_id, index);
  }

  void CollapsedPanel::itemDragEnter(const SourceDetails&) {
    drop_hover_ = true;
    repaint();
  }

  void CollapsedPanel::itemDragExit(const SourceDetails&) {
    drop_hover_ = false;
    repaint();
  }

  void CollapsedPanel::itemDropped(const SourceDetails& details) {
    drop_hover_ = false;
    repaint();
    std::string moving = details.description.toString().fromFirstOccurrenceOf("module:", false, false).toStdString();
    std::string chain_id;
    int index = 0;
    if (!locateInsert(context_.patch(), id_, chain_id, index))
      return;
    // Take its place: from earlier in the same row, that is the place after it (the index is
    // counted before the moving one is taken out).
    std::string from_chain;
    int from = 0;
    if (locateInsert(context_.patch(), moving, from_chain, from) && from_chain == chain_id && from < index)
      index++;
    context_.check(context_.editor().moveModule(moving, chain_id, index));
  }

  // ---------------------------------------------------------------- strip tools

  StripTools::StripTools(const juce::String& what) : what_(what) {
    add_.setTooltip("Add " + what.dropLastCharacters(1) + " (right-click: expand, collapse or remove all)");
    add_.onClick = [this] {
      if (!add_.right_clicked && onAdd)
        onAdd(&add_);
    };
    add_.onContext = [this] { showMenu(); };
    addAndMakeVisible(add_);
  }

  void StripTools::setState(bool any_collapsed, bool any_open, bool any) {
    any_collapsed_ = any_collapsed;
    any_open_ = any_open;
    any_ = any;
  }

  void StripTools::resized() {
    add_.setBounds(getLocalBounds().withSizeKeepingCentre(16, 16));
  }

  void StripTools::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu())
      showMenu();
  }

  void StripTools::showMenu() {
    juce::String all = what_.substring(0, 1).toUpperCase() + what_.substring(1); // "Inserts"
    juce::PopupMenu menu;
    menu.addItem(1, "Expand All " + all, any_collapsed_);
    menu.addItem(2, "Collapse All " + all, any_open_);
    menu.addSeparator();
    menu.addItem(3, "Remove All " + all, any_);
    juce::Component::SafePointer<StripTools> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe](int result) {
      if (!safe)
        return;
      // Each rebuilds the editor, this bar included: the callbacks are copied out first.
      if (result == 1 && safe->onExpandAll)
        std::function<void()>(safe->onExpandAll)();
      else if (result == 2 && safe->onCollapseAll)
        std::function<void()>(safe->onCollapseAll)();
      else if (result == 3 && safe->onRemoveAll)
        std::function<void()>(safe->onRemoveAll)();
    });
  }
} // namespace modulith::ui2
