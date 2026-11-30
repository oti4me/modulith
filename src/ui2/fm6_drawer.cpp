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

#include "fm6_drawer.h"

#include "fm6/dx7.h"
#include "theme.h"

#include <cmath>
#include <functional>

namespace modulith::ui2 {
  namespace {
    using patch::Fm6Voice;

    // Where operator n's (1..6) bytes start.
    int opBase(int n) { return (6 - n) * 21; }
    int byteOf(const Fm6Voice& voice, int index) { return voice[static_cast<size_t>(index)]; }
    void setByte(Fm6Voice& voice, int index, int value) {
      voice[static_cast<size_t>(index)] = static_cast<uint8_t>(juce::jlimit(0, fm6::maximum(index) > 0 ? fm6::maximum(index) : 127, value));
    }

    juce::Colour accent() { return themed(0xffcc8520); }
    juce::Colour accentSoft() { return themed(0xffd9a45a); }

    // A MIDI note's name (C3 is 60, as everywhere in Modulith).
    juce::String noteName(int note) {
      static const char* const kNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
      note = juce::jlimit(0, 127, note);
      return juce::String(kNames[note % 12]) + juce::String(note / 12 - 2);
    }

    juce::String frequencyText(const Fm6Voice& voice, int n) {
      int base = opBase(n);
      int coarse = byteOf(voice, base + 18), fine = byteOf(voice, base + 19);
      if (byteOf(voice, base + 17) != 0) {
        double hertz = std::pow(10.0, (coarse & 3) + fine / 100.0);
        return hertz >= 1000.0 ? juce::String(hertz / 1000.0, 2) + " kHz" : juce::String(hertz, hertz < 10.0 ? 2 : 1) + " Hz";
      }
      double ratio = (coarse == 0 ? 0.5 : coarse) * (1.0 + fine / 100.0);
      return juce::String::fromUTF8("\xc3\x97") + juce::String(ratio, 2);
    }

    const char* const kCurves[] = { "-LIN", "-EXP", "+EXP", "+LIN" };

    // The engine's keyboard level scaling (fm6/dx7.cpp), for drawing it.
    int scaleCurve(int group, int depth, int curve) {
      static const int kExp[] = { 0,  1,  2,  3,  4,  5,  6,  7,   8,   9,   11,  14,  16,  19,  23,  27,  33,
                                  39, 47, 56, 66, 80, 94, 110, 126, 142, 158, 174, 190, 206, 222, 238, 250 };
      int scale = curve == 0 || curve == 3 ? (group * depth * 329) >> 12 : (kExp[std::min(group, 32)] * depth * 329) >> 15;
      return curve < 2 ? -scale : scale;
    }
    int scaleLevel(int note, int bp, int ld, int rd, int lc, int rc) {
      int offset = note - bp - 17;
      return offset >= 0 ? scaleCurve((offset + 1) / 3, rd, rc) : scaleCurve(-(offset - 1) / 3, ld, lc);
    }

    // The algorithm picker: all 32 wirings, the current one lit.
    class AlgorithmPicker : public juce::Component {
      public:
        AlgorithmPicker(UiContext& context, std::string module_id) : context_(context), module_id_(std::move(module_id)) {
          setSize(8 * kCell + 12, 4 * kRow + 34);
        }
        void paint(juce::Graphics& g) override {
          int current = byteOf(fm6Voice(context_, module_id_), 134);
          g.setColour(colours::kText);
          g.setFont(fonts::label(11.5f));
          g.drawText("ALGORITHM: PICK ONE OF 32", 8, 6, getWidth() - 16, 16, juce::Justification::centredLeft);
          for (int a = 0; a < 32; ++a) {
            auto cell = cellOf(a).toFloat();
            if (a == current || a == hover_) {
              g.setColour(accent().withAlpha(a == current ? 0.22f : 0.1f));
              g.fillRoundedRectangle(cell, 4.0f);
            }
            drawFm6Wiring(g, cell.withTrimmedBottom(14.0f).reduced(2.0f, 1.0f), a, nullptr, accent(), colours::kPanel, -1, false,
                          6.0f);
            g.setColour(a == current ? accentSoft() : colours::kDimText);
            g.setFont(fonts::label(10.5f));
            g.drawText(juce::String(a + 1), cell.removeFromBottom(14.0f), juce::Justification::centred);
          }
        }
        void mouseMove(const juce::MouseEvent& event) override {
          int at = algorithmAt(event.getPosition());
          if (at != hover_) {
            hover_ = at;
            repaint();
          }
        }
        void mouseExit(const juce::MouseEvent&) override {
          hover_ = -1;
          repaint();
        }
        void mouseUp(const juce::MouseEvent& event) override {
          int at = algorithmAt(event.getPosition());
          if (at < 0)
            return;
          Fm6Voice voice = fm6Voice(context_, module_id_);
          voice[134] = static_cast<uint8_t>(at);
          setFm6Voice(context_, module_id_, voice);
          if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
        }

      private:
        static constexpr int kCell = 44, kRow = 54;
        juce::Rectangle<int> cellOf(int a) const { return { 6 + (a % 8) * kCell, 28 + (a / 8) * kRow, kCell - 2, kRow - 4 }; }
        int algorithmAt(juce::Point<int> at) const {
          for (int a = 0; a < 32; ++a)
            if (cellOf(a).contains(at))
              return a;
          return -1;
        }
        UiContext& context_;
        std::string module_id_;
        int hover_ = -1;
    };
  } // namespace

  // ---------------------------------------------------------------- the voice

  Fm6Voice fm6Voice(UiContext& context, const std::string& module_id) {
    const patch::Module* module = context.patch().findModule(module_id);
    return patch::fm6VoiceFromState(module ? module->state : json());
  }

  void setFm6Voice(UiContext& context, const std::string& module_id, const Fm6Voice& voice) {
    context.check(context.editor().setState(module_id, patch::fm6VoiceToState(voice)));
  }

  int fm6DrawerTab(UiContext& context, const std::string& module_id) {
    auto found = context.layout().fm_drawers.find(module_id);
    return found == context.layout().fm_drawers.end() ? -1 : juce::jlimit(0, kFm6Tabs - 1, found->second);
  }

  void toggleFm6Drawer(UiContext& context, const std::string& module_id, int tab) {
    auto& drawers = context.layout().fm_drawers;
    auto found = drawers.find(module_id);
    if (found != drawers.end() && found->second == tab)
      drawers.erase(found);
    else
      drawers[module_id] = tab;
    if (context.relayout)
      context.relayout();
  }

  // ---------------------------------------------------------------- the wiring

  Fm6Wiring fm6Wiring(int algorithm) {
    Fm6Wiring d;
    std::vector<int> bus[3];
    std::vector<int> modulators[6];
    for (int i = 0; i < 6; ++i) {
      int flags = fm6::Core::flags(algorithm, i);
      int in = (flags >> 4) & 3, out = flags & 3;
      if (in != 0)
        modulators[i] = bus[in];
      if (out == 0)
        d.carrier[i] = true;
      else if (flags & 4)
        bus[out].push_back(i);
      else
        bus[out] = { i };
      if ((flags & 0xc0) == 0xc0)
        d.feedback = i;
    }
    int targets[6] = {};
    int primary[6] = { -1, -1, -1, -1, -1, -1 };
    for (int t = 0; t < 6; ++t) {
      for (int m : modulators[t]) {
        d.edges.push_back({ m, t });
        targets[m]++;
        if (primary[m] < 0)
          primary[m] = t;
      }
    }
    std::function<int(int)> width = [&](int i) {
      int sum = 0;
      for (int m = 0; m < 6; ++m)
        if (primary[m] == i && targets[m] == 1)
          sum += width(m);
      return std::max(1, sum);
    };
    std::function<void(int, int, int)> place = [&](int i, int start, int row) {
      d.row[i] = row;
      d.x[i] = start + width(i) * 0.5f;
      int s = start;
      for (int m = 5; m >= 0; --m) {
        if (primary[m] == i && targets[m] == 1) {
          place(m, s, row + 1);
          s += width(m);
        }
      }
    };
    int cursor = 0;
    for (int i = 5; i >= 0; --i) {
      if (d.carrier[i]) {
        place(i, cursor, 0);
        cursor += width(i);
      }
    }
    for (int m = 0; m < 6; ++m) {
      if (targets[m] > 1) {
        float sum = 0.0f;
        int top = 0;
        for (auto [from, to] : d.edges) {
          if (from == m) {
            sum += d.x[to];
            top = std::max(top, d.row[to]);
          }
        }
        d.x[m] = sum / static_cast<float>(targets[m]);
        d.row[m] = top + 1;
      }
    }
    d.columns = std::max(1, cursor);
    for (int i = 0; i < 6; ++i)
      d.rows = std::max(d.rows, d.row[i] + 1);
    return d;
  }

  std::array<juce::Rectangle<float>, 6> fm6WiringBoxes(const Fm6Wiring& d, juce::Rectangle<float> area, float max_box) {
    area.removeFromBottom(area.getHeight() * 0.1f + 4.0f);
    float cell = area.getWidth() / static_cast<float>(d.columns);
    float rise = area.getHeight() / static_cast<float>(std::max(d.rows, 3));
    float size = juce::jlimit(4.0f, max_box, std::min(cell, rise) * 0.62f);
    std::array<juce::Rectangle<float>, 6> boxes;
    for (int i = 0; i < 6; ++i) {
      juce::Point<float> centre(area.getX() + d.x[i] * cell, area.getBottom() - (static_cast<float>(d.row[i]) + 0.5f) * rise);
      boxes[static_cast<size_t>(i)] = juce::Rectangle<float>(size, size).withCentre(centre);
    }
    return boxes;
  }

  void drawFm6Wiring(juce::Graphics& g, juce::Rectangle<float> area, int algorithm, const Fm6Voice* voice,
                     juce::Colour colour, juce::Colour background, int selected, bool labels, float max_box) {
    Fm6Wiring d = fm6Wiring(algorithm);
    auto boxes = fm6WiringBoxes(d, area, max_box);
    float line = labels ? 1.2f : 0.9f;
    float bus = area.getBottom() - 2.0f;
    float left = area.getRight(), right = area.getX();
    g.setColour(colours::kDimText);
    for (int i = 0; i < 6; ++i) {
      if (!d.carrier[i])
        continue;
      auto box = boxes[static_cast<size_t>(i)];
      g.drawLine(box.getCentreX(), box.getBottom(), box.getCentreX(), bus, line);
      left = std::min(left, box.getCentreX());
      right = std::max(right, box.getCentreX());
    }
    g.drawLine(left - 3.0f, bus, right + 3.0f, bus, line + 0.3f);
    for (auto [from, to] : d.edges) {
      auto a = boxes[static_cast<size_t>(from)], b = boxes[static_cast<size_t>(to)];
      g.drawLine(a.getCentreX(), a.getBottom(), b.getCentreX(), b.getY(), line);
    }
    if (d.feedback >= 0) {
      auto box = boxes[static_cast<size_t>(d.feedback)];
      float loop = box.getWidth() * 0.34f;
      juce::Path path;
      path.startNewSubPath(box.getRight(), box.getCentreY());
      path.lineTo(box.getRight() + loop, box.getCentreY());
      path.lineTo(box.getRight() + loop, box.getY() - loop);
      path.lineTo(box.getCentreX(), box.getY() - loop);
      path.lineTo(box.getCentreX(), box.getY());
      g.setColour(voice && (*voice)[135] == 0 ? colours::kDimText : colour);
      g.strokePath(path, juce::PathStrokeType(line));
    }
    for (int i = 0; i < 6; ++i) {
      auto box = boxes[static_cast<size_t>(i)];
      bool on = !voice || ((*voice)[155] & (1u << i)) != 0;
      float level = voice ? (*voice)[static_cast<size_t>(i * 21 + 16)] / 99.0f : 1.0f;
      if (i == selected) {
        g.setColour(accentSoft());
        g.drawRoundedRectangle(box.expanded(3.0f), 4.0f, 1.5f);
      }
      g.setColour(background);
      g.fillRoundedRectangle(box, 3.0f);
      if (d.carrier[i] && on) {
        g.setColour(colour.withAlpha(voice ? 0.25f + 0.65f * level : 0.9f));
        g.fillRoundedRectangle(box, 3.0f);
      }
      g.setColour(on ? (d.carrier[i] ? colour : colours::kText) : colours::kDimText.withAlpha(0.5f));
      g.drawRoundedRectangle(box, 3.0f, line);
      if (labels) {
        g.setColour(on ? (d.carrier[i] ? colours::kOutline : colours::kBrightText) : colours::kDimText);
        g.setFont(fonts::label(juce::jlimit(9.0f, 13.0f, box.getHeight() * 0.5f)));
        g.drawText(juce::String(6 - i), box, juce::Justification::centred);
      }
    }
  }

  // ---------------------------------------------------------------- menus

  void showFm6OperatorMenu(UiContext& context, const std::string& module_id, int n, juce::Component* target) {
    Fm6Voice voice = fm6Voice(context, module_id);
    int bit = 1 << (6 - n);
    bool on = (voice[155] & bit) != 0;
    juce::PopupMenu menu;
    menu.addSectionHeader("Operator " + juce::String(n));
    UiContext* ctx = &context;
    std::string id = module_id;
    auto change = [ctx, id](std::function<void(Fm6Voice&)> edit) {
      Fm6Voice v = fm6Voice(*ctx, id);
      edit(v);
      setFm6Voice(*ctx, id, v);
    };
    menu.addItem(on ? "Turn Off" : "Turn On", [change, bit] { change([bit](Fm6Voice& v) { v[155] = static_cast<uint8_t>(v[155] ^ bit); }); });
    menu.addItem("Solo (only this one on)", [change, bit] { change([bit](Fm6Voice& v) { v[155] = static_cast<uint8_t>(bit); }); });
    menu.addItem("All Operators On", [change] { change([](Fm6Voice& v) { v[155] = 0x3f; }); });
    menu.addSeparator();
    menu.addItem("Copy Operator", [voice, n] {
      json values = json::array();
      for (int i = 0; i < 21; ++i)
        values.push_back(static_cast<int>(voice[static_cast<size_t>(opBase(n) + i)]));
      json clip = json::object();
      clip["fm6_operator"] = values;
      juce::SystemClipboard::copyTextToClipboard(clip.dump());
    });
    json clip = json::parse(juce::SystemClipboard::getTextFromClipboard().toStdString(), nullptr, false);
    bool can_paste = clip.is_object() && clip.count("fm6_operator") > 0 && clip["fm6_operator"].is_array() &&
        clip["fm6_operator"].size() == 21;
    menu.addItem("Paste Operator", can_paste, false, [change, clip, n] {
      change([&clip, n](Fm6Voice& v) {
        for (int i = 0; i < 21; ++i) {
          const json& value = clip["fm6_operator"][static_cast<size_t>(i)];
          setByte(v, opBase(n) + i, value.is_number() ? value.get<int>() : 0);
        }
      });
    });
    juce::PopupMenu swap;
    for (int other = 1; other <= 6; ++other) {
      if (other == n)
        continue;
      swap.addItem("Operator " + juce::String(other), [change, n, other] {
        change([n, other](Fm6Voice& v) {
          for (int i = 0; i < 21; ++i)
            std::swap(v[static_cast<size_t>(opBase(n) + i)], v[static_cast<size_t>(opBase(other) + i)]);
        });
      });
    }
    menu.addSubMenu("Swap With", swap);
    menu.addItem("Reset Operator", [change, n] {
      change([n](Fm6Voice& v) {
        Fm6Voice init = fm6::initVoice();
        // As the init voice's heard operator if this one is heard, else a silent modulator.
        bool heard = fm6::Core::isCarrier(v[134], 6 - n);
        for (int i = 0; i < 21; ++i)
          v[static_cast<size_t>(opBase(n) + i)] = init[static_cast<size_t>(opBase(1) + i)];
        if (!heard)
          v[static_cast<size_t>(opBase(n) + 16)] = 0;
      });
    });
    auto options = juce::PopupMenu::Options();
    if (target)
      options = options.withTargetComponent(target);
    menu.showMenuAsync(options);
  }

  void showFm6AlgorithmPicker(UiContext& context, const std::string& module_id, juce::Component& anchor) {
    if (context.callOut)
      context.callOut(std::make_unique<AlgorithmPicker>(context, module_id), anchor);
  }

  // ---------------------------------------------------------------- the drawer

  Fm6Drawer::Fm6Drawer(UiContext& context, std::string module_id) : context_(context), module_id_(std::move(module_id)) {
    tab_ = std::max(0, fm6DrawerTab(context_, module_id_));
    shown_ = fm6Voice(context_, module_id_);
    setWantsKeyboardFocus(true);
    name_ = std::make_unique<juce::TextEditor>();
    name_->setInputRestrictions(10);
    name_->setFont(fonts::light(17.0f));
    name_->setColour(juce::TextEditor::backgroundColourId, colours::kInset);
    name_->setColour(juce::TextEditor::textColourId, colours::kBrightText);
    name_->setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    name_->setColour(juce::TextEditor::focusedOutlineColourId, accent().withAlpha(0.6f));
    auto commit = [this] {
      Fm6Voice voice = fm6Voice(context_, module_id_);
      patch::setFm6VoiceName(voice, name_->getText().toUpperCase().toStdString());
      write(voice);
    };
    name_->onReturnKey = commit;
    name_->onFocusLost = commit;
    addChildComponent(*name_);
    startTimerHz(15);
  }

  Fm6Drawer::~Fm6Drawer() { stopTimer(); }

  void Fm6Drawer::timerCallback() {
    Fm6Voice now = fm6Voice(context_, module_id_);
    if (now != shown_) {
      shown_ = now;
      if (name_->isVisible() && !name_->hasKeyboardFocus(false))
        name_->setText(juce::String(patch::fm6VoiceName(now)), false);
      repaint();
    }
  }

  void Fm6Drawer::write(const Fm6Voice& voice) {
    setFm6Voice(context_, module_id_, voice);
    shown_ = fm6Voice(context_, module_id_);
    repaint();
  }

  void Fm6Drawer::setTab(int tab) {
    tab = juce::jlimit(0, kFm6Tabs - 1, tab);
    if (tab == tab_)
      return;
    tab_ = tab;
    context_.layout().fm_drawers[module_id_] = tab;
    layoutTab();
    repaint();
    // The panel outlines the operator the drawer shows.
    if (auto* parent = getParentComponent())
      parent->repaint();
  }

  void Fm6Drawer::resized() { layoutTab(); }

  void Fm6Drawer::addField(juce::Rectangle<int> area, const juce::String& label, std::function<int(const Fm6Voice&)> get,
                           std::function<void(Fm6Voice&, int)> set, int min, int max, std::function<juce::String(int)> format,
                           Field::Kind kind, bool highlight) {
    Field field;
    field.area = area;
    field.label = label;
    field.get = std::move(get);
    field.set = std::move(set);
    field.min = min;
    field.max = max;
    field.format = std::move(format);
    field.kind = kind;
    field.accent = highlight;
    fields_.push_back(std::move(field));
  }

  void Fm6Drawer::layoutTab() {
    fields_.clear();
    auto bounds = getLocalBounds().reduced(10, 0);
    // The tab strip.
    auto strip = bounds.removeFromTop(34).withTrimmedTop(5).withTrimmedBottom(3);
    close_area_ = strip.removeFromRight(34);
    int x = strip.getX();
    for (int t = 0; t < kFm6Tabs; ++t) {
      int w = t < 6 ? 56 : (t == kFm6PitchEnv ? 92 : 58);
      if (t == kFm6Lfo)
        x += 12;
      tab_areas_[t] = { x, strip.getY(), w, strip.getHeight() };
      x += w + 4;
    }
    bounds.removeFromTop(6);
    envelope_area_ = scaling_area_ = wiring_area_ = picker_area_ = {};
    for (auto& area : wave_areas_)
      area = {};
    name_->setVisible(tab_ == kFm6VoiceTab);
    const int row = 24, gap = 6;

    auto numberFields = [&](juce::Rectangle<int> area, std::vector<std::tuple<juce::String, int, int, int>> specs) {
      // (label, byte, min, max) across the area.
      int count = static_cast<int>(specs.size());
      int w = (area.getWidth() - (count - 1) * gap) / count;
      for (int i = 0; i < count; ++i) {
        auto [label, index, min, max] = specs[static_cast<size_t>(i)];
        addField({ area.getX() + i * (w + gap), area.getY(), w, row }, label,
                 [index](const Fm6Voice& v) { return byteOf(v, index); }, [index](Fm6Voice& v, int value) { setByte(v, index, value); },
                 min, max);
      }
    };

    if (tab_ < 6 || tab_ == kFm6PitchEnv) {
      // The envelope on the left, its eight numbers under it.
      auto left = bounds.removeFromLeft(static_cast<int>(bounds.getWidth() * (tab_ < 6 ? 0.52f : 0.62f)));
      bounds.removeFromLeft(14);
      envelope_area_ = left.removeFromTop(left.getHeight() - row - gap - 22);
      left.removeFromTop(gap);
      auto numbers = left.removeFromTop(row);
      int base = envelopeOffset();
      int w = (numbers.getWidth() - 7 * 4) / 8;
      for (int s = 0; s < 4; ++s) {
        int rate = base + s, level = base + 4 + s;
        addField({ numbers.getX() + (2 * s) * (w + 4), numbers.getY(), w, row }, "R" + juce::String(s + 1),
                 [rate](const Fm6Voice& v) { return byteOf(v, rate); }, [rate](Fm6Voice& v, int value) { setByte(v, rate, value); }, 0, 99);
        std::function<juce::String(int)> show = nullptr;
        if (tab_ == kFm6PitchEnv)
          show = [](int value) { return (value > 50 ? "+" : "") + juce::String(value - 50); };
        addField({ numbers.getX() + (2 * s + 1) * (w + 4), numbers.getY(), w, row }, "L" + juce::String(s + 1),
                 [level](const Fm6Voice& v) { return byteOf(v, level); }, [level](Fm6Voice& v, int value) { setByte(v, level, value); }, 0,
                 99, show, Field::kNumber, true);
      }
    }

    if (tab_ < 6) {
      int n = tab_ + 1, b = opBase(n);
      auto right = bounds;
      // Frequency.
      auto freq = right.removeFromTop(row + 8);
      freq.removeFromLeft(118); // the frequency itself is drawn here
      auto on = freq.removeFromRight(58).withHeight(row).translated(0, 4);
      int bit = 1 << (6 - n);
      addField(on, "On", [bit](const Fm6Voice& v) { return (v[155] & bit) ? 1 : 0; },
               [bit](Fm6Voice& v, int value) { v[155] = static_cast<uint8_t>(value ? (v[155] | bit) : (v[155] & ~bit)); }, 0, 1,
               nullptr, Field::kToggle, true);
      freq.removeFromRight(gap);
      addField(freq.withHeight(row).translated(0, 4), "Mode", [b](const Fm6Voice& v) { return byteOf(v, b + 17); },
               [b](Fm6Voice& v, int value) { setByte(v, b + 17, value); }, 0, 1,
               [](int value) { return juce::String(value ? "FIXED" : "RATIO"); }, Field::kCycle);
      right.removeFromTop(gap);
      auto tune = right.removeFromTop(row);
      {
        int w = (tune.getWidth() - 2 * gap) / 3;
        addField({ tune.getX(), tune.getY(), w, row }, "Coarse", [b](const Fm6Voice& v) { return byteOf(v, b + 18); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 18, value); }, 0, 31);
        addField({ tune.getX() + w + gap, tune.getY(), w, row }, "Fine", [b](const Fm6Voice& v) { return byteOf(v, b + 19); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 19, value); }, 0, 99);
        addField({ tune.getX() + 2 * (w + gap), tune.getY(), w, row }, "Detune", [b](const Fm6Voice& v) { return byteOf(v, b + 20); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 20, value); }, 0, 14,
                 [](int value) { return (value > 7 ? "+" : "") + juce::String(value - 7); });
      }
      right.removeFromTop(gap);
      numberFields(right.removeFromTop(row),
                   { { "Level", b + 16, 0, 99 }, { "Velocity", b + 15, 0, 7 }, { "AMS", b + 14, 0, 3 }, { "Rate key", b + 13, 0, 7 } });
      fields_[fields_.size() - 4].accent = true;
      right.removeFromTop(gap + 2);
      auto keys_row = right.removeFromBottom(row + 22).withTrimmedBottom(22);
      scaling_area_ = right.withTrimmedBottom(gap);
      {
        int w = (keys_row.getWidth() - 4 * gap) / 5;
        int kx = keys_row.getX();
        addField({ kx, keys_row.getY(), w, row }, "Break", [b](const Fm6Voice& v) { return byteOf(v, b + 8); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 8, value); }, 0, 99, [](int value) { return noteName(value + 21); });
        addField({ kx + (w + gap), keys_row.getY(), w, row }, "Left", [b](const Fm6Voice& v) { return byteOf(v, b + 9); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 9, value); }, 0, 99);
        addField({ kx + 2 * (w + gap), keys_row.getY(), w, row }, "", [b](const Fm6Voice& v) { return byteOf(v, b + 11); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 11, value); }, 0, 3, [](int value) { return juce::String(kCurves[value & 3]); },
                 Field::kCycle);
        addField({ kx + 3 * (w + gap), keys_row.getY(), w, row }, "Right", [b](const Fm6Voice& v) { return byteOf(v, b + 10); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 10, value); }, 0, 99);
        addField({ kx + 4 * (w + gap), keys_row.getY(), w, row }, "", [b](const Fm6Voice& v) { return byteOf(v, b + 12); },
                 [b](Fm6Voice& v, int value) { setByte(v, b + 12, value); }, 0, 3, [](int value) { return juce::String(kCurves[value & 3]); },
                 Field::kCycle);
      }
    }
    else if (tab_ == kFm6PitchEnv) {
      auto right = bounds;
      right.removeFromTop(4);
      // Nothing else to set: the explanation is painted here.
      (void)right;
    }
    else if (tab_ == kFm6Lfo) {
      auto left = bounds.removeFromLeft(bounds.getWidth() / 2);
      bounds.removeFromLeft(14);
      auto waves = left.removeFromTop(row + 4);
      for (int w = 0; w < 6; ++w)
        wave_areas_[static_cast<size_t>(w)] = { waves.getX() + w * 44, waves.getY(), 40, row + 4 };
      left.removeFromTop(gap);
      envelope_area_ = {}; // the preview below is not draggable
      scaling_area_ = left.withTrimmedBottom(26); // the preview
      auto right = bounds;
      numberFields(right.removeFromTop(row), { { "Speed", 137, 0, 99 }, { "Delay", 138, 0, 99 } });
      right.removeFromTop(gap);
      numberFields(right.removeFromTop(row), { { "Pitch depth", 139, 0, 99 }, { "Amp depth", 140, 0, 99 } });
      right.removeFromTop(gap);
      numberFields(right.removeFromTop(row), { { "Pitch sens", 143, 0, 7 } });
      right.removeFromTop(gap);
      addField(right.removeFromTop(row), "Key sync", [](const Fm6Voice& v) { return byteOf(v, 141); },
               [](Fm6Voice& v, int value) { setByte(v, 141, value); }, 0, 1, nullptr, Field::kToggle, true);
    }
    else { // the voice
      auto left = bounds.removeFromLeft(static_cast<int>(bounds.getWidth() * 0.42f));
      bounds.removeFromLeft(14);
      wiring_area_ = left.withTrimmedBottom(22);
      auto right = bounds;
      name_->setBounds(right.removeFromTop(30));
      if (!name_->hasKeyboardFocus(false))
        name_->setText(juce::String(patch::fm6VoiceName(shown_)), false);
      right.removeFromTop(gap + 2);
      auto alg = right.removeFromTop(row);
      picker_area_ = alg.removeFromRight(110);
      alg.removeFromRight(gap);
      addField(alg, "Algorithm", [](const Fm6Voice& v) { return byteOf(v, 134); }, [](Fm6Voice& v, int value) { setByte(v, 134, value); },
               0, 31, [](int value) { return juce::String(value + 1); });
      right.removeFromTop(gap);
      auto fb = right.removeFromTop(row);
      int w = (fb.getWidth() - gap) / 2;
      addField(fb.removeFromLeft(w), "Feedback", [](const Fm6Voice& v) { return byteOf(v, 135); },
               [](Fm6Voice& v, int value) { setByte(v, 135, value); }, 0, 7);
      fb.removeFromLeft(gap);
      addField(fb, "Transpose", [](const Fm6Voice& v) { return byteOf(v, 144); }, [](Fm6Voice& v, int value) { setByte(v, 144, value); },
               0, 48, [](int value) { return (value > 24 ? "+" : "") + juce::String(value - 24); });
      right.removeFromTop(gap);
      addField(right.removeFromTop(row), "Oscillator key sync", [](const Fm6Voice& v) { return byteOf(v, 136); },
               [](Fm6Voice& v, int value) { setByte(v, 136, value); }, 0, 1, nullptr, Field::kToggle, true);
      right.removeFromTop(gap + 4);
      auto ops = right.removeFromTop(row);
      int ow = (ops.getWidth() - 5 * 4) / 6;
      for (int n = 1; n <= 6; ++n) {
        int bit = 1 << (6 - n);
        addField({ ops.getX() + (n - 1) * (ow + 4), ops.getY(), ow, row }, "Op " + juce::String(n),
                 [bit](const Fm6Voice& v) { return (v[155] & bit) ? 1 : 0; },
                 [bit](Fm6Voice& v, int value) { v[155] = static_cast<uint8_t>(value ? (v[155] | bit) : (v[155] & ~bit)); }, 0, 1,
                 nullptr, Field::kToggle, true);
      }
    }
  }

  int Fm6Drawer::envelopeOffset() const { return tab_ == kFm6PitchEnv ? 126 : opBase(tab_ + 1); }

  std::array<juce::Point<float>, 6> Fm6Drawer::envelopePoints(const Fm6Voice& voice, juce::Rectangle<float> area) const {
    int base = envelopeOffset();
    float times[4];
    int from = byteOf(voice, base + 7);
    float total = 0.0f;
    for (int s = 0; s < 4; ++s) {
      int to = byteOf(voice, base + 4 + s);
      float rate = static_cast<float>(byteOf(voice, base + s));
      times[s] = std::log1p(std::exp((99.0f - rate) * 0.06f) * (0.1f + std::abs(to - from) / 99.0f));
      total += times[s];
      from = to;
    }
    float hold = std::max(0.25f * total, 0.5f);
    total += hold;
    float scale = area.getWidth() / std::max(total, 1e-3f);
    auto y = [&](int level) { return area.getBottom() - area.getHeight() * level / 99.0f; };
    std::array<juce::Point<float>, 6> points;
    float x = area.getX();
    points[0] = { x, y(byteOf(voice, base + 7)) };
    for (int s = 0; s < 3; ++s) {
      x += times[s] * scale;
      points[static_cast<size_t>(s + 1)] = { x, y(byteOf(voice, base + 4 + s)) };
    }
    x += hold * scale;
    points[4] = { x, y(byteOf(voice, base + 6)) };
    x += times[3] * scale;
    points[5] = { x, y(byteOf(voice, base + 7)) };
    return points;
  }

  // ---------------------------------------------------------------- painting

  void Fm6Drawer::paint(juce::Graphics& g) {
    g.fillAll(colours::kPanel);
    const Fm6Voice& voice = shown_;
    paintTabs(g, voice);
    if (tab_ < 6) {
      paintEnvelope(g, voice);
      paintOperator(g, voice);
    }
    else if (tab_ == kFm6PitchEnv) {
      paintEnvelope(g, voice);
      auto note = getLocalBounds().reduced(10, 0).withTrimmedTop(40);
      note.removeFromLeft(static_cast<int>(note.getWidth() * 0.62f) + 14);
      g.setColour(colours::kDimText);
      g.setFont(fonts::label(12.0f));
      g.drawFittedText("The pitch envelope moves every operator that follows the note. 50 is in tune: up is sharp, down "
                       "flat, up to four octaves at the ends. It starts from level 4, goes through 1, 2 and holds at 3; at key "
                       "up it returns to 4.",
                       note.removeFromTop(120), juce::Justification::topLeft, 8);
    }
    else if (tab_ == kFm6Lfo)
      paintLfo(g, voice);
    else
      paintVoice(g, voice);
    for (const Field& field : fields_)
      paintField(g, field, voice);
  }

  void Fm6Drawer::paintTabs(juce::Graphics& g, const Fm6Voice& voice) {
    g.setColour(colours::kHeader);
    g.fillRect(0, 0, getWidth(), 34);
    Fm6Wiring wiring = fm6Wiring(voice[134]);
    static const char* const kNames[] = { "LFO", "PITCH ENV", "VOICE" };
    for (int t = 0; t < kFm6Tabs; ++t) {
      auto area = tab_areas_[t].toFloat();
      bool open = t == tab_;
      g.setColour(open ? accent().withAlpha(0.22f) : colours::kInset.withAlpha(0.6f));
      g.fillRoundedRectangle(area, 4.0f);
      g.setFont(fonts::label(11.5f));
      g.setColour(open ? accentSoft() : colours::kText);
      if (t < 6) {
        int i = 5 - t; // engine index
        bool on = (voice[155] & (1u << i)) != 0;
        auto dot = juce::Rectangle<float>(8.0f, 8.0f).withCentre({ area.getX() + 13.0f, area.getCentreY() });
        if (wiring.carrier[i] && on) {
          g.setColour(accent());
          g.fillEllipse(dot);
        }
        else {
          g.setColour(on ? colours::kDimText : colours::kDimText.withAlpha(0.4f));
          g.drawEllipse(dot, 1.2f);
        }
        g.setColour(open ? accentSoft() : (on ? colours::kText : colours::kDimText));
        g.drawText("OP " + juce::String(t + 1), area.withTrimmedLeft(20.0f), juce::Justification::centredLeft);
      }
      else
        g.drawText(kNames[t - 6], area, juce::Justification::centred);
    }
    // What the shown operator does, then the button that closes the drawer.
    auto info = juce::Rectangle<int>(tab_areas_[kFm6Tabs - 1].getRight() + 12, 5, 0, 26);
    info.setRight(close_area_.getX() - 8);
    if (tab_ < 6 && info.getWidth() > 60) {
      int i = 5 - tab_;
      juce::StringArray targets;
      for (auto [from, to] : wiring.edges)
        if (from == i)
          targets.add(juce::String(6 - to));
      juce::String text = wiring.carrier[i] ? juce::String("heard") : "modulates " + targets.joinIntoString(", ");
      if (i == wiring.feedback && voice[135] > 0)
        text << ", feedback " << voice[135];
      g.setColour(colours::kDimText);
      g.setFont(fonts::label(11.0f));
      g.drawFittedText(text.toUpperCase(), info, juce::Justification::centredRight, 1, 0.8f);
    }
    auto close = close_area_.toFloat().reduced(2.0f);
    g.setColour(colours::kInset.withAlpha(0.6f));
    g.fillRoundedRectangle(close, 4.0f);
    skin::drawChevron(g, close, false, colours::kText, false);
  }

  void Fm6Drawer::paintEnvelope(juce::Graphics& g, const Fm6Voice& voice) {
    ScopedSurface display(themeHasSurfaces() ? Surface::kDisplay : currentSurface()); // a well in a two-tone theme
    auto area = envelope_area_.toFloat();
    g.setColour(colours::kDisplay);
    g.fillRoundedRectangle(area, 5.0f);
    auto plot = area.reduced(10.0f, 12.0f);
    g.setColour(themed(0x10bbbbbb));
    for (int i = 1; i < 6; ++i)
      g.fillRect(plot.getX() + plot.getWidth() * i / 6.0f, area.getY(), 1.0f, area.getHeight());
    if (tab_ == kFm6PitchEnv) {
      g.setColour(themed(0x22bbbbbb));
      float centre = plot.getBottom() - plot.getHeight() * 50.0f / 99.0f;
      for (float x = plot.getX(); x < plot.getRight(); x += 6.0f)
        g.fillRect(x, centre, 3.0f, 1.0f);
    }
    auto points = envelopePoints(voice, plot);
    bool carrier = tab_ < 6 && fm6::Core::isCarrier(voice[134], 5 - tab_);
    juce::Colour colour = tab_ == kFm6PitchEnv || carrier ? accent() : accentSoft();
    juce::Path line, fill;
    line.startNewSubPath(points[0]);
    fill.startNewSubPath(points[0].x, plot.getBottom());
    fill.lineTo(points[0]);
    for (size_t i = 1; i < points.size(); ++i) {
      line.lineTo(points[i]);
      fill.lineTo(points[i]);
    }
    fill.lineTo(points[5].x, plot.getBottom());
    fill.closeSubPath();
    if (tab_ < 6) {
      g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.34f), 0.0f, plot.getY(), colour.withAlpha(0.0f), 0.0f,
                                             plot.getBottom(), false));
      g.fillPath(fill);
    }
    g.setColour(colour);
    g.strokePath(line, juce::PathStrokeType(1.7f));
    // Key up.
    g.setColour(themed(0x48bbbbbb));
    for (float y = area.getY() + 4.0f; y < area.getBottom(); y += 5.0f)
      g.fillRect(points[4].x, y, 1.0f, 2.0f);
    g.setColour(colours::kDimText);
    g.setFont(fonts::label(10.5f));
    g.drawText("KEY UP", juce::Rectangle<float>(points[4].x + 4.0f, area.getY() + 3.0f, 60.0f, 14.0f), juce::Justification::centredLeft);
    for (size_t i : { 1u, 2u, 3u, 5u }) {
      auto dot = juce::Rectangle<float>(9.0f, 9.0f).withCentre(points[i]);
      g.setColour(colours::kPanel);
      g.fillEllipse(dot);
      g.setColour(drag_ == Drag::kEnvelopePoint && static_cast<int>(i) == drag_index_ ? colours::kBrightText : colour);
      g.drawEllipse(dot, 1.6f);
    }
    g.setColour(colours::kDimText);
    g.setFont(fonts::label(11.0f));
    auto hint = envelope_area_.withY(envelope_area_.getBottom() + 6 + 24 + 4).withHeight(18);
    g.drawFittedText("Drag a point: across is its rate, up its level. Double-click a number to type it.", hint,
                     juce::Justification::centredLeft, 1, 0.85f);
  }

  void Fm6Drawer::paintOperator(juce::Graphics& g, const Fm6Voice& voice) {
    int n = tab_ + 1;
    auto right = getLocalBounds().reduced(10, 0).withTrimmedTop(40);
    right.removeFromLeft(static_cast<int>(right.getWidth() * 0.52f) + 14);
    g.setColour(fm6::Core::isCarrier(voice[134], 6 - n) ? colours::kBrightText : colours::kText);
    g.setFont(fonts::light(26.0f));
    g.drawFittedText(frequencyText(voice, n), right.withWidth(114).withHeight(32), juce::Justification::centredLeft, 1, 0.7f);
    if (!scaling_area_.isEmpty())
      paintScaling(g, voice, scaling_area_.toFloat());
  }

  void Fm6Drawer::paintScaling(juce::Graphics& g, const Fm6Voice& voice, juce::Rectangle<float> area) {
    ScopedSurface display(themeHasSurfaces() ? Surface::kDisplay : currentSurface());
    int b = opBase(tab_ + 1);
    g.setColour(colours::kDisplay);
    g.fillRoundedRectangle(area, 5.0f);
    auto plot = area.reduced(6.0f, 4.0f);
    auto keys = plot.removeFromBottom(12.0f);
    // The keyboard from A-1 to C7.
    for (int k = 0; k < 52; ++k) {
      g.setColour(themed(0xff3a3c40));
      g.fillRect(keys.getX() + keys.getWidth() * k / 52.0f, keys.getY(), keys.getWidth() / 52.0f - 0.7f, keys.getHeight());
    }
    plot.removeFromBottom(2.0f);
    float mid = plot.getCentreY();
    g.setColour(themed(0x18bbbbbb));
    g.fillRect(plot.getX(), mid, plot.getWidth(), 1.0f);
    juce::Path path;
    for (int i = 0; i <= 100; ++i) {
      int note = 21 + 88 * i / 100;
      int offset = scaleLevel(note, byteOf(voice, b + 8), byteOf(voice, b + 9), byteOf(voice, b + 10), byteOf(voice, b + 11),
                              byteOf(voice, b + 12));
      float y = mid - juce::jlimit(-1.0f, 1.0f, offset / 99.0f) * plot.getHeight() * 0.5f;
      float x = plot.getX() + plot.getWidth() * i / 100.0f;
      if (i == 0)
        path.startNewSubPath(x, y);
      else
        path.lineTo(x, y);
    }
    juce::Colour colour = fm6::Core::isCarrier(voice[134], 5 - tab_) ? accent() : accentSoft();
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(1.5f));
    float bp_x = plot.getX() + plot.getWidth() * juce::jlimit(0.0f, 1.0f, (byteOf(voice, b + 8) + 21 - 21) / 88.0f);
    g.setColour(colour.withAlpha(0.5f));
    for (float y = plot.getY(); y < plot.getBottom(); y += 4.0f)
      g.fillRect(bp_x, y, 1.0f, 2.0f);
    auto dot = juce::Rectangle<float>(9.0f, 9.0f).withCentre({ bp_x, mid });
    g.setColour(colours::kPanel);
    g.fillEllipse(dot);
    g.setColour(colour);
    g.drawEllipse(dot, 1.5f);
    g.setColour(colours::kDimText);
    g.setFont(fonts::label(10.5f));
    g.drawText("LOUDER", plot.withHeight(13.0f).translated(4.0f, 0.0f), juce::Justification::centredLeft);
    g.drawText("SOFTER", plot.withTop(plot.getBottom() - 13.0f).translated(4.0f, 0.0f), juce::Justification::centredLeft);
  }

  void Fm6Drawer::paintLfo(juce::Graphics& g, const Fm6Voice& voice) {
    static const char* const kPaths[] = { "M1 9 L5 1 L9 9 L13 1 L17 9", "M1 1 L9 9 M9 1 L17 9", "M1 9 L9 1 M9 9 L17 1",
                                          "M1 9 V1 H9 V9 H17 V1", "M1 5 C3 -1 7 -1 9 5 C11 11 15 11 17 5", "M1 7 H5 V2 H9 V8 H13 V4 H17" };
    int wave = voice[142];
    for (int w = 0; w < 6; ++w) {
      auto area = wave_areas_[static_cast<size_t>(w)].toFloat();
      bool on = w == wave;
      g.setColour(on ? accent().withAlpha(0.22f) : colours::kInset.withAlpha(0.6f));
      g.fillRoundedRectangle(area, 4.0f);
      juce::Path path = juce::Drawable::parseSVGPath(kPaths[w]);
      path.applyTransform(path.getTransformToScaleToFit(area.reduced(10.0f, 8.0f), false));
      g.setColour(on ? accentSoft() : colours::kText);
      g.strokePath(path, juce::PathStrokeType(1.4f));
    }
    // A preview: the wave as it fades in over the delay.
    ScopedSurface display(themeHasSurfaces() ? Surface::kDisplay : currentSurface());
    auto area = scaling_area_.toFloat();
    g.setColour(colours::kDisplay);
    g.fillRoundedRectangle(area, 5.0f);
    auto plot = area.reduced(8.0f, 10.0f);
    float delay = voice[138] / 99.0f * 0.5f;
    float cycles = 2.0f + voice[137] / 99.0f * 6.0f;
    juce::Path path;
    uint32_t random = 12345u;
    float held = 0.0f;
    for (int i = 0; i <= 200; ++i) {
      float t = i / 200.0f;
      float phase = std::fmod(t * cycles, 1.0f);
      float value = 0.0f;
      switch (wave) {
        case 0: value = phase < 0.5f ? phase * 4.0f - 1.0f : 3.0f - phase * 4.0f; break;
        case 1: value = 1.0f - 2.0f * phase; break;
        case 2: value = 2.0f * phase - 1.0f; break;
        case 3: value = phase < 0.5f ? 1.0f : -1.0f; break;
        case 4: value = std::sin(phase * juce::MathConstants<float>::twoPi); break;
        default:
          if (i == 0 || std::fmod((t - 1.0f / 200.0f) * cycles, 1.0f) > phase) {
            random = random * 1664525u + 1013904223u;
            held = static_cast<float>(random >> 8) / 8388608.0f - 1.0f;
          }
          value = held;
          break;
      }
      float fade = delay <= 0.0f ? 1.0f : juce::jlimit(0.0f, 1.0f, (t - delay * 0.5f) / std::max(0.01f, delay));
      float x = plot.getX() + plot.getWidth() * t;
      float y = plot.getCentreY() - value * fade * plot.getHeight() * 0.45f;
      if (i == 0)
        path.startNewSubPath(x, y);
      else
        path.lineTo(x, y);
    }
    g.setColour(accent());
    g.strokePath(path, juce::PathStrokeType(1.5f));
    g.setColour(colours::kDimText);
    g.setFont(fonts::label(11.0f));
    g.drawFittedText("One LFO per voice. Pitch and amp depth act at once; the wheel and pressure add to them (the panel's "
                     "Wheel and Pressure knobs). Amp depth reaches only operators with AMS above 0.",
                     scaling_area_.withY(scaling_area_.getBottom() + 4).withHeight(22), juce::Justification::topLeft, 2, 0.85f);
  }

  void Fm6Drawer::paintVoice(juce::Graphics& g, const Fm6Voice& voice) {
    auto area = wiring_area_.toFloat();
    {
      ScopedSurface display(themeHasSurfaces() ? Surface::kDisplay : currentSurface());
      g.setColour(colours::kDisplay);
      g.fillRoundedRectangle(area, 5.0f);
      drawFm6Wiring(g, area.reduced(12.0f, 10.0f), voice[134], &voice, accent(), colours::kDisplay, -1, true, 34.0f);
    }
    g.setColour(colours::kDimText);
    g.setFont(fonts::label(11.0f));
    g.drawText("Click an operator to open it", wiring_area_.withY(wiring_area_.getBottom() + 4).withHeight(16),
               juce::Justification::centredLeft);
    auto picker = picker_area_.toFloat();
    g.setColour(colours::kInset);
    g.fillRoundedRectangle(picker, 4.0f);
    g.setColour(colours::kText);
    g.setFont(fonts::label(11.5f));
    g.drawText("PICK ONE...", picker, juce::Justification::centred);
  }

  void Fm6Drawer::paintField(juce::Graphics& g, const Field& field, const Fm6Voice& voice) {
    auto area = field.area.toFloat();
    int value = field.get(voice);
    bool lit = field.kind == Field::kToggle ? value != 0 : false;
    g.setColour(lit ? accent().withAlpha(0.2f) : colours::kInset.withAlpha(0.75f));
    g.fillRoundedRectangle(area, 4.0f);
    if (drag_ == Drag::kField && &fields_[static_cast<size_t>(std::max(0, drag_index_))] == &field) {
      g.setColour(accent().withAlpha(0.5f));
      g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);
    }
    auto inner = area.reduced(7.0f, 0.0f);
    if (field.kind == Field::kToggle) {
      g.setColour(lit ? accentSoft() : colours::kText);
      g.setFont(fonts::label(11.0f));
      g.drawFittedText(field.label.toUpperCase(), inner.toNearestInt(), juce::Justification::centred, 1, 0.8f);
      return;
    }
    juce::String shown = field.format ? field.format(value) : juce::String(value);
    if (field.label.isEmpty()) {
      g.setColour(colours::kBrightText);
      g.setFont(fonts::label(12.0f));
      g.drawFittedText(shown, inner.toNearestInt(), juce::Justification::centred, 1, 0.8f);
      return;
    }
    g.setFont(fonts::label(12.0f));
    float value_width = std::min(inner.getWidth() * 0.6f, juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), shown) + 2.0f);
    g.setColour(field.accent ? accentSoft() : colours::kBrightText);
    g.drawText(shown, inner.removeFromRight(value_width), juce::Justification::centredRight);
    g.setColour(colours::kDimText);
    g.setFont(fonts::label(10.5f));
    g.drawFittedText(field.label.toUpperCase(), inner.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
  }

  // ---------------------------------------------------------------- the mouse and keys

  int Fm6Drawer::fieldAt(juce::Point<int> at) const {
    for (size_t i = 0; i < fields_.size(); ++i)
      if (fields_[i].area.contains(at))
        return static_cast<int>(i);
    return -1;
  }

  void Fm6Drawer::mouseDown(const juce::MouseEvent& event) {
    grabKeyboardFocus();
    auto at = event.getPosition();
    drag_ = Drag::kNone;
    drag_index_ = -1;
    if (close_area_.contains(at)) {
      toggleFm6Drawer(context_, module_id_, tab_);
      return;
    }
    for (int t = 0; t < kFm6Tabs; ++t) {
      if (!tab_areas_[t].contains(at))
        continue;
      if (event.mods.isPopupMenu() && t < 6)
        showFm6OperatorMenu(context_, module_id_, t + 1, this);
      else if (t == tab_)
        toggleFm6Drawer(context_, module_id_, t);
      else
        setTab(t);
      return;
    }
    Fm6Voice voice = fm6Voice(context_, module_id_);
    if (event.mods.isPopupMenu()) {
      if (tab_ < 6)
        showFm6OperatorMenu(context_, module_id_, tab_ + 1, this);
      return;
    }
    if (tab_ == kFm6Lfo) {
      for (int w = 0; w < 6; ++w) {
        if (wave_areas_[static_cast<size_t>(w)].contains(at)) {
          voice[142] = static_cast<uint8_t>(w);
          write(voice);
          return;
        }
      }
    }
    if (tab_ == kFm6VoiceTab) {
      if (picker_area_.contains(at)) {
        showFm6AlgorithmPicker(context_, module_id_, *this);
        return;
      }
      if (wiring_area_.contains(at)) {
        auto boxes = fm6WiringBoxes(fm6Wiring(voice[134]), wiring_area_.toFloat().reduced(12.0f, 10.0f), 34.0f);
        for (int i = 0; i < 6; ++i)
          if (boxes[static_cast<size_t>(i)].expanded(4.0f).contains(at.toFloat()))
            setTab(5 - i);
        return;
      }
    }
    int field = fieldAt(at);
    if (field >= 0) {
      Field& f = fields_[static_cast<size_t>(field)];
      int value = f.get(voice);
      if (f.kind == Field::kToggle || f.kind == Field::kCycle) {
        f.set(voice, f.kind == Field::kToggle ? (value ? 0 : 1) : (value >= f.max ? f.min : value + 1));
        write(voice);
        return;
      }
      context_.editor().beginGesture();
      drag_ = Drag::kField;
      drag_index_ = field;
      drag_start_value_ = value;
      repaint();
      return;
    }
    if ((tab_ < 6 || tab_ == kFm6PitchEnv) && envelope_area_.contains(at)) {
      auto points = envelopePoints(voice, envelope_area_.toFloat().reduced(10.0f, 12.0f));
      int best = -1;
      float nearest = 14.0f;
      for (int i : { 1, 2, 3, 5, 0 }) {
        float distance = points[static_cast<size_t>(i)].getDistanceFrom(at.toFloat());
        if (distance < nearest) {
          nearest = distance;
          best = i;
        }
      }
      if (best >= 0) {
        context_.editor().beginGesture();
        drag_ = Drag::kEnvelopePoint;
        drag_index_ = best;
        last_drag_ = event.position;
        drag_accumulator_x_ = drag_accumulator_y_ = 0.0f;
        repaint();
      }
      return;
    }
    if (tab_ < 6 && scaling_area_.contains(at)) {
      int b = opBase(tab_ + 1);
      auto plot = scaling_area_.toFloat().reduced(6.0f, 4.0f);
      float bp_x = plot.getX() + plot.getWidth() * byteOf(voice, b + 8) / 88.0f;
      context_.editor().beginGesture();
      last_drag_ = event.position;
      drag_accumulator_x_ = drag_accumulator_y_ = 0.0f;
      if (std::abs(event.position.x - bp_x) < 10.0f)
        drag_ = Drag::kBreakPoint;
      else
        drag_ = event.position.x < bp_x ? Drag::kLeftDepth : Drag::kRightDepth;
    }
  }

  void Fm6Drawer::mouseDrag(const juce::MouseEvent& event) {
    if (drag_ == Drag::kNone)
      return;
    Fm6Voice voice = fm6Voice(context_, module_id_);
    Fm6Voice before = voice;
    if (drag_ == Drag::kField && drag_index_ >= 0) {
      Field& f = fields_[static_cast<size_t>(drag_index_)];
      // Small ranges move a step for every 12 pixels, the 0..99 ones for every 3.
      float pixels = f.max - f.min <= 7 ? 12.0f : 3.0f;
      int value = juce::jlimit(f.min, f.max, drag_start_value_ - juce::roundToInt(event.getDistanceFromDragStartY() / pixels));
      f.set(voice, value);
    }
    else {
      float dx = event.position.x - last_drag_.x, dy = event.position.y - last_drag_.y;
      last_drag_ = event.position;
      drag_accumulator_x_ += dx;
      drag_accumulator_y_ += dy;
      auto takeX = [this](float per_step) {
        int steps = static_cast<int>(drag_accumulator_x_ / per_step);
        drag_accumulator_x_ -= steps * per_step;
        return steps;
      };
      auto takeY = [this](float per_step) {
        int steps = static_cast<int>(drag_accumulator_y_ / per_step);
        drag_accumulator_y_ -= steps * per_step;
        return steps;
      };
      if (drag_ == Drag::kEnvelopePoint) {
        int base = envelopeOffset();
        float height = envelope_area_.toFloat().reduced(10.0f, 12.0f).getHeight();
        int stage = drag_index_ == 0 ? 3 : (drag_index_ == 5 ? 3 : drag_index_ - 1);
        int level_steps = takeY(height / 99.0f);
        setByte(voice, base + 4 + stage, byteOf(voice, base + 4 + stage) - level_steps);
        if (drag_index_ != 0) {
          // Further right is a slower stage: a lower rate.
          int rate_steps = takeX(2.5f);
          setByte(voice, base + stage, byteOf(voice, base + stage) - rate_steps);
        }
        else
          drag_accumulator_x_ = 0.0f;
      }
      else {
        int b = opBase(tab_ + 1);
        if (drag_ == Drag::kBreakPoint) {
          float per_key = scaling_area_.getWidth() / 88.0f;
          setByte(voice, b + 8, byteOf(voice, b + 8) + takeX(std::max(1.0f, per_key)));
        }
        else {
          int depth = drag_ == Drag::kLeftDepth ? b + 9 : b + 10;
          int curve = drag_ == Drag::kLeftDepth ? b + 11 : b + 12;
          // Toward the side the curve bends: up for the + curves, down for the - ones.
          int steps = takeY(1.2f);
          setByte(voice, depth, byteOf(voice, depth) + (byteOf(voice, curve) >= 2 ? -steps : steps));
        }
      }
    }
    if (voice != before)
      write(voice);
  }

  void Fm6Drawer::mouseUp(const juce::MouseEvent&) {
    if (drag_ != Drag::kNone)
      context_.editor().endGesture();
    drag_ = Drag::kNone;
    drag_index_ = -1;
    repaint();
  }

  void Fm6Drawer::mouseDoubleClick(const juce::MouseEvent& event) {
    int field = fieldAt(event.getPosition());
    if (field >= 0 && fields_[static_cast<size_t>(field)].kind == Field::kNumber)
      editField(field);
  }

  void Fm6Drawer::editField(int index) {
    const Field field = fields_[static_cast<size_t>(index)];
    typing_ = std::make_unique<juce::TextEditor>();
    typing_->setFont(fonts::label(12.0f));
    typing_->setJustification(juce::Justification::centredRight);
    typing_->setColour(juce::TextEditor::backgroundColourId, colours::kInset);
    typing_->setColour(juce::TextEditor::textColourId, colours::kBrightText);
    typing_->setColour(juce::TextEditor::focusedOutlineColourId, accent());
    typing_->setInputRestrictions(4, "-+0123456789");
    typing_->setBounds(field.area);
    // What is typed is what is shown (detune -7..7, transpose -24..24, algorithm 1..32).
    int shown_offset = 0;
    if (field.format) {
      juce::String probe = field.format(field.min);
      shown_offset = probe.getIntValue() - field.min;
    }
    typing_->setText(juce::String(field.get(shown_) + shown_offset), false);
    typing_->selectAll();
    juce::Component::SafePointer<Fm6Drawer> safe(this);
    auto done = [safe, index, shown_offset](bool keep) {
      if (!safe || !safe->typing_)
        return;
      if (keep && index < static_cast<int>(safe->fields_.size())) {
        Field& f = safe->fields_[static_cast<size_t>(index)];
        Fm6Voice voice = fm6Voice(safe->context_, safe->module_id_);
        f.set(voice, juce::jlimit(f.min, f.max, safe->typing_->getText().getIntValue() - shown_offset));
        safe->write(voice);
      }
      juce::MessageManager::callAsync([safe] {
        if (safe)
          safe->typing_ = nullptr;
      });
    };
    typing_->onReturnKey = [done] { done(true); };
    typing_->onFocusLost = [done] { done(true); };
    typing_->onEscapeKey = [done] { done(false); };
    addAndMakeVisible(*typing_);
    typing_->grabKeyboardFocus();
  }

  void Fm6Drawer::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) {
    int field = fieldAt(event.getPosition());
    if (field < 0 || fields_[static_cast<size_t>(field)].kind != Field::kNumber) {
      Component::mouseWheelMove(event, wheel);
      return;
    }
    int delta = wheel.deltaY > 0.0f ? 1 : (wheel.deltaY < 0.0f ? -1 : 0);
    if (delta == 0)
      return;
    Field& f = fields_[static_cast<size_t>(field)];
    Fm6Voice voice = fm6Voice(context_, module_id_);
    f.set(voice, juce::jlimit(f.min, f.max, f.get(voice) + delta));
    write(voice);
  }

  bool Fm6Drawer::keyPressed(const juce::KeyPress& key) {
    // Left and right step through the operators.
    if (tab_ < 6 && (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)) {
      setTab((tab_ + (key == juce::KeyPress::rightKey ? 1 : 5)) % 6);
      return true;
    }
    return false;
  }

  juce::Rectangle<int> Fm6Drawer::fieldArea(const juce::String& label) const {
    for (const Field& field : fields_)
      if (field.label == label)
        return field.area;
    return {};
  }

  juce::Point<int> Fm6Drawer::envelopePoint(int index) const {
    auto points = envelopePoints(shown_, envelope_area_.toFloat().reduced(10.0f, 12.0f));
    return points[static_cast<size_t>(juce::jlimit(0, 5, index))].toInt();
  }
} // namespace modulith::ui2
