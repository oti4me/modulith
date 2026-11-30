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

#include "matrix_page.h"

#include <optional>

#include "line_generator.h"
#include "side_panels.h"

namespace modulith::ui2 {
  namespace {
    constexpr int kRowHeight = 24;
    constexpr float kRowUnits = 888.0f; // the design's row width; columns scale with the table

    const std::vector<std::pair<std::string, juce::String>> kVoiceSources = {
      { "voice.velocity", "Velocity" },       { "voice.note", "Note" },
      { "voice.note_in_octave", "Note in Octave" }, { "voice.lift", "Lift" },
      { "voice.aftertouch", "Aftertouch" },   { "voice.slide", "Slide" },
      { "voice.mod_wheel", "Mod Wheel" },     { "voice.pitch_wheel", "Pitch Wheel" },
      { "voice.random", "Random" },           { "voice.expression", "Expression" },
      { "voice.breath", "Breath" },
    };

    juce::String sourceName(const patch::Patch& patch, const std::string& source) {
      if (const patch::Module* module = patch.findModule(source))
        return module->name;
      for (const auto& voice : kVoiceSources)
        if (voice.first == source)
          return voice.second;
      return source;
    }

    juce::Colour sourceColour(const patch::Patch& patch, const std::string& source) {
      if (const patch::Module* module = patch.findModule(source))
        return skin::theme(module->type).arc.withAlpha(1.0f).brighter(0.25f); // macros have no curve colour
      return skin::kBodyText;
    }

    juce::String targetName(const patch::Patch& patch, const std::string& target) {
      size_t dot = target.rfind('.');
      if (dot == std::string::npos)
        return target;
      std::string id = target.substr(0, dot);
      std::string param = target.substr(dot + 1);
      const juce::String arrow = juce::String::fromUTF8("  \xe2\x80\xba  ");
      if (const patch::Module* module = patch.findModule(id)) {
        juce::String label = param;
        if (const graph::NodeType* type = graph::findNodeType(module->type)) {
          for (const graph::ParamSpec& spec : type->params)
            if (spec.name == param)
              label = paramLabel(spec);
        }
        return juce::String(module->name) + arrow + label;
      }
      for (size_t i = 0; i < patch.routings.size(); ++i)
        if (patch.routings[i].id == id)
          return "Routing " + juce::String(static_cast<int>(i) + 1) + arrow + "Amount";
      return target;
    }

    // Sources: modulators, macros, then the per-voice values.
    void addSourceItems(juce::PopupMenu& menu, const patch::Patch& patch, const std::string& current,
                        std::function<void(const std::string&)> choose) {
      menu.addSectionHeader("Modulators");
      for (const patch::Module& module : patch.modulators) {
        std::string id = module.id;
        menu.addItem(module.name, true, id == current, [choose, id] { choose(id); });
      }
      juce::PopupMenu macros;
      for (const patch::Module& module : patch.macros) {
        std::string id = module.id;
        macros.addItem(module.name, true, id == current, [choose, id] { choose(id); });
      }
      menu.addSubMenu("Macros", macros);
      juce::PopupMenu voice;
      for (const auto& source : kVoiceSources) {
        std::string id = source.first;
        voice.addItem(source.second, true, id == current, [choose, id] { choose(id); });
      }
      menu.addSubMenu("Voice", voice);
    }

    // Destinations: every module's parameters, then the other routings' amounts.
    void addTargetItems(juce::PopupMenu& menu, const patch::Patch& patch, const std::string& current,
                        const std::string& own_routing, std::function<void(const std::string&)> choose) {
      for (const patch::Module* module : patch.allModules()) {
        const graph::NodeType* type = graph::findNodeType(module->type);
        if (!type || type->params.empty())
          continue;
        juce::PopupMenu params;
        bool holds_current = false;
        for (const graph::ParamSpec& spec : type->params) {
          std::string target = module->id + "." + spec.name;
          holds_current = holds_current || target == current;
          params.addItem(paramLabel(spec), true, target == current, [choose, target] { choose(target); });
        }
        menu.addSubMenu(module->name, params, true, nullptr, holds_current);
      }
      juce::PopupMenu amounts;
      for (size_t i = 0; i < patch.routings.size(); ++i) {
        const patch::Routing& routing = patch.routings[i];
        if (routing.id == own_routing)
          continue;
        std::string target = routing.id + ".amount";
        amounts.addItem("Routing " + juce::String(static_cast<int>(i) + 1) + ": " + sourceName(patch, routing.source) +
                            " to " + targetName(patch, routing.target),
                        true, target == current, [choose, target] { choose(target); });
      }
      if (amounts.getNumItems() > 0)
        menu.addSubMenu("Routing Amounts", amounts);
    }
  } // namespace

  juce::String describeTarget(const patch::Patch& patch, const std::string& target) { return targetName(patch, target); }

  void addParameterMenu(juce::PopupMenu& menu, const patch::Patch& patch, const std::string& current,
                        std::function<void(const std::string&)> choose) {
    for (const patch::Module* module : patch.allModules()) {
      const graph::NodeType* type = graph::findNodeType(module->type);
      if (!type || type->params.empty())
        continue;
      juce::PopupMenu params;
      bool holds_current = false;
      for (const graph::ParamSpec& spec : type->params) {
        std::string target = module->id + "." + spec.name;
        holds_current = holds_current || target == current;
        params.addItem(paramLabel(spec), true, target == current, [choose, target] { choose(target); });
      }
      menu.addSubMenu(module->name, params, true, nullptr, holds_current);
    }
  }

  // ---------------------------------------------------------------- table

  class MatrixPage::Table : public juce::Component {
    public:
      explicit Table(UiContext& context) : context_(context) { }

      std::string selected;
      std::function<void()> onSelect;

      int preferredHeight() const {
        return (static_cast<int>(context_.patch().routings.size()) + 2) * kRowHeight;
      }

      // Columns in design units.
      enum Column { kDot, kNumber, kSource, kBipolar, kStereo, kPower, kAmount, kTarget, kRemove, kNone };
      float unit() const { return getWidth() / kRowUnits; }
      juce::Rectangle<float> cell(int row, float x, float w) const {
        float u = unit();
        return { x * u, static_cast<float>(row * kRowHeight), w * u, static_cast<float>(kRowHeight) };
      }
      juce::Rectangle<float> bar(int row) const { return cell(row, 408, 200).withSizeKeepingCentre(200 * unit(), 8.0f); }
      Column columnAt(float x) const {
        float at = x / unit();
        if (at < 22) return kDot;
        if (at < 48) return kNumber;
        if (at < 228) return kSource;
        if (at < 280) return kBipolar;
        if (at < 334) return kStereo;
        if (at < 396) return kPower;
        if (at < 672) return kAmount;
        if (at < 852) return kTarget;
        return kRemove;
      }

      void paint(juce::Graphics& g) override {
        const patch::Patch& patch = context_.patch();
        float u = unit();
        int visible = std::max(static_cast<int>(patch.routings.size()) + 1, getHeight() / kRowHeight);
        for (int row = 0; row < visible; ++row) {
          bool exists = row < static_cast<int>(patch.routings.size());
          auto line = juce::Rectangle<float>(0.0f, static_cast<float>(row * kRowHeight), static_cast<float>(getWidth()),
                                             static_cast<float>(kRowHeight));
          g.setFont(fonts::label(12.0f));
          g.setColour(themed(0xff6a6c70));
          g.drawText(juce::String(row + 1), cell(row, 18, 26), juce::Justification::centred);
          auto track = bar(row);
          if (!exists) {
            // An empty slot: the faint outline of a row. The first one adds a routing.
            bool first = row == static_cast<int>(patch.routings.size());
            g.setColour(themed(0xff3a3c40));
            g.fillEllipse(cell(row, 10, 8).withSizeKeepingCentre(8.0f, 8.0f));
            g.setColour(first ? themed(0xff9a9ca0) : themed(0xff55585e));
            g.setFont(fonts::label(first ? 11.0f : 13.0f));
            g.drawText(first ? juce::String("+ ROUTING") : juce::String::fromUTF8("\xe2\x80\x94"), cell(row, 50, 170),
                       juce::Justification::centredLeft);
            g.setColour(themed(0x12bbbbbb));
            g.fillRoundedRectangle(track, 4.0f);
            continue;
          }
          const patch::Routing& routing = patch.routings[static_cast<size_t>(row)];
          juce::Colour colour = sourceColour(patch, routing.source);
          juce::Colour off = themed(0xff6a6c70);
          if (routing.id == selected) {
            g.setColour(colours::kDisplay);
            g.fillRoundedRectangle(line.reduced(0.0f, 0.5f), 3.0f);
            g.setColour(colour);
            g.fillRoundedRectangle(line.withWidth(2.0f).reduced(0.0f, 3.0f), 1.0f);
            g.setColour(themed(0xff6a6c70));
            g.drawText(juce::String(row + 1), cell(row, 18, 26), juce::Justification::centred);
          }
          g.setColour(routing.bypass ? themed(0xff55585e) : colour);
          g.fillEllipse(cell(row, 10, 8).withSizeKeepingCentre(8.0f, 8.0f));
          g.setFont(fonts::label(13.0f));
          g.setColour(routing.bypass ? off : colour);
          g.drawFittedText(sourceName(patch, routing.source), cell(row, 50, 176).toNearestInt(),
                           juce::Justification::centredLeft, 1, 0.8f);
          // Bipolar: a line with an arrow at each end. Stereo: two rings.
          {
            auto box = cell(row, 236, 32).withSizeKeepingCentre(14.0f, 14.0f);
            g.setColour(routing.bipolar ? colours::kModulation : themed(0xff55585e));
            juce::Path path;
            float cx = box.getCentreX();
            path.startNewSubPath(cx, box.getY());
            path.lineTo(cx, box.getBottom());
            path.startNewSubPath(cx - 3.0f, box.getY() + 3.0f);
            path.lineTo(cx, box.getY());
            path.lineTo(cx + 3.0f, box.getY() + 3.0f);
            path.startNewSubPath(cx - 3.0f, box.getBottom() - 3.0f);
            path.lineTo(cx, box.getBottom());
            path.lineTo(cx + 3.0f, box.getBottom() - 3.0f);
            path.startNewSubPath(cx - 4.0f, box.getCentreY());
            path.lineTo(cx + 4.0f, box.getCentreY());
            g.strokePath(path, juce::PathStrokeType(1.2f));
            auto rings = cell(row, 294, 32).withSizeKeepingCentre(14.0f, 14.0f);
            g.setColour(routing.stereo ? colours::kModulation : themed(0xff55585e));
            g.drawEllipse(rings.withWidth(8.0f).withSizeKeepingCentre(8.0f, 8.0f).withX(rings.getX()), 1.2f);
            g.drawEllipse(rings.withWidth(8.0f).withSizeKeepingCentre(8.0f, 8.0f).withX(rings.getRight() - 8.0f), 1.2f);
          }
          g.setColour(themed(0xff9a9ca0));
          g.drawText(juce::String(routing.power, 1), cell(row, 340, 52), juce::Justification::centred);
          // Amount: a bar that fills from the centre.
          g.setColour(themed(0x24bbbbbb));
          g.fillRoundedRectangle(track, 4.0f);
          float amount = juce::jlimit(-1.0f, 1.0f, routing.amount);
          float half = track.getWidth() * 0.5f;
          float from = amount < 0.0f ? track.getCentreX() + amount * half : track.getCentreX();
          g.setColour(routing.bypass ? themed(0xff55585e) : colour);
          if (std::abs(amount) > 0.001f)
            g.fillRoundedRectangle(from, track.getY(), std::abs(amount) * half, track.getHeight(), 4.0f);
          g.setColour(themed(0x73bbbbbb));
          g.fillRect(track.getCentreX() - 0.5f, track.getY() - 2.0f, 1.0f, track.getHeight() + 4.0f);
          // Live: how much of the amount the source is sending right now.
          float source = 0.0f;
          if (!routing.bypass && context_.liveOutput(routing.source, 0, source)) {
            float sent = (routing.bipolar ? source * 2.0f - 1.0f : source) * amount;
            float x = track.getCentreX() + juce::jlimit(-1.0f, 1.0f, sent) * half;
            g.setColour(colours::kBrightText);
            g.fillRoundedRectangle(x - 1.5f, track.getY() - 2.0f, 3.0f, track.getHeight() + 4.0f, 1.5f);
          }
          g.setColour(routing.bypass ? off : skin::kBodyText);
          juce::String percent = (amount < 0.0f ? juce::String::fromUTF8("\xe2\x88\x92") : juce::String()) +
              juce::String(juce::roundToInt(std::abs(amount) * 100.0f)) + "%";
          g.drawText(percent, cell(row, 614, 50), juce::Justification::centredRight);
          g.drawFittedText(targetName(patch, routing.target) + (routing.bypass ? "  (bypassed)" : ""),
                           cell(row, 678, 172).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
          g.setColour(themed(0xff6a6c70));
          g.setFont(fonts::label(15.0f));
          g.drawText(juce::String::fromUTF8("\xc3\x97"), cell(row, 856, 28), juce::Justification::centred);
          (void)u;
        }
      }

      void mouseDown(const juce::MouseEvent& event) override {
        const patch::Patch& patch = context_.patch();
        int row = event.y / kRowHeight;
        dragging_ = kNone;
        if (row == static_cast<int>(patch.routings.size())) {
          addRouting();
          return;
        }
        if (row < 0 || row > static_cast<int>(patch.routings.size()))
          return;
        patch::Routing routing = patch.routings[static_cast<size_t>(row)];
        if (selected != routing.id) {
          selected = routing.id;
          if (onSelect)
            onSelect();
          repaint();
        }
        std::string id = routing.id;
        UiContext& context = context_;
        auto change = [&context, id](std::function<void(patch::Routing&)> edit) {
          if (const patch::Routing* current = context.patch().findRouting(id)) {
            patch::Routing changed = *current;
            edit(changed);
            context.check(context.editor().setRouting(changed));
          }
        };
        switch (columnAt(event.position.x)) {
          case kDot: change([](patch::Routing& r) { r.bypass = !r.bypass; }); break;
          case kBipolar: change([](patch::Routing& r) { r.bipolar = !r.bipolar; }); break;
          case kStereo: change([](patch::Routing& r) { r.stereo = !r.stereo; }); break;
          case kSource: {
            juce::PopupMenu menu;
            addSourceItems(menu, patch, routing.source,
                           [change](const std::string& source) { change([source](patch::Routing& r) { r.source = source; }); });
            menu.showMenuAsync(juce::PopupMenu::Options());
            break;
          }
          case kTarget: {
            juce::PopupMenu menu;
            addTargetItems(menu, patch, routing.target, id,
                           [change](const std::string& target) { change([target](patch::Routing& r) { r.target = target; }); });
            menu.showMenuAsync(juce::PopupMenu::Options());
            break;
          }
          case kRemove:
            // A double-click's second press would remove the routing that moved up into this row.
            if (event.getNumberOfClicks() == 1)
              context_.check(context_.editor().removeRouting(id));
            break;
          case kPower:
          case kAmount:
            dragging_ = columnAt(event.position.x);
            drag_row_ = row;
            drag_start_ = routing.power;
            context_.editor().beginGesture();
            if (dragging_ == kAmount)
              setAmount(event.position.x);
            break;
          default: break;
        }
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        if (dragging_ == kAmount) {
          setAmount(event.position.x);
        } else if (dragging_ == kPower) {
          float power = juce::jlimit(-10.0f, 10.0f, drag_start_ - event.getDistanceFromDragStartY() * 0.05f);
          edit([power](patch::Routing& r) { r.power = power; });
        }
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (dragging_ != kNone)
          context_.editor().endGesture();
        dragging_ = kNone;
      }

      // Double-click returns the amount or the curve to its centre.
      void mouseDoubleClick(const juce::MouseEvent& event) override {
        drag_row_ = event.y / kRowHeight;
        Column column = columnAt(event.position.x);
        if (column == kAmount)
          edit([](patch::Routing& r) { r.amount = 0.0f; });
        else if (column == kPower)
          edit([](patch::Routing& r) { r.power = 0.0f; });
      }

    private:
      void edit(std::function<void(patch::Routing&)> apply) {
        const patch::Patch& patch = context_.patch();
        if (drag_row_ < 0 || drag_row_ >= static_cast<int>(patch.routings.size()))
          return;
        patch::Routing changed = patch.routings[static_cast<size_t>(drag_row_)];
        apply(changed);
        context_.editor().setRouting(changed);
        repaint();
      }

      void setAmount(float x) {
        auto track = bar(drag_row_);
        float amount = juce::jlimit(-1.0f, 1.0f, (x - track.getCentreX()) / (track.getWidth() * 0.5f));
        // Near the centre it snaps to zero.
        if (std::abs(amount) < 0.02f)
          amount = 0.0f;
        edit([amount](patch::Routing& r) { r.amount = amount; });
      }

      // A source, then a destination, then the routing exists.
      void addRouting() {
        juce::PopupMenu menu;
        juce::Component::SafePointer<Table> safe(this);
        addSourceItems(menu, context_.patch(), {}, [safe](const std::string& source) {
          if (safe == nullptr)
            return;
          juce::PopupMenu targets;
          targets.addSectionHeader("Destination");
          addTargetItems(targets, safe->context_.patch(), {}, {}, [safe, source](const std::string& target) {
            if (safe == nullptr)
              return;
            std::string id = safe->context_.editor().addRouting(source, target, 0.5f);
            if (safe->context_.check(!id.empty())) {
              safe->selected = id;
              if (safe->onSelect)
                safe->onSelect();
            }
          });
          targets.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(safe.getComponent()));
        });
        menu.showMenuAsync(juce::PopupMenu::Options());
      }

      UiContext& context_;
      Column dragging_ = kNone;
      int drag_row_ = -1;
      float drag_start_ = 0.0f;
  };

  // ---------------------------------------------------------------- remap curve

  class MatrixPage::Remap : public juce::Component {
    public:
      explicit Remap(UiContext& context) : context_(context) { line_.initLinear(); }

      std::string routing_id;

      juce::Rectangle<float> display() const {
        return getLocalBounds().toFloat().withTrimmedTop(40.0f).withTrimmedBottom(90.0f).reduced(16.0f, 0.0f);
      }
      juce::Rectangle<float> tools() const {
        return getLocalBounds().toFloat().removeFromBottom(62.0f).reduced(16.0f, 0.0f);
      }
      // Tool cells: shape (with arrows), grid x, grid y, smooth, reset.
      juce::Rectangle<float> tool(int index) const {
        auto row = tools();
        float widths[] = { 0.36f, 0.14f, 0.14f, 0.16f, 0.2f };
        float x = row.getX();
        for (int i = 0; i < index; ++i)
          x += row.getWidth() * widths[i];
        return { x, row.getY(), row.getWidth() * widths[index], row.getHeight() };
      }

      void paint(juce::Graphics& g) override {
        const patch::Patch& patch = context_.patch();
        const patch::Routing* routing = patch.findRouting(routing_id);
        g.setFont(fonts::label(11.0f));
        g.setColour(themed(0xff9a9ca0));
        g.drawText("REMAP", 16, 8, 60, 20, juce::Justification::centredLeft);
        auto area = display();
        // The curve's display is a well in a two-tone theme (its own colours until the labels).
        std::optional<ScopedSurface> well;
        if (themeHasSurfaces())
          well.emplace(Surface::kDisplay);
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(area, 7.0f);
        if (!routing) {
          g.setColour(themed(0xff6a6c70));
          g.setFont(fonts::label(13.0f));
          g.drawText("Select a routing to shape how its source is mapped", area, juce::Justification::centred);
          return;
        }
        juce::Colour colour = sourceColour(patch, routing->source);
        juce::String source = sourceName(patch, routing->source);
        g.setFont(fonts::label(13.0f));
        g.setColour(colour);
        int source_width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), source)) + 4;
        g.drawText(source, 76, 8, source_width, 20, juce::Justification::centredLeft);
        g.setColour(themed(0xff6a6c70));
        g.drawText(juce::String::fromUTF8("\xe2\x86\x92"), 76 + source_width, 8, 22, 20, juce::Justification::centred);
        g.setColour(skin::kBodyText);
        g.drawFittedText(targetName(patch, routing->target), 76 + source_width + 24, 8,
                         std::max(10, getWidth() - 116 - source_width), 20, juce::Justification::centredLeft, 1, 0.75f);

        load(*routing);
        g.setColour(themed(0x1abbbbbb));
        for (int i = 1; i < grid_x_; ++i)
          g.fillRect(area.getX() + area.getWidth() * i / grid_x_, area.getY(), 1.0f, area.getHeight());
        for (int i = 1; i < grid_y_; ++i)
          g.fillRect(area.getX(), area.getY() + area.getHeight() * i / grid_y_, area.getWidth(), 1.0f);
        juce::Path curve;
        for (int i = 0; i <= 256; ++i) {
          float phase = i / 256.0f;
          auto at = toScreen({ phase, 1.0f - line_.valueAtPhase(phase) });
          if (i == 0)
            curve.startNewSubPath(at);
          else
            curve.lineTo(at);
        }
        {
          juce::Graphics::ScopedSaveState state(g);
          juce::Path clip;
          clip.addRoundedRectangle(area, 7.0f);
          g.reduceClipRegion(clip);
          juce::Path fill(curve);
          fill.lineTo(area.getRight(), area.getBottom());
          fill.lineTo(area.getX(), area.getBottom());
          fill.closeSubPath();
          g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.4f), 0.0f, area.getY(), colour.withAlpha(0.0f), 0.0f,
                                                 area.getBottom(), false));
          g.fillPath(fill);
          g.setColour(colour);
          g.strokePath(curve, juce::PathStrokeType(1.5f));
        }
        for (int i = 0; i < line_.getNumPoints(); ++i) {
          auto at = toScreen(line_.getPoint(i));
          g.setColour(skin::kBody);
          g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre(at));
          g.setColour(colour);
          g.drawEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre(at), 1.5f);
        }
        well.reset();
        g.setFont(fonts::label(10.0f));
        g.setColour(themed(0xff9a9ca0));
        g.drawText("SOURCE IN", area.withY(area.getBottom() + 4.0f).withHeight(14.0f), juce::Justification::centredLeft);
        g.drawText("FULL", area.withY(area.getBottom() + 4.0f).withHeight(14.0f), juce::Justification::centredRight);

        // Tools.
        auto value = [&](int index, const juce::String& text, const juce::String& label, juce::Colour ink) {
          auto box = tool(index);
          g.setFont(fonts::label(13.0f));
          g.setColour(ink);
          g.drawText(text, box.withHeight(box.getHeight() * 0.5f), juce::Justification::centred);
          g.setFont(fonts::label(11.0f));
          g.setColour(skin::kBodyText);
          g.drawText(label, box.withTrimmedTop(box.getHeight() * 0.5f), juce::Justification::centred);
        };
        auto shape = tool(0);
        auto top = shape.withHeight(shape.getHeight() * 0.5f);
        skin::drawChevron(g, top.removeFromLeft(top.getHeight()).reduced(5.0f), false, colours::kText, true);
        skin::drawChevron(g, top.removeFromRight(top.getHeight()).reduced(5.0f), true, colours::kText, true);
        value(0, shapeName().toUpperCase(), "SHAPE", skin::kBodyText);
        value(1, juce::String(grid_x_), "GRID X", skin::kBodyText);
        value(2, juce::String(grid_y_), "GRID Y", skin::kBodyText);
        value(3, line_.smooth() ? "ON" : "OFF", "SMOOTH", line_.smooth() ? colours::kModulation : themed(0xff9a9ca0));
        g.setFont(fonts::label(11.0f));
        g.setColour(skin::kBodyText);
        g.drawText("RESET", tool(4), juce::Justification::centred);
      }

      void mouseDown(const juce::MouseEvent& event) override {
        const patch::Routing* routing = context_.patch().findRouting(routing_id);
        dragging_ = -1;
        grid_drag_ = 0;
        if (!routing)
          return;
        load(*routing);
        if (display().expanded(6.0f).contains(event.position)) {
          dragging_ = pointAt(event.position);
          if (dragging_ >= 0 && event.mods.isPopupMenu()) {
            removePoint(dragging_);
            dragging_ = -1;
            return;
          }
          if (dragging_ >= 0)
            context_.editor().beginGesture();
          return;
        }
        for (int index = 0; index < 5; ++index) {
          auto box = tool(index);
          if (!box.contains(event.position))
            continue;
          if (index == 0) {
            stepShape(event.position.x < box.getCentreX() ? -1 : 1);
          } else if (index == 1 || index == 2) {
            grid_drag_ = index;
            grid_start_ = index == 1 ? grid_x_ : grid_y_;
          } else if (index == 3) {
            line_.setSmooth(!line_.smooth());
            save();
          } else {
            setMap(json());
          }
        }
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        if (grid_drag_ != 0) {
          int value = juce::jlimit(1, 16, grid_start_ - event.getDistanceFromDragStartY() / 8);
          (grid_drag_ == 1 ? grid_x_ : grid_y_) = value;
          repaint();
          return;
        }
        if (dragging_ < 0)
          return;
        auto point = snap(fromScreen(event.position));
        int last = line_.getNumPoints() - 1;
        // The ends stay at the edges; the others stay between their neighbours.
        if (dragging_ == 0)
          point.first = 0.0f;
        else if (dragging_ == last)
          point.first = 1.0f;
        else
          point.first = juce::jlimit(line_.getPoint(dragging_ - 1).first, line_.getPoint(dragging_ + 1).first, point.first);
        line_.setPoint(dragging_, point);
        save();
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (dragging_ >= 0)
          context_.editor().endGesture();
        dragging_ = -1;
        grid_drag_ = 0;
      }

      // Double-click: on a point removes it, elsewhere adds one.
      void mouseDoubleClick(const juce::MouseEvent& event) override {
        const patch::Routing* routing = context_.patch().findRouting(routing_id);
        if (!routing || !display().contains(event.position))
          return;
        load(*routing);
        int hit = pointAt(event.position);
        if (hit >= 0) {
          removePoint(hit);
          return;
        }
        if (line_.getNumPoints() >= LineGenerator::kMaxPoints)
          return;
        auto point = snap(fromScreen(event.position));
        int index = 0;
        while (index < line_.getNumPoints() && line_.getPoint(index).first < point.first)
          ++index;
        line_.addPoint(index, point);
        save();
      }

    private:
      juce::Point<float> toScreen(std::pair<float, float> point) const {
        auto area = display();
        return { area.getX() + point.first * area.getWidth(), area.getY() + point.second * area.getHeight() };
      }
      std::pair<float, float> fromScreen(juce::Point<float> at) const {
        auto area = display();
        return { juce::jlimit(0.0f, 1.0f, (at.x - area.getX()) / area.getWidth()),
                 juce::jlimit(0.0f, 1.0f, (at.y - area.getY()) / area.getHeight()) };
      }
      // Points settle on a grid line when they come close to one.
      std::pair<float, float> snap(std::pair<float, float> point) const {
        auto settle = [](float value, int grid) {
          float nearest = std::round(value * grid) / grid;
          return std::abs(nearest - value) < 0.02f ? nearest : value;
        };
        return { settle(point.first, grid_x_), settle(point.second, grid_y_) };
      }
      int pointAt(juce::Point<float> at) const {
        for (int i = 0; i < line_.getNumPoints(); ++i)
          if (toScreen(line_.getPoint(i)).getDistanceFrom(at) < 9.0f)
            return i;
        return -1;
      }
      void removePoint(int index) {
        if (index <= 0 || index >= line_.getNumPoints() - 1)
          return; // the ends stay
        line_.removePoint(index);
        save();
      }
      void load(const patch::Routing& routing) {
        if (routing.map.is_null() || !LineGenerator::isValidJson(routing.map))
          line_.initLinear();
        else
          line_.jsonToState(routing.map);
        line_.render();
      }
      void save() {
        line_.render();
        setMap(line_.stateToJson());
      }
      void setMap(json map) {
        if (const patch::Routing* current = context_.patch().findRouting(routing_id)) {
          patch::Routing changed = *current;
          changed.map = std::move(map);
          context_.check(context_.editor().setRouting(changed));
        }
        repaint();
      }
      juce::String shapeName() const {
        if (shape_ >= 0)
          return kShapes[shape_];
        return line_.linear() ? "Linear" : "Custom";
      }
      void stepShape(int direction) {
        int count = 5;
        shape_ = shape_ < 0 ? (direction > 0 ? 0 : count - 1) : (shape_ + direction + count) % count;
        bool smooth = false;
        switch (shape_) {
          case 0: line_.initLinear(); break;
          case 1:
            line_.initLinear();
            smooth = true; // the smoothed line is an S
            break;
          case 2: line_.initSawDown(); break;
          case 3: line_.initTriangle(); break;
          default: line_.initSquare(); break;
        }
        line_.setSmooth(smooth);
        int chosen = shape_;
        save();
        shape_ = chosen;
      }

      static constexpr const char* kShapes[] = { "Linear", "S Curve", "Inverted", "Triangle", "Square" };
      UiContext& context_;
      LineGenerator line_;
      int dragging_ = -1;
      int grid_x_ = 8;
      int grid_y_ = 4;
      int grid_drag_ = 0;
      int grid_start_ = 0;
      int shape_ = -1;
  };

  // ---------------------------------------------------------------- page

  MatrixPage::MatrixPage(UiContext& context) : context_(context) {
    table_ = std::make_unique<Table>(context);
    remap_ = std::make_unique<Remap>(context);
    table_->onSelect = [this] {
      remap_->routing_id = table_->selected;
      remap_->repaint();
    };
    view_.setViewedComponent(table_.get(), false);
    view_.setScrollBarsShown(true, false);
    view_.setScrollBarThickness(6);
    addAndMakeVisible(view_);
    addAndMakeVisible(*remap_);
    refresh();
  }

  MatrixPage::~MatrixPage() = default;

  void MatrixPage::refresh() {
    const patch::Patch& patch = context_.patch();
    // The selection follows the patch: a removed routing hands over to the first one.
    if (!patch.findRouting(table_->selected))
      table_->selected = patch.routings.empty() ? std::string() : patch.routings[0].id;
    remap_->routing_id = table_->selected;
    resized();
    table_->repaint();
    remap_->repaint();
  }

  void MatrixPage::animate() {
    // The rows' live ticks: repainted when what they show changes. A source that runs with no
    // voice (a global LFO, a macro) moves its tick with no note held, too.
    std::vector<float> shown;
    for (const patch::Routing& routing : context_.patch().routings) {
      float source = -2.0f; // not live
      if (!routing.bypass)
        context_.liveOutput(routing.source, 0, source);
      shown.push_back(source);
    }
    if (shown != live_shown_)
      table_->repaint();
    live_shown_ = std::move(shown);
  }

  void MatrixPage::resized() {
    auto bounds = getLocalBounds().reduced(3);
    remap_box_ = bounds.removeFromRight(juce::jlimit(320, 520, bounds.getWidth() * 35 / 100));
    bounds.removeFromRight(3);
    table_box_ = bounds;
    remap_->setBounds(remap_box_);
    auto rows = table_box_.reduced(6, 0).withTrimmedTop(36).withTrimmedBottom(4);
    view_.setBounds(rows);
    int width = rows.getWidth() - (table_->preferredHeight() > rows.getHeight() ? 6 : 0);
    table_->setSize(std::max(1, width), std::max(table_->preferredHeight(), rows.getHeight()));
  }

  void MatrixPage::paint(juce::Graphics& g) {
    drawSectionBox(g, table_box_.toFloat());
    drawSectionBox(g, remap_box_.toFloat());
    // Column headings, in the table's units.
    auto rows = table_box_.reduced(6, 0);
    float u = table_->getWidth() / kRowUnits;
    g.setFont(fonts::label(11.0f));
    g.setColour(themed(0xff9a9ca0));
    auto heading = [&](const char* text, float x, float w, juce::Justification where) {
      g.drawText(text, juce::Rectangle<float>(rows.getX() + x * u, table_box_.getY() + 8.0f, w * u, 20.0f), where);
    };
    heading("#", 18, 26, juce::Justification::centred);
    heading("SOURCE", 50, 170, juce::Justification::centredLeft);
    heading("BIPOLAR", 222, 60, juce::Justification::centred);
    heading("STEREO", 280, 60, juce::Justification::centred);
    heading("CURVE", 340, 52, juce::Justification::centred);
    heading("AMOUNT", 408, 200, juce::Justification::centredLeft);
    heading("DESTINATION", 678, 172, juce::Justification::centredLeft);
    g.setColour(themed(0xff3a3c40));
    g.fillRect(rows.getX() + 4, table_box_.getY() + 32, rows.getWidth() - 8, 1);
  }
} // namespace modulith::ui2
