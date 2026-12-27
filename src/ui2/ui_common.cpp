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

#include "ui_common.h"

#include <optional>

#include "synth_parameters.h"

#include <cmath>
#include <limits>

namespace modulith::ui2 {
  bool UiContext::modulated(const std::string& target) {
    // The set of driven parameters is rebuilt only when the patch changes.
    int revision = editor().revision();
    if (revision != modulated_revision_) {
      modulated_revision_ = revision;
      modulated_.clear();
      for (const patch::Routing& routing : patch().routings)
        if (!routing.bypass)
          modulated_.insert(routing.target);
    }
    return modulated_.count(target) > 0;
  }

  bool UiContext::liveParam(const std::string& module_id, const std::string& param, float& value, int lane) {
    if (!modulated(module_id + "." + param))
      return false;
    graph::Node* node = host_.builder().node(module_id);
    if (!node || (node->poly() && !playing()))
      return false;
    int index = node->findParam(param);
    if (index < 0)
      return false;
    const graph::ParamSpec& spec = node->param(index).spec();
    value = juce::jlimit(spec.min, spec.max, node->param(index).live(lane));
    return true;
  }

  bool UiContext::liveOutput(const std::string& module_id, int output, float& value, int lane) {
    graph::Node* node = host_.builder().node(module_id);
    if (!node)
      return false;
    // Fresh only if the node ran in the last few blocks: a node nothing listens to is left
    // out of the program, and a voice's nodes stop when the last voice ends.
    uint32_t age = host_.engine().liveClock() - node->liveClock();
    if (node->liveClock() == 0 || age > 8)
      return false;
    value = node->live(output, lane);
    return true;
  }

  bool UiContext::loadPreset(const juce::File& file) {
    try {
      json data = json::parse(file.loadFileAsString().toStdString());
      if (!editor().loadPresetJson(data)) {
        if (report)
          report("Not loaded: " + editor().lastError());
        return false;
      }
      current_preset = file;
      if (report)
        report({});
      return true;
    } catch (const std::exception& e) {
      if (report)
        report(std::string("Not loaded: ") + e.what());
      return false;
    }
  }

  bool UiContext::savePreset(const juce::File& file) {
    file.getParentDirectory().createDirectory();
    if (!file.replaceWithText(editor().saveJson().dump(2) + "\n")) {
      if (report)
        report("Could not save " + file.getFullPathName().toStdString());
      return false;
    }
    current_preset = file;
    if (report)
      report("Saved " + file.getFileName().toStdString());
    return true;
  }

  juce::String formatValue(const graph::ParamSpec& spec, float value) {
    const ValueDetails* details = spec.details;
    if (!details)
      return juce::String(value, 2);
    if (details->value_scale == ValueDetails::kIndexed && details->string_lookup) {
      int index =
          juce::jlimit(0, static_cast<int>(details->max - details->min), juce::roundToInt(value - details->min));
      return details->string_lookup[index];
    }

    double adjusted = value;
    switch (details->value_scale) {
      case ValueDetails::kQuadratic: adjusted *= adjusted; break;
      case ValueDetails::kCubic: adjusted *= adjusted * adjusted; break;
      case ValueDetails::kQuartic: adjusted = adjusted * adjusted * adjusted * adjusted; break;
      case ValueDetails::kExponential: adjusted = std::pow(2.0, adjusted); break;
      case ValueDetails::kSquareRoot: adjusted = std::sqrt(std::max(adjusted, 0.0)); break;
      default: break;
    }
    adjusted += details->post_offset;
    if (details->display_invert && adjusted != 0.0)
      adjusted = 1.0 / adjusted;
    adjusted *= details->display_multiply;

    int decimals = std::abs(adjusted) >= 100.0 ? 0 : std::abs(adjusted) >= 10.0 ? 1 : 2;
    if (details->value_scale == ValueDetails::kIndexed)
      decimals = 0;
    return juce::String(adjusted, decimals) + juce::String(details->display_units);
  }

  bool parseValue(const graph::ParamSpec& spec, const juce::String& text, float& value) {
    juce::String trimmed = text.trim();
    const ValueDetails* details = spec.details;
    if (details && details->value_scale == ValueDetails::kIndexed && details->string_lookup) {
      int count = static_cast<int>(details->max - details->min) + 1;
      for (int i = 0; i < count; ++i) {
        if (trimmed.equalsIgnoreCase(juce::String(details->string_lookup[i]).trim())) {
          value = details->min + static_cast<float>(i);
          return true;
        }
      }
    }
    if (!trimmed.containsAnyOf("0123456789"))
      return false;
    // The leading number; what follows it (units) is ignored, but for a "k" (2k, 2 kHz).
    double number = trimmed.getDoubleValue();
    juce::String rest = trimmed.trimCharactersAtStart("+-.0123456789 ").trim();
    if (rest.startsWithIgnoreCase("k"))
      number *= 1000.0;

    double raw = number;
    if (details) {
      // formatValue backwards.
      if (details->display_multiply != 0.0f)
        raw /= details->display_multiply;
      // Shown inverted (a rate as a period): 0 is the shortest period there is.
      if (details->display_invert)
        raw = raw != 0.0 ? 1.0 / raw : std::numeric_limits<double>::max();
      raw -= details->post_offset;
      switch (details->value_scale) {
        case ValueDetails::kQuadratic: raw = std::copysign(std::sqrt(std::abs(raw)), raw); break;
        case ValueDetails::kCubic: raw = std::cbrt(raw); break;
        case ValueDetails::kQuartic: raw = std::pow(std::max(raw, 0.0), 0.25); break;
        case ValueDetails::kExponential: raw = std::log2(std::max(raw, 1e-30)); break;
        case ValueDetails::kSquareRoot: raw = raw * raw; break;
        case ValueDetails::kIndexed: raw = std::round(raw); break;
        default: break;
      }
    }
    if (!std::isfinite(raw))
      return false;
    value = juce::jlimit(spec.min, spec.max, static_cast<float>(raw));
    return true;
  }

  float paramValue(const patch::Module& module, const graph::ParamSpec& spec) {
    auto found = module.params.find(spec.name);
    return found == module.params.end() ? spec.default_value : found->second;
  }

  juce::String typeLabel(const std::string& type) {
    static const std::map<std::string, juce::String> labels = {
      { "gen.wavetable", "Wavetable" },
      { "gen.sampler", "Sampler" },
      { "gen.analog", "Analog" },
      { "gen.noise", "Noise" },
      { "gen.sine", "Sine" },
      { "gen.fm", "FM" },
      { "gen.fm6", "6-Op FM" },
      { "gen.string", "String" },
      { "gen.modal", "Modal" },
      { "gen.alias", "Alias" },
      { "gen.grain", "Granular" },
      { "gen.twist", "Twist" },
      { "gen.input", "Audio Input" },
      { "gen.multi", "Multisample" },
      { "gen.spectral", "Spectral" },
      { "gen.harmonic", "Harmonic" },
      { "filter.analog", "Analog Filter" },
      { "filter.dirty", "Dirty Filter" },
      { "filter.ladder", "Ladder Filter" },
      { "filter.digital", "Digital Filter" },
      { "filter.diode", "Diode Filter" },
      { "filter.formant", "Formant Filter" },
      { "filter.comb", "Comb Filter" },
      { "filter.phaser", "Phaser Filter" },
      { "insert.distortion", "Distortion" },
      { "insert.eq", "EQ" },
      { "insert.filters", "Filter Block" },
      { "insert.tableshaper", "Table Shaper" },
      { "insert.tablefilter", "Table Filter" },
      { "fx.tableshaper", "Table Shaper" },
      { "fx.tablefilter", "Table Filter" },
      { "fx.chorus", "Chorus" },
      { "fx.compressor", "Compressor" },
      { "fx.delay", "Delay" },
      { "fx.distortion", "Distortion" },
      { "fx.eq", "EQ" },
      { "fx.flanger", "Flanger" },
      { "fx.phaser", "Phaser" },
      { "fx.reverb", "Reverb" },
      { "fx.filter.analog", "Analog Filter" },
      { "fx.filter.dirty", "Dirty Filter" },
      { "fx.filter.ladder", "Ladder Filter" },
      { "fx.filter.digital", "Digital Filter" },
      { "fx.filter.diode", "Diode Filter" },
      { "fx.filter.formant", "Formant Filter" },
      { "fx.filter.comb", "Comb Filter" },
      { "fx.filter.phaser", "Phaser Filter" },
      { "mod.envelope", "Envelope" },
      { "mod.lfo", "LFO" },
      { "mod.lfo.global", "Global LFO" },
      { "mod.random", "Random" },
      { "mod.random.global", "Global Random" },
      { "mod.macro", "Macro" },
      { "mod.steps", "Seq" },
      { "voice.pitch", "Voice" },
      { "mix.gain", "Output" },
      { "mix.amp", "Amp Envelope" },
      { "fx.airwindows", "Airwindows" },
      { "fx.limiter", "Limiter" },
      { "fx.parametric", "Parametric EQ" },
      { "fx.graphic", "Graphic EQ" },
      { "fx.conditioner", "Conditioner" },
      { "fx.shifter", "Frequency Shifter" },
      { "fx.rotary", "Rotary Speaker" },
      { "fx.ringmod", "Ring Modulator" },
      { "fx.midside", "Mid/Side" },
      { "fx.combs", "Comb Bank" },
      { "fx.resonator", "Resonator" },
      { "fx.gain", "Fader" },
    };
    auto found = labels.find(type);
    return found == labels.end() ? juce::String(type) : found->second;
  }

  juce::String paramLabel(const graph::ParamSpec& spec) {
    static const std::map<std::string, juce::String> overrides = {
      { "dry_wet", "Mix" },
      { "wave_frame", "Frame" },
      { "unison_voices", "Voices" },
      { "unison_detune", "Detune" },
      { "unison_blend", "Blend" },
      { "distortion_type", "Warp" },
      { "distortion_amount", "Warp Amt" },
      { "distortion_phase", "Warp Phase" },
      { "distortion_spread", "Warp Spread" },
      { "spectral_morph_type", "Spectral" },
      { "spectral_morph_amount", "Spectral Amt" },
      { "spectral_morph_spread", "Spectral Spread" },
      { "midi_track", "Keytrack" },
      { "smooth_interpolation", "Smooth" },
      { "spectral_unison", "Spectral Unison" },
      { "stack_style", "Stack" },
      { "transpose_quantize", "Quantize" },
      { "random_phase", "Random Phase" },
      { "stereo_spread", "Spread" },
      { "frame_spread", "Frame Spread" },
      { "detune_power", "Detune Power" },
      { "detune_range", "Detune Range" },
      { "blend_transpose", "Comb Offset" },
      { "formant_x", "Formant X" },
      { "formant_y", "Formant Y" },
      { "value", "Value" },
      { "portamento_time", "Glide" },
      { "portamento_slope", "Glide Slope" },
      { "portamento_force", "Always Glide" },
      { "portamento_scale", "Octave Scale" },
      { "pitch_bend_range", "Bend Range" },
      { "voice_tune", "Tune" },
      { "voice_transpose", "Transpose" },
      { "fade_time", "Fade In" },
      { "delay_time", "Delay" },
      { "keytrack_transpose", "Key Transpose" },
      { "keytrack_tune", "Key Tune" },
    };
    auto found = overrides.find(spec.name);
    if (found != overrides.end())
      return found->second;
    juce::String label;
    bool capital = true;
    for (char c : spec.name) {
      if (c == '_') {
        label << ' ';
        capital = true;
      }
      else {
        label << juce::String::charToString(capital ? juce::CharacterFunctions::toUpperCase(c) : c);
        capital = false;
      }
    }
    return label;
  }

  // ---------------------------------------------------------------- look and feel

  LookAndFeel::LookAndFeel() {
    applyTheme();
  }

  void LookAndFeel::applyTheme() {
    setColour(juce::ResizableWindow::backgroundColourId, colours::kBackground);
    setColour(juce::Label::textColourId, colours::kText);
    setColour(juce::TextButton::buttonColourId, colours::kInset);
    setColour(juce::TextButton::textColourOffId, colours::kText);
    setColour(juce::TextButton::textColourOnId, colours::kText);
    setColour(juce::ComboBox::backgroundColourId, colours::kHeader);
    setColour(juce::ComboBox::outlineColourId, colours::kOutline);
    setColour(juce::ComboBox::textColourId, colours::kText);
    setColour(juce::PopupMenu::backgroundColourId, colours::kPanel);
    setColour(juce::PopupMenu::textColourId, colours::kText);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::kAccent.withAlpha(0.3f));
    setColour(juce::ToggleButton::textColourId, colours::kText);
    setColour(juce::ToggleButton::tickColourId, colours::kAccent);
    setColour(juce::Slider::textBoxTextColourId, colours::kText);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::ScrollBar::thumbColourId, colours::kOutline);
    setColour(juce::TooltipWindow::backgroundColourId, colours::kHeader);
    setColour(juce::TooltipWindow::textColourId, colours::kText);
    setColour(juce::BubbleComponent::backgroundColourId, colours::kHeader);
    setColour(juce::AlertWindow::backgroundColourId, skin::kBody);
    setColour(juce::AlertWindow::textColourId, colours::kBrightText);
    setColour(juce::AlertWindow::outlineColourId, colours::kOutline);
    setColour(juce::TextEditor::backgroundColourId, colours::kDisplay);
    setColour(juce::TextEditor::textColourId, skin::kBodyText);
    setColour(juce::TextEditor::highlightColourId, colours::kAccent.withAlpha(0.35f));
    setColour(juce::TextEditor::highlightedTextColourId, colours::kBrightText);
    setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::focusedOutlineColourId, colours::kAccent.withAlpha(0.7f));
    setColour(juce::CaretComponent::caretColourId, colours::kAccent);
    setColour(juce::ListBox::backgroundColourId, colours::kDisplay);
  }

  // ---- dialogs, text fields, toggles, tooltips ----

  void LookAndFeel::drawAlertBox(juce::Graphics& g, juce::AlertWindow& window, const juce::Rectangle<int>& text_area, juce::TextLayout& layout) {
    auto bounds = window.getLocalBounds().toFloat();
    g.setColour(skin::kBody);
    g.fillRoundedRectangle(bounds, 5.0f);
    // A section's edges: a faint warm line outside a thin dark one.
    g.setColour(themed(0x30bb7500));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.0f);
    g.setColour(colours::kOutline);
    g.drawRoundedRectangle(bounds.reduced(1.5f), 4.0f, 1.0f);
    layout.draw(g, text_area.toFloat());
  }
  juce::Font LookAndFeel::getAlertWindowTitleFont() { return fonts::light(17.0f); }
  juce::Font LookAndFeel::getAlertWindowMessageFont() { return fonts::label(13.0f); }
  juce::Font LookAndFeel::getAlertWindowFont() { return fonts::label(13.0f); }
  int LookAndFeel::getAlertWindowButtonHeight() { return 28; }

  void LookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& editor) {
    auto bounds = juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height));
    g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle(bounds, 3.0f);
  }
  void LookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& editor) {
    if (!editor.isEnabled())
      return;
    auto bounds = juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
    bool typing = editor.hasKeyboardFocus(true) && !editor.isReadOnly();
    juce::Colour edge = editor.findColour(typing ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId);
    if (edge.isTransparent())
      return;
    g.setColour(edge);
    g.drawRoundedRectangle(bounds, 3.0f, 1.0f);
  }

  void LookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool) {
    auto bounds = button.getLocalBounds().toFloat();
    bool on = button.getToggleState();
    auto track = juce::Rectangle<float>(28.0f, 16.0f).withPosition(bounds.getX() + 2.0f, bounds.getCentreY() - 8.0f);
    juce::Colour lit = button.findColour(juce::ToggleButton::tickColourId);
    g.setColour(on ? lit.withAlpha(highlighted ? 0.7f : 0.55f) : themed(highlighted ? 0xff4a4d54 : 0xff3a3d44));
    g.fillRoundedRectangle(track, 8.0f);
    float knob = track.getHeight() - 4.0f;
    g.setColour(on ? juce::Colour(colours::kBrightText) : themed(0xff9a9da3));
    g.fillEllipse(on ? track.getRight() - 2.0f - knob : track.getX() + 2.0f, track.getY() + 2.0f, knob, knob);
    g.setColour(button.findColour(juce::ToggleButton::textColourId).withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
    g.setFont(fonts::label(12.0f));
    g.drawFittedText(button.getButtonText(), bounds.withTrimmedLeft(track.getRight() + 6.0f).toNearestInt(), juce::Justification::centredLeft, 1,
                     0.8f);
  }

  namespace {
    // A tooltip's words, laid out to at most 340 pixels a line.
    juce::TextLayout tooltipLayout(const juce::String& text) {
      juce::AttributedString words;
      words.setJustification(juce::Justification::centredLeft);
      words.append(text, fonts::label(12.5f), colours::kText);
      juce::TextLayout layout;
      layout.createLayoutWithBalancedLineLengths(words, 340.0f);
      return layout;
    }
  } // namespace

  void LookAndFeel::drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) {
    auto bounds = juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height));
    g.setColour(skin::kBody);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(colours::kOutline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    tooltipLayout(text).draw(g, bounds.reduced(9.0f, 5.0f));
  }
  juce::Rectangle<int> LookAndFeel::getTooltipBounds(const juce::String& text, juce::Point<int> position, juce::Rectangle<int> parent) {
    juce::TextLayout layout = tooltipLayout(text);
    int width = juce::roundToInt(layout.getWidth()) + 20, height = juce::roundToInt(layout.getHeight()) + 12;
    int x = position.x > parent.getCentreX() ? position.x - (width + 12) : position.x + 20;
    int y = position.y > parent.getCentreY() ? position.y - (height + 6) : position.y + 6;
    return juce::Rectangle<int>(x, y, width, height).constrainedWithin(parent);
  }

  void LookAndFeel::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool vertical,
                                  int thumb_start, int thumb_size, bool mouse_over, bool mouse_down) {
    if (thumb_size <= 0)
      return;
    auto thumb = vertical ? juce::Rectangle<float>(x, thumb_start, width, thumb_size)
                          : juce::Rectangle<float>(thumb_start, y, thumb_size, height);
    thumb = thumb.reduced(1.0f);
    // The text colour, mostly see-through: what is behind the bar shows through it.
    g.setColour(colours::kText.withAlpha(mouse_down ? 0.5f : mouse_over ? 0.38f : 0.16f));
    g.fillRoundedRectangle(thumb, std::min(thumb.getWidth(), thumb.getHeight()) * 0.5f);
  }

  KnobGeometry knobGeometry(juce::Rectangle<float> slider_bounds) {
    auto bounds = slider_bounds.reduced(1.0f);
    KnobGeometry knob;
    // 0.86 of the width: the rings outside the arc reach 23.4 units from the centre. The
    // height needs only a little more than the width (1.08), for the shadow under the knob,
    // so a knob fills its box the way the reference's do.
    float diameter = std::min(bounds.getWidth(), bounds.getHeight() / 1.08f) * 0.86f;
    knob.u = diameter / 40.0f;
    knob.centre = { bounds.getCentreX(), bounds.getY() + 23.6f * knob.u };
    knob.arc_radius = 19.3f * knob.u;
    knob.body_radius = 16.8f * knob.u;
    knob.meter_radius = 21.4f * knob.u;
    knob.amount_radius = 22.9f * knob.u;
    return knob;
  }

  void LookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                     float start_angle, float end_angle, juce::Slider& slider) {
    // The reference skin's knob, in its units (u = arc diameter / 40): arc size 40 and
    // thickness 2, body size 36, hand 0.8 of the body radius from the rim inwards, shadow
    // offset 8 with width 15. Order: shadow, unselected arc, value arc, body, border, hand.
    KnobGeometry knob = knobGeometry(juce::Rectangle<float>(x, y, width, height));
    float u = knob.u;
    juce::Point<float> centre = knob.centre;
    // The ring sits just outside the body with a small gap, as in the reference.
    float arc_radius = knob.arc_radius;
    float body_radius = knob.body_radius;
    // Hovered or dragged, the arc thickens to 1.4 times (eased by the control's tick).
    float hover = static_cast<float>(static_cast<double>(slider.getProperties().getWithDefault("hover", 0.0)));
    float thickness = std::max(1.3f, 1.4f * u) * (1.0f + 0.4f * hover);
    float angle = start_angle + position * (end_angle - start_angle);
    juce::Colour arc_colour = slider.findColour(juce::Slider::rotarySliderFillColourId);
    bool enabled = slider.isEnabled();

    {
      // Shadow: the body's disc moved down and blurred, so it shows below the knob only.
      juce::Point<float> focus(centre.x, centre.y + 4.0f * u);
      float outer = 22.5f * u;
      juce::ColourGradient shadow(skin::kShadow, focus.x, focus.y, skin::kShadow.withAlpha(0.0f), focus.x,
                                  focus.y + outer, true);
      shadow.addColour(15.5f / 22.5f, skin::kShadow);
      shadow.addColour(18.5f / 22.5f, skin::kShadow.withAlpha(0.42f));
      shadow.addColour(20.5f / 22.5f, skin::kShadow.withAlpha(0.14f));
      g.setGradientFill(shadow);
      g.fillEllipse(juce::Rectangle<float>(outer * 2.0f, outer * 2.0f).withCentre(focus));
    }

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, start_angle, end_angle, true);
    g.setColour(themed(0xff39332e)); // the unselected arc over the body border's warm tint
    g.strokePath(track, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    double minimum = slider.getMinimum();
    double maximum = slider.getMaximum();
    bool centred = slider.getProperties()["bipolar"].toString() == "1";
    float origin = centred ? 0.5f : minimum < 0.0 && maximum > 0.0 ? static_cast<float>(-minimum / (maximum - minimum)) : 0.0f;
    float origin_angle = start_angle + origin * (end_angle - start_angle);
    if (std::abs(angle - origin_angle) > 0.02f) {
      juce::Path value;
      value.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, std::min(origin_angle, angle),
                          std::max(origin_angle, angle), true);
      g.setColour(enabled ? arc_colour.withAlpha(1.0f).interpolatedWith(themed(0xff39332e), 1.0f - arc_colour.getFloatAlpha())
                          : themed(0xff4a4744));
      g.strokePath(value, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    auto body = juce::Rectangle<float>(body_radius * 2.0f, body_radius * 2.0f).withCentre(centre);
    // A two-tone theme's knobs are dark caps on its light deck, lit from above, with a hand in
    // the caps' light text; a metal theme rings them in bright steel.
    bool two_tone = themeHasSurfaces();
    juce::Colour cap_hand;
    if (two_tone) {
      const Theme& theme = activeTheme();
      ScopedSurface caps(Surface::kCap);
      juce::Colour top = themed(0xff2c2f33), bottom = themed(0xff141516);
      if (theme.knob_rim) {
        g.setColour(theme.body.brighter(0.55f));
        g.drawEllipse(body.expanded(1.1f), std::max(1.4f, 0.75f * u));
      }
      g.setGradientFill(juce::ColourGradient(top.brighter(0.25f), body.getX() + body.getWidth() * 0.35f, body.getY(), bottom,
                                             body.getX() + body.getWidth() * 0.6f, body.getBottom(), false));
      g.fillEllipse(body);
      g.setColour(bottom);
      g.drawEllipse(body.reduced(0.5f), std::max(1.0f, 0.5f * u));
      cap_hand = themed(0xffe4e5e7);
    }
    else {
      g.setColour(skin::kBody);
      g.fillEllipse(body);
      // A hairline rim in the unlit ring's colour.
      g.setColour(themed(0xff39332e));
      g.drawEllipse(body.reduced(0.5f), std::max(1.0f, 0.5f * u));
    }

    juce::Colour hand = two_tone ? cap_hand : themed(0xffbbbbbb);
    juce::String hand_text = slider.getProperties()["hand"].toString();
    // (A neutral hand set by the section would be the deck's: a dark cap keeps its light one.)
    // (On a two-tone theme's dark cap the hand is always the caps' light one.)
    if (hand_text.isNotEmpty() && !two_tone)
      hand = juce::Colour(static_cast<juce::uint32>(hand_text.getHexValue64()));
    if (!enabled)
      hand = colours::kDisabled;
    juce::Point<float> tip = centre.getPointOnCircumference(body_radius, angle);
    juce::Point<float> base = centre.getPointOnCircumference(body_radius * 0.2f, angle);
    g.setColour(hand);
    g.drawLine(juce::Line<float>(base, tip), std::max(1.8f, 1.0f * u));
  }

  namespace {
    // The handle's colour: the slider's own thumb colour, else the section colour, a little muted.
    juce::Colour g_handle(juce::Slider& slider, juce::Colour colour) {
      juce::String thumb = slider.getProperties()["thumb"].toString();
      if (thumb.isNotEmpty())
        return juce::Colour(static_cast<juce::uint32>(thumb.getHexValue64()));
      // The section colour at the skin's 60%, over the body: the reference's thumb.
      // (A section colour given opaque is used as it is.)
      return skin::kBody.interpolatedWith(colour.withAlpha(1.0f), colour.isOpaque() ? 1.0f : 0.6f);
    }
  } // namespace

  void LookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                     float, float, juce::Slider::SliderStyle style, juce::Slider& slider) {
    juce::String kind = slider.getProperties()["style"].toString();
    auto bounds = juce::Rectangle<float>(x, y, width, height);
    juce::Colour colour = slider.findColour(juce::Slider::rotarySliderFillColourId);
    if (kind == "value") {
      // Draggable value text ("16v", "180", "100%"). In a two-tone theme, a readout: light
      // text on a dark box set into the deck.
      std::optional<ScopedSurface> display;
      if (themeHasSurfaces()) {
        display.emplace(Surface::kDisplay);
        g.setColour(colours::kDisplay);
        g.fillRoundedRectangle(bounds.reduced(1.0f, 2.0f), 3.0f);
      }
      // A step greyer than the headings they sit beside.
      g.setColour(slider.isMouseOverOrDragging() ? colours::kBrightText : skin::kBodyText.withMultipliedAlpha(0.7f));
      g.setFont(fonts::label(juce::jlimit(12.5f, 20.0f, bounds.getHeight() * 0.62f)));
      g.drawText(slider.getTextFromValue(slider.getValue()), bounds, juce::Justification::centred, false);
      return;
    }
    bool vertical = style == juce::Slider::LinearVertical || style == juce::Slider::LinearBarVertical;
    if (!vertical && slider.getProperties()["fader"].toString() == "1") {
      // A level fader (the master's design): a thin track filled in the section colour up to
      // a slim bright line, the track a little thicker under the mouse.
      double span = slider.getMaximum() - slider.getMinimum();
      float at = span > 0.0 ? static_cast<float>((slider.getValue() - slider.getMinimum()) / span) : 0.0f;
      float track = slider.isMouseOverOrDragging() ? 4.0f : 3.0f;
      auto line = bounds.withSizeKeepingCentre(bounds.getWidth(), track);
      g.setColour(themed(0x24bbbbbb));
      g.fillRoundedRectangle(line, track * 0.5f);
      constexpr float kHandle = 2.5f;
      float x = bounds.getX() + at * (bounds.getWidth() - kHandle);
      g.setColour(colour);
      g.fillRoundedRectangle(line.withRight(x + kHandle * 0.5f), track * 0.5f);
      float tall = std::min(bounds.getHeight(), 12.0f);
      g.setColour(colours::kBrightText);
      g.fillRoundedRectangle(x, bounds.getCentreY() - tall * 0.5f, kHandle, tall, 1.0f);
      return;
    }
    bool bare = slider.getProperties()["tick"].toString() == "bare";
    bool tick = bare || slider.getProperties()["tick"].toString() == "1";
    // A bar given room to grow: thin at rest, thicker under the mouse or while dragged.
    float rest = static_cast<float>(static_cast<double>(slider.getProperties().getWithDefault("rest", 0.0)));
    float full = vertical ? bounds.getWidth() : bounds.getHeight();
    if (rest > 0.0f && rest < full) {
      float shown = slider.isMouseOverOrDragging() ? std::max(rest, full - 2.0f) : rest;
      bounds = vertical ? bounds.withSizeKeepingCentre(shown, bounds.getHeight())
                        : bounds.withSizeKeepingCentre(bounds.getWidth(), shown);
    }
    // A rounded track one step lighter than the panel, with a rounded handle.
    float thickness = vertical ? bounds.getWidth() : bounds.getHeight();
    float radius = tick ? 0.0f : std::min(thickness * 0.5f, 4.0f);
    g.setColour(themed(tick ? 0x0cbbbbbb : 0x24bbbbbb));
    g.fillRoundedRectangle(bounds, radius);
    double range = slider.getMaximum() - slider.getMinimum();
    float t = range > 0.0 ? static_cast<float>((slider.getValue() - slider.getMinimum()) / range) : 0.0f;
    juce::String thumb = slider.getProperties()["thumb"].toString();
    g.setColour(thumb.isNotEmpty() ? juce::Colour(static_cast<juce::uint32>(thumb.getHexValue64())) : colour);
    if (bare)
      return;
    if (tick) {
      // A thin grey tick (the reference's unison blend marker).
      g.setColour(themed(0x66bbbbbb));
      float tick_x = bounds.getX() + t * (bounds.getWidth() - 1.5f);
      g.fillRect(juce::Rectangle<float>(tick_x, bounds.getY() + bounds.getHeight() * 0.2f, 1.5f, bounds.getHeight() * 0.6f));
      return;
    }
    // The handle is as long as about five track widths (the reference's proportion), within reason.
    float track = vertical ? bounds.getHeight() : bounds.getWidth();
    float length = juce::jlimit(6.0f, std::max(6.0f, track * 0.35f), (rest > 0.0f ? std::min(rest, full) : thickness) * 5.4f);
    g.setColour(g_handle(slider, colour));
    if (vertical)
      g.fillRoundedRectangle(bounds.withHeight(length).withY(bounds.getBottom() - length - t * (bounds.getHeight() - length)),
                             radius);
    else
      g.fillRoundedRectangle(bounds.withWidth(length).withX(bounds.getX() + t * (bounds.getWidth() - length)), radius);
  }

  // ---- pop-up menus and dropdowns ----

  void LookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height) {
    auto panel = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
    g.setColour(themed(0xfa25272c));
    g.fillRoundedRectangle(panel, 9.0f);
    g.setColour(themed(0xff3a3c40));
    g.drawRoundedRectangle(panel, 9.0f, 1.0f);
  }

  juce::Font LookAndFeel::getPopupMenuFont() {
    return fonts::light(16.0f);
  }

  void LookAndFeel::getIdealPopupMenuItemSize(const juce::String& text, bool is_separator, int, int& ideal_width,
                                              int& ideal_height) {
    if (is_separator) {
      ideal_width = 60;
      ideal_height = 17;
      return;
    }
    ideal_height = 27;
    ideal_width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(getPopupMenuFont(), text)) + 44;
  }

  void LookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool is_separator, bool is_active,
                                      bool is_highlighted, bool is_ticked, bool has_sub_menu, const juce::String& text,
                                      const juce::String& shortcut, const juce::Drawable*, const juce::Colour* text_colour) {
    if (is_separator) {
      g.setColour(themed(0xff3a3c40));
      g.fillRect(area.reduced(8, 0).withSizeKeepingCentre(area.getWidth() - 16, 1));
      return;
    }
    if (is_highlighted && is_active) {
      g.setColour(themed(0x18bbbbbb));
      g.fillRoundedRectangle(area.reduced(4, 1).toFloat(), 5.0f);
    }
    juce::Colour ink = text_colour ? *text_colour : colours::kBrightText.withAlpha(0.92f);
    if (is_ticked)
      ink = colours::kModulation;
    if (!is_active)
      ink = themed(0xff6a6c70);
    g.setColour(ink);
    g.setFont(getPopupMenuFont());
    auto row = area.reduced(14, 0);
    if (has_sub_menu)
      skin::drawChevron(g, row.removeFromRight(12).toFloat().withSizeKeepingCentre(10.0f, 10.0f), true, ink);
    if (shortcut.isNotEmpty()) {
      g.setFont(fonts::label(12.0f));
      g.drawText(shortcut, row, juce::Justification::centredRight);
      g.setFont(getPopupMenuFont());
    }
    g.drawFittedText(text, row, juce::Justification::centredLeft, 1, 0.85f);
  }

  void LookAndFeel::drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name) {
    g.setFont(fonts::label(11.0f));
    g.setColour(themed(0xff9a9ca0));
    g.drawFittedText(name.toUpperCase(), area.reduced(14, 0), juce::Justification::centredLeft, 1, 0.8f);
  }

  void LookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) {
    auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
    g.setColour(colours::kDisplay);
    g.fillRoundedRectangle(bounds, 5.0f);
    g.setColour(themed(box.hasKeyboardFocus(true) ? 0xff55585e : 0xff3a3c40));
    g.drawRoundedRectangle(bounds, 5.0f, 1.0f);
    // A small chevron pointing down.
    auto arrow = juce::Rectangle<float>(width - 22.0f, 0.0f, 12.0f, static_cast<float>(height)).withSizeKeepingCentre(9.0f, 5.0f);
    juce::Path chevron;
    chevron.startNewSubPath(arrow.getX(), arrow.getY());
    chevron.lineTo(arrow.getCentreX(), arrow.getBottom());
    chevron.lineTo(arrow.getRight(), arrow.getY());
    g.setColour(themed(0xff9a9ca0));
    g.strokePath(chevron, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  }

  juce::Font LookAndFeel::getComboBoxFont(juce::ComboBox&) {
    return fonts::label(14.0f);
  }

  juce::Typeface::Ptr LookAndFeel::getTypefaceForFont(const juce::Font& font) {
    if (font.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
      return fonts::label(font.getHeight()).getTypefacePtr();
    return juce::LookAndFeel_V4::getTypefaceForFont(font);
  }

  void LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                                         bool highlighted, bool down) {
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    juce::Colour colour = background;
    if (button.getToggleState())
      colour = colours::kAccent.withAlpha(0.35f);
    if (down)
      colour = colour.brighter(0.15f);
    else if (highlighted)
      colour = colour.brighter(0.07f);
    g.setColour(colour);
    g.fillRoundedRectangle(bounds, 3.0f);
  }

  juce::Font LookAndFeel::getTextButtonFont(juce::TextButton&, int height) {
    return fonts::label(std::min(14.0f, height * 0.52f));
  }

  juce::Font LookAndFeel::getLabelFont(juce::Label& label) {
    return label.getFont();
  }
} // namespace modulith::ui2

#include "BinaryData.h"

namespace modulith::ui2 {
  namespace fonts {
    namespace {
      juce::Typeface::Ptr typeface(const char* data, int size) {
        return juce::Typeface::createSystemTypefaceFor(data, static_cast<size_t>(size));
      }
    } // namespace

    juce::Font label(float size) {
      static juce::Typeface::Ptr face = typeface(BinaryData::LatoRegular_ttf, BinaryData::LatoRegular_ttfSize);
      // A hardware theme's labels: a condensed face, a touch larger to match Lato's x-height.
      if (activeTheme().condensed_labels) {
        static juce::Typeface::Ptr condensed =
            typeface(BinaryData::BarlowSemiCondensedMedium_ttf, BinaryData::BarlowSemiCondensedMedium_ttfSize);
        return juce::Font(juce::FontOptions(condensed).withHeight(size * 1.06f));
      }
      return juce::Font(juce::FontOptions(face).withHeight(size));
    }

    juce::Font light(float size) {
      static juce::Typeface::Ptr face =
          typeface(BinaryData::MontserratLight_otf, BinaryData::MontserratLight_otfSize);
      return juce::Font(juce::FontOptions(face).withHeight(size));
    }
  } // namespace fonts

  namespace skin {
    namespace {
    // A module type's section in the default theme.
    const SectionTheme& referenceTheme(const std::string& type) {
      // Values of the reference skin's section overrides (ARGB).
      auto make = [](uint32_t arc, uint32_t hand, uint32_t line, uint32_t line2, uint32_t fill, uint32_t heading,
                     uint32_t power, uint32_t thumb, float rounding = 7.0f, float boost = 1.6f,
                     uint32_t widget = 0xff2c2f33) {
        SectionTheme t;
        t.arc = juce::Colour(arc);
        t.hand = juce::Colour(hand);
        t.line = juce::Colour(line);
        t.line2 = juce::Colour(line2);
        t.fill = juce::Colour(fill);
        t.heading = juce::Colour(heading);
        t.power = juce::Colour(power);
        t.thumb = juce::Colour(thumb);
        t.rounding = rounding;
        t.fill_boost = boost;
        t.widget = juce::Colour(widget);
        return t;
      };
      auto effect = [&](uint32_t rgb, uint32_t line_alpha = 0x99000000) {
        return make(0x99000000 | rgb, 0x99000000 | rgb, line_alpha | rgb, line_alpha | rgb, 0x45000000 | rgb,
                    0x99000000 | rgb, 0x99000000 | rgb, 0x99000000 | rgb, 10.0f, 1.0f);
      };
      // The amber here is the skin's cc8520 shifted to d07f14: the reference draws without
      // colour management, so on a wide-gamut display its amber shows deeper than the same
      // numbers drawn by us. Sampled side by side, this is the value that matches.
      static const SectionTheme oscillator = make(0x99d07f14, 0xffbbbbbb, 0x99d07f14, 0xffd07f14, 0x45d07f14, 0x99d07f14,
                                                  0x99d07f14, 0x99d07f14, 0.0f, 1.6f, 0xff2a2c30);
      // Like the amber, each colour below is the skin's value shifted halfway to its wide-gamut
      // reading, so it looks on screen as it does in the reference.
      // The filter's orange is set by measurement instead: the reference's curve, bar handles,
      // knob arcs and power dot as they show on screen, converted to the values that show the
      // same when drawn by us (deeper and more saturated than the skin's ff5800 at 60%).
      static const SectionTheme filter = make(0xffc23000, 0xffbbbbbb, 0xffe94000, 0xffe94000, 0x45e94000, 0xffbbbbbb,
                                              0xffff4100, 0xffc23000, 10.0f);
      static const SectionTheme envelope = make(0x99c41244, 0xffc41244, 0xffc41244, 0xffc41244, 0x60c41244, 0xffbbbbbb,
                                                0xff989898, 0xffbbbbbb);
      static const SectionTheme lfo = make(0x9908ac00, 0xff08ac00, 0xae08ac00, 0xaa109a82, 0x4508ac00, 0xffbbbbbb,
                                           0xff989898, 0xffbbbbbb);
      static const SectionTheme random = make(0xaa1067be, 0xffbbbbbb, 0xff1067be, 0xff9d6810, 0x991067be, 0xffbbbbbb,
                                              0xff989898, 0xffbbbbbb, 10.0f);
      static const SectionTheme macro = make(0x9910bcce, 0xffbbbbbb, 0xffbbbbbb, 0xffbbbbbb, 0x66bbbbbb, 0xffbbbbbb,
                                             0xff989898, 0xffbbbbbb);
      static const SectionTheme plain;
      static const std::map<std::string, SectionTheme> effects = {
        { "fx.chorus", effect(0x80bc2e) },      { "fx.compressor", effect(0x10f0a8) },
        { "fx.delay", effect(0xff96f0, 0xdd000000) }, { "fx.distortion", effect(0xff1810) },
        { "insert.distortion", effect(0xff1810) }, { "fx.eq", effect(0x7a54ff, 0xbb000000) },
        { "insert.eq", effect(0x7a54ff, 0xbb000000) }, { "fx.flanger", effect(0xffdc10) },
        { "fx.phaser", effect(0xb04cd0) },      { "fx.reverb", effect(0xd27e5c) },
        { "fx.airwindows", effect(0x3aa684) },
        { "fx.filter", make(0xffc23000, 0xffc23000, 0xffe94000, 0xffe94000, 0x45e94000, 0xffc23000, 0xffff4100,
                            0xffc23000, 10.0f, 1.0f) },
      };
      if (type.rfind("gen.", 0) == 0 || type == "mix.gain" || type == "mix.amp")
        return oscillator;
      if (type.rfind("filter.", 0) == 0 || type == "insert.filters")
        return filter;
      if (type.rfind("fx.filter.", 0) == 0 || type.find("tablefilter") != std::string::npos)
        return effects.at("fx.filter");
      if (type.find("tableshaper") != std::string::npos)
        return effects.at("fx.distortion");
      if (type == "mod.envelope")
        return envelope;
      if (type.rfind("mod.lfo", 0) == 0)
        return lfo;
      if (type.rfind("mod.random", 0) == 0)
        return random;
      if (type == "mod.macro")
        return macro;
      if (type == "mod.steps")
        return lfo;
      if (type == "fx.gain")
        return effects.at("fx.compressor");
      auto found = effects.find(type);
      if (found == effects.end() && type.rfind("fx.", 0) == 0)
        return effects.at("fx.airwindows"); // the general effect colour
      return found == effects.end() ? plain : found->second;
    }
    } // namespace

    // The section in the active theme: each colour of the default theme's section as the
    // same shade of the theme's accent for that kind of module, on the surface being drawn
    // (a two-tone theme's displays differ from its deck). Kept until the theme changes.
    const SectionTheme& theme(const std::string& type) {
      static std::map<std::string, SectionTheme> cache;
      static int revision = -1;
      if (revision != themeRevision()) {
        cache.clear();
        revision = themeRevision();
      }
      std::string key = std::to_string(static_cast<int>(currentSurface())) + type;
      auto known = cache.find(key);
      if (known != cache.end())
        return known->second;
      SectionTheme section = referenceTheme(type);
      std::string kind = type == "fx.gain" ? std::string("fx.compressor") : accentKind(type);
      for (juce::Colour* colour : { &section.arc, &section.hand, &section.line, &section.line2, &section.fill,
                                    &section.heading, &section.power, &section.thumb, &section.widget })
        *colour = themedAccent(colour->getARGB(), kind);
      return cache.emplace(key, section).first->second;
    }

    juce::Colour sectionColour(const std::string& type) {
      return theme(type).arc;
    }

    void drawChevron(juce::Graphics& g, juce::Rectangle<float> area, bool right, juce::Colour colour, bool bold) {
      float size = std::min(area.getWidth(), area.getHeight()) * (bold ? 0.62f : 0.5f);
      auto box = area.withSizeKeepingCentre(size * 0.6f, size);
      juce::Path path;
      if (right) {
        path.startNewSubPath(box.getX(), box.getY());
        path.lineTo(box.getRight(), box.getCentreY());
        path.lineTo(box.getX(), box.getBottom());
      } else {
        path.startNewSubPath(box.getRight(), box.getY());
        path.lineTo(box.getX(), box.getCentreY());
        path.lineTo(box.getRight(), box.getBottom());
      }
      g.setColour(colour);
      g.strokePath(path, juce::PathStrokeType(bold ? std::max(2.5f, size * 0.24f) : std::max(1.3f, size * 0.12f),
                                              juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    }

    void drawPowerDot(juce::Graphics& g, juce::Rectangle<float> area, bool on, juce::Colour colour) {
      float size = std::min(area.getWidth(), area.getHeight()) * 0.62f;
      auto dot = area.withSizeKeepingCentre(size, size);
      g.setColour(on ? colour : skin::kPowerOff);
      g.fillEllipse(dot);
    }

    void drawVerticalText(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                          const juce::Font& font, juce::Colour colour) {
      juce::Graphics::ScopedSaveState state(g);
      g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, area.getCentreX(),
                                                     area.getCentreY()));
      auto rotated = juce::Rectangle<float>(area.getHeight(), area.getWidth()).withCentre(area.getCentre());
      g.setColour(colour);
      g.setFont(font);
      g.drawText(text, rotated, juce::Justification::centred, false);
    }

    void drawNote(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, int sync_mode) {
      float h = std::min(area.getHeight(), area.getWidth() * 1.6f);
      auto box = area.withSizeKeepingCentre(h * 0.6f, h);
      float head_w = box.getWidth() * 0.62f;
      float head_h = head_w * 0.72f;
      auto head = juce::Rectangle<float>(box.getX(), box.getBottom() - head_h, head_w, head_h);
      g.setColour(colour);
      g.fillEllipse(head);
      float stem_x = head.getRight() - std::max(1.5f, h * 0.06f);
      g.fillRect(stem_x, box.getY(), std::max(1.5f, h * 0.07f), box.getHeight() - head_h * 0.5f);
      if (sync_mode == 2) // dotted
        g.fillEllipse(head.getRight() + h * 0.08f, head.getCentreY() - h * 0.05f, h * 0.1f, h * 0.1f);
      else if (sync_mode == 3) { // triplet
        g.setFont(fonts::label(h * 0.38f));
        g.drawText("3", juce::Rectangle<float>(stem_x + h * 0.06f, box.getY(), h * 0.3f, h * 0.4f),
                   juce::Justification::centredLeft);
      }
    }
  } // namespace skin
  juce::ImageEffectFilter* greyEffect() {
    struct Grey : juce::ImageEffectFilter {
        void applyEffect(juce::Image& image, juce::Graphics& g, float, float alpha) override {
          image.desaturate();
          g.setOpacity(alpha);
          g.drawImageAt(image, 0, 0);
        }
    };
    static Grey effect;
    return &effect;
  }
} // namespace modulith::ui2
