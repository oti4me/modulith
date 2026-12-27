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

#include "vital_import.h"
#include "module_panel.h"

#include "line_generator.h"
#include "multisample.h"
#include "node_library.h"
#include "sample_source.h"
#include "shape_browser.h"
#include "synth_constants.h"
#include "wavetable.h"
#include "wavetable_creator.h"

namespace modulith::ui2 {
  namespace {
    constexpr int kHeaderHeight = 26;
    constexpr int kExtraHeight = 64;
    constexpr int kFmRowHeight = 26;
    constexpr int kPadding = 6;

    json shapeState(int shape) {
      LineGenerator line;
      switch (shape) {
        case 0: line.initSin(); break;
        case 1: line.initTriangle(); break;
        case 2: line.initSawUp(); break;
        case 3: line.initSawDown(); break;
        default: line.initSquare(); break;
      }
      return line.stateToJson();
    }

    const char* const kShapeNames[] = { "Sine", "Triangle", "Saw Up", "Saw Down", "Square" };

    juce::String moduleDrag(const std::string& id) {
      return "module:" + juce::String(id);
    }

    // The container (chain, lane or "master") holding a movable module, and its index.
    bool locate(const patch::Patch& patch, const std::string& id, std::string& container, int& index) {
      auto search = [&](const std::vector<patch::Module>& list, const std::string& owner) {
        for (size_t i = 0; i < list.size(); ++i) {
          if (list[i].id == id) {
            container = owner;
            index = static_cast<int>(i);
            return true;
          }
        }
        return false;
      };
      for (const patch::Chain& chain : patch.chains) {
        if (search(chain.sources, chain.id) || search(chain.inserts, chain.id))
          return true;
      }
      for (const patch::Lane& lane : patch.lanes) {
        if (search(lane.effects, lane.id))
          return true;
      }
      return search(patch.master.effects, patch::kMasterId);
    }
  } // namespace

  // One generator driving this one: who, what of this one it drives (phase, pitch or level),
  // and by how much. Sits under the source's face.
  class ModulePanel::DriveRow : public juce::Component, public juce::SettableTooltipClient {
    public:
      static constexpr int kHeight = 24;

      DriveRow(UiContext& context, std::string module_id, int index, juce::Colour colour, unsigned targets) :
          context_(context), module_id_(std::move(module_id)), index_(index), colour_(colour), targets_(targets) {
        setTooltip("Another generator driving this one. Drag the amount; click the name to choose who.");
      }

      void resized() override {
        auto area = getLocalBounds().reduced(0, 3);
        area.removeFromLeft(10);
        icon_ = area.removeFromLeft(18);
        area.removeFromLeft(6);
        caption_ = area.removeFromLeft(86);
        previous_ = area.removeFromLeft(16);
        name_ = area.removeFromLeft(112);
        next_ = area.removeFromLeft(16);
        area.removeFromLeft(14);
        drives_ = area.removeFromLeft(46);
        for (auto& target : target_)
          target = area.removeFromLeft(48).reduced(1, 0);
        area.removeFromLeft(14);
        amount_caption_ = area.removeFromLeft(54);
        amount_ = area.removeFromLeft(48);
        remove_ = getLocalBounds().removeFromRight(30).reduced(7, 5);
      }

      void paint(juce::Graphics& g) override {
        const patch::Drive* drive = current();
        if (!drive)
          return;
        g.setColour(colours::kOutline.withAlpha(0.6f));
        g.fillRect(0, 0, getWidth(), 1);
        // A small "into" mark: a line turning down into this source.
        g.setColour(colour_);
        juce::Path mark;
        auto icon = icon_.toFloat().reduced(3.0f, 4.0f);
        mark.startNewSubPath(icon.getX(), icon.getY());
        mark.lineTo(icon.getX(), icon.getCentreY());
        mark.lineTo(icon.getRight(), icon.getCentreY());
        g.strokePath(mark, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillEllipse(icon.getRight() - 2.0f, icon.getCentreY() - 2.5f, 5.0f, 5.0f);

        g.setFont(fonts::label(10.5f));
        g.setColour(colours::kDimText);
        g.drawText("MODULATED BY", caption_, juce::Justification::centredLeft);
        g.drawText("DRIVES", drives_, juce::Justification::centredLeft);
        g.drawText("AMOUNT", amount_caption_, juce::Justification::centredLeft);

        g.setColour(colours::kInset);
        g.fillRoundedRectangle(previous_.getUnion(next_).toFloat(), 3.0f);
        const patch::Module* source = context_.patch().findModule(drive->source);
        g.setColour(source && source->enabled ? colours::kBrightText : colours::kDimText);
        g.setFont(fonts::label(11.5f));
        g.drawText(source ? juce::String(source->name) : juce::String("?"), name_, juce::Justification::centred);
        g.setColour(colours::kText);
        arrow(g, previous_, true);
        arrow(g, next_, false);

        static const char* const kNames[] = { "Phase", "Pitch", "Level" };
        for (int t = 0; t < 3; ++t) {
          bool possible = (targets_ & (1u << t)) != 0;
          bool chosen = drive->target == t;
          auto box = target_[t].toFloat();
          g.setColour(chosen ? colour_.withAlpha(0.9f) : colours::kInset);
          g.fillRoundedRectangle(box, 3.0f);
          g.setColour(chosen ? colours::kOutline : possible ? colours::kText : colours::kDisabled);
          g.drawText(kNames[t], target_[t], juce::Justification::centred);
        }

        g.setColour(colours::kInset);
        g.fillRoundedRectangle(amount_.toFloat(), 3.0f);
        g.setColour(colours::kBrightText);
        g.drawText(juce::String(juce::roundToInt(drive->amount * 100.0f)) + "%", amount_, juce::Justification::centred);

        g.setColour(colours::kDimText);
        auto cross = remove_.toFloat().reduced(3.0f);
        g.drawLine(cross.getX(), cross.getY(), cross.getRight(), cross.getBottom(), 1.3f);
        g.drawLine(cross.getX(), cross.getBottom(), cross.getRight(), cross.getY(), 1.3f);
      }

      void mouseDown(const juce::MouseEvent& event) override {
        const patch::Drive* drive = current();
        if (!drive)
          return;
        auto at = event.getPosition();
        dragging_ = false;
        if (amount_.contains(at)) {
          dragging_ = true;
          start_amount_ = drive->amount;
          context_.editor().beginGesture();
          return;
        }
        if (remove_.expanded(4).contains(at))
          return change([](std::vector<patch::Drive>& drives, size_t index) { drives.erase(drives.begin() + index); });
        if (previous_.contains(at) || next_.contains(at))
          return step(previous_.contains(at) ? -1 : 1);
        if (name_.contains(at))
          return chooseSource();
        for (int t = 0; t < 3; ++t) {
          if (target_[t].contains(at) && (targets_ & (1u << t)) && drive->target != t)
            return change([t](std::vector<patch::Drive>& drives, size_t index) { drives[index].target = t; });
        }
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        if (!dragging_)
          return;
        float amount = juce::jlimit(0.0f, 1.0f, start_amount_ - event.getDistanceFromDragStartY() / 150.0f);
        setAmount(amount);
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (dragging_)
          context_.editor().endGesture();
        dragging_ = false;
      }

      void mouseDoubleClick(const juce::MouseEvent& event) override {
        if (amount_.contains(event.getPosition()))
          setAmount(0.5f);
      }

    private:
      const patch::Drive* current() const {
        const patch::Module* module = context_.patch().findModule(module_id_);
        return module && index_ < static_cast<int>(module->drives.size()) ? &module->drives[static_cast<size_t>(index_)]
                                                                           : nullptr;
      }

      static void arrow(juce::Graphics& g, juce::Rectangle<int> box, bool left) {
        auto area = box.toFloat().withSizeKeepingCentre(5.0f, 8.0f);
        juce::Path path;
        path.startNewSubPath(left ? area.getRight() : area.getX(), area.getY());
        path.lineTo(left ? area.getX() : area.getRight(), area.getCentreY());
        path.lineTo(left ? area.getRight() : area.getX(), area.getBottom());
        g.strokePath(path, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      }

      // Every other generator, in patch order.
      std::vector<std::string> choices() const {
        std::vector<std::string> ids;
        for (const patch::Chain& chain : context_.patch().chains)
          for (const patch::Module& source : chain.sources)
            if (source.id != module_id_)
              ids.push_back(source.id);
        return ids;
      }

      void setAmount(float amount) {
        const patch::Module* module = context_.patch().findModule(module_id_);
        if (!module || index_ >= static_cast<int>(module->drives.size()))
          return;
        std::vector<patch::Drive> drives = module->drives;
        drives[static_cast<size_t>(index_)].amount = amount;
        context_.check(context_.editor().setDrives(module_id_, drives));
        repaint();
      }

      // A change to the wiring rebuilds the panels (this row with them): run it after the
      // mouse event has finished with this component.
      void change(std::function<void(std::vector<patch::Drive>&, size_t)> edit) {
        UiContext* context = &context_;
        std::string id = module_id_;
        size_t index = static_cast<size_t>(index_);
        juce::MessageManager::callAsync([context, id, index, edit] {
          const patch::Module* module = context->patch().findModule(id);
          if (!module || index >= module->drives.size())
            return;
          std::vector<patch::Drive> drives = module->drives;
          edit(drives, index);
          context->check(context->editor().setDrives(id, drives));
        });
      }

      void step(int direction) {
        const patch::Drive* drive = current();
        std::vector<std::string> ids = choices();
        if (!drive || ids.empty())
          return;
        auto found = std::find(ids.begin(), ids.end(), drive->source);
        int at = found == ids.end() ? 0 : static_cast<int>(found - ids.begin());
        int count = static_cast<int>(ids.size());
        std::string next = ids[static_cast<size_t>(((at + direction) % count + count) % count)];
        change([next](std::vector<patch::Drive>& drives, size_t index) { drives[index].source = next; });
      }

      void chooseSource() {
        const patch::Drive* drive = current();
        if (!drive)
          return;
        std::vector<std::string> ids = choices();
        juce::PopupMenu menu;
        for (size_t i = 0; i < ids.size(); ++i) {
          const patch::Module* source = context_.patch().findModule(ids[i]);
          menu.addItem(static_cast<int>(i) + 1, source ? juce::String(source->name) : juce::String(ids[i]), true,
                       ids[i] == drive->source);
        }
        juce::Component::SafePointer<DriveRow> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                               localAreaToGlobal(name_)),
                           [safe, ids](int result) {
                             if (!safe || result <= 0 || result > static_cast<int>(ids.size()))
                               return;
                             std::string next = ids[static_cast<size_t>(result - 1)];
                             safe->change([next](std::vector<patch::Drive>& drives, size_t index) {
                               drives[index].source = next;
                             });
                           });
      }

      UiContext& context_;
      std::string module_id_;
      int index_;
      juce::Colour colour_;
      unsigned targets_;
      juce::Rectangle<int> icon_, caption_, previous_, name_, next_, drives_, target_[3], amount_caption_, amount_, remove_;
      bool dragging_ = false;
      float start_amount_ = 0.0f;
  };

  // Drag this onto any control to modulate it.
  class ModulePanel::DragHandle : public juce::Component, public juce::SettableTooltipClient {
    public:
      explicit DragHandle(std::string source) : source_(std::move(source)) {
        setTooltip("Drag onto a control to modulate it");
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
      }
      void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();
        drawModulationPie(g, bounds.withSizeKeepingCentre(16.0f, 16.0f), true);
      }
      void mouseDrag(const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu())
          return; // a right-click opens the menu; it does not start a drag
        startModulationDrag(*this, source_);
      }
      // The handle sits on the side bar: a double-click or right-click there acts as on the bar.
      void mouseDown(const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu() && onMenu)
          onMenu();
      }
      void mouseDoubleClick(const juce::MouseEvent& event) override {
        if (!event.mods.isPopupMenu() && onDoubleClick)
          onDoubleClick();
      }
      std::function<void()> onMenu;
      std::function<void()> onDoubleClick;

    private:
      std::string source_;
  };

  // The oscillator's first wavetable frame, or the LFO shape.
  class ModulePanel::Waveform : public juce::Component {
    public:
      Waveform(UiContext& context, std::string module_id) : context_(context), module_id_(std::move(module_id)) { }
      void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();
        g.setColour(colours::kBackground);
        g.fillRoundedRectangle(bounds, 4.0f);
        graph::Node* node = context_.host().builder().node(module_id_);
        if (!node)
          return;
        juce::Path path;
        if (Wavetable* wavetable = graph::nodeWavetable(*node)) {
          // Up to 16 frames stacked in perspective; the one the Frame knob selects in front.
          int num_frames = std::max(1, wavetable->getAllData()->num_frames);
          const patch::Module* module = context_.patch().findModule(module_id_);
          int frame_param = node->findParam("wave_frame");
          float position = module && frame_param >= 0 ? paramValue(*module, node->type().params[frame_param]) /
                  std::max(1.0f, node->type().params[frame_param].max)
                                                      : 0.0f;
          int current = juce::jlimit(0, num_frames - 1, juce::roundToInt(position * (num_frames - 1)));
          int shown = std::min(16, num_frames);
          int size = Wavetable::kWaveformSize;
          float depth = num_frames > 1 ? bounds.getHeight() * 0.35f : 0.0f;
          float width = bounds.getWidth() - depth;
          float amplitude = (bounds.getHeight() - depth) * 0.4f;
          auto trace = [&](int frame_index, float offset) {
            juce::Path frame_path;
            const mono_float* frame = wavetable->getBuffer(frame_index);
            for (int i = 0; i <= size; i += 8) {
              float x = bounds.getX() + offset + width * i / size;
              float y = bounds.getBottom() - offset - amplitude - frame[i % size] * amplitude;
              if (i == 0)
                frame_path.startNewSubPath(x, y);
              else
                frame_path.lineTo(x, y);
            }
            return frame_path;
          };
          for (int k = shown - 1; k >= 0; --k) {
            int frame_index = shown > 1 ? k * (num_frames - 1) / (shown - 1) : 0;
            float offset = shown > 1 ? depth * k / (shown - 1) : 0.0f;
            g.setColour(colours::kAccent.withAlpha(0.18f));
            g.strokePath(trace(frame_index, offset), juce::PathStrokeType(1.0f));
          }
          float current_offset = num_frames > 1 ? depth * current / (num_frames - 1) : 0.0f;
          path = trace(current, current_offset);
        }
        else if (node->type().id == std::string_view("mod.envelope")) {
          // Delay, attack, hold, decay, sustain (fixed width), release; times have a quartic curve.
          const patch::Module* module = context_.patch().findModule(module_id_);
          if (!module)
            return;
          auto value = [&](const char* name) {
            int index = node->findParam(name);
            return index < 0 ? 0.0f : paramValue(*module, node->type().params[index]);
          };
          auto time = [&](const char* name) {
            float v = value(name);
            return v * v * v * v;
          };
          float delay = time("delay");
          float attack = time("attack");
          float hold = time("hold");
          float decay = time("decay");
          float release = time("release");
          float sustain = juce::jlimit(0.0f, 1.0f, value("sustain"));
          float sustain_time = std::max(0.25f, (delay + attack + hold + decay + release) * 0.25f);
          float total = delay + attack + hold + decay + sustain_time + release;
          float scale = bounds.getWidth() / std::max(total, 1e-4f);
          float x = bounds.getX();
          auto y = [&](float level) { return bounds.getBottom() - 3.0f - level * (bounds.getHeight() - 6.0f); };
          path.startNewSubPath(x, y(0.0f));
          x += delay * scale;
          path.lineTo(x, y(0.0f));
          x += attack * scale;
          path.lineTo(x, y(1.0f));
          x += hold * scale;
          path.lineTo(x, y(1.0f));
          x += decay * scale;
          path.lineTo(x, y(sustain));
          x += sustain_time * scale;
          path.lineTo(x, y(sustain));
          x += release * scale;
          path.lineTo(x, y(0.0f));
        }
        else if (::LineGenerator* shape = graph::nodeLfoShape(*node)) {
          for (int i = 0; i <= 128; ++i) {
            float phase = i / 128.0f;
            float value = shape->valueAtPhase(phase);
            float x = bounds.getX() + bounds.getWidth() * phase;
            float y = bounds.getBottom() - value * bounds.getHeight() * 0.9f - bounds.getHeight() * 0.05f;
            if (i == 0)
              path.startNewSubPath(x, y);
            else
              path.lineTo(x, y);
          }
        }
        g.setColour(colours::kAccent);
        g.strokePath(path, juce::PathStrokeType(1.5f));
      }

    private:
      UiContext& context_;
      std::string module_id_;
  };

  // Edits an LFO shape: drag points, double-click to add one, right-click to remove one.
  // Each drag is committed as one undo step.
  class ShapeEditor : public juce::Component {
    public:
      ShapeEditor(const json& state, std::function<void(json)> commit) : commit_(std::move(commit)) {
        if (state.is_null())
          line_.initTriangle();
        else
          line_.jsonToState(state);
        line_.render();
        setSize(420, 220);
      }

      void paint(juce::Graphics& g) override {
        auto area = plotArea();
        g.fillAll(colours::kPanel);
        g.setColour(colours::kBackground);
        g.fillRect(area);
        g.setColour(colours::kOutline);
        for (int i = 1; i < 4; ++i)
          g.drawVerticalLine(juce::roundToInt(area.getX() + area.getWidth() * i / 4.0f), area.getY(), area.getBottom());
        juce::Path path;
        for (int i = 0; i <= 256; ++i) {
          float phase = i / 256.0f;
          float x = area.getX() + phase * area.getWidth();
          float y = area.getBottom() - line_.valueAtPhase(phase) * area.getHeight();
          if (i == 0)
            path.startNewSubPath(x, y);
          else
            path.lineTo(x, y);
        }
        g.setColour(colours::kModulation);
        g.strokePath(path, juce::PathStrokeType(2.0f));
        for (int i = 0; i < line_.getNumPoints(); ++i) {
          auto point = toScreen(line_.getPoint(i));
          g.setColour(i == dragging_ ? colours::kText : colours::kModulation);
          g.fillEllipse(point.x - 5.0f, point.y - 5.0f, 10.0f, 10.0f);
        }
      }

      void mouseDown(const juce::MouseEvent& event) override {
        dragging_ = nearest(event.position);
        if (event.mods.isPopupMenu() && dragging_ > 0 && dragging_ < line_.getNumPoints() - 1) {
          line_.removePoint(dragging_);
          dragging_ = -1;
          changed(true);
        }
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        if (dragging_ < 0)
          return;
        auto area = plotArea();
        float x = juce::jlimit(0.0f, 1.0f, (event.position.x - area.getX()) / area.getWidth());
        float y = juce::jlimit(0.0f, 1.0f, (event.position.y - area.getY()) / area.getHeight());
        int last = line_.getNumPoints() - 1;
        if (dragging_ == 0)
          x = 0.0f;
        else if (dragging_ == last)
          x = 1.0f;
        else
          x = juce::jlimit(line_.getPoint(dragging_ - 1).first, line_.getPoint(dragging_ + 1).first, x);
        line_.setPoint(dragging_, { x, y });
        // The ends share a value so the shape loops.
        if (dragging_ == 0)
          line_.setPoint(last, { 1.0f, y });
        else if (dragging_ == last)
          line_.setPoint(0, { 0.0f, y });
        changed(false);
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (dragging_ >= 0)
          changed(true);
        dragging_ = -1;
        repaint();
      }

      void mouseDoubleClick(const juce::MouseEvent& event) override {
        auto area = plotArea();
        float x = juce::jlimit(0.0f, 1.0f, (event.position.x - area.getX()) / area.getWidth());
        float y = juce::jlimit(0.0f, 1.0f, (event.position.y - area.getY()) / area.getHeight());
        if (line_.getNumPoints() >= LineGenerator::kMaxPoints)
          return;
        int index = 1;
        while (index < line_.getNumPoints() && line_.getPoint(index).first < x)
          index++;
        line_.addPoint(index, { x, y });
        changed(true);
      }

    private:
      juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced(12.0f); }

      juce::Point<float> toScreen(std::pair<float, float> point) const {
        auto area = plotArea();
        return { area.getX() + point.first * area.getWidth(), area.getY() + point.second * area.getHeight() };
      }

      int nearest(juce::Point<float> position) const {
        int best = -1;
        float best_distance = 12.0f;
        for (int i = 0; i < line_.getNumPoints(); ++i) {
          float distance = toScreen(line_.getPoint(i)).getDistanceFrom(position);
          if (distance < best_distance) {
            best_distance = distance;
            best = i;
          }
        }
        return best;
      }

      void changed(bool commit) {
        line_.render();
        repaint();
        if (commit && commit_)
          commit_(line_.stateToJson());
      }

      LineGenerator line_;
      std::function<void(json)> commit_;
      int dragging_ = -1;
  };

  ModulePanel::ModulePanel(UiContext& context, const patch::Module& module, PanelRole role, bool generic) :
      context_(context), module_id_(module.id), type_(module.type), role_(role) {
    name_.setText(module.name, juce::dontSendNotification);
    name_.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    name_.setColour(juce::Label::textColourId, module.enabled ? colours::kText : colours::kDimText);
    name_.setEditable(false, true);
    name_.onTextChange = [this] {
      context_.check(context_.editor().rename(module_id_, name_.getText().toStdString()));
    };
    name_.addMouseListener(this, false);
    addAndMakeVisible(name_);
    meter_.setFont(juce::Font(juce::FontOptions(10.0f)));
    meter_.setColour(juce::Label::textColourId, colours::kDimText);
    meter_.setJustificationType(juce::Justification::centredRight);
    meter_.setTooltip("Share of real time this module uses");
    addAndMakeVisible(meter_);

    bool can_toggle = role == PanelRole::kSource || role == PanelRole::kInsert || role == PanelRole::kEffect ||
        role == PanelRole::kModulator || role == PanelRole::kAmp;
    if (can_toggle) {
      power_.setToggleState(module.enabled, juce::dontSendNotification);
      power_.setTooltip("On / off");
      power_.onClick = [this] { context_.check(context_.editor().setEnabled(module_id_, power_.getToggleState())); };
      addAndMakeVisible(power_);
      menu_.onClick = [this] { showModuleMenu(); };
      addAndMakeVisible(menu_);
    }

    const graph::NodeType* type = graph::findNodeType(module.type);
    if (type && type->num_mod_outputs > 0) {
      handle_ = std::make_unique<DragHandle>(module.id);
      juce::Component::SafePointer<ModulePanel> panel(this);
      handle_->onMenu = [panel] {
        if (!panel)
          return;
        // Modulating something: what it modulates, each with its amount. Else the module's menu.
        bool modulating = false;
        for (const patch::Routing& routing : panel->context_.patch().routings)
          modulating = modulating || routing.source == panel->module_id_;
        if (modulating && panel->handle_)
          showRoutingMenu(panel->context_, *panel->handle_, panel->module_id_, true,
                          sourceMenuItems(panel->context_, panel->module_id_));
        else
          panel->showModuleMenu();
      };
      handle_->onDoubleClick = [panel] {
        if (panel && panel->onCollapse)
          panel->onCollapse();
      };
      addAndMakeVisible(*handle_);
    }

    if (module.type == "mod.envelope") {
      waveform_ = std::make_unique<Waveform>(context, module.id);
      addAndMakeVisible(*waveform_);
    }
    else if (module.type == "gen.wavetable" || module.type.rfind("mod.lfo", 0) == 0) {
      waveform_ = std::make_unique<Waveform>(context, module.id);
      addAndMakeVisible(*waveform_);
      extra_button_.setButtonText(module.type == "gen.wavetable" ? "Wave" : "Shape");
      extra_button_.onClick = [this] {
        if (type_ == "gen.wavetable")
          showWaveMenu();
        else
          showShapeMenu();
      };
      addAndMakeVisible(extra_button_);
    }
    else if (module.type == "gen.sampler") {
      extra_button_.setButtonText("Load Sample...");
      extra_button_.onClick = [this] { loadSample(); };
      addAndMakeVisible(extra_button_);
    }

    if (module.type == "gen.wavetable") {
      fm_choices_.push_back("");
      for (const patch::Chain& chain : context.patch().chains) {
        for (const patch::Module& source : chain.sources) {
          if (source.id != module.id)
            fm_choices_.push_back(source.id);
        }
      }
      for (juce::ComboBox* box : { &fm_a_, &fm_b_ }) {
        box->addItem(box == &fm_a_ ? "FM/RM A: none" : "FM/RM B: none", 1);
        for (size_t i = 1; i < fm_choices_.size(); ++i) {
          const patch::Module* source = context.patch().findModule(fm_choices_[i]);
          box->addItem((box == &fm_a_ ? "A: " : "B: ") + juce::String(source ? source->name : fm_choices_[i]),
                       static_cast<int>(i) + 1);
        }
        const std::string& current = box == &fm_a_ ? module.fm_a : module.fm_b;
        auto found = std::find(fm_choices_.begin(), fm_choices_.end(), current);
        box->setSelectedItemIndex(found == fm_choices_.end() ? 0 : static_cast<int>(found - fm_choices_.begin()),
                                  juce::dontSendNotification);
        box->setTooltip("Generator used by the FM/RM A or B distortion types");
        int slot = box == &fm_a_ ? 0 : 1;
        box->onChange = [this, slot, box] { setFm(slot, *box); };
        addAndMakeVisible(*box);
      }
    }

    if (type) {
      juce::Colour colour = generic ? roleColour() : skin::sectionColour(module.type);
      for (const graph::ParamSpec& spec : type->params) {
        auto control = std::make_unique<ParamControl>(context, module.id, spec, colour);
        addAndMakeVisible(*control);
        controls_.push_back(std::move(control));
      }
    }

    if (!generic) {
      std::vector<ParamControl*> raw;
      for (auto& control : controls_)
        raw.push_back(control.get());
      FaceHost host;
      juce::Component::SafePointer<ModulePanel> safe(this);
      host.showModuleMenu = [safe] { if (safe) safe->showModuleMenu(); };
      host.showWaveMenu = [safe] { if (safe) safe->showWaveMenu(); };
      host.showShapeMenu = [safe] { if (safe) safe->showShapeMenu(); };
      host.stepBasicShape = [safe](int direction) { if (safe) safe->stepBasicShape(direction); };
      host.showShapeBrowser = [safe](juce::Component& anchor) { if (safe) safe->showShapeBrowser(anchor); };
      host.editWavetable = [safe] {
        if (safe && safe->context_.openWavetableEditor)
          safe->context_.openWavetableEditor(safe->module_id_);
      };
      host.loadSample = [safe] { if (safe) safe->loadSample(); };
      host.stepSample = [safe](int direction) { if (safe) safe->stepSample(direction); };
      host.showSampleMenu = [safe] { if (safe) safe->showSampleMenu(); };
      host.sampleSlot = [safe] { return safe ? safe->sample_slot_ : 0; };
      host.setSampleSlot = [safe](int slot) {
        if (safe)
          safe->sample_slot_ = slot;
      };
      host.stepFilterModel = [safe](int direction) { if (safe) safe->stepFilterModel(direction); };
      host.showFilterModels = [safe](juce::Component& anchor, bool styles) {
        if (safe)
          safe->showFilterModels(anchor, styles);
      };
      face_ = Face::create(context, *this, module, raw, host);
    }
    if (face_ && role == PanelRole::kSource) {
      unsigned targets = graph::driveTargets(module.type);
      for (int i = 0; i < static_cast<int>(module.drives.size()); ++i) {
        drive_rows_.push_back(
            std::make_unique<DriveRow>(context, module.id, i, skin::theme(module.type).line, targets));
        addAndMakeVisible(*drive_rows_.back());
      }
    }
    if (face_ && !module.enabled)
      setComponentEffect(greyEffect()); // switched off: no colour
    if (face_) {
      for (juce::Component* part : { static_cast<juce::Component*>(&name_), static_cast<juce::Component*>(&meter_),
                                     static_cast<juce::Component*>(&menu_), static_cast<juce::Component*>(&extra_button_),
                                     static_cast<juce::Component*>(&fm_a_), static_cast<juce::Component*>(&fm_b_) })
        part->setVisible(false);
      if (waveform_)
        waveform_->setVisible(false);
      power_.colour = skin::theme(module.type).power;
      bool dot = face_->chrome() == Face::Chrome::kSourceStrip || face_->chrome() == Face::Chrome::kEffectStrip ||
          face_->chrome() == Face::Chrome::kFilterHeader || face_->chrome() == Face::Chrome::kModulatorStrip;
      if (face_->chrome() == Face::Chrome::kModulatorStrip) {
        // Modulators draw their curve in the section colour; the dot takes it too.
        power_.colour = skin::theme(module.type).line;
        power_.setTooltip("On / off: while off it modulates nothing");
      }
      power_.setVisible(can_toggle && dot);
      if (handle_)
        handle_->setVisible(face_->chrome() == Face::Chrome::kModulatorStrip || role == PanelRole::kMacro);
      // A modulator folds with a double-click on its strip: no button for it.
      bool strip = face_->chrome() == Face::Chrome::kSourceStrip || face_->chrome() == Face::Chrome::kEffectStrip ||
          face_->chrome() == Face::Chrome::kModulatorStrip;
      bool removable = role == PanelRole::kSource || role == PanelRole::kInsert || role == PanelRole::kEffect ||
          role == PanelRole::kModulator;
      if (strip && removable) {
        remove_ = std::make_unique<IconButton>(IconButton::Kind::kRemove);
        remove_->setTooltip("Remove");
        remove_->onClick = [this] {
          // Removing rebuilds the editor, this panel included: after the click has returned.
          juce::Component::SafePointer<ModulePanel> safe(this);
          juce::MessageManager::callAsync([safe] {
            if (safe)
              safe->context_.check(safe->context_.editor().removeModule(safe->module_id_));
          });
        };
        addAndMakeVisible(*remove_);
        face_->setStripFoot(ModulatorStrip::kRemoveFoot);
      }
    }
  }

  ModulePanel::~ModulePanel() = default;

  void ModulePanel::setStripWidth(float pixels) {
    if (!face_ || face_->chrome() != Face::Chrome::kEffectStrip)
      return;
    face_->setStripPixels(pixels);
    resized();
    repaint();
  }


  juce::Colour ModulePanel::roleColour() const {
    switch (role_) {
      case PanelRole::kEffect:
      case PanelRole::kFader: return colours::kEffect;
      case PanelRole::kModulator:
      case PanelRole::kMacro: return colours::kModulation;
      default: return colours::kAccent;
    }
  }

  int ModulePanel::columnsFor(int width) const {
    return std::max(1, (width - 2 * kPadding) / ParamControl::kWidth);
  }

  int ModulePanel::preferredWidth(int height) const {
    return face_ ? face_->widthForHeight(height) : height;
  }

  int ModulePanel::driveRowsHeight() const {
    return static_cast<int>(drive_rows_.size()) * DriveRow::kHeight;
  }

  int ModulePanel::preferredHeight(int width) const {
    if (face_)
      return face_->heightForWidth(width) + driveRowsHeight();
    int columns = columnsFor(width);
    int rows = 0;
    int column = columns;
    for (const auto& control : controls_) {
      int span = std::min(control->span(), columns);
      if (column + span > columns) {
        rows++;
        column = 0;
      }
      column += span;
    }
    int height = kHeaderHeight + kPadding + rows * ParamControl::kHeight + kPadding;
    if (waveform_ || extra_button_.isVisible())
      height += kExtraHeight;
    if (type_ == "gen.wavetable")
      height += kFmRowHeight;
    return height;
  }

  void ModulePanel::resized() {
    if (face_) {
      auto face_bounds = getLocalBounds();
      auto rows = face_bounds.removeFromBottom(driveRowsHeight());
      for (auto& row : drive_rows_)
        row->setBounds(rows.removeFromTop(DriveRow::kHeight).reduced(2, 0));
      face_->layout(face_bounds, power_.isVisible() ? &power_ : nullptr, handle_.get());
      if (handle_ && role_ == PanelRole::kMacro) {
        int size = std::max(14, getWidth() / 7);
        handle_->setBounds(getWidth() - size - 2, 2, size, size);
      }
      if (remove_)
        remove_->setBounds(ModulatorStrip::remove(face_->stripWidth(), face_bounds.getHeight()).translated(face_bounds.getX(), face_bounds.getY()));
      return;
    }
    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop(kHeaderHeight).reduced(4, 2);
    if (power_.isVisible())
      power_.setBounds(header.removeFromLeft(24));
    if (handle_)
      handle_->setBounds(header.removeFromRight(22));
    if (menu_.isVisible())
      menu_.setBounds(header.removeFromRight(28).reduced(0, 1));
    meter_.setBounds(header.removeFromRight(46));
    name_.setBounds(header);

    bounds.reduce(kPadding, kPadding);
    if (waveform_ || extra_button_.isVisible()) {
      auto extra = bounds.removeFromTop(kExtraHeight - kPadding);
      bounds.removeFromTop(kPadding);
      if (extra_button_.isVisible()) {
        auto button = extra.removeFromRight(waveform_ ? 70 : extra.getWidth());
        extra_button_.setBounds(button.withSizeKeepingCentre(button.getWidth() - 6, 26));
      }
      if (waveform_)
        waveform_->setBounds(extra.reduced(0, 2));
    }
    if (type_ == "gen.wavetable") {
      auto row = bounds.removeFromTop(kFmRowHeight - 4);
      bounds.removeFromTop(4);
      fm_a_.setBounds(row.removeFromLeft(row.getWidth() / 2).reduced(2, 0));
      fm_b_.setBounds(row.reduced(2, 0));
    }

    int columns = columnsFor(getWidth());
    int row = -1;
    int column = columns;
    for (auto& control : controls_) {
      int span = std::min(control->span(), columns);
      if (column + span > columns) {
        row++;
        column = 0;
      }
      control->setBounds(bounds.getX() + column * ParamControl::kWidth, bounds.getY() + row * ParamControl::kHeight,
                         span * ParamControl::kWidth, ParamControl::kHeight);
      column += span;
    }
  }

  void ModulePanel::paint(juce::Graphics& g) {
    if (face_) {
      const patch::Module* module = context_.patch().findModule(module_id_);
      // The drawer's strip says "AMP"; its full name ("Generator 1 Amp") is for target lists.
      juce::String name = role_ == PanelRole::kAmp ? juce::String("Amp") : module ? juce::String(module->name) : juce::String();
      // An Airwindows effect goes by the name of the effect chosen, unless it was renamed.
      if (module && type_ == "fx.airwindows" && name.startsWith("Airwindows")) {
        const auto& all = graph::airwindowsAlgorithms();
        auto chosen = module->params.find("algorithm");
        int algorithm = chosen == module->params.end() ? graph::kAirwindowsDefault : juce::roundToInt(chosen->second);
        if (algorithm >= 0 && algorithm < static_cast<int>(all.size()))
          name = all[static_cast<size_t>(algorithm)].name;
      }
      // The CPU reading is kept off the strip: it is on the module's menu and the on/off dot's tip.
      face_->paint(g, name, !module || module->enabled, {});
      return;
    }
    auto bounds = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(colours::kPanel);
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(colours::kHeader);
    g.fillRoundedRectangle(bounds.withHeight(kHeaderHeight), 6.0f);
    g.setColour(roleColour().withAlpha(0.8f));
    g.fillRect(bounds.withHeight(2.0f).withTrimmedLeft(6.0f).withTrimmedRight(6.0f));
    g.setColour(colours::kOutline);
    g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
  }

  void ModulePanel::setFramed(bool framed) {
    framed_ = framed;
    if (face_)
      face_->setFilled(framed);
    repaint();
  }

  void ModulePanel::paintOverChildren(juce::Graphics& g) {
    // Each section is a box sitting on the board (unless it sits on a generator's plate).
    if (framed_ && face_ && face_->chrome() != Face::Chrome::kNone)
      drawSectionBox(g, getLocalBounds().toFloat());
    if (highlighted_) {
      g.setColour(themed(0xd05aa0e0));
      g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 6.0f, 1.6f);
    }
    if (!drop_hover_)
      return;
    g.setColour(colours::kText.withAlpha(0.8f));
    g.fillRoundedRectangle(getLocalBounds().toFloat().removeFromTop(4.0f), 2.0f);
  }

  void ModulePanel::mouseDrag(const juce::MouseEvent& event) {
    bool movable = role_ == PanelRole::kSource || role_ == PanelRole::kInsert || role_ == PanelRole::kEffect;
    if (!movable || event.getDistanceFromDragStart() < 8)
      return;
    auto position = event.getEventRelativeTo(this).getMouseDownPosition();
    if (face_ ? !face_->inChrome(position) : position.y > kHeaderHeight)
      return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this)) {
      if (!container->isDragAndDropActive())
        container->startDragging(moduleDrag(module_id_), this);
    }
  }

  bool ModulePanel::isInterestedInDragSource(const SourceDetails& details) {
    juce::String description = details.description.toString();
    if (!description.startsWith("module:"))
      return false;
    std::string container;
    int index = 0;
    return description.fromFirstOccurrenceOf("module:", false, false).toStdString() != module_id_ &&
        locate(context_.patch(), module_id_, container, index);
  }

  void ModulePanel::itemDragEnter(const SourceDetails&) {
    drop_hover_ = true;
    repaint();
  }

  void ModulePanel::itemDragExit(const SourceDetails&) {
    drop_hover_ = false;
    repaint();
  }

  void ModulePanel::itemDropped(const SourceDetails& details) {
    drop_hover_ = false;
    repaint();
    std::string moving = details.description.toString().fromFirstOccurrenceOf("module:", false, false).toStdString();
    std::string container;
    int index = 0;
    if (!locate(context_.patch(), module_id_, container, index))
      return;
    // Dropped on this panel: take its place. The index is counted before the moving one is
    // taken out, so from earlier in the same list it is the place after this one.
    std::string from_container;
    int from = 0;
    if (locate(context_.patch(), moving, from_container, from) && from_container == container && from < index)
      index++;
    context_.check(context_.editor().moveModule(moving, container, index));
  }

  void ModulePanel::refresh() {
    for (auto& control : controls_)
      control->refresh();
    if (waveform_)
      waveform_->repaint();
    if (face_) {
      const patch::Module* module = context_.patch().findModule(module_id_);
      if (module)
        power_.setToggleState(module->enabled, juce::dontSendNotification);
      // Switched off: the whole panel loses its colour.
      setComponentEffect(module && !module->enabled ? greyEffect() : nullptr);
      face_->refresh();
      for (auto& row : drive_rows_)
        row->repaint();
      repaint();
    }
  }

  void ModulePanel::animate() {
    if (face_)
      face_->animate();
    for (auto& control : controls_)
      control->animate();
  }

  void ModulePanel::updateMeter() {
    graph::Node* node = context_.host().builder().node(module_id_);
    float load = node ? node->cpuLoad() * 100.0f : 0.0f;
    juce::String text = load >= 0.05f ? juce::String(load, 1) + "%" : juce::String();
    meter_.setText(text, juce::dontSendNotification);
    if (face_ && text != meter_text_) {
      meter_text_ = text;
      juce::String tip = role_ == PanelRole::kModulator ? "On / off: while off it modulates nothing" : "On / off";
      power_.setTooltip(text.isEmpty() ? tip : tip + "  (CPU " + text + ")");
    }
  }

  void ModulePanel::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() && event.eventComponent == this && role_ != PanelRole::kAmp)
      showModuleMenu();
  }

  // A double-click on the side bar collapses the panel (a source: its whole generator).
  void ModulePanel::mouseDoubleClick(const juce::MouseEvent& event) {
    if (!onCollapse || !face_ || event.mods.isPopupMenu() || event.eventComponent != this)
      return;
    if (face_->inChrome(event.getPosition()))
      onCollapse();
  }

  // The basic shape the module has now, from the patch (not a count kept on the panel, which
  // a rebuild, a preset or an undo would leave behind): 0 to 4 for Sine to Square, -1 for none.
  int ModulePanel::currentShape() const {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (!module || !module->state.is_object())
      return type_ == "gen.wavetable" ? -1 : 1; // an untouched LFO is a triangle; a wavetable, Init
    if (!module->state.count("name") || !module->state["name"].is_string())
      return -1;
    std::string name = module->state["name"].get<std::string>();
    for (int shape = 0; shape < 5; ++shape)
      if (name == kShapeNames[shape])
        return shape;
    return -1;
  }

  // The library a table effect's tables are in (Table Shaper curves, Table Filter responses).
  namespace {
    bool isTableEffect(const std::string& type) { return type.find(".table") != std::string::npos; }
    patch::LibraryKind tableKind(const std::string& type) {
      return type.find("tablefilter") != std::string::npos ? patch::LibraryKind::kFilters : patch::LibraryKind::kCurves;
    }
    const char* tableFolder(const std::string& type) { return tableKind(type) == patch::LibraryKind::kFilters ? "Filter Tables" : "Shaper Curves"; }
  } // namespace

  void ModulePanel::stepBasicShape(int direction) {
    if (type_ == "gen.wavetable") {
      stepWavetable(direction);
      return;
    }
    if (isTableEffect(type_)) {
      const patch::Module* module = context_.patch().findModule(module_id_);
      if (auto state = ShapeBrowser::stepped(module && module->state.is_object() ? module->state : json(),
                                             patch::ShapeLibrary(libraryFolder(tableFolder(type_)), tableKind(type_)), direction))
        context_.check(context_.editor().setState(module_id_, *state));
      return;
    }
    // An LFO: the shapes in its shape's library folder, wrapping (from a drawn one, the classics).
    if (const patch::Module* module = context_.patch().findModule(module_id_)) {
      if (auto state = ShapeBrowser::stepped(module->state.is_object() ? module->state : json(), patch::ShapeLibrary(libraryFolder("Shapes")), direction)) {
        context_.check(context_.editor().setState(module_id_, *state));
        return;
      }
    }
    // The five basic shapes, wrapping; from a drawn shape, the first or the last.
    int shape = currentShape();
    shape = shape < 0 ? (direction > 0 ? 0 : 4) : (shape + direction + 5) % 5;
    json state = shapeState(shape);
    state["name"] = kShapeNames[shape];
    context_.check(context_.editor().setState(module_id_, state));
  }

  namespace {
    const char* const kFilterModels[] = { "analog", "dirty", "ladder", "digital", "diode", "formant", "comb", "phaser" };
    constexpr int kNumFilterModels = 8;

    std::string filterPrefix(const std::string& type) {
      return type.rfind("fx.filter.", 0) == 0 ? "fx.filter." : "filter.";
    }
    // Sets a filter module's model and style as one step.
    void setFilter(UiContext& context, const std::string& module_id, int model, int style) {
      const patch::Module* module = context.patch().findModule(module_id);
      if (!module)
        return;
      model = juce::jlimit(0, kNumFilterModels - 1, model);
      int styles = static_cast<int>(graph::filterStyles(static_cast<graph::FilterModel>(model)).size());
      style = juce::jlimit(0, styles - 1, style);
      context.check(context.editor().setModuleType(module_id, filterPrefix(module->type) + kFilterModels[model],
                                                   { { "style", static_cast<float>(style) } }));
    }

    // A filter module's model and style now.
    std::pair<int, int> filterNow(UiContext& context, const std::string& module_id) {
      const patch::Module* module = context.patch().findModule(module_id);
      graph::FilterModel model = graph::FilterModel::kAnalog;
      if (!module || !graph::filterModelOf(module->type, &model))
        return { 0, 0 };
      auto style = module->params.find("style");
      int styles = static_cast<int>(graph::filterStyles(model).size());
      int index = style == module->params.end() ? 0 : juce::roundToInt(style->second);
      return { static_cast<int>(model), juce::jlimit(0, styles - 1, index) };
    }
  } // namespace

  void ModulePanel::stepFilterModel(int direction) {
    auto [model, style] = filterNow(context_, module_id_);
    setFilter(context_, module_id_, (model + direction + kNumFilterModels) % kNumFilterModels, style);
  }

  // Each selector opens its own list, under itself: the models, or the styles of the model
  // that is set.
  void ModulePanel::showFilterModels(juce::Component& anchor, bool styles) {
    auto [model, style] = filterNow(context_, module_id_);
    juce::PopupMenu menu;
    if (styles) {
      const auto& names = graph::filterStyles(static_cast<graph::FilterModel>(model));
      for (int i = 0; i < static_cast<int>(names.size()); ++i)
        menu.addItem(i + 1, names[static_cast<size_t>(i)], true, i == style);
    }
    else {
      std::string prefix = filterPrefix(type_);
      for (int i = 0; i < kNumFilterModels; ++i)
        menu.addItem(i + 1, typeLabel(prefix + kFilterModels[i]).upToFirstOccurrenceOf(" ", false, false), true, i == model);
    }
    juce::Component::SafePointer<ModulePanel> safe(this);
    int now_model = model, now_style = style;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor).withMinimumWidth(anchor.getWidth()),
                       [safe, styles, now_model, now_style](int result) {
                         if (!safe || result == 0)
                           return;
                         if (styles)
                           setFilter(safe->context_, safe->module_id_, now_model, result - 1);
                         else
                           setFilter(safe->context_, safe->module_id_, result - 1, now_style);
                       });
  }

  void ModulePanel::showAllParameters() {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (!module || !context_.callOut)
      return;
    auto panel = std::make_unique<ModulePanel>(context_, *module, role_, true);
    panel->setSize(420, panel->preferredHeight(420));
    context_.callOut(std::move(panel), *this);
  }

  void ModulePanel::setFm(int slot, juce::ComboBox& box) {
    int index = box.getSelectedItemIndex();
    if (index < 0 || index >= static_cast<int>(fm_choices_.size()))
      return;
    context_.check(context_.editor().setFmSource(module_id_, slot, fm_choices_[index]));
  }

  void ModulePanel::showModuleMenu() {
    juce::PopupMenu menu;
    const patch::Module* current = context_.patch().findModule(module_id_);
    if (meter_text_.isNotEmpty()) {
      menu.addItem(999, "CPU " + meter_text_, false);
      menu.addSeparator();
    }
    menu.addItem(7, "Rename...");
    menu.addItem(8, "All Parameters...");
    if (current && role_ == PanelRole::kModulator)
      menu.addItem(9, current->enabled ? "Disable" : "Enable");
    if (onCollapse)
      menu.addItem(10, role_ == PanelRole::kSource ? "Collapse Generator" : "Collapse");
    if (current && type_ == "gen.wavetable") {
      // FM/RM sources for the FM and RM warp modes.
      juce::PopupMenu fm_a, fm_b;
      fm_a.addItem(100, "None", true, current->fm_a.empty());
      fm_b.addItem(200, "None", true, current->fm_b.empty());
      for (size_t i = 1; i < fm_choices_.size(); ++i) {
        const patch::Module* source = context_.patch().findModule(fm_choices_[i]);
        juce::String name = source ? juce::String(source->name) : juce::String(fm_choices_[i]);
        fm_a.addItem(100 + static_cast<int>(i), name, true, current->fm_a == fm_choices_[i]);
        fm_b.addItem(200 + static_cast<int>(i), name, true, current->fm_b == fm_choices_[i]);
      }
      menu.addSubMenu("FM/RM Source A", fm_a);
      menu.addSubMenu("FM/RM Source B", fm_b);
      // The "from sample" warp modes read a sampler.
      juce::PopupMenu fm_sample;
      fm_sample.addItem(300, "None", true, current->fm_sample.empty());
      for (size_t i = 1; i < fm_choices_.size(); ++i) {
        const patch::Module* source = context_.patch().findModule(fm_choices_[i]);
        if (source && source->type == "gen.sampler")
          fm_sample.addItem(300 + static_cast<int>(i), source->name, true, current->fm_sample == fm_choices_[i]);
      }
      menu.addSubMenu("FM/RM Source Sample", fm_sample);
    }
    std::vector<std::string> drivers;
    if (current && role_ == PanelRole::kSource) {
      // Another generator to drive this one's phase, pitch or level: a row under the panel.
      juce::PopupMenu from;
      for (const patch::Chain& chain : context_.patch().chains) {
        for (const patch::Module& source : chain.sources) {
          if (source.id == module_id_)
            continue;
          drivers.push_back(source.id);
          from.addItem(400 + static_cast<int>(drivers.size()) - 1, source.name);
        }
      }
      bool room = static_cast<int>(current->drives.size()) < patch::kMaxModuleDrives;
      menu.addSubMenu("Add Modulation From", from, room && !drivers.empty());
    }
    menu.addSeparator();
    menu.addItem(5, "Copy Settings");
    menu.addItem(6, "Paste Settings", juce::SystemClipboard::getTextFromClipboard().contains("\"modulith_module\""));
    menu.addSeparator();
    menu.addItem(1, "Duplicate");
    menu.addItem(2, "Move Up");
    menu.addItem(3, "Move Down");
    menu.addSeparator();
    menu.addItem(4, "Remove");
    juce::Component::SafePointer<ModulePanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, drivers](int result) {
      if (!safe || result == 0)
        return;
      UiContext& context = safe->context_;
      std::string id = safe->module_id_;
      const patch::Patch& patch = context.patch();
      if (result >= 400 && result < 400 + static_cast<int>(drivers.size())) {
        const patch::Module* module = patch.findModule(id);
        if (!module)
          return;
        // Start on the first thing this generator can have driven.
        unsigned targets = graph::driveTargets(module->type);
        int target = (targets & 1u) ? graph::kDrivePhase : (targets & 2u) ? graph::kDrivePitch : graph::kDriveLevel;
        std::vector<patch::Drive> drives = module->drives;
        drives.push_back({ drivers[static_cast<size_t>(result - 400)], target, 0.5f });
        context.check(context.editor().setDrives(id, drives));
        return;
      }
      if (result >= 100 && result < 400) {
        int slot = (result - 100) / 100; // A, B, sample
        size_t index = static_cast<size_t>(result - 100 - slot * 100);
        std::string source = index < safe->fm_choices_.size() ? safe->fm_choices_[index] : std::string();
        context.check(context.editor().setFmSource(id, slot, index == 0 ? std::string() : source));
        return;
      }
      if (result == 10) {
        if (safe->onCollapse)
          safe->onCollapse();
        return;
      }
      if (result == 7) {
        const patch::Module* module = patch.findModule(id);
        auto* window = new juce::AlertWindow("Rename", "", juce::MessageBoxIconType::NoIcon, safe.getComponent());
        window->setLookAndFeel(&safe.getComponent()->getLookAndFeel()); // ours, not the default a window would take
        window->addTextEditor("name", module ? juce::String(module->name) : juce::String());
        window->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, id](int ok) {
                                  if (safe && ok == 1 && window->getTextEditorContents("name").trim().isNotEmpty())
                                    safe->context_.check(safe->context_.editor().rename(
                                        id, window->getTextEditorContents("name").trim().toStdString()));
                                }),
                                true);
        return;
      }
      if (result == 8) {
        safe->showAllParameters();
        return;
      }
      if (result == 9) {
        if (const patch::Module* module = patch.findModule(id))
          context.check(context.editor().setEnabled(id, !module->enabled));
        return;
      }
      if (result == 5) {
        if (const patch::Module* module = patch.findModule(id)) {
          json data;
          data["modulith_module"] = patch::moduleToJson(*module);
          juce::SystemClipboard::copyTextToClipboard(data.dump());
        }
        return;
      }
      if (result == 6) {
        try {
          json data = json::parse(juce::SystemClipboard::getTextFromClipboard().toStdString());
          patch::Module source;
          std::string error;
          if (data.count("modulith_module") && patch::moduleFromJson(data["modulith_module"], source, &error))
            context.check(context.editor().pasteSettings(id, source));
        }
        catch (const std::exception&) {
        }
        return;
      }
      if (result == 1)
        context.check(context.editor().duplicateModule(id));
      else if (result == 4)
        context.check(context.editor().removeModule(id));
      else {
        // Find the container and position to move within it.
        auto findIn = [&](const std::vector<patch::Module>& list, const std::string& container) -> bool {
          for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].id == id) {
              int target = static_cast<int>(i) + (result == 2 ? -1 : 2);
              if (target >= 0 && target <= static_cast<int>(list.size()))
                context.check(context.editor().moveModule(id, container, target));
              return true;
            }
          }
          return false;
        };
        for (const patch::Chain& chain : patch.chains) {
          if (findIn(chain.sources, chain.id) || findIn(chain.inserts, chain.id))
            return;
        }
        for (const patch::Lane& lane : patch.lanes) {
          if (findIn(lane.effects, lane.id))
            return;
        }
        findIn(patch.master.effects, patch::kMasterId);
      }
    });
  }

  void ModulePanel::showWaveMenu() {
    juce::PopupMenu menu;
    menu.addItem(101, "Browse Wavetables...");
    menu.addItem(100, "Edit Wavetable...");
    menu.addSeparator();
    menu.addItem(1, "Init (Saw)");
    for (int shape = 0; shape < 5; ++shape)
      menu.addItem(10 + shape, kShapeNames[shape]);
    menu.addSeparator();
    juce::PopupMenu import;
    import.addItem(2, "Splice into Frames...");
    import.addItem(3, "Vocode...");
    import.addItem(4, "Vocode (TTWT)...");
    import.addItem(5, "Pitch Splice...");
    menu.addSubMenu("Load Audio as Wavetable", import);
    juce::Component::SafePointer<ModulePanel> safe(this);
    // The wavetable library, and the clipboard.
    menu.addSeparator();
    juce::Array<juce::File> tables = libraryFiles("Wavetables", "*.modtable;*.vitaltable");
    juce::File table_root = libraryFolder("Wavetables");
    juce::PopupMenu browse;
    for (const juce::File& file : tables)
      browse.addItem(file.getRelativePathFrom(table_root).upToLastOccurrenceOf(".", false, false), [safe, file] {
        if (safe)
          safe->loadWavetableFile(file);
      });
    menu.addSubMenu("Wavetables", browse, !tables.isEmpty());
    menu.addItem("Save to Wavetables...", [safe] {
      if (safe)
        safe->saveWavetable();
    });
    menu.addItem("Open Wavetable File...", [safe] {
      if (!safe)
        return;
      juce::File start = safe->libraryFolder("Wavetables");
      safe->chooser_ = std::make_unique<juce::FileChooser>("Open a wavetable", start.isDirectory() ? start : juce::File(),
                                                           "*.modtable;*.vitaltable");
      safe->chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe](const juce::FileChooser& chooser) {
                                    if (safe && chooser.getResult() != juce::File())
                                      safe->loadWavetableFile(chooser.getResult());
                                  });
    });
    menu.addItem("Import Wavetables from Folder...", [safe] {
      if (safe)
        safe->importWavetables();
    });
    menu.addItem("Resynthesize Preset to Wavetable", [safe] {
      if (safe)
        safe->resynthesize();
    });
    menu.addItem("Show Wavetables Folder", [table_root] {
      table_root.createDirectory();
      table_root.revealToUser();
    });
    menu.addSeparator();
    menu.addItem("Copy Wavetable", [safe] {
      if (safe)
        juce::SystemClipboard::copyTextToClipboard(json({ { "modulith_wavetable", safe->wavetableState() } }).dump());
    });
    bool can_paste = juce::SystemClipboard::getTextFromClipboard().contains("\"modulith_wavetable\"");
    menu.addItem("Paste Wavetable", can_paste, false, [safe] {
      if (!safe)
        return;
      try {
        json data = json::parse(juce::SystemClipboard::getTextFromClipboard().toStdString());
        if (data.is_object() && data.count("modulith_wavetable") && WavetableCreator::isValidJson(data["modulith_wavetable"]))
          safe->context_.check(safe->context_.editor().setState(safe->module_id_, data["modulith_wavetable"]));
      } catch (const std::exception&) {
      }
    });
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe](int result) {
      if (!safe || result == 0)
        return;
      if (result == 101)
        safe->showShapeBrowser(safe->extra_button_);
      else if (result == 100) {
        if (safe->context_.openWavetableEditor)
          safe->context_.openWavetableEditor(safe->module_id_);
      }
      else if (result == 1)
        safe->context_.check(safe->context_.editor().setState(safe->module_id_, json()));
      else if (result >= 2 && result <= 5) {
        static constexpr WavetableCreator::AudioFileLoadStyle kStyles[] = { WavetableCreator::kWavetableSplice,
                                                                            WavetableCreator::kVocoded,
                                                                            WavetableCreator::kTtwt,
                                                                            WavetableCreator::kPitched };
        safe->loadWavetableAudio(kStyles[result - 2]);
      }
      else {
        LineGenerator line;
        line.jsonToState(shapeState(result - 10));
        line.render();
        Wavetable wavetable(kNumOscillatorWaveFrames);
        WavetableCreator creator(&wavetable);
        creator.initFromLineGenerator(&line);
        safe->context_.check(safe->context_.editor().setState(safe->module_id_, creator.stateToJson()));
      }
    });
  }

  void ModulePanel::showShapeMenu() {
    if (isTableEffect(type_)) {
      showTableMenu();
      return;
    }
    juce::PopupMenu menu;
    menu.addItem(101, "Browse Shapes...");
    menu.addItem(100, "Edit Shape...");
    menu.addSeparator();
    for (int shape = 0; shape < 5; ++shape)
      menu.addItem(shape + 1, kShapeNames[shape]);
    juce::Component::SafePointer<ModulePanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe](int result) {
      if (!safe || result == 0)
        return;
      if (result == 101) {
        safe->showShapeBrowser(safe->extra_button_);
        return;
      }
      if (result == 100) {
        safe->editShape();
        return;
      }
      json state = shapeState(result - 1);
      state["name"] = kShapeNames[result - 1];
      safe->context_.check(safe->context_.editor().setState(safe->module_id_, state));
    });
  }

  void ModulePanel::editShape() {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (!module || !context_.callOut)
      return;
    UiContext& context = context_;
    std::string id = module_id_;
    json state = module->state;
    if (state.is_object())
      state.erase("library"); // drawn on: no longer the library's shape
    auto editor = std::make_unique<ShapeEditor>(state, [&context, id](json edited) {
      if (edited.is_object())
        edited.erase("library");
      context.check(context.editor().setState(id, std::move(edited)));
    });
    context_.callOut(std::move(editor), extra_button_);
  }

  void ModulePanel::showShapeBrowser(juce::Component& anchor) {
    if (!context_.callOut)
      return;
    juce::Component::SafePointer<ModulePanel> safe(this);
    // An oscillator's wavetables, a table effect's tables (edited in the wavetable editor too),
    // or an LFO's shapes.
    bool tables = type_ == "gen.wavetable" || isTableEffect(type_);
    patch::LibraryKind kind = type_ == "gen.wavetable" ? patch::LibraryKind::kWavetables
                              : isTableEffect(type_)    ? tableKind(type_)
                                                        : patch::LibraryKind::kShapes;
    juce::String folder = type_ == "gen.wavetable" ? "Wavetables" : isTableEffect(type_) ? tableFolder(type_) : "Shapes";
    auto browser = std::make_unique<ShapeBrowser>(context_, module_id_, libraryFolder(folder), kind, skin::sectionColour(type_), [safe, tables] {
      if (!safe)
        return;
      if (!tables)
        safe->editShape();
      else if (safe->context_.openWavetableEditor)
        safe->context_.openWavetableEditor(safe->module_id_);
    });
    context_.callOut(std::move(browser), anchor);
  }

  void ModulePanel::showTableMenu() {
    juce::PopupMenu menu;
    bool filter = tableKind(type_) == patch::LibraryKind::kFilters;
    menu.addItem(1, filter ? "Browse Filters..." : "Browse Curves...");
    menu.addItem(2, "Edit Table...");
    menu.addSeparator();
    menu.addItem(3, filter ? "Back to Lowpass" : "Back to Soft Clip");
    menu.addItem(4, "Show Folder");
    juce::Component::SafePointer<ModulePanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe](int result) {
      if (!safe || result == 0)
        return;
      if (result == 1)
        safe->showShapeBrowser(*safe);
      else if (result == 2 && safe->context_.openWavetableEditor)
        safe->context_.openWavetableEditor(safe->module_id_);
      else if (result == 3)
        safe->context_.check(safe->context_.editor().setState(safe->module_id_, json()));
      else if (result == 4) {
        juce::File folder = safe->libraryFolder(tableFolder(safe->type_));
        folder.createDirectory();
        folder.revealToUser();
      }
    });
  }

  void ModulePanel::loadWavetableAudio(int style) {
    chooser_ =
        std::make_unique<juce::FileChooser>("Load audio as a wavetable", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    juce::Component::SafePointer<ModulePanel> safe(this);
    chooser_->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, style](const juce::FileChooser& chooser) {
          if (safe && chooser.getResult() != juce::File())
            safe->loadWavetableAudioFile(chooser.getResult(), style);
        });
  }

  void ModulePanel::loadWavetableAudioFile(const juce::File& file, int style) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader) {
      if (context_.report)
        context_.report("Could not read " + file.getFileName().toStdString());
      return;
    }
    int samples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 1 << 22));
    juce::AudioBuffer<float> audio(1, samples);
    reader->read(&audio, 0, samples, 0, true, false);
    Wavetable wavetable(kNumOscillatorWaveFrames);
    WavetableCreator creator(&wavetable);
    creator.initFromAudioFile(audio.getReadPointer(0), samples, static_cast<int>(reader->sampleRate),
                              static_cast<WavetableCreator::AudioFileLoadStyle>(style), FileSource::kWaveBlend);
    creator.setName(file.getFileNameWithoutExtension().toStdString());
    context_.check(context_.editor().setState(module_id_, creator.stateToJson()));
  }

  void ModulePanel::loadSfzFile(const juce::File& file) {
    std::string error, warning;
    if (!patch::loadSfz(file, &error, &warning)) {
      if (context_.report)
        context_.report(error);
      return;
    }
    if (!warning.empty() && context_.report)
      context_.report(warning);
    json state;
    state["sfz"] = file.getFullPathName().toStdString();
    context_.check(context_.editor().setState(module_id_, state));
  }

  juce::File ModulePanel::droppable(const juce::StringArray& files) const {
    if (role_ != PanelRole::kSource)
      return {};
    bool wavetable = type_ == "gen.wavetable";
    bool sample = type_ == "gen.sampler" || type_ == "gen.grain" || type_ == "gen.spectral";
    bool sfz = type_ == "gen.multi";
    for (const juce::String& path : files) {
      juce::File file(path);
      juce::String extension = file.getFileExtension().toLowerCase();
      bool audio = extension == ".wav" || extension == ".aif" || extension == ".aiff" || extension == ".flac";
      bool table = extension == ".modtable" || extension == ".vitaltable";
      if (((wavetable || sample) && audio) || (wavetable && table) || (sfz && extension == ".sfz"))
        return file;
    }
    return {};
  }

  bool ModulePanel::isInterestedInFileDrag(const juce::StringArray& files) {
    return droppable(files) != juce::File();
  }

  void ModulePanel::fileDragEnter(const juce::StringArray&, int, int) {
    drop_hover_ = true;
    repaint();
  }

  void ModulePanel::fileDragExit(const juce::StringArray&) {
    drop_hover_ = false;
    repaint();
  }

  void ModulePanel::filesDropped(const juce::StringArray& files, int, int) {
    drop_hover_ = false;
    repaint();
    juce::File file = droppable(files);
    if (file == juce::File())
      return;
    juce::String extension = file.getFileExtension().toLowerCase();
    if (type_ == "gen.multi")
      loadSfzFile(file);
    else if (type_ != "gen.wavetable")
      loadSampleFile(file); // into the shown slot, for the granular generator
    else if (extension == ".modtable" || extension == ".vitaltable")
      loadWavetableFile(file);
    else
      loadWavetableAudioFile(file, WavetableCreator::kWavetableSplice);
  }

  void ModulePanel::loadSample() {
    juce::File start = libraryFolder("Samples");
    chooser_ = std::make_unique<juce::FileChooser>("Load a sample", start.isDirectory() ? start : juce::File(),
                                                   "*.wav;*.aif;*.aiff;*.flac");
    juce::Component::SafePointer<ModulePanel> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe](const juce::FileChooser& chooser) {
                            if (safe && chooser.getResult() != juce::File())
                              safe->loadSampleFile(chooser.getResult());
                          });
  }

  void ModulePanel::loadSampleFile(const juce::File& file) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader) {
      if (context_.report)
        context_.report("Could not read " + file.getFileName().toStdString());
      return;
    }
    int samples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 1 << 22));
    juce::AudioBuffer<float> audio(2, samples);
    reader->read(&audio, 0, samples, 0, true, true);
    Sample sample;
    sample.loadSample(audio.getReadPointer(0), audio.getReadPointer(1), samples, static_cast<int>(reader->sampleRate));
    sample.setName(file.getFileNameWithoutExtension().toStdString());
    setSlotSample(sample.stateToJson());
  }

  void ModulePanel::setSlotSample(const json& sample) {
    if (type_ != "gen.grain") {
      context_.check(context_.editor().setState(module_id_, sample));
      return;
    }
    // The first sample is the state itself; the other three sit beside it under "more".
    const patch::Module* module = context_.patch().findModule(module_id_);
    json more = json::array();
    if (module && module->state.is_object() && module->state.count("more") > 0 && module->state["more"].is_array())
      more = module->state["more"];
    json state = module && module->state.is_object() ? module->state : json::object();
    if (sample_slot_ == 0)
      state = sample.is_object() ? sample : json::object();
    else {
      while (static_cast<int>(more.size()) < sample_slot_)
        more.push_back(json());
      more[static_cast<size_t>(sample_slot_ - 1)] = sample;
    }
    bool any = false;
    for (const json& extra : more)
      any = any || extra.is_object();
    state.erase("more");
    if (any)
      state["more"] = more;
    context_.check(context_.editor().setState(module_id_, state.empty() ? json() : state));
  }

  // ---- libraries ----

  // Wavetables and Samples live beside the Presets folder.
  juce::File ModulePanel::libraryFolder(const juce::String& name) const {
    return context_.library().root().getSiblingFile(name);
  }

  juce::Array<juce::File> ModulePanel::libraryFiles(const juce::String& name, const juce::String& patterns) const {
    juce::Array<juce::File> files = libraryFolder(name).findChildFiles(juce::File::findFiles, true, patterns);
    files.sort();
    return files;
  }

  // The current sample's name, to find its place in the library.
  void ModulePanel::stepSample(int direction) {
    juce::Array<juce::File> files = libraryFiles("Samples", "*.wav;*.aif;*.aiff;*.flac");
    if (files.isEmpty()) {
      if (context_.report)
        context_.report("No samples in " + libraryFolder("Samples").getFullPathName().toStdString());
      return;
    }
    const patch::Module* module = context_.patch().findModule(module_id_);
    juce::String current;
    // The sample in the slot being shown.
    const json* shown = module && module->state.is_object() ? &module->state : nullptr;
    if (shown && type_ == "gen.grain" && sample_slot_ > 0) {
      bool held = shown->count("more") > 0 && (*shown)["more"].is_array() &&
          static_cast<int>((*shown)["more"].size()) >= sample_slot_;
      shown = held ? &(*shown)["more"][static_cast<size_t>(sample_slot_ - 1)] : nullptr;
    }
    if (shown && shown->is_object() && shown->count("name") && (*shown)["name"].is_string())
      current = (*shown)["name"].get<std::string>();
    int index = direction > 0 ? -1 : files.size();
    for (int i = 0; i < files.size(); ++i)
      if (files[i].getFileNameWithoutExtension() == current)
        index = i;
    loadSampleFile(files[(index + direction + files.size()) % files.size()]);
  }

  void ModulePanel::showSampleMenu() {
    juce::PopupMenu menu;
    juce::Component::SafePointer<ModulePanel> safe(this);
    menu.addItem("Load Sample File...", [safe] {
      if (safe)
        safe->loadSample();
    });
    juce::Array<juce::File> files = libraryFiles("Samples", "*.wav;*.aif;*.aiff;*.flac");
    juce::PopupMenu browse;
    juce::File root = libraryFolder("Samples");
    for (const juce::File& file : files)
      browse.addItem(file.getRelativePathFrom(root).upToLastOccurrenceOf(".", false, false), [safe, file] {
        if (safe)
          safe->loadSampleFile(file);
      });
    menu.addSubMenu("Samples", browse, !files.isEmpty());
    menu.addSeparator();
    bool extra_slot = type_ == "gen.grain" && sample_slot_ > 0;
    menu.addItem(extra_slot ? "Empty This Slot" : "White Noise", [safe] {
      if (safe)
        safe->setSlotSample(json());
    });
    menu.addItem("Show Samples Folder", [root] {
      root.createDirectory();
      root.revealToUser();
    });
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
  }

  // The oscillator's wavetable as its creator state (the default saw when it has none).
  json ModulePanel::wavetableState() const {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (module && module->state.is_object())
      return module->state;
    Wavetable wavetable(kNumOscillatorWaveFrames);
    WavetableCreator creator(&wavetable);
    creator.init();
    return creator.stateToJson();
  }

  void ModulePanel::loadWavetableFile(const juce::File& file) {
    json state;
    if (patch::readWavetableFile(file, state))
      context_.check(context_.editor().setState(module_id_, state));
    else if (context_.report)
      context_.report("Not a wavetable file: " + file.getFileName().toStdString());
  }

  void ModulePanel::saveWavetable() {
    json state = wavetableState();
    juce::String name = state.count("name") && state["name"].is_string() ? juce::String(state["name"].get<std::string>())
                                                                         : juce::String("My Wavetable");
    auto* window = new juce::AlertWindow("Save to Wavetables", "", juce::MessageBoxIconType::NoIcon, this);
    window->setLookAndFeel(&getLookAndFeel()); // ours, not the default a window would take
    window->addTextEditor("name", name);
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<ModulePanel> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, state](int ok) mutable {
                              juce::String chosen = window->getTextEditorContents("name").trim();
                              if (safe == nullptr || ok != 1 || chosen.isEmpty())
                                return;
                              juce::File folder = safe->libraryFolder("Wavetables");
                              folder.createDirectory();
                              state["name"] = chosen.toStdString();
                              juce::File file = folder.getChildFile(juce::File::createLegalFileName(chosen) + ".modtable");
                              if (!file.replaceWithText(state.dump()) && safe->context_.report)
                                safe->context_.report("Could not write " + file.getFullPathName().toStdString());
                              else
                                safe->context_.check(safe->context_.editor().setState(safe->module_id_, state));
                            }),
                            true);
  }

  void ModulePanel::importWavetables() {
    // Any folder: every wavetable under it comes across, subfolders kept. It starts in the
    // upstream synth's user folder, where its packs keep theirs.
    juce::File start = patch::defaultVitalFolder();
    chooser_ = std::make_unique<juce::FileChooser>("Choose a folder of wavetables to import (subfolders are included)",
                                                   start.isDirectory() ? start : juce::File());
    juce::Component::SafePointer<ModulePanel> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe](const juce::FileChooser& chooser) {
                            juce::File folder = chooser.getResult();
                            if (safe == nullptr || !folder.isDirectory())
                              return;
                            patch::VitalImportSummary summary =
                                patch::importWavetableFolder(folder, safe->libraryFolder("Wavetables"));
                            std::string message = "Imported " + std::to_string(summary.converted) + " wavetables";
                            if (summary.skipped > 0)
                              message += ", " + std::to_string(summary.skipped) + " already there";
                            if (!summary.failures.empty())
                              message += ", " + std::to_string(summary.failures.size()) + " could not be read";
                            if (safe->context_.report)
                              safe->context_.report(message);
                          });
  }

  void ModulePanel::resynthesize() {
    // A private copy of the engine plays the patch as it is now: half a second of silence to
    // settle, then three seconds of a low C, whose periods become the wavetable's frames.
    constexpr int kRate = 48000;
    constexpr int kBlock = 256;
    constexpr int kNote = 24;
    constexpr int kSamples = kRate * 3;
    patch::EngineHost offline(0);
    if (!offline.editor().loadJson(context_.editor().saveJson())) {
      context_.check(false);
      return;
    }
    offline.prepare(kRate);
    offline.idle();
    juce::AudioBuffer<float> block(2, kBlock);
    std::vector<float> audio(kSamples, 0.0f);
    for (int done = 0; done < kRate / 2; done += kBlock) {
      juce::MidiBuffer midi;
      block.clear();
      offline.processBlock(block, midi);
    }
    float loudest = 0.01f;
    for (int done = 0; done < kSamples; done += kBlock) {
      juce::MidiBuffer midi;
      if (done == 0)
        midi.addEvent(juce::MidiMessage::noteOn(1, kNote, 0.7f), 0);
      block.clear();
      offline.processBlock(block, midi);
      int count = std::min(kBlock, kSamples - done);
      for (int i = 0; i < count; ++i) {
        float sample = block.getSample(0, i);
        audio[static_cast<size_t>(done + i)] = sample;
        loudest = std::max(loudest, std::abs(sample));
      }
    }
    if (loudest <= 0.011f) {
      if (context_.report)
        context_.report("The patch made no sound to resynthesize");
      return;
    }
    for (float& sample : audio)
      sample /= loudest;
    Wavetable wavetable(kNumOscillatorWaveFrames);
    WavetableCreator creator(&wavetable);
    creator.initFromAudioFile(audio.data(), kSamples, kRate, WavetableCreator::kPitched, FileSource::kWaveBlend);
    creator.setName("Resynthesized");
    context_.check(context_.editor().setState(module_id_, creator.stateToJson()));
  }

  // Through the wavetable's folder in the library (ours or the user's), wrapping.
  void ModulePanel::stepWavetable(int direction) {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (auto state = ShapeBrowser::stepped(module && module->state.is_object() ? module->state : json(),
                                           patch::ShapeLibrary(libraryFolder("Wavetables"), patch::LibraryKind::kWavetables), direction)) {
      context_.check(context_.editor().setState(module_id_, *state));
      return;
    }
    stepWavetableList(direction);
  }

  // Init, the five basic shapes, then every wavetable in the library, wrapping.
  void ModulePanel::stepWavetableList(int direction) {
    juce::Array<juce::File> files = libraryFiles("Wavetables", "*.modtable;*.vitaltable");
    int count = 6 + files.size();
    const patch::Module* module = context_.patch().findModule(module_id_);
    juce::String current;
    if (module && module->state.is_object() && module->state.count("name") && module->state["name"].is_string())
      current = module->state["name"].get<std::string>();
    // Where we are: Init, a basic shape or a library file, by its name (else from Init).
    int index = currentShape() + 1;
    for (int i = 0; i < files.size(); ++i)
      if (files[i].getFileNameWithoutExtension() == current)
        index = 6 + i;
    index = (index + direction + count) % count;
    if (index >= 6) {
      loadWavetableFile(files[index - 6]);
      return;
    }
    if (index == 0) {
      context_.check(context_.editor().setState(module_id_, json()));
      return;
    }
    LineGenerator line;
    line.jsonToState(shapeState(index - 1));
    line.render();
    Wavetable wavetable(kNumOscillatorWaveFrames);
    WavetableCreator creator(&wavetable);
    creator.initFromLineGenerator(&line);
    json state = creator.stateToJson();
    state["name"] = kShapeNames[index - 1];
    context_.check(context_.editor().setState(module_id_, state));
  }
} // namespace modulith::ui2
