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

#include "shape_browser.h"

#include "line_generator.h"
#include "side_panels.h"
#include "synth_constants.h"
#include "wavetable.h"
#include "wavetable_creator.h"

#include <chrono>
#include <set>

namespace modulith::ui2 {
  namespace {
    constexpr int kCompactWidth = 600, kCompactHeight = 412;
    constexpr int kFullWidth = 780, kFullHeight = 540;
    constexpr int kTopBar = 44, kTree = 196, kFoot = 40;

    // A shape drawn into `area`: the line, and a faint fill under it.
    void drawShape(juce::Graphics& g, const patch::json& line, juce::Rectangle<float> area, juce::Colour colour, float thickness = 1.5f) {
      static std::map<std::string, std::vector<float>> cache; // by the line's text: drawn once
      std::string key = line.dump();
      auto found = cache.find(key);
      if (found == cache.end()) {
        LineGenerator shape(512);
        if (LineGenerator::isValidJson(line))
          shape.jsonToState(line);
        shape.render();
        std::vector<float> values;
        for (int i = 0; i <= 160; ++i)
          values.push_back(juce::jlimit(0.0f, 1.0f, shape.valueAtPhase(static_cast<float>(i) / 160.0f)));
        if (cache.size() > 600)
          cache.clear();
        found = cache.emplace(key, values).first;
      }
      const std::vector<float>& values = found->second;
      juce::Path stroke, fill;
      for (size_t i = 0; i < values.size(); ++i) {
        float x = area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(values.size() - 1);
        float y = area.getBottom() - 2.0f - values[i] * (area.getHeight() - 4.0f);
        if (i == 0) {
          stroke.startNewSubPath(x, y);
          fill.startNewSubPath(x, area.getBottom());
        }
        else
          stroke.lineTo(x, y);
        fill.lineTo(x, y);
      }
      fill.lineTo(area.getRight(), area.getBottom());
      fill.closeSubPath();
      g.setColour(colour.withAlpha(0.18f));
      g.fillPath(fill);
      g.setColour(colour);
      g.strokePath(stroke, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // A wavetable's frames (a few, evenly through it), as a short list of points each.
    using Frames = std::vector<std::vector<float>>;
    Frames renderFrames(const patch::json& state, bool responses = false) {
      modulith::Wavetable wavetable(modulith::kNumOscillatorWaveFrames);
      WavetableCreator creator(&wavetable);
      if (state.is_object())
        creator.jsonToState(state);
      else
        creator.init();
      creator.render();
      int frames = std::max(1, wavetable.numFrames());
      int shown = std::min(frames, 6);
      Frames out;
      for (int k = 0; k < shown; ++k) {
        int frame = shown > 1 ? juce::roundToInt(static_cast<float>(k) * (frames - 1) / (shown - 1)) : 0;
        std::vector<float> points;
        if (responses) {
          // A filter's response: the frame's harmonics over 20 Hz to 20 kHz with the cutoff at
          // 1 kHz, 0 dB at the top and -48 at the bottom.
          const float* levels = reinterpret_cast<const float*>(wavetable.getFrequencyAmplitudes(frame));
          constexpr int kTop = modulith::Wavetable::kNumHarmonics - 1;
          float peak = 1e-9f;
          std::vector<float> raw;
          for (int i = 0; i <= 96; ++i) {
            float hz = 20.0f * std::pow(1000.0f, static_cast<float>(i) / 96.0f);
            float h = juce::jlimit(1.0f, static_cast<float>(kTop), 24.0f * hz / 1000.0f);
            int below = static_cast<int>(h);
            float f = h - static_cast<float>(below);
            float level = levels[2 * below] + (levels[2 * std::min(kTop, below + 1)] - levels[2 * below]) * f;
            raw.push_back(std::max(0.0f, level));
            peak = std::max(peak, raw.back());
          }
          for (float level : raw) {
            float db = 20.0f * std::log10(std::max(level / peak, 1e-6f));
            points.push_back(1.0f + 2.0f * juce::jlimit(-1.0f, 0.0f, db / 48.0f));
          }
        }
        else {
          const float* wave = wavetable.getBuffer(frame);
          for (int i = 0; i <= 96; ++i)
            points.push_back(juce::jlimit(-1.2f, 1.2f, wave[std::min(modulith::Wavetable::kWaveformSize - 1, i * modulith::Wavetable::kWaveformSize / 96)]));
        }
        out.push_back(std::move(points));
      }
      return out;
    }
    // Back frames up and to the right, faint; the first in front.
    void drawFrames(juce::Graphics& g, const Frames& frames, juce::Rectangle<float> area, juce::Colour colour) {
      int n = static_cast<int>(frames.size());
      float w = area.getWidth() * (n > 1 ? 0.8f : 1.0f), h = area.getHeight() * (n > 1 ? 0.66f : 1.0f);
      for (int k = n - 1; k >= 0; --k) {
        float t = n > 1 ? static_cast<float>(k) / static_cast<float>(n - 1) : 0.0f;
        auto box = juce::Rectangle<float>(area.getX() + t * (area.getWidth() - w), area.getBottom() - h - t * (area.getHeight() - h), w, h);
        juce::Path stroke;
        const std::vector<float>& points = frames[static_cast<size_t>(k)];
        for (size_t i = 0; i < points.size(); ++i) {
          float x = box.getX() + box.getWidth() * static_cast<float>(i) / static_cast<float>(points.size() - 1);
          float y = box.getCentreY() - points[i] * box.getHeight() * 0.42f;
          if (i == 0)
            stroke.startNewSubPath(x, y);
          else
            stroke.lineTo(x, y);
        }
        g.setColour(colour.withAlpha(k == 0 ? 1.0f : 0.55f - 0.35f * t));
        g.strokePath(stroke, juce::PathStrokeType(k == 0 ? 1.5f : 1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      }
    }

    void drawHeart(juce::Graphics& g, juce::Rectangle<float> box, bool on, bool over) {
      float s = box.getWidth() / 16.0f;
      juce::Path heart;
      auto at = [&](float x, float y) { return juce::Point<float>(box.getX() + x * s, box.getY() + y * s); };
      heart.startNewSubPath(at(8, 13.5f));
      heart.cubicTo(at(3, 10), at(1.5f, 7.5f), at(1.5f, 5.4f));
      heart.cubicTo(at(1.5f, 3.6f), at(2.9f, 2.3f), at(4.6f, 2.3f));
      heart.cubicTo(at(6, 2.3f), at(7.2f, 3.1f), at(8, 4.3f));
      heart.cubicTo(at(8.8f, 3.1f), at(10, 2.3f), at(11.4f, 2.3f));
      heart.cubicTo(at(13.1f, 2.3f), at(14.5f, 3.6f), at(14.5f, 5.4f));
      heart.cubicTo(at(14.5f, 7.5f), at(13, 10), at(8, 13.5f));
      heart.closeSubPath();
      juce::Colour pink = themed(0xffe86a8a);
      if (on) {
        g.setColour(pink);
        g.fillPath(heart);
      }
      g.setColour(on ? pink : over ? juce::Colour(colours::kBrightText) : themed(0xff6f7277));
      g.strokePath(heart, juce::PathStrokeType(1.2f * std::max(0.8f, s)));
    }
    // The bar's small icons.
    void drawIcon(juce::Graphics& g, juce::Rectangle<float> box, const char* kind, juce::Colour colour) {
      auto c = box.getCentre();
      juce::Path p;
      std::string k = kind;
      g.setColour(colour);
      if (k == "back" || k == "forward") {
        float d = k == "back" ? -1.0f : 1.0f;
        p.startNewSubPath(c.x - 2.5f * d, c.y - 5.0f);
        p.lineTo(c.x + 2.5f * d, c.y);
        p.lineTo(c.x - 2.5f * d, c.y + 5.0f);
      }
      else if (k == "close") {
        p.startNewSubPath(c.x - 4.5f, c.y - 4.5f);
        p.lineTo(c.x + 4.5f, c.y + 4.5f);
        p.startNewSubPath(c.x + 4.5f, c.y - 4.5f);
        p.lineTo(c.x - 4.5f, c.y + 4.5f);
      }
      else if (k == "save") {
        p.startNewSubPath(c.x - 5.0f, c.y + 1.0f);
        p.lineTo(c.x - 5.0f, c.y + 5.0f);
        p.lineTo(c.x + 5.0f, c.y + 5.0f);
        p.lineTo(c.x + 5.0f, c.y + 1.0f);
        p.startNewSubPath(c.x, c.y - 5.5f);
        p.lineTo(c.x, c.y + 1.5f);
        p.startNewSubPath(c.x - 3.0f, c.y - 1.5f);
        p.lineTo(c.x, c.y + 1.5f);
        p.lineTo(c.x + 3.0f, c.y - 1.5f);
      }
      else if (k == "edit") {
        p.startNewSubPath(c.x - 5.0f, c.y + 5.0f);
        p.lineTo(c.x - 4.4f, c.y + 2.4f);
        p.lineTo(c.x + 2.8f, c.y - 4.8f);
        p.lineTo(c.x + 4.8f, c.y - 2.8f);
        p.lineTo(c.x - 2.4f, c.y + 4.4f);
        p.closeSubPath();
      }
      else if (k == "full" || k == "compact") {
        // The full view: a list beside a grid; the compact one: a grid alone.
        p.addRoundedRectangle(c.x - 6.0f, c.y - 5.0f, 12.0f, 10.0f, 2.0f);
        if (k == "full") {
          p.startNewSubPath(c.x - 2.0f, c.y - 5.0f);
          p.lineTo(c.x - 2.0f, c.y + 5.0f);
        }
        else {
          p.startNewSubPath(c.x - 6.0f, c.y);
          p.lineTo(c.x + 6.0f, c.y);
          p.startNewSubPath(c.x, c.y - 5.0f);
          p.lineTo(c.x, c.y + 5.0f);
        }
      }
      else if (k == "wave") {
        juce::Path w;
        for (int i = 0; i <= 24; ++i) {
          float u = static_cast<float>(i) / 24.0f;
          juce::Point<float> at(c.x - 7.0f + 14.0f * u, c.y - 4.5f * std::sin(u * 6.2831853f));
          if (i == 0)
            w.startNewSubPath(at);
          else
            w.lineTo(at);
        }
        g.strokePath(w, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
      }
      else if (k == "folder") {
        juce::Path f;
        f.startNewSubPath(c.x - 7.0f, c.y - 4.5f);
        f.lineTo(c.x - 2.5f, c.y - 4.5f);
        f.lineTo(c.x - 1.0f, c.y - 3.0f);
        f.lineTo(c.x + 7.0f, c.y - 3.0f);
        f.lineTo(c.x + 7.0f, c.y + 5.0f);
        f.lineTo(c.x - 7.0f, c.y + 5.0f);
        f.closeSubPath();
        g.fillPath(f);
        return;
      }
      else if (k == "user") {
        g.fillEllipse(c.x - 3.0f, c.y - 6.0f, 6.0f, 6.0f);
        juce::Path body;
        body.addPieSegment(c.x - 6.0f, c.y + 0.5f, 12.0f, 11.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, 0.0f);
        g.fillPath(body);
        return;
      }
      else if (k == "factory") {
        juce::Path f;
        f.startNewSubPath(c.x - 7.0f, c.y + 6.0f);
        f.lineTo(c.x - 7.0f, c.y - 1.0f);
        f.lineTo(c.x - 3.5f, c.y + 1.0f);
        f.lineTo(c.x - 3.5f, c.y - 1.0f);
        f.lineTo(c.x, c.y + 1.0f);
        f.lineTo(c.x, c.y - 1.0f);
        f.lineTo(c.x + 3.5f, c.y + 1.0f);
        f.lineTo(c.x + 3.5f, c.y - 5.0f);
        f.lineTo(c.x + 6.5f, c.y - 5.0f);
        f.lineTo(c.x + 6.5f, c.y + 6.0f);
        f.closeSubPath();
        g.fillPath(f);
        return;
      }
      else if (k == "add") {
        juce::Path box_path;
        box_path.addRoundedRectangle(c.x - 6.0f, c.y - 6.0f, 12.0f, 12.0f, 2.0f);
        juce::Path dashed;
        float dashes[] = { 2.2f, 1.8f };
        juce::PathStrokeType(1.2f).createDashedStroke(dashed, box_path, dashes, 2);
        g.fillPath(dashed);
        return;
      }
      g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
  } // namespace

  namespace {
    // Every folder entries are in, with the folders those are in ("A/B" brings "A"), sorted.
    std::vector<std::string> foldersOf(const std::vector<patch::ShapeEntry>& entries) {
      std::set<std::string> found;
      for (const patch::ShapeEntry& entry : entries) {
        std::string folder = entry.folder;
        while (!folder.empty()) {
          found.insert(folder);
          size_t cut = folder.find_last_of('/');
          folder = cut == std::string::npos ? std::string() : folder.substr(0, cut);
        }
      }
      return { found.begin(), found.end() };
    }
    bool inFolder(const patch::ShapeEntry& entry, const std::string& folder) {
      return folder.empty() || entry.folder == folder || entry.folder.rfind(folder + "/", 0) == 0;
    }
  } // namespace

  // ---------------------------------------------------------------- the grid

  class ShapeBrowser::Grid : public juce::Component {
    public:
      explicit Grid(ShapeBrowser& owner) : owner_(owner) { setWantsKeyboardFocus(false); }
      int tileWidth() const { return owner_.compact() ? 104 : 116; }
      int thumbHeight() const { return owner_.compact() ? 44 : 54; }
      int tileHeight() const { return thumbHeight() + 30; }
      // Inset so a picked tile's outline shows whole.
      static constexpr int kInset = 6;
      int columns() const { return std::max(1, (getWidth() - 2 * kInset + 12) / (tileWidth() + 12)); }
      int gap() const {
        int c = columns();
        return c > 1 ? (getWidth() - 2 * kInset - c * tileWidth()) / (c - 1) : 0;
      }
      juce::Rectangle<int> tile(int index) const {
        int c = columns();
        return { kInset + (index % c) * (tileWidth() + gap()), kInset + (index / c) * (tileHeight() + 10), tileWidth(), tileHeight() };
      }
      juce::Rectangle<float> heartArea(int index) const {
        auto t = tile(index);
        return juce::Rectangle<float>(static_cast<float>(t.getX()), static_cast<float>(t.getY() + thumbHeight() + 8), 14.0f, 14.0f);
      }
      int height() const {
        int rows = (static_cast<int>(owner_.entries_.size()) + columns() - 1) / columns();
        return std::max(40, 12 + rows * (tileHeight() + 10));
      }
      int indexAt(juce::Point<int> at) const {
        for (int i = 0; i < static_cast<int>(owner_.entries_.size()); ++i)
          if (tile(i).expanded(4).contains(at))
            return i;
        return -1;
      }
      void paint(juce::Graphics& g) override {
        const auto& entries = owner_.entries_;
        if (entries.empty()) {
          g.setColour(colours::kDimText);
          g.setFont(fonts::label(12.0f));
          juce::String why = owner_.place_.kind == Place::kSearch ? "Nothing found"
                             : owner_.place_.kind == Place::kFavorites ? "No favourites yet: the heart on one adds it"
                             : owner_.place_.kind == Place::kUser ? "None of your own yet: the save button keeps " + owner_.player() + "'s " + owner_.noun(false) + " here"
                                                                   : "No " + owner_.noun(true) + " here";
          g.drawText(why, getLocalBounds().withHeight(60), juce::Justification::centred);
          return;
        }
        // Wavetable pictures take a moment each: some per paint, then another paint for the rest.
        auto budget = std::chrono::steady_clock::now() + std::chrono::milliseconds(40);
        bool pending = false;
        for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
          auto t = tile(i).toFloat();
          if (!g.getClipBounds().toFloat().intersects(t.expanded(6.0f)))
            continue;
          bool selected = i == owner_.selected_;
          if (selected) {
            g.setColour(themed(0x3a5aa0e0));
            g.fillRoundedRectangle(t.expanded(5.0f), 6.0f);
            g.setColour(themed(0x8c5aa0e0));
            g.drawRoundedRectangle(t.expanded(5.0f), 6.0f, 1.0f);
          }
          auto thumb = t.withHeight(static_cast<float>(thumbHeight()));
          g.setColour(themed(0xff26292d));
          g.fillRoundedRectangle(thumb, 5.0f);
          juce::Colour ink = entries[static_cast<size_t>(i)].factory ? owner_.colour_ : owner_.colour_.brighter(0.35f);
          bool may_render = std::chrono::steady_clock::now() < budget;
          if (!owner_.drawThumb(g, entries[static_cast<size_t>(i)], thumb.reduced(3.0f, 2.0f), ink, may_render))
            pending = true;
          drawHeart(g, heartArea(i), owner_.library_.isFavorite(entries[static_cast<size_t>(i)].id), hover_heart_ == i);
          g.setColour(selected ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
          g.setFont(fonts::label(12.0f));
          g.drawText(entries[static_cast<size_t>(i)].name, t.withTrimmedTop(thumb.getHeight() + 5.0f).withTrimmedLeft(19.0f).withHeight(18.0f),
                     juce::Justification::centredLeft, true);
        }
        if (pending)
          juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Grid>(this)] {
            if (safe != nullptr)
              safe->repaint();
          });
      }
      void mouseMove(const juce::MouseEvent& event) override {
        int over = -1;
        for (int i = 0; i < static_cast<int>(owner_.entries_.size()); ++i)
          if (heartArea(i).expanded(2.0f).contains(event.position))
            over = i;
        if (over != hover_heart_) {
          hover_heart_ = over;
          repaint();
        }
      }
      void mouseExit(const juce::MouseEvent&) override {
        hover_heart_ = -1;
        repaint();
      }
      void mouseDown(const juce::MouseEvent& event) override {
        int index = indexAt(event.getPosition());
        if (index < 0)
          return;
        if (event.mods.isPopupMenu()) {
          owner_.pick(index);
          owner_.tileMenu(index);
          return;
        }
        if (heartArea(index).expanded(2.0f).contains(event.position)) {
          owner_.toggleFavorite(index);
          return;
        }
        owner_.pick(index);
      }
      void mouseDoubleClick(const juce::MouseEvent& event) override {
        int index = indexAt(event.getPosition());
        if (index >= 0 && !event.mods.isPopupMenu() && !heartArea(index).expanded(2.0f).contains(event.position)) {
          owner_.pick(index);
          owner_.keep();
        }
      }

    private:
      ShapeBrowser& owner_;
      int hover_heart_ = -1;
  };

  // ---------------------------------------------------------------- the browser

  std::string ShapeBrowser::shapeIdOf(const patch::json& state, const patch::ShapeLibrary& library) {
    if (state.is_object() && state.count("library") && state["library"].is_string())
      return state["library"].get<std::string>();
    bool tables = library.kind() == patch::LibraryKind::kWavetables;
    // None: the default (an LFO's triangle; an oscillator's own saw).
    std::string name = tables ? "Init" : "Triangle";
    if (state.is_object()) {
      if (!state.count("name") || !state["name"].is_string())
        return {};
      name = state["name"].get<std::string>();
    }
    // A basic one, by its name.
    std::string id = "factory/" + library.factoryFolders().front() + "/" + name;
    for (const patch::ShapeEntry& entry : library.factory())
      if (entry.id == id)
        return id;
    // A wavetable from the library is named after its file.
    if (tables)
      for (const patch::ShapeEntry& entry : library.userShapes())
        if (entry.name == name)
          return entry.id;
    return {};
  }

  std::optional<patch::json> ShapeBrowser::stateFor(const patch::ShapeLibrary& library, const patch::ShapeEntry& entry) {
    std::optional<patch::json> state = library.stateOf(entry);
    if (!state)
      return std::nullopt;
    if (state->is_object()) { // (Init is no state: the oscillator's own saw)
      (*state)["name"] = entry.name;
      (*state)["library"] = entry.id;
    }
    return state;
  }

  std::optional<patch::json> ShapeBrowser::stepped(const patch::json& state, const patch::ShapeLibrary& library, int direction) {
    std::string id = shapeIdOf(state, library);
    std::vector<patch::ShapeEntry> list = id.empty() ? std::vector<patch::ShapeEntry>() : library.siblings(id);
    if (list.empty()) {
      // A drawn one (or one gone from the library): from the first factory folder.
      list = library.siblings(library.factory().front().id);
      if (list.empty())
        return std::nullopt;
      return stateFor(library, direction > 0 ? list.front() : list.back());
    }
    int at = 0;
    for (size_t i = 0; i < list.size(); ++i)
      if (list[i].id == id)
        at = static_cast<int>(i);
    int count = static_cast<int>(list.size());
    return stateFor(library, list[static_cast<size_t>(((at + (direction > 0 ? 1 : -1)) % count + count) % count)]);
  }

  bool ShapeBrowser::drawThumb(juce::Graphics& g, const patch::ShapeEntry& entry, juce::Rectangle<float> area, juce::Colour colour, bool may_render) {
    if (!tables()) {
      drawShape(g, entry.line, area, colour);
      return true;
    }
    // Drawn once each (for as long as the plugin is open; a file again when it changes).
    static std::map<std::string, Frames> cache;
    std::string key = std::to_string(static_cast<int>(library_.kind())) + ":" + entry.id;
    if (!entry.factory && !fromTables(entry))
      key += "@" + std::to_string(juce::File(entry.id).getLastModificationTime().toMilliseconds());
    auto found = cache.find(key);
    if (found == cache.end()) {
      if (!may_render) {
        g.setColour(colour.withAlpha(0.25f));
        g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX() + 6.0f, area.getRight() - 6.0f);
        return false;
      }
      std::optional<patch::json> state = stateOfEntry(entry);
      if (cache.size() > 2000)
        cache.clear();
      bool responses = library_.kind() == patch::LibraryKind::kFilters && !fromTables(entry);
      found = cache.emplace(key, state ? renderFrames(*state, responses) : Frames()).first;
    }
    if (found->second.empty()) {
      g.setColour(colours::kDimText);
      g.setFont(fonts::label(11.0f));
      g.drawText("Can't read", area, juce::Justification::centred);
      return true;
    }
    drawFrames(g, found->second, area, colour);
    return true;
  }

  std::optional<patch::ShapeEntry> ShapeBrowser::findEntry(const std::string& id) const {
    if (id.rfind(kTablePrefix, 0) == 0) {
      if (!wavetables_)
        return std::nullopt;
      auto entry = wavetables_->find(id.substr(std::string(kTablePrefix).size()));
      if (entry)
        entry->id = id;
      return entry;
    }
    return library_.find(id);
  }

  std::optional<patch::json> ShapeBrowser::stateOfEntry(const patch::ShapeEntry& entry) const {
    if (!fromTables(entry))
      return library_.stateOf(entry);
    if (!wavetables_)
      return std::nullopt;
    patch::ShapeEntry inner = entry;
    inner.id = entry.id.substr(std::string(kTablePrefix).size());
    return wavetables_->stateOf(inner);
  }

  juce::String ShapeBrowser::noun(bool plural) const {
    switch (library_.kind()) {
      case patch::LibraryKind::kWavetables: return plural ? "wavetables" : "wavetable";
      case patch::LibraryKind::kCurves: return plural ? "curves" : "curve";
      case patch::LibraryKind::kFilters: return plural ? "filters" : "filter";
      default: return plural ? "shapes" : "shape";
    }
  }

  juce::String ShapeBrowser::player() const {
    switch (library_.kind()) {
      case patch::LibraryKind::kWavetables: return "the oscillator";
      case patch::LibraryKind::kShapes: return "the LFO";
      default: return "the effect";
    }
  }

  void ShapeBrowser::put(const patch::ShapeEntry& entry) {
    std::optional<patch::json> state = stateOfEntry(entry);
    if (state && state->is_object()) {
      (*state)["name"] = entry.name;
      (*state)["library"] = entry.id;
    }
    if (state)
      context_.check(context_.editor().setState(module_id_, *state));
    else if (context_.report)
      context_.report("Can't read " + entry.name);
  }

  ShapeBrowser::ShapeBrowser(UiContext& context, std::string module_id, juce::File root, patch::LibraryKind kind, juce::Colour colour,
                             std::function<void()> edit) :
      context_(context), module_id_(std::move(module_id)), colour_(colour), edit_(std::move(edit)), library_(std::move(root), kind) {
    if (const patch::Module* module = context_.patch().findModule(module_id_))
      original_ = module->state;
    if (library_.kind() == patch::LibraryKind::kCurves || library_.kind() == patch::LibraryKind::kFilters)
      wavetables_ = std::make_unique<patch::ShapeLibrary>(library_.root().getSiblingFile("Wavetables"), patch::LibraryKind::kWavetables);
    setWantsKeyboardFocus(true);
    search_.setTextToShowWhenEmpty(tables() ? "Search " + noun(true) + ", #tags" : juce::String("Search shapes, #tags, by:author"), colours::kDimText);
    search_.setFont(fonts::label(12.5f));
    search_.setJustification(juce::Justification::centredLeft);
    search_.setIndents(26, 4);
    search_.onTextChange = [this] {
      juce::String text = search_.getText().trim();
      if (text.isEmpty()) {
        if (place_.kind == Place::kSearch)
          show(before_search_, false);
        return;
      }
      if (place_.kind != Place::kSearch)
        before_search_ = place_;
      place_ = { Place::kSearch, 0 };
      refresh();
    };
    search_.onEscapeKey = [this] { close(); };
    search_.onReturnKey = [this] { keep(); };
    addAndMakeVisible(search_);
    grid_ = std::make_unique<Grid>(*this);
    view_.setViewedComponent(grid_.get(), false);
    view_.setScrollBarsShown(true, false);
    view_.setScrollBarThickness(6);
    addAndMakeVisible(view_);
    // One undo step for the whole visit (and none if it goes back).
    context_.editor().beginGesture();
    // Open on the folder of the one the module has, that one picked; else on the one last
    // picked here (a module's own drawn or loaded one is not in the library).
    rescan();
    // A module still on its default (no state: Init, or an LFO's triangle) opens on the last
    // one picked too, if there is one.
    std::string id = shapeIdOf(original_, library_);
    std::optional<patch::ShapeEntry> entry = id.empty() || !original_.is_object() ? std::nullopt : findEntry(id);
    if (!entry && !library_.last().empty())
      entry = findEntry(library_.last());
    if (!entry && !id.empty())
      entry = findEntry(id);
    place_ = entry ? placeOf(*entry) : Place{ Place::kFolder, 0, {} };
    refresh();
    for (size_t i = 0; entry && i < entries_.size(); ++i)
      if (entries_[i].id == entry->id)
        selected_ = static_cast<int>(i);
    setSize(compact() ? kCompactWidth : kFullWidth, compact() ? kCompactHeight : kFullHeight);
    reveal(selected_);
  }

  ShapeBrowser::Place ShapeBrowser::placeOf(const patch::ShapeEntry& entry) const {
    if (fromTables(entry))
      return { Place::kTables, 0, {} };
    if (entry.factory) {
      const auto& folders = library_.factoryFolders();
      return { Place::kFolder, static_cast<int>(std::find(folders.begin(), folders.end(), entry.folder) - folders.begin()), {} };
    }
    for (size_t i = 0; i < library_.locations().size(); ++i)
      if (juce::File(entry.id).isAChildOf(library_.locations()[i]))
        return { Place::kLocation, static_cast<int>(i), entry.folder };
    return { Place::kUser, 0, entry.folder };
  }

  void ShapeBrowser::rescan() {
    std::vector<patch::ShapeEntry> user = library_.userShapes();
    user_folders_ = foldersOf(user);
    user_counts_.clear();
    user_counts_[""] = user.size();
    for (const std::string& folder : user_folders_)
      user_counts_[folder] = static_cast<size_t>(std::count_if(user.begin(), user.end(), [&](const patch::ShapeEntry& e) { return inFolder(e, folder); }));
    location_folders_.clear();
    for (const juce::File& location : library_.locations())
      location_folders_.push_back(foldersOf(library_.shapesIn(location)));
    favorite_count_ = library_.favorites().size();
    tables_count_ = wavetables_ ? wavetables_->factory().size() + wavetables_->userShapes().size() : 0;
  }

  std::vector<std::string> ShapeBrowser::shownFolders(const Place& section) const {
    // All of them when there are a few; else those of the section open.
    const std::vector<std::string>* all = nullptr;
    if (section.kind == Place::kUser)
      all = &user_folders_;
    else if (section.kind == Place::kLocation && section.index >= 0 && section.index < static_cast<int>(location_folders_.size()))
      all = &location_folders_[static_cast<size_t>(section.index)];
    if (!all)
      return {};
    bool open = place_.kind == section.kind && place_.index == section.index;
    return all->size() <= 6 || open ? *all : std::vector<std::string>();
  }

  void ShapeBrowser::reveal(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size()))
      return;
    auto tile = grid_->tile(index);
    if (tile.getY() < view_.getViewPositionY() || tile.getBottom() > view_.getViewPositionY() + view_.getViewHeight())
      view_.setViewPosition(0, std::max(0, tile.getY() - 8));
  }

  ShapeBrowser::~ShapeBrowser() {
    if (!kept_) {
      // Closed without keeping one (Escape, a click outside): the shape it had.
      context_.editor().setState(module_id_, original_);
    }
    context_.editor().endGesture();
  }

  void ShapeBrowser::parentHierarchyChanged() {
    if (isShowing())
      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ShapeBrowser>(this)] {
        if (safe != nullptr && safe->isShowing())
          safe->grabKeyboardFocus();
      });
  }

  juce::String ShapeBrowser::placeName(const Place& place) const {
    switch (place.kind) {
      case Place::kAll: return "All";
      case Place::kFavorites: return "Favorites";
      case Place::kUser:
        return place.folder.empty() ? juce::String("User") : juce::String(place.folder).fromLastOccurrenceOf("/", false, false);
      case Place::kFolder: {
        const auto& folders = library_.factoryFolders();
        return place.index >= 0 && place.index < static_cast<int>(folders.size()) ? juce::String(folders[static_cast<size_t>(place.index)]) : juce::String();
      }
      case Place::kLocation:
        if (!place.folder.empty())
          return juce::String(place.folder).fromLastOccurrenceOf("/", false, false);
        return place.index >= 0 && place.index < static_cast<int>(library_.locations().size())
                   ? library_.locations()[static_cast<size_t>(place.index)].getFileName()
                   : juce::String();
      case Place::kSearch: return "Search: " + search_.getText().trim();
      case Place::kTables: return "Wavetables";
    }
    return {};
  }

  // Over the grid: a subfolder with what it is in ("User / Complex").
  juce::String ShapeBrowser::placeTitle(const Place& place) const {
    if (place.folder.empty() || (place.kind != Place::kUser && place.kind != Place::kLocation))
      return placeName(place);
    Place section = place;
    section.folder.clear();
    return placeName(section) + " / " + juce::String(place.folder).replace("/", " / ");
  }

  void ShapeBrowser::show(Place place, bool remember) {
    if (remember && !(place == place_)) {
      back_.push_back(place_);
      forward_.clear();
    }
    if (place.kind != Place::kSearch && search_.getText().isNotEmpty()) {
      search_.setText({}, juce::dontSendNotification);
    }
    place_ = place;
    refresh();
  }

  void ShapeBrowser::refresh() {
    if (place_.kind != Place::kSearch)
      rescan();
    std::string current = selected_ >= 0 && selected_ < static_cast<int>(entries_.size()) ? entries_[static_cast<size_t>(selected_)].id : std::string();
    entries_.clear();
    switch (place_.kind) {
      case Place::kAll: entries_ = library_.all(); break;
      case Place::kFavorites: entries_ = library_.favorites(); break;
      case Place::kUser:
        for (const patch::ShapeEntry& entry : library_.userShapes())
          if (inFolder(entry, place_.folder))
            entries_.push_back(entry);
        break;
      case Place::kFolder: {
        const auto& folders = library_.factoryFolders();
        for (const patch::ShapeEntry& entry : library_.factory())
          if (place_.index >= 0 && place_.index < static_cast<int>(folders.size()) && entry.folder == folders[static_cast<size_t>(place_.index)])
            entries_.push_back(entry);
        break;
      }
      case Place::kLocation:
        if (place_.index >= 0 && place_.index < static_cast<int>(library_.locations().size()))
          for (const patch::ShapeEntry& entry : library_.shapesIn(library_.locations()[static_cast<size_t>(place_.index)]))
            if (inFolder(entry, place_.folder))
              entries_.push_back(entry);
        break;
      case Place::kSearch: entries_ = library_.search(search_.getText().trim().toStdString()); break;
      case Place::kTables:
        if (wavetables_)
          for (patch::ShapeEntry entry : wavetables_->all()) {
            entry.id = kTablePrefix + entry.id;
            entries_.push_back(std::move(entry));
          }
        break;
    }
    selected_ = -1;
    for (size_t i = 0; i < entries_.size(); ++i)
      if (entries_[i].id == current)
        selected_ = static_cast<int>(i);
    resized();
    repaint();
  }

  void ShapeBrowser::pick(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size()))
      return;
    selected_ = index;
    put(entries_[static_cast<size_t>(index)]);
    library_.setLast(entries_[static_cast<size_t>(index)].id);
    grid_->repaint();
    reveal(index);
  }

  void ShapeBrowser::keep() {
    kept_ = true;
    close();
  }

  void ShapeBrowser::close() {
    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
      box->dismiss();
  }

  void ShapeBrowser::toggleFavorite(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size()))
      return;
    const std::string& id = entries_[static_cast<size_t>(index)].id;
    if (fromTables(entries_[static_cast<size_t>(index)]))
      return; // (favourites are the library's own)
    library_.setFavorite(id, !library_.isFavorite(id));
    favorite_count_ = library_.favorites().size();
    repaint();
    if (place_.kind == Place::kFavorites)
      refresh();
    else
      grid_->repaint();
  }

  void ShapeBrowser::tileMenu(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size()))
      return;
    patch::ShapeEntry entry = entries_[static_cast<size_t>(index)];
    juce::PopupMenu menu;
    if (fromTables(entry))
      menu.addItem(2, "Copy to User");
    else
      menu.addItem(1, library_.isFavorite(entry.id) ? "Remove from Favorites" : "Add to Favorites");
    if (fromTables(entry)) {
    }
    else if (entry.factory)
      menu.addItem(2, "Copy to User");
    else {
      menu.addItem(3, "Rename...");
      menu.addItem(4, "Delete");
      menu.addItem(5, "Show in Finder");
    }
    juce::Component::SafePointer<ShapeBrowser> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, entry](int result) {
      if (!safe || result == 0)
        return;
      ShapeBrowser& self = *safe;
      if (result == 1) {
        self.library_.setFavorite(entry.id, !self.library_.isFavorite(entry.id));
        self.refresh();
      }
      else if (result == 2) {
        if (auto state = self.stateOfEntry(entry))
          self.library_.save(entry.name, entry.note, self.tables() ? *state : entry.line);
        self.show({ Place::kUser, 0 });
      }
      else if (result == 3) {
        auto* window = new juce::AlertWindow("Rename " + safe->noun(false), "", juce::MessageBoxIconType::NoIcon, safe.getComponent());
        window->setLookAndFeel(&safe->getLookAndFeel());
        window->addTextEditor("name", entry.name);
        window->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, entry](int ok) {
                                  if (safe && ok == 1) {
                                    safe->library_.rename(entry.id, window->getTextEditorContents("name").trim().toStdString());
                                    safe->refresh();
                                  }
                                }),
                                true);
      }
      else if (result == 4) {
        self.library_.remove(entry.id);
        self.refresh();
      }
      else if (result == 5)
        juce::File(entry.id).revealToUser();
    });
  }

  void ShapeBrowser::placeMenu(const Place& place) {
    if (place.kind != Place::kLocation)
      return;
    juce::PopupMenu menu;
    menu.addItem(1, "Remove This Location");
    menu.addItem(2, "Show in Finder");
    juce::Component::SafePointer<ShapeBrowser> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, place](int result) {
      if (!safe || result == 0 || place.index >= static_cast<int>(safe->library_.locations().size()))
        return;
      juce::File folder = safe->library_.locations()[static_cast<size_t>(place.index)];
      if (result == 2) {
        folder.revealToUser();
        return;
      }
      safe->library_.removeLocation(folder);
      if (safe->place_.kind == Place::kLocation)
        safe->show({ Place::kUser, 0 }, false);
      else
        safe->refresh();
    });
  }

  void ShapeBrowser::saveShape() {
    const patch::Module* module = context_.patch().findModule(module_id_);
    if (!module)
      return;
    patch::json line = module->state;
    if (!tables() && (!line.is_object() || !LineGenerator::isValidJson(line))) {
      LineGenerator shape;
      shape.initTriangle();
      line = shape.stateToJson();
    }
    if (line.is_object())
      line.erase("library");
    juce::String fallback = "My " + noun(false).substring(0, 1).toUpperCase() + noun(false).substring(1);
    juce::String name = line.is_object() && line.count("name") && line["name"].is_string() && !line["name"].get<std::string>().empty()
                            ? juce::String(line["name"].get<std::string>())
                            : fallback;
    auto* window = new juce::AlertWindow("Save " + noun(false),
                                         tables() ? "Saved to your " + noun(true) + " (User), found by its name." : juce::String("Saved to your shapes (User), found by its name and #tags."),
                                         juce::MessageBoxIconType::NoIcon, this);
    window->setLookAndFeel(&getLookAndFeel());
    window->addTextEditor("name", name, "Name");
    if (!tables())
      window->addTextEditor("note", "", "Note (#tags)");
    window->addTextEditor("folder", "", "Folder (optional)");
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<ShapeBrowser> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, line](int ok) {
                              if (!safe || ok != 1)
                                return;
                              juce::File saved = safe->library_.save(window->getTextEditorContents("name").trim().toStdString(),
                                                                     safe->tables() ? std::string() : window->getTextEditorContents("note").trim().toStdString(), line,
                                                                     window->getTextEditorContents("folder").trim().toStdString());
                              if (saved == juce::File())
                                return;
                              // Shown in the folder it went to.
                              auto entry = safe->library_.find(saved.getFullPathName().toStdString());
                              safe->show(entry ? safe->placeOf(*entry) : Place{ Place::kUser, 0, {} });
                              for (size_t i = 0; i < safe->entries_.size(); ++i)
                                if (safe->entries_[i].id == saved.getFullPathName().toStdString()) {
                                  safe->selected_ = static_cast<int>(i);
                                  // The module now has the saved one (so its arrows step from it).
                                  safe->put(safe->entries_[i]);
                                }
                              safe->repaint();
                            }),
                            true);
  }

  void ShapeBrowser::addLocation() {
    chooser_ = std::make_unique<juce::FileChooser>("A folder of " + noun(true), library_.root().getParentDirectory());
    juce::Component::SafePointer<ShapeBrowser> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe](const juce::FileChooser& chooser) {
                            if (!safe || !chooser.getResult().isDirectory())
                              return;
                            safe->library_.addLocation(chooser.getResult());
                            int index = static_cast<int>(safe->library_.locations().size()) - 1;
                            safe->show({ Place::kLocation, index });
                          });
  }

  std::vector<ShapeBrowser::Hit> ShapeBrowser::hits() const {
    std::vector<Hit> out;
    int w = getWidth(), h = getHeight();
    int right = w - 10;
    out.push_back({ { right - 26, 9, 26, 26 }, kClose, {} });
    out.push_back({ { right - 58, 9, 26, 26 }, kLayout, {} });
    if (compact())
      out.push_back({ { right - 90, 9, 26, 26 }, kEdit, {} });
    out.push_back({ { right - (compact() ? 122 : 90), 9, 26, 26 }, kSave, {} });
    if (!compact()) {
      out.push_back({ { 8, 9, 24, 26 }, kBack, {} });
      out.push_back({ { 32, 9, 24, 26 }, kForward, {} });
      // The folder list.
      int y = kTopBar + 10;
      out.push_back({ { 6, y, kTree - 12, 24 }, kGoPlace, { Place::kFavorites, 0 } });
      y += 26;
      out.push_back({ { 6, y, kTree - 12, 24 }, kGoPlace, { Place::kUser, 0, {} } });
      y += 26;
      for (const std::string& folder : shownFolders({ Place::kUser, 0, {} })) {
        out.push_back({ { 6, y, kTree - 12, 22 }, kGoPlace, { Place::kUser, 0, folder } });
        y += 24;
      }
      for (size_t i = 0; i < library_.locations().size(); ++i) {
        out.push_back({ { 6, y, kTree - 12, 22 }, kGoPlace, { Place::kLocation, static_cast<int>(i), {} } });
        y += 24;
        for (const std::string& folder : shownFolders({ Place::kLocation, static_cast<int>(i), {} })) {
          out.push_back({ { 6, y, kTree - 12, 22 }, kGoPlace, { Place::kLocation, static_cast<int>(i), folder } });
          y += 24;
        }
      }
      out.push_back({ { 6, y, kTree - 12, 24 }, kGoPlace, { Place::kAll, 0 } }); // Factory: all of it
      y += 26;
      for (size_t i = 0; i < library_.factoryFolders().size(); ++i, y += 24)
        out.push_back({ { 6, y, kTree - 12, 22 }, kGoPlace, { Place::kFolder, static_cast<int>(i) } });
      if (wavetables_) {
        y += 2;
        out.push_back({ { 6, y, kTree - 12, 24 }, kGoPlace, { Place::kTables, 0, {} } });
        y += 26;
      }
      y += 6;
      out.push_back({ { 6, y, kTree - 12, 24 }, kAddLocation, {} });
      out.push_back({ { w - 96, h - kFoot + 8, 84, 24 }, kKeep, {} });
      out.push_back({ { w - 190, h - kFoot + 8, 84, 24 }, kEdit, {} });
    }
    else {
      // Folders as chips.
      std::vector<Place> chips = { { Place::kAll, 0, {} }, { Place::kFavorites, 0, {} }, { Place::kUser, 0, {} } };
      for (const std::string& folder : shownFolders({ Place::kUser, 0, {} }))
        chips.push_back({ Place::kUser, 0, folder });
      for (size_t i = 0; i < library_.factoryFolders().size(); ++i)
        chips.push_back({ Place::kFolder, static_cast<int>(i), {} });
      if (wavetables_)
        chips.push_back({ Place::kTables, 0, {} });
      for (size_t i = 0; i < library_.locations().size(); ++i) {
        chips.push_back({ Place::kLocation, static_cast<int>(i), {} });
        for (const std::string& folder : shownFolders({ Place::kLocation, static_cast<int>(i), {} }))
          chips.push_back({ Place::kLocation, static_cast<int>(i), folder });
      }
      int x = 10, y = kTopBar + 2;
      juce::Font font = fonts::label(12.0f);
      for (const Place& place : chips) {
        // A subfolder's chip has a folder before its name (so User's Basic is not ours).
        int chip = static_cast<int>(juce::GlyphArrangement::getStringWidth(font, placeName(place))) +
                   (place.kind == Place::kFavorites || place.kind == Place::kTables || !place.folder.empty() ? 34 : 20);
        if (x + chip > w - 10) {
          x = 10;
          y += 30;
        }
        out.push_back({ { x, y, chip, 24 }, kGoPlace, place });
        x += chip + 6;
      }
      int add = 20 + static_cast<int>(juce::GlyphArrangement::getStringWidth(font, "+ Location"));
      if (x + add > w - 10) {
        x = 10;
        y += 30;
      }
      out.push_back({ { x, y, add, 24 }, kAddLocation, {} });
    }
    return out;
  }

  int ShapeBrowser::actionAt(juce::Point<int> at, Place& place) const {
    for (const Hit& hit : hits())
      if (hit.area.contains(at)) {
        place = hit.place;
        return hit.action;
      }
    return kNoAction;
  }

  void ShapeBrowser::resized() {
    int w = getWidth(), h = getHeight();
    if (compact()) {
      search_.setBounds(10, 9, 280, 26);
      int chips_bottom = kTopBar;
      for (const Hit& hit : hits())
        if (hit.action == kGoPlace || hit.action == kAddLocation)
          chips_bottom = std::max(chips_bottom, hit.area.getBottom());
      view_.setBounds(4, chips_bottom + 6, w - 8, h - chips_bottom - 6 - 34);
    }
    else {
      search_.setBounds(64, 9, 320, 26);
      view_.setBounds(kTree + 8, kTopBar + 50, w - kTree - 12, h - kTopBar - 50 - kFoot - 2);
    }
    grid_->setSize(view_.getMaximumVisibleWidth() - 4, 1);
    grid_->setSize(view_.getMaximumVisibleWidth() - 4, grid_->height());
  }

  void ShapeBrowser::paint(juce::Graphics& g) {
    auto bounds = getLocalBounds().toFloat();
    g.setColour(themed(0xff1d1f22));
    g.fillRoundedRectangle(bounds, 8.0f);
    for (const Hit& hit : hits()) {
      auto box = hit.area.toFloat();
      bool over = hover_action_ == hit.action && (hit.action != kGoPlace || hover_place_ == hit.place);
      juce::Colour ink = over ? juce::Colour(colours::kBrightText) : themed(0xffa7aaaf);
      switch (hit.action) {
        case kClose: drawIcon(g, box, "close", ink); break;
        case kLayout: drawIcon(g, box, compact() ? "full" : "compact", ink); break;
        case kSave: drawIcon(g, box, "save", ink); break;
        case kBack: drawIcon(g, box, "back", back_.empty() ? themed(0xff55585e) : ink); break;
        case kForward: drawIcon(g, box, "forward", forward_.empty() ? themed(0xff55585e) : ink); break;
        case kEdit:
          if (compact())
            drawIcon(g, box, "edit", ink);
          else {
            g.setColour(themed(over ? 0xff34373c : 0xff2c2f33));
            g.fillRoundedRectangle(box, 5.0f);
            drawIcon(g, box.withWidth(24.0f).translated(4.0f, 0.0f), "edit", ink);
            g.setColour(colours::kText);
            g.setFont(fonts::label(12.0f));
            g.drawText("Edit...", box.withTrimmedLeft(28.0f), juce::Justification::centredLeft);
          }
          break;
        case kKeep:
          g.setColour(colour_.withAlpha(over ? 0.45f : 0.3f));
          g.fillRoundedRectangle(box, 5.0f);
          g.setColour(colours::kBrightText);
          g.setFont(fonts::label(12.5f).boldened());
          g.drawText("Keep", box, juce::Justification::centred);
          break;
        case kAddLocation:
          if (compact()) {
            g.setColour(themed(0xff26292d));
            g.fillRoundedRectangle(box, 12.0f);
            g.setColour(colour_);
            g.setFont(fonts::label(12.0f));
            g.drawText("+ Location", box, juce::Justification::centred);
          }
          else {
            drawIcon(g, box.withWidth(22.0f), "add", colour_);
            g.setColour(colour_);
            g.setFont(fonts::label(13.0f));
            g.drawText("Add location", box.withTrimmedLeft(28.0f), juce::Justification::centredLeft);
          }
          break;
        case kGoPlace: {
          bool chosen = place_ == hit.place && place_.kind != Place::kSearch;
          juce::String name = placeName(hit.place);
          if (compact()) {
            g.setColour(chosen ? colour_.withAlpha(0.22f) : themed(0xff26292d));
            g.fillRoundedRectangle(box, 12.0f);
            g.setColour(chosen ? colour_ : themed(over ? 0xff4a4d52 : 0xff34373c));
            g.drawRoundedRectangle(box.reduced(0.5f), 12.0f, 1.0f);
            g.setFont(fonts::label(12.0f));
            g.setColour(chosen ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
            if (hit.place.kind == Place::kFavorites) {
              drawHeart(g, juce::Rectangle<float>(box.getX() + 8.0f, box.getCentreY() - 6.0f, 12.0f, 12.0f), true, false);
              g.drawText(name, box.withTrimmedLeft(24.0f), juce::Justification::centredLeft);
            }
            else if (hit.place.kind == Place::kTables) {
              drawIcon(g, juce::Rectangle<float>(box.getX() + 5.0f, box.getCentreY() - 8.0f, 16.0f, 16.0f), "wave",
                       chosen ? juce::Colour(colours::kBrightText) : themed(0xff8c8f94));
              g.setColour(chosen ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
              g.drawText(name, box.withTrimmedLeft(24.0f), juce::Justification::centredLeft);
            }
            else if (!hit.place.folder.empty()) {
              drawIcon(g, juce::Rectangle<float>(box.getX() + 5.0f, box.getCentreY() - 8.0f, 16.0f, 16.0f), "folder",
                       chosen ? juce::Colour(colours::kBrightText) : themed(0xff8c8f94));
              g.setColour(chosen ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
              g.drawText(name, box.withTrimmedLeft(24.0f), juce::Justification::centredLeft);
            }
            else
              g.drawText(name, box, juce::Justification::centred);
            break;
          }
          if (chosen) {
            g.setColour(colour_.withAlpha(0.22f));
            g.fillRoundedRectangle(box, 5.0f);
          }
          else if (over) {
            g.setColour(themed(0x10bbbbbb));
            g.fillRoundedRectangle(box, 5.0f);
          }
          bool folder = hit.place.kind == Place::kFolder || hit.place.kind == Place::kLocation || !hit.place.folder.empty();
          int depth = hit.place.folder.empty() ? 0 : 1 + static_cast<int>(std::count(hit.place.folder.begin(), hit.place.folder.end(), '/')) +
                                                         (hit.place.kind == Place::kLocation ? 1 : 0);
          float indent = folder ? 18.0f + 12.0f * static_cast<float>(std::max(0, depth - 1)) : 0.0f;
          auto icon = juce::Rectangle<float>(box.getX() + 4.0f + indent, box.getY() + 3.0f, 18.0f, 18.0f);
          juce::Colour icon_ink = chosen ? juce::Colour(colours::kBrightText) : folder ? themed(0xff8c8f94) : colour_;
          if (hit.place.kind == Place::kFavorites)
            drawHeart(g, icon.reduced(1.5f), true, false);
          else
            drawIcon(g, icon, !hit.place.folder.empty() ? "folder" : hit.place.kind == Place::kUser ? "user" : hit.place.kind == Place::kAll ? "factory"
                              : hit.place.kind == Place::kTables ? "wave" : "folder", icon_ink);
          g.setColour(chosen ? juce::Colour(colours::kBrightText) : juce::Colour(colours::kText));
          g.setFont(fonts::label(folder ? 13.0f : 13.5f));
          g.drawText(hit.place.kind == Place::kAll ? juce::String("Factory") : name, box.withTrimmedLeft(28.0f + indent).withTrimmedRight(34.0f),
                     juce::Justification::centredLeft, true);
          break;
        }
        default: break;
      }
    }
    if (!compact()) {
      g.setColour(themed(0xff2e3135));
      g.fillRect(0.0f, static_cast<float>(kTopBar), bounds.getWidth(), 1.0f);
      g.fillRect(static_cast<float>(kTree), static_cast<float>(kTopBar + 1), 1.0f, bounds.getHeight() - kTopBar - kFoot - 1.0f);
      g.fillRect(0.0f, bounds.getHeight() - kFoot, bounds.getWidth(), 1.0f);
      // The place shown, and how many shapes.
      auto header = juce::Rectangle<float>(static_cast<float>(kTree + 14), static_cast<float>(kTopBar + 8), 400.0f, 40.0f);
      drawIcon(g, header.withWidth(24.0f).withHeight(24.0f), "folder", themed(0xffc5c7cb));
      g.setColour(colours::kBrightText);
      g.setFont(fonts::light(19.0f));
      g.drawText(placeTitle(place_), header.withTrimmedLeft(34.0f).withHeight(24.0f), juce::Justification::centredLeft, true);
      g.setColour(colours::kDimText);
      g.setFont(fonts::label(11.5f));
      bool factory = place_.kind == Place::kFolder || place_.kind == Place::kAll;
      if (place_.kind == Place::kTables)
        factory = false;
      g.drawText(juce::String(entries_.size()) + " " + noun(entries_.size() != 1) + (factory ? juce::String::fromUTF8("  \xc2\xb7  ours, read-only") : juce::String()),
                 header.withTrimmedLeft(34.0f).withTrimmedTop(24.0f).withHeight(16.0f), juce::Justification::centredLeft);
      g.setFont(fonts::label(11.5f));
      g.drawText("Click: " + player() + " plays it.  Double-click: keep it.  Esc: back to the one you had.",
                 juce::Rectangle<float>(14.0f, bounds.getHeight() - kFoot, bounds.getWidth() - 220.0f, static_cast<float>(kFoot)),
                 juce::Justification::centredLeft, true);
    }
    else {
      g.setColour(colours::kDimText);
      g.setFont(fonts::label(11.0f));
      g.drawText("Click: " + player() + " plays it.  Double-click or Enter: keep it.  Esc: back.", juce::Rectangle<float>(12.0f, bounds.getHeight() - 26.0f, bounds.getWidth() - 24.0f, 20.0f),
                 juce::Justification::centredLeft, true);
    }
    // The column counts in the folder list.
    if (!compact()) {
      g.setFont(fonts::label(11.0f));
      for (const Hit& hit : hits()) {
        if (hit.action != kGoPlace)
          continue;
        size_t count = 0;
        switch (hit.place.kind) {
          case Place::kFavorites: count = favorite_count_; break;
          case Place::kUser: {
            auto found = user_counts_.find(hit.place.folder);
            count = found == user_counts_.end() ? 0 : found->second;
            break;
          }
          case Place::kAll: count = library_.factory().size(); break;
          case Place::kTables: count = tables_count_; break;
          case Place::kFolder:
            for (const patch::ShapeEntry& entry : library_.factory())
              count += entry.folder == library_.factoryFolders()[static_cast<size_t>(hit.place.index)] ? 1 : 0;
            break;
          default: continue;
        }
        g.setColour(colours::kDimText);
        g.drawText(juce::String(static_cast<int>(count)), hit.area.toFloat().withTrimmedRight(6.0f), juce::Justification::centredRight);
      }
    }
  }

  void ShapeBrowser::paintOverChildren(juce::Graphics& g) {
    // The search field's lens (over the field).
    auto lens = juce::Rectangle<float>(static_cast<float>(search_.getX() + 9), static_cast<float>(search_.getY() + 7), 9.0f, 9.0f);
    g.setColour(colours::kDimText);
    g.drawEllipse(lens, 1.4f);
    g.drawLine(lens.getRight() - 1.0f, lens.getBottom() - 1.0f, lens.getRight() + 3.0f, lens.getBottom() + 3.0f, 1.5f);
  }

  void ShapeBrowser::mouseMove(const juce::MouseEvent& event) {
    Place place;
    int action = actionAt(event.getPosition(), place);
    if (action != hover_action_ || !(place == hover_place_)) {
      hover_action_ = action;
      hover_place_ = place;
      repaint();
    }
  }

  void ShapeBrowser::mouseExit(const juce::MouseEvent&) {
    hover_action_ = kNoAction;
    repaint();
  }

  void ShapeBrowser::mouseDown(const juce::MouseEvent& event) {
    Place place;
    int action = actionAt(event.getPosition(), place);
    if (event.mods.isPopupMenu()) {
      if (action == kGoPlace)
        placeMenu(place);
      return;
    }
    switch (action) {
      case kClose: close(); break;
      case kKeep: keep(); break;
      case kSave: saveShape(); break;
      case kEdit:
        kept_ = true; // the editor opens on the shape the LFO has now
        if (edit_)
          juce::MessageManager::callAsync(edit_);
        close();
        break;
      case kLayout:
        library_.setCompact(!compact());
        setSize(compact() ? kCompactWidth : kFullWidth, compact() ? kCompactHeight : kFullHeight);
        resized();
        repaint();
        break;
      case kBack:
        if (!back_.empty()) {
          forward_.push_back(place_);
          Place to = back_.back();
          back_.pop_back();
          show(to, false);
        }
        break;
      case kForward:
        if (!forward_.empty()) {
          back_.push_back(place_);
          Place to = forward_.back();
          forward_.pop_back();
          show(to, false);
        }
        break;
      case kAddLocation: addLocation(); break;
      case kGoPlace: show(place); break;
      default: break;
    }
  }

  bool ShapeBrowser::keyPressed(const juce::KeyPress& key) {
    int code = key.getKeyCode();
    int count = static_cast<int>(entries_.size());
    if (code == juce::KeyPress::escapeKey) {
      close();
      return true;
    }
    if (code == juce::KeyPress::returnKey) {
      keep();
      return true;
    }
    if (count == 0)
      return false;
    int columns = grid_->columns();
    int move = code == juce::KeyPress::rightKey ? 1 : code == juce::KeyPress::leftKey ? -1 : code == juce::KeyPress::downKey ? columns
               : code == juce::KeyPress::upKey ? -columns : 0;
    if (move == 0)
      return false;
    int at = selected_ < 0 ? (move > 0 ? 0 : count - 1) : juce::jlimit(0, count - 1, selected_ + move);
    pick(at);
    return true;
  }
} // namespace modulith::ui2
