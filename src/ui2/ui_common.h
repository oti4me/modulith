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

// Engine v2 editor (docs/07-engine-v2.md, E6): shared types, theme and helpers.

#pragma once

#include "juce_ui.h"
#include "engine_host.h"
#include "node_library.h"
#include "preset_library.h"

#include <functional>
#include <string>

namespace modulith::ui2 {
  namespace colours {
    const juce::Colour kBackground(0xff15171c);
    const juce::Colour kColumn(0xff1b1e24);
    const juce::Colour kPanel(0xff23262e);
    const juce::Colour kHeader(0xff2d313b);
    const juce::Colour kOutline(0xff3a3f4b);
    const juce::Colour kText(0xffe3e6ea);
    const juce::Colour kDimText(0xff8d93a0);
    const juce::Colour kAccent(0xff4fc3f7); // generators and values
    const juce::Colour kEffect(0xff81c784); // lanes and effects
    const juce::Colour kModulation(0xffffb74d); // modulators and routings
    const juce::Colour kDisabled(0xff555a66);
  } // namespace colours

  // What the editor's components share.
  class UiContext {
    public:
      UiContext(patch::EngineHost& host, std::function<void(int)> set_oversampling) :
          host_(host), set_oversampling_(std::move(set_oversampling)) { }

      patch::EngineHost& host() { return host_; }
      patch::PatchEditor& editor() { return host_.editor(); }
      const patch::Patch& patch() { return host_.editor().patch(); }
      // Changing the oversampling re-prepares every node, with audio suspended.
      void setOversampling(int oversample) { set_oversampling_(oversample); }

      // Reports an edit that failed (shown in the top bar).
      std::function<void(const std::string&)> report;
      // Opens the wavetable editor for an oscillator.
      std::function<void(const std::string&)> openWavetableEditor;
      // Shows a component in a call-out next to `anchor`.
      std::function<void(std::unique_ptr<juce::Component>, juce::Component& anchor)> callOut;

      // ---- Presets ----
      patch::PresetLibrary& library() { return *library_; }
      void setLibraryRoot(const juce::File& root) { library_ = std::make_unique<patch::PresetLibrary>(root); }
      // The file the patch was last loaded from or saved to.
      juce::File current_preset;
      // The browser's current list (its folder, search and tags), for the top bar's < and >.
      std::vector<juce::File> preset_order;
      // Loads a patch file; reports why it failed.
      bool loadPreset(const juce::File& file);
      // Writes the patch to `file`; reports failures.
      bool savePreset(const juce::File& file);

      bool check(bool ok) {
        if (!ok && report)
          report(editor().lastError());
        return ok;
      }

    private:
      patch::EngineHost& host_;
      std::function<void(int)> set_oversampling_;
      std::unique_ptr<patch::PresetLibrary> library_ = std::make_unique<patch::PresetLibrary>();
  };

  // Display text for a parameter value, using the upstream display rules.
  juce::String formatValue(const graph::ParamSpec& spec, float value);
  // The parameter's current value in the patch (its default when not stored).
  float paramValue(const patch::Module& module, const graph::ParamSpec& spec);
  // A short display name for a node type.
  juce::String typeLabel(const std::string& type);
  // A short label for a parameter ("unison_detune" → "Unison Detune", "dry_wet" → "Mix").
  juce::String paramLabel(const graph::ParamSpec& spec);
  // "→" as UTF-8.
  inline juce::String arrow() {
    return juce::String::fromUTF8(" \xe2\x86\x92 ");
  }

  // Drag descriptions: a modulation source being dragged onto a control.
  inline juce::String dragSource(const std::string& source) {
    return "mod:" + juce::String(source);
  }
  inline bool isDragSource(const juce::var& description) {
    return description.toString().startsWith("mod:");
  }
  inline std::string dragSourceId(const juce::var& description) {
    return description.toString().fromFirstOccurrenceOf("mod:", false, false).toStdString();
  }

  class LookAndFeel : public juce::LookAndFeel_V4 {
    public:
      LookAndFeel();
      void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float start_angle,
                            float end_angle, juce::Slider& slider) override;
      void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                                bool highlighted, bool down) override;
      juce::Font getTextButtonFont(juce::TextButton& button, int height) override;
      juce::Font getLabelFont(juce::Label& label) override;
  };
} // namespace modulith::ui2
