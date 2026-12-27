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
#include "theme.h"
#include "engine_host.h"
#include "node_library.h"
#include "preset_library.h"

#include <map>
#include <set>
#include <functional>
#include <string>

namespace modulith::ui2 {
  namespace colours {
    const Themed kBackground{ 0xff1b1c1e }; // window
    const Themed kColumn{ 0xff222428 }; // area behind panels
    const Themed kPanel{ 0xff25272c }; // section body
    const Themed kInset{ 0xff2d2f34 }; // value boxes and selectors inside a section
    const Themed kDisplay{ 0xff2c2f33 }; // waveform, curve and graph backgrounds
    const Themed kGrid{ 0xff3f4145 };
    const Themed kHeader{ 0xff2f3136 };
    const Themed kOutline{ 0xff17181a };
    const Themed kKnobBody{ 0xff25272c };
    const Themed kKnobTrack{ 0xff1d1b19 };
    const Themed kText{ 0xffbbbbbb }; // labels
    const Themed kBrightText{ 0xffe4e5e7 };
    const Themed kDimText{ 0xff808286 };
    const Themed kAccent{ 0xffd07f14, "generator" }; // oscillators and samplers (amber, matched to the reference by eye)
    const Themed kFilter{ 0xffff5800, "filter" };
    const Themed kEnvelope{ 0xffc41244, "envelope" };
    const Themed kLfo{ 0xff08ac00, "lfo" };
    const Themed kEffect{ 0xff3aa684, "effect" }; // lanes (default effect colour)
    const Themed kModulation{ 0xffbe7012, "modulation" }; // modulation handles and routing arcs
    const Themed kDisabled{ 0xff606265 };
  } // namespace colours

  // Fonts: Lato for labels, Montserrat Light for large text and values (embedded).
  namespace fonts {
    juce::Font label(float size);
    juce::Font light(float size);
  } // namespace fonts

  // Where a knob sits inside its slider's bounds, so everything drawn around it (the knob
  // itself, the modulation meter, the amount arcs) agrees. The knob leaves room above and
  // beside it for the two rings that modulation adds.
  struct KnobGeometry {
      juce::Point<float> centre;
      float u = 1.0f; // one fortieth of the arc's diameter
      float arc_radius = 0.0f; // the value arc
      float body_radius = 0.0f;
      float meter_radius = 0.0f; // the live modulation meter
      float amount_radius = 0.0f; // the routing amount arcs
  };
  KnobGeometry knobGeometry(juce::Rectangle<float> slider_bounds);

  // The theme, section by section, in the terms of the reference skin file: the knob arc and
  // hand, the widget (curve) line and fill, the heading and the power dot.
  struct SectionTheme {
      juce::Colour arc{ 0x99bbbbbb }; // Rotary Arc
      juce::Colour hand{ 0xffbbbbbb }; // Rotary Hand
      juce::Colour line{ 0xffbbbbbb }; // Widget Primary 1
      juce::Colour line2{ 0xffbbbbbb }; // Widget Primary 2
      juce::Colour fill{ 0x66bbbbbb }; // Widget Secondary 1
      juce::Colour heading{ 0xffbbbbbb }; // Heading Text
      juce::Colour power{ 0xff989898 }; // Power Button On
      juce::Colour thumb{ 0xffbbbbbb }; // Linear Slider Thumb
      juce::Colour widget{ 0xff2c2f33 }; // Widget Background
      float fill_boost = 1.6f; // Widget Fill Boost
      float rounding = 7.0f; // Widget Rounded Corner
  };

  namespace skin {
    const SectionTheme& theme(const std::string& type);
    // Global skin values.
    const Themed kBody{ 0xff25272c };
    const Themed kBodyText{ 0xffbbbbbb };
    const Themed kValueText{ 0xff9e9e9e }; // Text Component Text
    const Themed kShadow{ 0xbb160c02 };
    const Themed kArcUnselected{ 0x25bbbbbb };
    const Themed kBodyBorder{ 0x30bb7500 };
    const Themed kSliderTrack{ 0x20bbbbbb };
    const Themed kPowerOff{ 0xff606265 };
    const Themed kModulationMeter{ 0xffbe7012, "modulation" };
    const Themed kModulationSelected{ 0xb93f3a37 };
    // The colour of a module type's section (oscillators amber, envelopes red, LFOs green,
    // each effect its own).
    juce::Colour sectionColour(const std::string& type);
    // "<" or ">" chevrons.
    void drawChevron(juce::Graphics& g, juce::Rectangle<float> area, bool right, juce::Colour colour,
                     bool bold = false);
    // The round on/off button sections have in their corner.
    void drawPowerDot(juce::Graphics& g, juce::Rectangle<float> area, bool on, juce::Colour colour);
    // Text rotated to read bottom to top, centred in `area`.
    void drawVerticalText(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                          const juce::Font& font, juce::Colour colour);
    // A quarter note (tempo sync) icon; dotted or triplet marks.
    void drawNote(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, int sync_mode);
  } // namespace skin

  // Draws a component and everything in it without colour: for modules that are switched
  // off. Set with Component::setComponentEffect (null to draw normally again).
  juce::ImageEffectFilter* greyEffect();

  // What the editor's components share.
  // How the editor is arranged. It outlives the editor window (the plugin keeps it and saves
  // it with the project), so closing and reopening the editor changes nothing.
  struct EditorLayout {
    int width = 0; // 0: the default size
    int height = 0;
    int modulator_height = 232;
    int macro_width = 58; // opens at its narrowest
    bool macro_collapsed = false;
    int page = 0; // 0: synth, 1: matrix, 2: sequencer, 3: advanced
    int macro_page = 0; // 0: macros 1 to 8, 1: macros 9 to 16
    bool voice_collapsed = false;
    float sequencer_scale = 1.4f; // how much larger the sequencer's large view is drawn
    bool sequencer_advanced = false; // Chords mode: each chord's notes on a piano roll, placed by hand
    bool sequencer_snap = true; // Advanced: a note dragged lands on the scale's notes
    bool sequencer_settings_folded = false; // the sequencer page's settings column as a strip
    bool modulators_collapsed = false; // the bottom section (modulators and voice) as a thin bar
    float split = 0.575f; // generators' share of the width: an insert shows whole in the default window
    std::set<std::string> collapsed_modulators;
    std::set<std::string> folded_inserts; // generators whose insert row is hidden
    std::set<std::string> collapsed_inserts; // inserts folded to their side strip, in their row
    std::set<std::string> collapsed_generators; // generators reduced to their caption
    std::set<std::string> open_envelopes; // generators whose amp envelope drawer shows
    std::map<std::string, int> fm_drawers; // six-operator generators whose drawer shows, and its tab
    std::set<std::string> folded_preset_folders; // preset folders whose subfolders are hidden in the browser
    std::string selected_lane;
    std::string selected_effect; // Modulith FX: the effect picked in the overview or the chain (not saved)
    int revision = 0; // raised when the layout is replaced from outside the editor
  };

  class UiContext {
    public:
      UiContext(patch::EngineHost& host, std::function<void(int)> set_oversampling) :
          host_(host), set_oversampling_(std::move(set_oversampling)) { }

      patch::EngineHost& host() { return host_; }
      EditorLayout& layout() { return *layout_; }
      // Uses a layout kept elsewhere (it must outlive this context).
      void setLayout(EditorLayout* layout) { layout_ = layout ? layout : &own_layout_; }
      patch::PatchEditor& editor() { return host_.editor(); }
      const patch::Patch& patch() { return host_.editor().patch(); }
      // Changing the oversampling re-prepares every node, with audio suspended.
      void setOversampling(int oversample) { set_oversampling_(oversample); }

      // Reports an edit that failed (shown in the top bar).
      std::function<void(const std::string&)> report;
      // Builds the editor again from nothing (set by whoever owns it): after the theme
      // changes, so nothing keeps a colour of the old one.
      std::function<void()> reloadEditor;
      // Where theme files live: a Themes folder beside the presets.
      juce::File themesFolder() { return library().root().getSiblingFile("Themes"); }
      // Loads the previous (-1) or next (+1) preset in the browser's order.
      std::function<void(int)> stepPreset;
      // The master volume (0..1, 0.5 unity): set through the plugin so the host hears it, a drag
      // bracketed as one gesture. Unset (tools), the footer sets the engine host's value itself.
      std::function<void(float)> setMasterVolume;
      std::function<void(bool starting)> masterVolumeGesture;
      // Opens the wavetable editor for an oscillator.
      std::function<void(const std::string&)> openWavetableEditor;
      // Lays the page out again (a drawer opened or closed); set by the main editor.
      std::function<void()> relayout;
      // Shows a component in a call-out next to `anchor`.
      std::function<void(std::unique_ptr<juce::Component>, juce::Component& anchor)> callOut;

      // ---- Presets ----
      patch::PresetLibrary& library() { return *library_; }
      // Modulith FX: the editor shows the effect plugin's window (set before it is made).
      bool effectPlugin() const { return effect_plugin_; }
      void setEffectPlugin(bool effect) { effect_plugin_ = effect; }
      void setLibraryRoot(const juce::File& root) { library_ = std::make_shared<patch::PresetLibrary>(root); }
      // The plugin's own library (kept, and scanned, from when the plugin loads).
      void setLibrary(std::shared_ptr<patch::PresetLibrary> library) {
        if (library)
          library_ = std::move(library);
      }
      // The file the patch was last loaded from or saved to.
      juce::File current_preset;
      // The browser's current list (its folder, search and tags), for the top bar's < and >.
      std::vector<juce::File> preset_order;
      // Loads a patch file; reports why it failed.
      bool loadPreset(const juce::File& file);
      // Writes the patch to `file`; reports failures.
      bool savePreset(const juce::File& file);

      // ---- Live values (what the newest voice is doing right now) ----
      // Whether an enabled routing drives "<module id>.<param>".
      bool modulated(const std::string& target);
      // The parameter's value as the engine last used it: base plus modulation when a routing
      // drives it and its node is sounding, else the patch's value. False: not modulated.
      bool liveParam(const std::string& module_id, const std::string& param, float& value, int lane = 0);
      // A node's live output (see Node::liveOutputs); false when it is not sounding.
      bool liveOutput(const std::string& module_id, int output, float& value, int lane = 0);
      // Whether any voice is sounding.
      bool playing() { return host_.engine().numActiveVoices() > 0; }

      bool check(bool ok) {
        if (!ok && report)
          report(editor().lastError());
        return ok;
      }

    private:
      patch::EngineHost& host_;
      std::function<void(int)> set_oversampling_;
      EditorLayout own_layout_;
      std::set<std::string> modulated_;
      int modulated_revision_ = -1;
      EditorLayout* layout_ = &own_layout_;
      std::shared_ptr<patch::PresetLibrary> library_ = std::make_shared<patch::PresetLibrary>();
      bool effect_plugin_ = false;
  };

  // Display text for a parameter value, using the upstream display rules.
  juce::String formatValue(const graph::ParamSpec& spec, float value);
  // The value typed text stands for, in formatValue's terms ("440 Hz", "50%", "-6", "2k", a
  // choice's name), clamped to the parameter's range. False when it holds no number or name.
  bool parseValue(const graph::ParamSpec& spec, const juce::String& text, float& value);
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

  // The round on/off button in a section's corner.
  class PowerDot : public juce::Button {
    public:
      PowerDot() : juce::Button({}) { setClickingTogglesState(true); }
      juce::Colour colour = colours::kAccent;
      void paintButton(juce::Graphics& g, bool highlighted, bool) override {
        skin::drawPowerDot(g, getLocalBounds().toFloat(), getToggleState(), highlighted ? colour.brighter(0.2f) : colour);
      }
  };

  class LookAndFeel : public juce::LookAndFeel_V4 {
    public:
      LookAndFeel();
      // Sets the JUCE colour ids from the active theme.
      void applyTheme();
      // Scrollbars: no track, and a see-through thumb that firms up under the mouse.
      void drawScrollbar(juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height, bool vertical,
                         int thumb_start, int thumb_size, bool mouse_over, bool mouse_down) override;
      void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float start_angle,
                            float end_angle, juce::Slider& slider) override;
      void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                                bool highlighted, bool down) override;
      juce::Font getTextButtonFont(juce::TextButton& button, int height) override;
      void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position, float min_position,
                            float max_position, juce::Slider::SliderStyle style, juce::Slider& slider) override;
      juce::Typeface::Ptr getTypefaceForFont(const juce::Font& font) override;
      juce::Font getLabelFont(juce::Label& label) override;

      // Pop-up menus and dropdowns, after the reference: a dark rounded panel with a hairline
      // edge, light type with room around it, thin rules, and no tick marks (the chosen item
      // is written in the accent colour).
      void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;
      void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool is_separator, bool is_active,
                             bool is_highlighted, bool is_ticked, bool has_sub_menu, const juce::String& text,
                             const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* text_colour) override;
      void drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name) override;
      juce::Font getPopupMenuFont() override;
      void getIdealPopupMenuItemSize(const juce::String& text, bool is_separator, int standard_height, int& ideal_width,
                                     int& ideal_height) override;
      int getPopupMenuBorderSize() override { return 8; }
      void preparePopupMenuWindow(juce::Component& window) override { window.setOpaque(false); }
      int getMenuWindowFlags() override { return 0; } // no system shadow round the rounded panel
      void drawComboBox(juce::Graphics& g, int width, int height, bool down, int button_x, int button_y, int button_w,
                        int button_h, juce::ComboBox& box) override;
      juce::Font getComboBoxFont(juce::ComboBox& box) override;

      // Dialogs (rename, a tag...): the body and edges of a section, a light title, our buttons.
      void drawAlertBox(juce::Graphics& g, juce::AlertWindow& window, const juce::Rectangle<int>& text_area, juce::TextLayout& layout) override;
      juce::Font getAlertWindowTitleFont() override;
      juce::Font getAlertWindowMessageFont() override;
      juce::Font getAlertWindowFont() override;
      int getAlertWindowButtonHeight() override;
      // Text fields: a rounded inset, outlined in the accent while typed in.
      void fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& editor) override;
      void drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& editor) override;
      // Toggles: the on/off switch the pages use.
      void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down) override;
      // Tooltips: a rounded body in the label font.
      void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override;
      juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int> position, juce::Rectangle<int> parent) override;
  };

  // One look for the whole plugin, set as the default while any editor is open so pop-up
  // menus opened without an owner wear it too.
  struct SharedLook {
      SharedLook() { juce::LookAndFeel::setDefaultLookAndFeel(&look); }
      // (Its colours are set again by every editor as it is built: see LookAndFeel::applyTheme.)
      ~SharedLook() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
      LookAndFeel look;
  };
} // namespace modulith::ui2
