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

#include "wavetable_editor.h"

#include "shape_library.h"

#include "file_source.h"
#include "frequency_filter_modifier.h"
#include "line_generator.h"
#include "phase_modifier.h"
#include "slew_limit_modifier.h"
#include "wave_fold_modifier.h"
#include "wave_frame.h"
#include "wave_line_source.h"
#include "wave_source.h"
#include "wave_warp_modifier.h"
#include "wave_window_modifier.h"
#include "wavetable_component.h"
#include "wavetable_group.h"

namespace modulith::ui2 {
  namespace {
    using Factory = WavetableComponentFactory;
    constexpr int kLastFrame = kNumOscillatorWaveFrames - 1;
    constexpr int kWaveSize = WaveFrame::kWaveformSize;

    bool isSource(Factory::ComponentType type) {
      return type < Factory::kBeginModifierTypes;
    }

    juce::Colour componentColour(Factory::ComponentType type) {
      return isSource(type) ? colours::kAccent : colours::kModulation;
    }

    juce::Path wavePath(const float* samples, int size, juce::Rectangle<float> area) {
      juce::Path path;
      float mid = area.getCentreY();
      float half = area.getHeight() * 0.5f;
      int points = std::min(size, juce::roundToInt(area.getWidth() * 2.0f));
      for (int i = 0; i <= points; ++i) {
        int index = std::min(size - 1, i * size / std::max(1, points));
        float x = area.getX() + area.getWidth() * i / static_cast<float>(points);
        float y = mid - juce::jlimit(-1.0f, 1.0f, samples[index]) * half;
        if (i == 0)
          path.startNewSubPath(x, y);
        else
          path.lineTo(x, y);
      }
      return path;
    }

    void drawGrid(juce::Graphics& g, juce::Rectangle<float> area) {
      g.setColour(colours::kBackground);
      g.fillRect(area);
      g.setColour(colours::kOutline.withAlpha(0.6f));
      for (int i = 1; i < 8; ++i)
        g.drawVerticalLine(juce::roundToInt(area.getX() + area.getWidth() * i / 8.0f), area.getY(), area.getBottom());
      g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());
    }
  } // namespace

  // ---------------------------------------------------------------- tracks

  // The bottom half: one row per component, its name on the left and its keyframes on a lane
  // to the right; "+ Add Modifier" under each source's components and "+ Add Source" last.
  // The lanes share one time axis (frames 0 to 256), which also carries the frame cursor.
  class WavetableEditor::Tracks : public juce::Component {
    public:
      static constexpr int kRow = 21;
      static constexpr int kTop = 22; // the ruler above the first row
      enum Kind { kComponent, kAddModifier, kAddSource };
      struct Row {
          Kind kind;
          int group;
          int component;
      };

      explicit Tracks(WavetableEditor& editor) : editor_(editor) { }

      void refresh() {
        rows_.clear();
        WavetableCreator& creator = editor_.creator();
        for (int g = 0; g < creator.numGroups(); ++g) {
          for (int c = 0; c < creator.getGroup(g)->numComponents(); ++c)
            rows_.push_back({ kComponent, g, c });
          rows_.push_back({ kAddModifier, g, -1 });
        }
        rows_.push_back({ kAddSource, -1, -1 });
        repaint();
      }
      int preferredHeight() const { return kTop + static_cast<int>(rows_.size()) * kRow + 12; }

      void paint(juce::Graphics& g) override {
        auto lanes = laneArea();
        // The time grid: a line every four frames, a firmer one every sixteen.
        for (int frame = 0; frame <= kLastFrame; frame += 4) {
          bool major = frame % 16 == 0;
          g.setColour(themed(major ? 0x16bbbbbb : 0x0cbbbbbb));
          g.fillRect(toX(frame), major ? 4.0f : 12.0f, 1.0f, getHeight() - (major ? 4.0f : 12.0f));
        }
        // The gutters at each end of the lanes.
        g.setColour(themed(0x0cbbbbbb));
        g.fillRect(static_cast<float>(labelWidth()), 0.0f, lanes.getX() - labelWidth(), static_cast<float>(getHeight()));
        g.fillRect(lanes.getRight(), 0.0f, getWidth() - lanes.getRight(), static_cast<float>(getHeight()));

        for (size_t r = 0; r < rows_.size(); ++r) {
          const Row& row = rows_[r];
          auto line = rowArea(static_cast<int>(r));
          float indent = row.kind == kAddModifier ? 38.0f : 18.0f;
          auto label = line.withLeft(indent).withRight(static_cast<float>(labelWidth()));
          juce::Path pill;
          pill.addRoundedRectangle(label.getX(), label.getY(), label.getWidth(), label.getHeight(), 9.0f, 9.0f, true, false, true,
                                   false);
          bool selected = row.kind == kComponent && row.group == editor_.group_ && row.component == editor_.component_;
          g.setColour(themed(selected ? 0xff3a3d42 : 0xff32353a));
          g.fillPath(pill);
          g.setFont(fonts::label(13.5f));
          if (row.kind != kComponent) {
            g.setColour(colours::kAccent);
            auto text = label.withTrimmedLeft(10.0f);
            g.setFont(fonts::light(16.0f));
            g.drawText("+", text.removeFromLeft(14.0f), juce::Justification::centred);
            g.setFont(fonts::label(13.5f));
            g.drawText(row.kind == kAddModifier ? "Add Modifier" : "Add Source", text.withTrimmedLeft(6.0f),
                       juce::Justification::centredLeft);
            continue;
          }
          WavetableComponent* item = editor_.creator().getGroup(row.group)->getComponent(row.component);
          juce::Colour colour = componentColour(item->getType());
          g.setColour(selected ? colours::kBrightText : skin::kBodyText);
          g.drawText(Factory::getComponentName(item->getType()), label.withTrimmedLeft(9.0f).withTrimmedRight(26.0f),
                     juce::Justification::centredLeft);
          // The row's menu.
          auto menu = menuArea(static_cast<int>(r));
          g.setColour(skin::kBodyText);
          for (float at : { 0.3f, 0.5f, 0.7f })
            g.fillRect(menu.getX(), menu.getY() + menu.getHeight() * at - 0.5f, menu.getWidth(), 1.0f);
          // The lane, tinted in the component's colour, with its keyframes.
          g.setColour(colour.withAlpha(0.13f));
          g.fillRect(line.withLeft(static_cast<float>(labelWidth())));
          if (!item->hasKeyframes())
            continue;
          for (int k = 0; k < item->numFrames(); ++k) {
            float x = toX(item->getFrameAt(k)->position());
            bool current = selected && k == editor_.selectedKeyframeIndex();
            float size = 8.5f;
            juce::Path diamond;
            diamond.startNewSubPath(x - size, line.getCentreY());
            diamond.lineTo(x, line.getCentreY() - size);
            diamond.lineTo(x + size, line.getCentreY());
            diamond.lineTo(x, line.getCentreY() + size);
            diamond.closeSubPath();
            g.setColour(current ? colour.brighter(0.25f) : colour.withMultipliedBrightness(0.8f));
            g.fillPath(diamond);
          }
        }
        // The frame cursor.
        g.setColour(themed(0x50ffffff));
        g.fillRect(toX(editor_.frame()), 0.0f, 1.0f, static_cast<float>(getHeight()));
      }

      void mouseDown(const juce::MouseEvent& event) override {
        dragging_ = -1;
        moved_ = false;
        int index = rowAt(event.y);
        const Row* row = index >= 0 ? &rows_[static_cast<size_t>(index)] : nullptr;
        if (event.x < labelWidth()) {
          if (!row)
            return;
          if (row->kind == kAddSource) {
            editor_.showAddMenu(false);
          } else if (row->kind == kAddModifier) {
            editor_.group_ = row->group;
            editor_.showAddMenu(true);
          } else {
            if (row->group != editor_.group_ || row->component != editor_.component_)
              editor_.select(row->group, row->component);
            if (event.mods.isPopupMenu() || menuArea(index).expanded(5.0f).contains(event.position))
              showRowMenu(*row);
          }
          return;
        }
        // On the lanes: a row's keyframes, else the frame cursor.
        if (!row || row->kind != kComponent) {
          editor_.setFrame(toFrame(event.position.x));
          return;
        }
        if (row->group != editor_.group_ || row->component != editor_.component_)
          editor_.select(row->group, row->component);
        WavetableComponent* component = editor_.selectedComponent();
        int hit = component && component->hasKeyframes() ? keyframeAt(event.position.x) : -1;
        if (event.mods.isPopupMenu()) {
          if (hit >= 0 && component->numFrames() > 1) {
            component->remove(component->getFrameAt(hit));
            editor_.selectKeyframe(std::max(0, hit - 1));
            editor_.edited(true);
          }
          return;
        }
        if (hit >= 0) {
          dragging_ = hit;
          editor_.selectKeyframe(hit);
          editor_.setFrame(component->getFrameAt(hit)->position());
        } else {
          editor_.setFrame(toFrame(event.position.x));
        }
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        if (event.getMouseDownX() < labelWidth())
          return;
        WavetableComponent* component = editor_.selectedComponent();
        int frame = toFrame(event.position.x);
        if (dragging_ < 0 || component == nullptr) {
          editor_.setFrame(frame);
          return;
        }
        WavetableKeyframe* keyframe = component->getFrameAt(dragging_);
        if (keyframe->position() == frame || hasKeyframeAt(*component, frame))
          return;
        keyframe->setPosition(frame);
        component->reposition(keyframe);
        dragging_ = component->indexOf(keyframe);
        moved_ = true;
        editor_.selectKeyframe(dragging_);
        editor_.setFrame(frame);
        editor_.edited(false);
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (dragging_ >= 0 && moved_)
          editor_.edited(true);
        dragging_ = -1;
      }

      // Double-click on a lane adds a keyframe there.
      void mouseDoubleClick(const juce::MouseEvent& event) override {
        int index = rowAt(event.y);
        if (index < 0 || rows_[static_cast<size_t>(index)].kind != kComponent || event.x < labelWidth())
          return;
        WavetableComponent* component = editor_.selectedComponent();
        if (component == nullptr || !component->hasKeyframes())
          return;
        int frame = toFrame(event.position.x);
        if (hasKeyframeAt(*component, frame))
          return;
        // The new keyframe starts as what the component renders there now.
        std::unique_ptr<WavetableKeyframe> value(component->createKeyframe(frame));
        value->setOwner(component);
        component->interpolate(value.get(), static_cast<float>(frame));
        WavetableKeyframe* keyframe = component->insertNewKeyframe(frame);
        keyframe->copy(value.get());
        keyframe->setPosition(frame);
        editor_.selectKeyframe(component->indexOf(keyframe));
        editor_.setFrame(frame);
        editor_.edited(true);
      }

    private:
      int labelWidth() const { return juce::jlimit(180, 300, getWidth() * 254 / 1000); }
      juce::Rectangle<float> laneArea() const {
        return { labelWidth() + 10.0f, 0.0f, std::max(10.0f, getWidth() - labelWidth() - 20.0f), static_cast<float>(getHeight()) };
      }
      juce::Rectangle<float> rowArea(int row) const {
        return { 0.0f, static_cast<float>(kTop + row * kRow), static_cast<float>(getWidth()), kRow - 1.0f };
      }
      juce::Rectangle<float> menuArea(int row) const {
        auto line = rowArea(row);
        return juce::Rectangle<float>(labelWidth() - 18.0f, line.getY(), 12.0f, line.getHeight()).reduced(0.0f, 3.0f);
      }
      int rowAt(int y) const {
        int row = (y - kTop) / kRow;
        return y >= kTop && row < static_cast<int>(rows_.size()) ? row : -1;
      }
      float toX(int frame) const {
        auto area = laneArea();
        return area.getX() + area.getWidth() * frame / static_cast<float>(kLastFrame);
      }
      int toFrame(float x) const {
        auto area = laneArea();
        return juce::jlimit(0, kLastFrame, juce::roundToInt((x - area.getX()) / area.getWidth() * kLastFrame));
      }
      int keyframeAt(float x) const {
        WavetableComponent* component = editor_.selectedComponent();
        int best = -1;
        float best_distance = 9.0f;
        for (int i = 0; component && i < component->numFrames(); ++i) {
          float distance = std::abs(toX(component->getFrameAt(i)->position()) - x);
          if (distance < best_distance) {
            best_distance = distance;
            best = i;
          }
        }
        return best;
      }
      static bool hasKeyframeAt(WavetableComponent& component, int frame) {
        for (int i = 0; i < component.numFrames(); ++i) {
          if (component.getFrameAt(i)->position() == frame)
            return true;
        }
        return false;
      }
      void showRowMenu(const Row& row) {
        juce::PopupMenu menu;
        WavetableEditor& editor = editor_;
        int group = row.group, component = row.component;
        int count = editor.creator().getGroup(group)->numComponents();
        menu.addItem("Move Up", component > 0, false, [&editor, group, component] { editor.moveComponent(group, component, -1); });
        menu.addItem("Move Down", component < count - 1, false,
                     [&editor, group, component] { editor.moveComponent(group, component, 1); });
        bool last = count == 1 && editor.creator().numGroups() == 1;
        menu.addItem("Remove", !last, false, [&editor, group, component] { editor.removeComponent(group, component); });
        menu.addSeparator();
        menu.addItem("Move Source Up", group > 0, false, [&editor, group] { editor.moveGroup(group, -1); });
        menu.addItem("Move Source Down", group < editor.creator().numGroups() - 1, false,
                     [&editor, group] { editor.moveGroup(group, 1); });
        menu.addItem("Remove Source and Its Modifiers", editor.creator().numGroups() > 1, false,
                     [&editor, group] { editor.removeGroup(group); });
        menu.showMenuAsync(juce::PopupMenu::Options());
      }

      WavetableEditor& editor_;
      std::vector<Row> rows_;
      int dragging_ = -1;
      bool moved_ = false;
  };

  // ---------------------------------------------------------------- wave view

  // The rendered frame at the cursor; for a wave source, its selected keyframe drawn over it
  // and editable with the mouse.
  class WavetableEditor::WaveView : public juce::Component {
    public:
      explicit WaveView(WavetableEditor& editor) : editor_(editor) { }

      void paint(juce::Graphics& g) override {
        auto area = plot();
        const float* rendered = editor_.wavetable().getBuffer(editor_.frame());
        WaveFrame* frame = editableFrame();
        // What is edited (a wave source's keyframe) is drawn filled; when that differs from
        // what the whole chain renders at the cursor, the rendered wave shows faintly behind.
        if (frame) {
          g.setColour(themed(0x40bbbbbb));
          g.strokePath(wavePath(rendered, kWaveSize, area), juce::PathStrokeType(1.0f));
        }
        juce::Path wave = wavePath(frame ? frame->time_domain : rendered, kWaveSize, area);
        juce::Path region(wave);
        region.lineTo(area.getRight(), area.getCentreY());
        region.lineTo(area.getX(), area.getCentreY());
        region.closeSubPath();
        {
          juce::Graphics::ScopedSaveState state(g);
          g.reduceClipRegion(region);
          juce::Colour strong = colours::kAccent.withAlpha(0.3f), none = colours::kAccent.withAlpha(0.02f);
          g.setGradientFill(juce::ColourGradient(strong, 0.0f, area.getY(), none, 0.0f, area.getCentreY(), false));
          g.fillRect(area.withBottom(area.getCentreY()));
          g.setGradientFill(juce::ColourGradient(none, 0.0f, area.getCentreY(), strong, 0.0f, area.getBottom(), false));
          g.fillRect(area.withTop(area.getCentreY()));
        }
        g.setColour(colours::kAccent);
        g.strokePath(wave, juce::PathStrokeType(1.5f));
      }

      void mouseDown(const juce::MouseEvent& event) override {
        last_ = event.position;
        draw(event.position, event.position);
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        draw(last_, event.position);
        last_ = event.position;
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (editableFrame())
          editor_.edited(true);
      }

    private:
      juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(1.0f, 2.0f); }

      WaveFrame* editableFrame() const {
        WavetableComponent* component = editor_.selectedComponent();
        if (!component || component->getType() != Factory::kWaveSource)
          return nullptr;
        auto* keyframe = dynamic_cast<WaveSourceKeyframe*>(editor_.selectedKeyframe());
        return keyframe ? keyframe->wave_frame() : nullptr;
      }

      void draw(juce::Point<float> from, juce::Point<float> to) {
        WaveFrame* frame = editableFrame();
        if (!frame)
          return;
        auto area = plot();
        auto index = [&](float x) {
          return juce::jlimit(0, kWaveSize - 1, juce::roundToInt((x - area.getX()) / area.getWidth() * (kWaveSize - 1)));
        };
        auto value = [&](float y) { return juce::jlimit(-1.0f, 1.0f, (area.getCentreY() - y) / (area.getHeight() * 0.5f)); };
        int start = index(from.x);
        int end = index(to.x);
        float start_value = value(from.y);
        float end_value = value(to.y);
        if (start > end) {
          std::swap(start, end);
          std::swap(start_value, end_value);
        }
        for (int i = start; i <= end; ++i) {
          float t = end == start ? 1.0f : (i - start) / static_cast<float>(end - start);
          frame->time_domain[i] = start_value + (end_value - start_value) * t;
        }
        frame->toFrequencyDomain();
        editor_.edited(false);
      }

      WavetableEditor& editor_;
      juce::Point<float> last_;
  };

  // ---------------------------------------------------------------- line view

  // A line source keyframe: drag its points (the ends stay at the edges).
  class WavetableEditor::LineView : public juce::Component {
    public:
      explicit LineView(WavetableEditor& editor) : editor_(editor) { }

      void paint(juce::Graphics& g) override {
        auto area = plot();
        drawGrid(g, area);
        g.setColour(colours::kDimText.withAlpha(0.6f));
        g.strokePath(wavePath(editor_.wavetable().getBuffer(editor_.frame()), kWaveSize, area), juce::PathStrokeType(1.0f));
        LineGenerator* line = lineGenerator();
        if (!line)
          return;
        juce::Path path;
        for (int i = 0; i < line->getNumPoints(); ++i) {
          auto point = toScreen(line->getPoint(i));
          if (i == 0)
            path.startNewSubPath(point);
          else
            path.lineTo(point);
        }
        g.setColour(colours::kAccent);
        g.strokePath(path, juce::PathStrokeType(2.0f));
        for (int i = 0; i < line->getNumPoints(); ++i) {
          auto point = toScreen(line->getPoint(i));
          g.setColour(i == dragging_ ? colours::kText : colours::kAccent);
          g.fillEllipse(point.x - 5.0f, point.y - 5.0f, 10.0f, 10.0f);
        }
      }

      void mouseDown(const juce::MouseEvent& event) override {
        dragging_ = -1;
        LineGenerator* line = lineGenerator();
        float best = 12.0f;
        for (int i = 0; line && i < line->getNumPoints(); ++i) {
          float distance = toScreen(line->getPoint(i)).getDistanceFrom(event.position);
          if (distance < best) {
            best = distance;
            dragging_ = i;
          }
        }
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        LineGenerator* line = lineGenerator();
        if (!line || dragging_ < 0)
          return;
        auto area = plot();
        float x = juce::jlimit(0.0f, 1.0f, (event.position.x - area.getX()) / area.getWidth());
        float y = juce::jlimit(0.0f, 1.0f, (event.position.y - area.getY()) / area.getHeight());
        int last = line->getNumPoints() - 1;
        if (dragging_ == 0)
          x = 0.0f;
        else if (dragging_ == last)
          x = 1.0f;
        else
          x = juce::jlimit(line->getPoint(dragging_ - 1).first, line->getPoint(dragging_ + 1).first, x);
        line->setPoint(dragging_, { x, y });
        line->render();
        editor_.edited(false);
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (dragging_ >= 0)
          editor_.edited(true);
        dragging_ = -1;
        repaint();
      }

    private:
      juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(12.0f); }
      juce::Point<float> toScreen(std::pair<float, float> point) const {
        auto area = plot();
        return { area.getX() + point.first * area.getWidth(), area.getY() + point.second * area.getHeight() };
      }
      LineGenerator* lineGenerator() const {
        auto* keyframe = dynamic_cast<WaveLineSource::WaveLineSourceKeyframe*>(editor_.selectedKeyframe());
        return keyframe ? keyframe->getLineGenerator() : nullptr;
      }

      WavetableEditor& editor_;
      int dragging_ = -1;
  };

  // ---------------------------------------------------------------- audio view

  // An audio file source: the loaded audio with the selected keyframe's window; drag to move
  // the window.
  class WavetableEditor::AudioView : public juce::Component {
    public:
      explicit AudioView(WavetableEditor& editor) : editor_(editor) { }

      void paint(juce::Graphics& g) override {
        auto area = getLocalBounds().toFloat().reduced(8.0f);
        drawGrid(g, area);
        FileSource* source = fileSource();
        if (!source)
          return;
        const FileSource::SampleBuffer* buffer = source->buffer();
        if (buffer->size <= 0 || !buffer->data) {
          g.setColour(colours::kDimText);
          g.setFont(juce::Font(juce::FontOptions(14.0f)));
          g.drawText("No audio yet: use Load Audio below", area, juce::Justification::centred);
          return;
        }
        const float* data = source->getDataBuffer();
        int width = juce::roundToInt(area.getWidth());
        g.setColour(colours::kAccent.withAlpha(0.7f));
        for (int x = 0; x < width; ++x) {
          int from = x * buffer->size / width;
          int to = std::max(from + 1, (x + 1) * buffer->size / width);
          float low = 0.0f;
          float high = 0.0f;
          for (int i = from; i < to && i < buffer->size; ++i) {
            low = std::min(low, data[i]);
            high = std::max(high, data[i]);
          }
          float mid = area.getCentreY();
          float half = area.getHeight() * 0.5f;
          g.drawVerticalLine(juce::roundToInt(area.getX()) + x, mid - high * half, mid - low * half + 1.0f);
        }
        if (auto* keyframe = dynamic_cast<FileSource::FileSourceKeyframe*>(editor_.selectedKeyframe())) {
          float start = static_cast<float>(keyframe->getStartPosition() / buffer->size);
          float size = static_cast<float>(source->getWindowSize() / buffer->size);
          auto window = juce::Rectangle<float>(area.getX() + start * area.getWidth(), area.getY(),
                                               std::max(2.0f, size * area.getWidth()), area.getHeight());
          g.setColour(colours::kModulation.withAlpha(0.25f));
          g.fillRect(window);
          g.setColour(colours::kModulation);
          g.drawRect(window, 1.5f);
        }
      }

      void mouseDown(const juce::MouseEvent& event) override { last_x_ = event.position.x; }

      void mouseDrag(const juce::MouseEvent& event) override {
        FileSource* source = fileSource();
        auto* keyframe = dynamic_cast<FileSource::FileSourceKeyframe*>(editor_.selectedKeyframe());
        if (!source || !keyframe || source->buffer()->size <= 0)
          return;
        double samples_per_pixel = source->buffer()->size / std::max(1.0, getWidth() - 16.0);
        double start = keyframe->getStartPosition() + (event.position.x - last_x_) * samples_per_pixel;
        last_x_ = event.position.x;
        double limit = std::max(0.0, source->buffer()->size - source->getWindowSize());
        keyframe->setStartPosition(juce::jlimit(0.0, limit, start));
        editor_.edited(false);
      }

      void mouseUp(const juce::MouseEvent&) override { editor_.edited(true); }

    private:
      FileSource* fileSource() const { return dynamic_cast<FileSource*>(editor_.selectedComponent()); }

      WavetableEditor& editor_;
      float last_x_ = 0.0f;
  };

  // ---------------------------------------------------------------- frame strip

  // Every eighth rendered frame as a thumbnail; click one to move the cursor there.
  // The frame as harmonics: a row of amplitude bars over a row of phase bars. With a wave
  // source's keyframe selected the bars are that keyframe's and can be drawn on; otherwise
  // they show what the whole chain renders at the frame cursor.
  class WavetableEditor::Spectrum : public juce::Component {
    public:
      // The reference's bar scaling: heights are square roots, and "power scale" also
      // multiplies by harmonic number over 5 so a natural 1/n roll-off reads level.
      static constexpr float kScaleConstant = 5.0f;
      static constexpr int kMaxBars = WaveFrame::kWaveformSize / 2;

      explicit Spectrum(WavetableEditor& editor) : editor_(editor) { }

      bool power_scale = true;
      int zoom = 8; // 1, 2, 4, 8 or 16: how much of the harmonic series is spread across

      int bars() const { return std::max(16, kMaxBars / zoom); }

      void paint(juce::Graphics& g) override {
        WaveFrame* frame = source();
        bool editable = editableFrame() != nullptr;
        juce::Colour bar = colours::kAccent.withMultipliedBrightness(0.55f).withAlpha(editable ? 0.9f : 0.55f);
        int count = bars();
        auto amplitudes = amplitudeArea(), phases = phaseArea();
        float step = amplitudes.getWidth() / count;
        g.setColour(bar);
        for (int index = 1; index <= count; ++index) {
          std::complex<float> value = frame->frequency_domain[index];
          float x = amplitudes.getX() + (index - 1) * step;
          float width = std::max(1.0f, step - (step > 3.0f ? 1.0f : 0.0f));
          float level = toHeight(std::abs(value) / WaveFrame::kWaveformSize, index);
          if (level > 0.004f)
            g.fillRect(x, amplitudes.getBottom() - level * amplitudes.getHeight(), width, level * amplitudes.getHeight());
          // Phase: -pi at the floor, +pi at the top.
          float phase = (std::arg(value) / juce::MathConstants<float>::pi) * 0.5f + 0.5f;
          g.fillRect(x, phases.getBottom() - phase * phases.getHeight(), width, phase * phases.getHeight());
        }
      }

      void mouseDown(const juce::MouseEvent& event) override {
        row_ = amplitudeArea().expanded(0.0f, 4.0f).contains(event.position) ? 0 : phaseArea().expanded(0.0f, 4.0f).contains(event.position) ? 1 : -1;
        last_ = event.position;
        if (row_ < 0 || !editableFrame())
          return;
        if (event.mods.isPopupMenu()) {
          showClearMenu(indexAt(event.position.x));
          row_ = -1;
          return;
        }
        draw(event.position, event.position);
      }

      void mouseDrag(const juce::MouseEvent& event) override {
        if (row_ < 0 || !editableFrame())
          return;
        draw(last_, event.position);
        last_ = event.position;
      }

      void mouseUp(const juce::MouseEvent&) override {
        if (row_ >= 0 && editableFrame())
          editor_.edited(true);
        row_ = -1;
      }

    private:
      juce::Rectangle<float> amplitudeArea() const {
        auto bounds = getLocalBounds().toFloat().withTrimmedLeft(14.0f);
        return bounds.removeFromTop(bounds.getHeight() * 0.62f);
      }
      juce::Rectangle<float> phaseArea() const {
        auto bounds = getLocalBounds().toFloat().withTrimmedLeft(14.0f);
        return bounds.removeFromBottom(bounds.getHeight() * 0.31f);
      }
      // Amplitude (as a fraction of full scale) to a bar's height, and back.
      float toHeight(float amplitude, int index) const {
        float value = amplitude;
        if (power_scale)
          value *= std::max(index, 1) / kScaleConstant;
        return juce::jlimit(0.0f, 1.0f, std::sqrt(std::max(0.0f, value)));
      }
      float toAmplitude(float height, int index) const {
        float value = height * height;
        if (power_scale)
          value /= std::max(index, 1) / kScaleConstant;
        return value;
      }
      int indexAt(float x) const {
        auto area = amplitudeArea();
        return juce::jlimit(1, bars(), 1 + static_cast<int>((x - area.getX()) / area.getWidth() * bars()));
      }

      // The selected wave source keyframe's frame, when there is one to edit.
      WaveFrame* editableFrame() const {
        WavetableComponent* component = editor_.selectedComponent();
        if (!component || component->getType() != Factory::kWaveSource)
          return nullptr;
        auto* keyframe = dynamic_cast<WaveSourceKeyframe*>(editor_.selectedKeyframe());
        return keyframe ? keyframe->wave_frame() : nullptr;
      }
      // What the bars show: that keyframe, else the rendered frame at the cursor.
      WaveFrame* source() {
        if (WaveFrame* frame = editableFrame())
          return frame;
        const float* rendered = editor_.wavetable().getBuffer(editor_.frame());
        for (int i = 0; i < kWaveSize; ++i)
          rendered_.time_domain[i] = rendered[i];
        rendered_.toFrequencyDomain();
        return &rendered_;
      }

      void setBar(WaveFrame& frame, int index, int row, float height) {
        std::complex<float> value = frame.frequency_domain[index];
        float amplitude = std::abs(value), phase = std::arg(value);
        if (row == 0)
          amplitude = toAmplitude(juce::jlimit(0.0f, 1.0f, height), index) * WaveFrame::kWaveformSize;
        else
          phase = (juce::jlimit(0.0f, 1.0f, height) * 2.0f - 1.0f) * juce::MathConstants<float>::pi;
        frame.frequency_domain[index] = std::polar(amplitude, phase);
      }

      // Sets every bar between two mouse positions, sliding the height between them.
      void draw(juce::Point<float> from, juce::Point<float> to) {
        WaveFrame* frame = editableFrame();
        if (!frame)
          return;
        auto area = row_ == 0 ? amplitudeArea() : phaseArea();
        auto height = [&](float y) { return (area.getBottom() - y) / area.getHeight(); };
        int start = indexAt(from.x), end = indexAt(to.x);
        float start_height = height(from.y), end_height = height(to.y);
        if (start > end) {
          std::swap(start, end);
          std::swap(start_height, end_height);
        }
        for (int index = start; index <= end; ++index) {
          float t = end == start ? 1.0f : (index - start) / static_cast<float>(end - start);
          setBar(*frame, index, row_, start_height + (end_height - start_height) * t);
        }
        frame->toTimeDomain();
        editor_.edited(false);
      }

      void showClearMenu(int at) {
        juce::PopupMenu menu;
        int row = row_;
        juce::Component::SafePointer<Spectrum> safe(this);
        auto item = [&](const char* name, std::function<bool(int)> which, bool random = false) {
          menu.addItem(name, [safe, row, at, which, random] {
            WaveFrame* frame = safe != nullptr ? safe->editableFrame() : nullptr;
            if (!frame)
              return;
            juce::Random generator;
            for (int index = 1; index <= kMaxBars - 1; ++index) {
              if (!which(index - at))
                continue;
              // Cleared amplitudes are silent; cleared phases rest a quarter turn back.
              float height = random ? generator.nextFloat() : (row == 0 ? 0.0f : 0.25f);
              safe->setBar(*frame, index, row, height);
            }
            frame->toTimeDomain();
            safe->editor_.edited(true);
          });
        };
        item("Clear", [](int) { return true; });
        item("Clear Left", [](int offset) { return offset < 0; });
        item("Clear Right", [](int offset) { return offset > 0; });
        int base = at;
        item("Clear Odd", [base](int offset) { return (offset + base) % 2 == 1; });
        item("Clear Even", [base](int offset) { return (offset + base) % 2 == 0; });
        item("Randomize", [](int) { return true; }, true);
        menu.showMenuAsync(juce::PopupMenu::Options());
      }

      WavetableEditor& editor_;
      WaveFrame rendered_;
      int row_ = -1;
      juce::Point<float> last_;
  };

  // ---------------------------------------------------------------- controls

  struct WavetableEditor::ControlSpec {
      enum Kind {
        kSlider,
        kChoice,
        kToggle,
        kButton
      };
      Kind kind = kSlider;
      juce::String name;
      double min = 0.0;
      double max = 1.0;
      double step = 0.0;
      double reset = 0.0;
      juce::StringArray choices;
      std::function<double()> get;
      std::function<void(double)> set;
      // Choices that rebuild the controls (interpolation, sizes).
      bool restructure = false;
  };

  // ---------------------------------------------------------------- editor

  WavetableEditor::WavetableEditor(UiContext& context, std::string oscillator_id) :
      context_(context), oscillator_id_(std::move(oscillator_id)), wavetable_(kNumOscillatorWaveFrames),
      creator_(&wavetable_) {
    tracks_ = std::make_unique<Tracks>(*this);
    wave_view_ = std::make_unique<WaveView>(*this);
    line_view_ = std::make_unique<LineView>(*this);
    audio_view_ = std::make_unique<AudioView>(*this);
    spectrum_ = std::make_unique<Spectrum>(*this);
    tracks_view_.setViewedComponent(tracks_.get(), false);
    tracks_view_.setScrollBarsShown(true, false);
    tracks_view_.setScrollBarThickness(6);
    tracks_view_.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, themed(0x50bbbbbb));
    addAndMakeVisible(tracks_view_);
    addChildComponent(*wave_view_);
    addChildComponent(*line_view_);
    addChildComponent(*audio_view_);
    addAndMakeVisible(*spectrum_);
    addAndMakeVisible(controls_);

    menu_.setTooltip("Wavetable menu");
    menu_.onClick = [this] {
      juce::PopupMenu menu;
      menu.addSectionHeader(title_.getText());
      menu.addItem("Init Wavetable", [this] {
        creator_.init();
        group_ = component_ = keyframe_ = 0;
        edited(true);
        structureChanged();
      });
      menu.addItem("Close", [this] {
        if (onClose)
          onClose();
      });
      menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menu_));
    };
    addAndMakeVisible(menu_);

    setWantsKeyboardFocus(true);
    loadFromPatch();
  }

  WavetableEditor::~WavetableEditor() {
    stopTimer();
    if (pending_)
      commit();
    if (in_gesture_)
      context_.editor().endGesture();
  }

  WavetableComponent* WavetableEditor::selectedComponent() const {
    if (group_ < 0 || group_ >= creator_.numGroups())
      return nullptr;
    WavetableGroup* group = creator_.getGroup(group_);
    if (component_ < 0 || component_ >= group->numComponents())
      return nullptr;
    return group->getComponent(component_);
  }

  WavetableKeyframe* WavetableEditor::selectedKeyframe() const {
    WavetableComponent* component = selectedComponent();
    if (!component || keyframe_ < 0 || keyframe_ >= component->numFrames())
      return nullptr;
    return component->getFrameAt(keyframe_);
  }

  void WavetableEditor::setFrame(int frame) {
    frame_ = juce::jlimit(0, kLastFrame, frame);
    repaint();
  }

  void WavetableEditor::selectKeyframe(int index) {
    if (index == keyframe_ && selectedKeyframe() == controls_keyframe_)
      return;
    keyframe_ = index;
    buildControls();
    repaint();
  }

  void WavetableEditor::select(int group, int component) {
    group_ = group;
    component_ = component;
    keyframe_ = 0;
    if (WavetableKeyframe* keyframe = selectedKeyframe())
      setFrame(keyframe->position());
    structureChanged();
  }

  bool WavetableEditor::patchChanged() {
    const patch::Module* module = context_.patch().findModule(oscillator_id_);
    // An oscillator's wavetable, or a Table Shaper's or Table Filter's table.
    if (!module || (module->type != "gen.wavetable" && module->type.find(".table") == std::string::npos))
      return false;
    if (!pending_ && module->state != committed_)
      loadFromPatch();
    title_.setText(juce::String(module->name), juce::dontSendNotification);
    return true;
  }

  void WavetableEditor::loadFromPatch() {
    const patch::Module* module = context_.patch().findModule(oscillator_id_);
    if (!module)
      return;
    title_.setText(juce::String(module->name), juce::dontSendNotification);
    try {
      // A table effect with no table of its own plays our default curves or responses.
      std::optional<patch::json> fallback;
      if (module->state.is_null() && module->type.find(".table") != std::string::npos) {
        patch::LibraryKind kind = module->type.find("tablefilter") != std::string::npos ? patch::LibraryKind::kFilters : patch::LibraryKind::kCurves;
        fallback = patch::factoryTableState(kind, patch::defaultTableId(kind));
      }
      if (fallback && fallback->is_object())
        creator_.jsonToState(*fallback);
      else if (module->state.is_null())
        creator_.init();
      else
        creator_.jsonToState(module->state);
    } catch (const std::exception&) {
      creator_.init();
    }
    creator_.render();
    committed_ = module->state;
    if (!selectedComponent()) {
      group_ = 0;
      component_ = 0;
    }
    WavetableComponent* component = selectedComponent();
    if (component && keyframe_ >= component->numFrames())
      keyframe_ = 0;
    setFrame(frame_);
    structureChanged();
  }

  void WavetableEditor::edited(bool final) {
    creator_.render();
    repaint();
    if (!in_gesture_) {
      context_.editor().beginGesture();
      in_gesture_ = true;
    }
    pending_ = true;
    if (final) {
      commit();
      context_.editor().endGesture();
      in_gesture_ = false;
    } else if (!isTimerRunning()) {
      startTimerHz(15);
    }
  }

  void WavetableEditor::commit() {
    pending_ = false;
    committed_ = creator_.stateToJson();
    context_.check(context_.editor().setState(oscillator_id_, committed_));
  }

  void WavetableEditor::timerCallback() {
    if (pending_)
      commit();
    else
      stopTimer();
  }

  void WavetableEditor::structureChanged() {
    tracks_->refresh();
    WavetableComponent* component = selectedComponent();
    Factory::ComponentType type = component ? component->getType() : Factory::kWaveSource;
    wave_view_->setVisible(type != Factory::kLineSource && type != Factory::kFileSource);
    line_view_->setVisible(type == Factory::kLineSource);
    audio_view_->setVisible(type == Factory::kFileSource);
    buildControls();
    resized();
    repaint();
  }

  void WavetableEditor::addControl(const ControlSpec& spec) {
    // The controls wear the editor's theme: its knob, quiet text, and the accent colour.
    const juce::Colour ink = skin::kBodyText;
    const juce::Colour quiet = themed(0xff9a9ca0);
    const juce::Colour edge = themed(0xff3a3c40);
    std::shared_ptr<ControlSpec> shared = std::make_shared<ControlSpec>(spec);
    auto holder = std::make_unique<juce::Component>();
    holder->setSize(spec.kind == ControlSpec::kChoice ? 150 : (spec.kind == ControlSpec::kSlider ? 86 : 110), 84);
    auto label = std::make_unique<juce::Label>(juce::String(), spec.name.toUpperCase());
    label->setFont(fonts::label(11.0f));
    label->setColour(juce::Label::textColourId, quiet);
    label->setJustificationType(juce::Justification::centred);
    label->setBounds(0, 66, holder->getWidth(), 16);
    holder->addAndMakeVisible(*label);

    std::unique_ptr<juce::Component> control;
    if (spec.kind == ControlSpec::kSlider) {
      // The knob with its value underneath, then its name.
      auto slider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
      slider->setLookAndFeel(&knob_look_);
      slider->setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
      slider->setRange(spec.min, spec.max, spec.step);
      slider->setValue(spec.get(), juce::dontSendNotification);
      slider->setDoubleClickReturnValue(true, spec.reset);
      slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 15);
      slider->setNumDecimalPlacesToDisplay(spec.step >= 1.0 ? 0 : (spec.max - spec.min > 50.0 ? 1 : 2));
      slider->setColour(juce::Slider::rotarySliderFillColourId, colours::kAccent);
      slider->setColour(juce::Slider::textBoxTextColourId, ink);
      slider->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
      slider->setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
      slider->setColour(juce::Slider::textBoxHighlightColourId, colours::kAccent.withAlpha(0.4f));
      juce::Slider* raw = slider.get();
      slider->onValueChange = [this, shared, raw] {
        shared->set(raw->getValue());
        edited(!raw->isMouseButtonDown());
      };
      slider->onDragEnd = [this] { edited(true); };
      slider->setBounds(0, 0, holder->getWidth(), 66);
      control = std::move(slider);
    } else if (spec.kind == ControlSpec::kChoice) {
      auto combo = std::make_unique<juce::ComboBox>();
      combo->addItemList(spec.choices, 1);
      combo->setSelectedItemIndex(static_cast<int>(spec.get()), juce::dontSendNotification);
      combo->setColour(juce::ComboBox::backgroundColourId, colours::kDisplay);
      combo->setColour(juce::ComboBox::outlineColourId, edge);
      combo->setColour(juce::ComboBox::textColourId, ink);
      combo->setColour(juce::ComboBox::arrowColourId, quiet);
      juce::ComboBox* raw = combo.get();
      combo->onChange = [this, shared, raw] {
        shared->set(raw->getSelectedItemIndex());
        edited(true);
        if (shared->restructure)
          juce::MessageManager::callAsync([safe = juce::Component::SafePointer<WavetableEditor>(this)] {
            if (safe != nullptr)
              safe->buildControls();
          });
      };
      combo->setBounds(4, 22, holder->getWidth() - 8, 26);
      control = std::move(combo);
    } else if (spec.kind == ControlSpec::kToggle) {
      // A word that lights in the accent colour when on.
      auto toggle = std::make_unique<juce::TextButton>();
      toggle->setClickingTogglesState(true);
      toggle->setToggleState(spec.get() > 0.5, juce::dontSendNotification);
      toggle->setButtonText(toggle->getToggleState() ? "ON" : "OFF");
      toggle->setColour(juce::TextButton::buttonColourId, colours::kDisplay);
      toggle->setColour(juce::TextButton::buttonOnColourId, colours::kDisplay);
      toggle->setColour(juce::TextButton::textColourOffId, quiet);
      toggle->setColour(juce::TextButton::textColourOnId, colours::kModulation);
      toggle->setColour(juce::ComboBox::outlineColourId, edge);
      juce::TextButton* raw = toggle.get();
      toggle->onClick = [this, shared, raw] {
        raw->setButtonText(raw->getToggleState() ? "ON" : "OFF");
        shared->set(raw->getToggleState() ? 1.0 : 0.0);
        edited(true);
      };
      toggle->setBounds(24, 22, holder->getWidth() - 48, 26);
      control = std::move(toggle);
    } else {
      label->setText({}, juce::dontSendNotification);
      auto button = std::make_unique<juce::TextButton>(spec.name);
      button->setColour(juce::TextButton::buttonColourId, colours::kDisplay);
      button->setColour(juce::TextButton::textColourOffId, ink);
      button->setColour(juce::ComboBox::outlineColourId, edge);
      button->onClick = [shared] { shared->set(1.0); };
      button->setBounds(4, 22, holder->getWidth() - 8, 26);
      control = std::move(button);
    }
    holder->addAndMakeVisible(*control);
    control_items_.push_back(std::move(label));
    control_items_.push_back(std::move(control));
    controls_.addAndMakeVisible(*holder);
    control_items_.push_back(std::move(holder));
  }

  void WavetableEditor::buildControls() {
    control_items_.clear();
    WavetableComponent* component = selectedComponent();
    WavetableKeyframe* keyframe = selectedKeyframe();
    controls_keyframe_ = keyframe;
    if (!component) {
      resized();
      return;
    }
    Factory::ComponentType type = component->getType();
    ControlSpec spec;

    // Interpolation between keyframes.
    if (type == Factory::kWaveSource) {
      auto* source = static_cast<WaveSource*>(component);
      spec = {};
      spec.kind = ControlSpec::kChoice;
      spec.name = "Interpolation";
      spec.choices = { "None", "Waveform Blend", "Spectral Blend", "Smooth Waveform Blend", "Smooth Spectral Blend" };
      spec.get = [source] {
        int style = source->getInterpolationStyle();
        if (style == WavetableComponent::kNone)
          return 0.0;
        return static_cast<double>(2 * style - 1 + (source->getInterpolationMode() == WaveSource::kFrequency ? 1 : 0));
      };
      spec.set = [source](double value) {
        int index = static_cast<int>(value);
        auto style = static_cast<WavetableComponent::InterpolationStyle>((index + 1) / 2);
        source->setInterpolationStyle(style);
        source->setInterpolationMode(index > 0 && (index + 1) % 2 ? WaveSource::kFrequency : WaveSource::kTime);
      };
      addControl(spec);
    } else if (component->hasKeyframes()) {
      spec = {};
      spec.kind = ControlSpec::kChoice;
      spec.name = "Interpolation";
      spec.choices = { "None", "Linear", "Smooth" };
      spec.get = [component] { return static_cast<double>(component->getInterpolationStyle()); };
      spec.set = [component](double value) {
        component->setInterpolationStyle(static_cast<WavetableComponent::InterpolationStyle>(static_cast<int>(value)));
      };
      addControl(spec);
    }

    auto slider = [&](const juce::String& name, double min, double max, double reset, std::function<double()> get,
                      std::function<void(double)> set, double step = 0.0) {
      ControlSpec item;
      item.name = name;
      item.min = min;
      item.max = max;
      item.reset = reset;
      item.step = step;
      item.get = std::move(get);
      item.set = std::move(set);
      addControl(item);
    };
    auto choice = [&](const juce::String& name, juce::StringArray choices, std::function<double()> get,
                      std::function<void(double)> set) {
      ControlSpec item;
      item.kind = ControlSpec::kChoice;
      item.name = name;
      item.choices = std::move(choices);
      item.get = std::move(get);
      item.set = std::move(set);
      addControl(item);
    };
    auto toggle = [&](const juce::String& name, std::function<double()> get, std::function<void(double)> set) {
      ControlSpec item;
      item.kind = ControlSpec::kToggle;
      item.name = name;
      item.get = std::move(get);
      item.set = std::move(set);
      addControl(item);
    };

    switch (type) {
      case Factory::kWaveSource: {
        auto* frame_keyframe = dynamic_cast<WaveSourceKeyframe*>(keyframe);
        if (!frame_keyframe)
          break;
        ControlSpec shapes;
        shapes.kind = ControlSpec::kChoice;
        shapes.name = "Load Shape";
        shapes.choices = { "Choose...", "Sine", "Saturated Sine", "Triangle", "Square", "Pulse", "Saw", "Silence" };
        shapes.get = [] { return 0.0; };
        shapes.restructure = true;
        shapes.set = [frame_keyframe](double value) {
          int index = static_cast<int>(value);
          WaveFrame* frame = frame_keyframe->wave_frame();
          if (index >= 1 && index <= PredefinedWaveFrames::kNumShapes)
            frame->copy(PredefinedWaveFrames::getWaveFrame(static_cast<PredefinedWaveFrames::Shape>(index - 1)));
          else if (index == PredefinedWaveFrames::kNumShapes + 1) {
            frame->clear();
            frame->toFrequencyDomain();
          }
        };
        addControl(shapes);
        break;
      }
      case Factory::kLineSource: {
        auto* line_source = static_cast<WaveLineSource*>(component);
        if (auto* line_keyframe = dynamic_cast<WaveLineSource::WaveLineSourceKeyframe*>(keyframe))
          slider("Pull Power", 0.0, 5.0, 0.0, [line_keyframe] { return line_keyframe->getPullPower(); },
                 [line_keyframe](double value) { line_keyframe->setPullPower(static_cast<float>(value)); });
        slider("Points", 2, LineGenerator::kMaxPoints, WaveLineSource::kDefaultLinePoints,
               [line_source] { return static_cast<double>(line_source->numPoints()); },
               [line_source](double value) { line_source->setNumPoints(static_cast<int>(value)); }, 1.0);
        break;
      }
      case Factory::kFileSource: {
        auto* file_source = static_cast<FileSource*>(component);
        ControlSpec load;
        load.kind = ControlSpec::kButton;
        load.name = "Load Audio";
        load.get = [] { return 0.0; };
        load.set = [this](double) { loadAudioIntoFileSource(); };
        addControl(load);
        double size = std::max(1, file_source->buffer()->size);
        if (auto* file_keyframe = dynamic_cast<FileSource::FileSourceKeyframe*>(keyframe)) {
          slider("Start", 0.0, std::max(1.0, size - file_source->getWindowSize()), 0.0,
                 [file_keyframe] { return file_keyframe->getStartPosition(); },
                 [file_keyframe](double value) { file_keyframe->setStartPosition(value); }, 1.0);
          slider("Window Fade", 0.0, 1.0, 1.0, [file_keyframe] { return file_keyframe->getWindowFade(); },
                 [file_keyframe](double value) { file_keyframe->setWindowFade(value); });
        }
        slider("Window Size", 1.0, 9999.9, kWaveSize, [file_source] { return file_source->getWindowSize(); },
               [file_source](double value) { file_source->setWindowSize(value); }, 0.1);
        choice("Blend", { "File Blend", "None", "Time", "Spectral" },
               [file_source] { return static_cast<double>(file_source->getFadeStyle()); },
               [file_source](double value) {
                 file_source->setFadeStyle(static_cast<FileSource::FadeStyle>(static_cast<int>(value)));
               });
        choice("Phase", { "None", "Clear", "Vocode" },
               [file_source] { return static_cast<double>(file_source->getPhaseStyle()); },
               [file_source](double value) {
                 file_source->setPhaseStyle(static_cast<FileSource::PhaseStyle>(static_cast<int>(value)));
               });
        toggle("Normalize", [file_source] { return file_source->getNormalizeGain() ? 1.0 : 0.0; },
               [file_source](double value) { file_source->setNormalizeGain(value > 0.5); });
        break;
      }
      case Factory::kPhaseModifier: {
        auto* modifier = static_cast<PhaseModifier*>(component);
        if (auto* phase = dynamic_cast<PhaseModifier::PhaseModifierKeyframe*>(keyframe)) {
          slider("Phase", 0.0, 360.0, 0.0, [phase] { return phase->getPhase() * 360.0 / (2.0 * kPi); },
                 [phase](double value) { phase->setPhase(static_cast<float>(value * 2.0 * kPi / 360.0)); });
          slider("Mix", 0.0, 1.0, 1.0, [phase] { return phase->getMix(); },
                 [phase](double value) { phase->setMix(static_cast<float>(value)); });
        }
        choice("Style", { "Normal", "+Even/-Odd", "Harmonic", "Harm +Even/-Odd", "Clear" },
               [modifier] { return static_cast<double>(modifier->getPhaseStyle()); },
               [modifier](double value) {
                 modifier->setPhaseStyle(static_cast<PhaseModifier::PhaseStyle>(static_cast<int>(value)));
               });
        break;
      }
      case Factory::kWaveWindow: {
        auto* modifier = static_cast<WaveWindowModifier*>(component);
        if (auto* window = dynamic_cast<WaveWindowModifier::WaveWindowModifierKeyframe*>(keyframe)) {
          slider("Left", 0.0, 1.0, 0.0, [window] { return window->getLeft(); },
                 [window](double value) { window->setLeft(static_cast<float>(value)); });
          slider("Right", 0.0, 1.0, 1.0, [window] { return window->getRight(); },
                 [window](double value) { window->setRight(static_cast<float>(value)); });
        }
        choice("Shape", { "Raised Cos", "Half Sin", "Linear", "Square", "Wiggle" },
               [modifier] { return static_cast<double>(modifier->getWindowShape()); },
               [modifier](double value) {
                 modifier->setWindowShape(static_cast<WaveWindowModifier::WindowShape>(static_cast<int>(value)));
               });
        break;
      }
      case Factory::kFrequencyFilter: {
        auto* modifier = static_cast<FrequencyFilterModifier*>(component);
        choice("Style", { "Low Pass", "Band Pass", "High Pass", "Comb" },
               [modifier] { return static_cast<double>(modifier->getStyle()); },
               [modifier](double value) {
                 modifier->setStyle(static_cast<FrequencyFilterModifier::FilterStyle>(static_cast<int>(value)));
               });
        if (auto* filter = dynamic_cast<FrequencyFilterModifier::FrequencyFilterModifierKeyframe*>(keyframe)) {
          slider("Cutoff", 0.0, WaveFrame::kWaveformBits - 1, 4.0, [filter] { return filter->getCutoff(); },
                 [filter](double value) { filter->setCutoff(static_cast<float>(value)); });
          slider("Shape", 0.0, 1.0, 0.5, [filter] { return filter->getShape(); },
                 [filter](double value) { filter->setShape(static_cast<float>(value)); });
        }
        toggle("Normalize", [modifier] { return modifier->getNormalize() ? 1.0 : 0.0; },
               [modifier](double value) { modifier->setNormalize(value > 0.5); });
        break;
      }
      case Factory::kSlewLimiter: {
        if (auto* slew = dynamic_cast<SlewLimitModifier::SlewLimitModifierKeyframe*>(keyframe)) {
          slider("Up Slew", 0.0, 1.0, 0.0, [slew] { return slew->getSlewUpLimit(); },
                 [slew](double value) { slew->setSlewUpLimit(static_cast<float>(value)); });
          slider("Down Slew", 0.0, 1.0, 0.0, [slew] { return slew->getSlewDownLimit(); },
                 [slew](double value) { slew->setSlewDownLimit(static_cast<float>(value)); });
        }
        break;
      }
      case Factory::kWaveFolder: {
        if (auto* fold = dynamic_cast<WaveFoldModifier::WaveFoldModifierKeyframe*>(keyframe))
          slider("Fold Boost", 1.0, 32.0, 1.0, [fold] { return fold->getWaveFoldBoost(); },
                 [fold](double value) { fold->setWaveFoldBoost(static_cast<float>(value)); });
        break;
      }
      case Factory::kWaveWarp: {
        auto* modifier = static_cast<WaveWarpModifier*>(component);
        if (auto* warp = dynamic_cast<WaveWarpModifier::WaveWarpModifierKeyframe*>(keyframe)) {
          slider("Horizontal", -20.0, 20.0, 0.0, [warp] { return warp->getHorizontalPower(); },
                 [warp](double value) { warp->setHorizontalPower(static_cast<float>(value)); });
          slider("Vertical", -20.0, 20.0, 0.0, [warp] { return warp->getVerticalPower(); },
                 [warp](double value) { warp->setVerticalPower(static_cast<float>(value)); });
        }
        toggle("H Asymmetric", [modifier] { return modifier->getHorizontalAsymmetric() ? 1.0 : 0.0; },
               [modifier](double value) { modifier->setHorizontalAsymmetric(value > 0.5); });
        toggle("V Asymmetric", [modifier] { return modifier->getVerticalAsymmetric() ? 1.0 : 0.0; },
               [modifier](double value) { modifier->setVerticalAsymmetric(value > 0.5); });
        break;
      }
      default:
        break;
    }
    resized();
  }

  void WavetableEditor::loadAudioIntoFileSource() {
    chooser_ = std::make_unique<juce::FileChooser>("Load audio for the file source", juce::File(),
                                                   "*.wav;*.aif;*.aiff;*.flac");
    juce::Component::SafePointer<WavetableEditor> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe](const juce::FileChooser& chooser) {
                            juce::File file = chooser.getResult();
                            if (safe == nullptr || file == juce::File())
                              return;
                            auto* source = dynamic_cast<FileSource*>(safe->selectedComponent());
                            if (!source)
                              return;
                            juce::AudioFormatManager formats;
                            formats.registerBasicFormats();
                            std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
                            if (!reader) {
                              if (safe->context_.report)
                                safe->context_.report("Could not read " + file.getFileName().toStdString());
                              return;
                            }
                            int samples = static_cast<int>(
                                std::min<juce::int64>(reader->lengthInSamples, FileSource::kMaxFileSourceSamples));
                            juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), samples);
                            reader->read(&buffer, 0, samples, 0, true, true);
                            std::vector<float> mono(samples, 0.0f);
                            for (int channel = 0; channel < buffer.getNumChannels(); ++channel) {
                              const float* data = buffer.getReadPointer(channel);
                              for (int i = 0; i < samples; ++i)
                                mono[i] += data[i] / buffer.getNumChannels();
                            }
                            source->loadBuffer(mono.data(), samples, static_cast<int>(reader->sampleRate));
                            source->detectPitch();
                            double limit = std::max(0.0, samples - source->getWindowSize());
                            for (int i = 0; i < source->numFrames(); ++i) {
                              auto* keyframe = source->getKeyframe(i);
                              keyframe->setStartPosition(std::min(keyframe->getStartPosition(), limit));
                            }
                            safe->edited(true);
                            safe->buildControls();
                          });
  }

  void WavetableEditor::showAddMenu(bool modifier) {
    juce::PopupMenu menu;
    if (modifier) {
      for (int i = 0; i < Factory::numModifierTypes(); ++i) {
        Factory::ComponentType type = Factory::getModifierType(i);
        menu.addItem(Factory::getComponentName(type), selectedComponent() != nullptr, false,
                     [this, i] { addModifier(i); });
      }
    } else {
      for (int i = 0; i < Factory::numSourceTypes(); ++i)
        menu.addItem(Factory::getComponentName(Factory::getSourceType(i)), [this, i] { addSource(i); });
    }
    menu.showMenuAsync(juce::PopupMenu::Options());
  }

  void WavetableEditor::addSource(int type) {
    WavetableComponent* component = Factory::createComponent(Factory::getSourceType(type));
    component->insertNewKeyframe(0);
    auto* group = new WavetableGroup();
    group->addComponent(component);
    creator_.addGroup(group);
    group_ = creator_.numGroups() - 1;
    component_ = 0;
    keyframe_ = 0;
    edited(true);
    structureChanged();
  }

  void WavetableEditor::addModifier(int type) {
    if (group_ < 0 || group_ >= creator_.numGroups())
      return;
    WavetableComponent* component = Factory::createComponent(Factory::getModifierType(type));
    component->insertNewKeyframe(0);
    WavetableGroup* group = creator_.getGroup(group_);
    group->addComponent(component);
    component_ = group->numComponents() - 1;
    keyframe_ = 0;
    edited(true);
    structureChanged();
  }

  void WavetableEditor::removeComponent(int group, int component) {
    WavetableGroup* item = creator_.getGroup(group);
    item->removeComponent(component);
    if (item->numComponents() == 0 && creator_.numGroups() > 1)
      creator_.removeGroup(group);
    group_ = std::min(group, creator_.numGroups() - 1);
    component_ = std::max(0, std::min(component, creator_.getGroup(group_)->numComponents() - 1));
    keyframe_ = 0;
    edited(true);
    structureChanged();
  }

  void WavetableEditor::moveComponent(int group, int component, int direction) {
    WavetableGroup* item = creator_.getGroup(group);
    if (direction < 0)
      item->moveUp(component);
    else
      item->moveDown(component);
    group_ = group;
    component_ = juce::jlimit(0, item->numComponents() - 1, component + direction);
    edited(true);
    structureChanged();
  }

  void WavetableEditor::removeGroup(int group) {
    if (creator_.numGroups() <= 1)
      return;
    creator_.removeGroup(group);
    group_ = std::min(group, creator_.numGroups() - 1);
    component_ = 0;
    keyframe_ = 0;
    edited(true);
    structureChanged();
  }

  void WavetableEditor::moveGroup(int group, int direction) {
    if (direction < 0)
      creator_.moveUp(group);
    else
      creator_.moveDown(group);
    group_ = juce::jlimit(0, creator_.numGroups() - 1, group + direction);
    edited(true);
    structureChanged();
  }

  bool WavetableEditor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey && onClose) {
      onClose();
      return true;
    }
    return false;
  }

  // The header's pieces: < name > and the menu in the middle, the X at the right.
  juce::Rectangle<int> WavetableEditor::headerZone(int which) const {
    int centre = getWidth() / 2;
    switch (which) {
      case 0: return { centre - 172, 0, 40, 46 }; // previous preset (a generous target)
      case 1: return { centre + 132, 0, 40, 46 }; // next preset
      case 2: return { getWidth() - 44, 8, 30, 30 }; // close
      default: return { 6, displayBottom_ + 6, 20, 20 }; // gear: the harmonic bars' scale and zoom
    }
  }

  void WavetableEditor::mouseDown(const juce::MouseEvent& event) {
    if (headerZone(2).contains(event.getPosition())) {
      if (onClose)
        onClose();
      return;
    }
    if (headerZone(3).contains(event.getPosition())) {
      // The gear: how the harmonic bars are scaled and how many are spread across.
      juce::PopupMenu menu;
      juce::Component::SafePointer<WavetableEditor> safe(this);
      auto scale = [&](const char* name, bool power) {
        menu.addItem(name, true, spectrum_->power_scale == power, [safe, power] {
          if (safe != nullptr) {
            safe->spectrum_->power_scale = power;
            safe->spectrum_->repaint();
          }
        });
      };
      scale("Power Scale", true);
      scale("Amplitude Scale", false);
      menu.addSeparator();
      for (int zoom : { 1, 2, 4, 8, 16 })
        menu.addItem("Zoom " + juce::String(zoom) + "x", true, spectrum_->zoom == zoom, [safe, zoom] {
          if (safe != nullptr) {
            safe->spectrum_->zoom = zoom;
            safe->spectrum_->repaint();
          }
        });
      menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(headerZone(3))));
      return;
    }
    // The arrows load the previous or next preset; the editor follows to its oscillator.
    for (int direction : { -1, 1 })
      if (headerZone(direction < 0 ? 0 : 1).contains(event.getPosition()) && context_.stepPreset)
        context_.stepPreset(direction);
  }

  void WavetableEditor::paint(juce::Graphics& g) {
    g.fillAll(skin::kBody);
    // Header.
    skin::drawChevron(g, headerZone(0).toFloat().withSizeKeepingCentre(18.0f, 18.0f), false, skin::kBodyText);
    skin::drawChevron(g, headerZone(1).toFloat().withSizeKeepingCentre(18.0f, 18.0f), true, skin::kBodyText);
    g.setFont(fonts::light(21.0f));
    g.setColour(skin::kBodyText);
    g.drawFittedText(context_.patch().name, getWidth() / 2 - 130, 6, 260, 34, juce::Justification::centred, 1, 0.7f);
    // Which oscillator is being edited.
    g.setFont(fonts::label(11.0f));
    g.setColour(themed(0xff9a9ca0));
    g.drawText("WAVETABLE  -  " + title_.getText().toUpperCase(), 16, 6, 300, 34, juce::Justification::centredLeft);
    g.setColour(skin::kBodyText);
    auto cross = headerZone(2).toFloat().reduced(6.0f);
    g.drawLine(cross.getX(), cross.getY(), cross.getRight(), cross.getBottom(), 1.4f);
    g.drawLine(cross.getX(), cross.getBottom(), cross.getRight(), cross.getY(), 1.4f);

    // The upper panel (wave, controls, harmonics) and the lower one (tracks).
    for (const auto& panel : { upper_, lower_ }) {
      g.setColour(themed(0xff262a32));
      g.fillRect(panel);
      g.setColour(themed(0xff17181b));
      g.drawRect(panel, 1);
    }
    g.setColour(themed(0xff25272c));
    g.fillRect(lower_.reduced(1));
    g.setColour(themed(0xff1c1e22));
    g.fillRect(upper_.getX(), displayBottom_, upper_.getWidth(), 1);

    // The gear.
    auto gear = headerZone(3).toFloat().reduced(3.0f);
    g.setColour(skin::kBodyText);
    juce::Path cog;
    cog.addStar(gear.getCentre(), 8, gear.getWidth() * 0.36f, gear.getWidth() * 0.5f);
    g.fillPath(cog);
    g.setColour(themed(0xff262a32));
    g.fillEllipse(gear.withSizeKeepingCentre(gear.getWidth() * 0.34f, gear.getWidth() * 0.34f));
  }

  void WavetableEditor::resized() {
    // Header, then the upper panel (wave on top, a band for the selected keyframe's controls,
    // the harmonics at its foot), then the tracks.
    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop(46);
    menu_.setBounds(juce::Rectangle<int>(header.getCentreX() + 166, 14, 18, 18));
    bounds = bounds.reduced(6, 0).withTrimmedBottom(4);
    upper_ = bounds.removeFromTop(bounds.getHeight() * 67 / 100);
    bounds.removeFromTop(4);
    lower_ = bounds;

    auto upper = upper_.reduced(1);
    auto wave = upper.removeFromTop(upper.getHeight() * 58 / 100);
    displayBottom_ = wave.getBottom();
    for (juce::Component* view : { static_cast<juce::Component*>(wave_view_.get()),
                                   static_cast<juce::Component*>(line_view_.get()),
                                   static_cast<juce::Component*>(audio_view_.get()) })
      view->setBounds(wave);
    // The bars take everything under the wave, as in the reference: the amplitude row is
    // tall, so a full-scale harmonic has room. The controls sit over its top-left corner.
    spectrum_->setBounds(upper.reduced(2, 4));
    controls_.setBounds(upper.withHeight(std::min(92, upper.getHeight())).withTrimmedLeft(34).reduced(0, 4));
    controls_.toFront(false);
    int x = 0;
    for (juce::Component* child : controls_.getChildren()) {
      child->setTopLeftPosition(x, std::max(0, (controls_.getHeight() - child->getHeight()) / 2));
      x += child->getWidth() + 6;
    }
    // Only as wide as its controls, so the bars beside it can still be drawn on.
    controls_.setSize(std::max(1, x), controls_.getHeight());

    tracks_view_.setBounds(lower_.reduced(1));
    int height = std::max(tracks_->preferredHeight(), tracks_view_.getHeight());
    tracks_->setSize(tracks_view_.getWidth() - (height > tracks_view_.getHeight() ? 6 : 0), height);
  }
} // namespace modulith::ui2
