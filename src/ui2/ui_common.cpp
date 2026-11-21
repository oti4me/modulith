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

#include "synth_parameters.h"

#include <cmath>

namespace modulith::ui2 {
  bool UiContext::loadPreset(const juce::File& file) {
    try {
      json data = json::parse(file.loadFileAsString().toStdString());
      if (!editor().loadJson(data)) {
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

  float paramValue(const patch::Module& module, const graph::ParamSpec& spec) {
    auto found = module.params.find(spec.name);
    return found == module.params.end() ? spec.default_value : found->second;
  }

  juce::String typeLabel(const std::string& type) {
    static const std::map<std::string, juce::String> labels = {
      { "gen.wavetable", "Wavetable" },
      { "gen.sampler", "Sampler" },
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
      { "voice.pitch", "Voice" },
      { "mix.gain", "Output" },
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
    setColour(juce::ResizableWindow::backgroundColourId, colours::kBackground);
    setColour(juce::Label::textColourId, colours::kText);
    setColour(juce::TextButton::buttonColourId, colours::kHeader);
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
  }

  void LookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                     float start_angle, float end_angle, juce::Slider& slider) {
    auto bounds = juce::Rectangle<float>(x, y, width, height).reduced(6.0f);
    float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    auto centre = bounds.getCentre();
    float line = std::max(2.0f, radius * 0.16f);
    float arc_radius = radius - line * 0.5f;
    float angle = start_angle + position * (end_angle - start_angle);
    juce::Colour value_colour = slider.findColour(juce::Slider::rotarySliderFillColourId);

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, start_angle, end_angle, true);
    g.setColour(colours::kOutline);
    g.strokePath(track, juce::PathStrokeType(line, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Bipolar ranges fill from the centre.
    double minimum = slider.getMinimum();
    double maximum = slider.getMaximum();
    float origin = minimum < 0.0 && maximum > 0.0 ? static_cast<float>(-minimum / (maximum - minimum)) : 0.0f;
    float origin_angle = start_angle + origin * (end_angle - start_angle);
    juce::Path value;
    value.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, std::min(origin_angle, angle),
                        std::max(origin_angle, angle), true);
    g.setColour(value_colour);
    g.strokePath(value, juce::PathStrokeType(line, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    float knob_radius = radius - line * 1.8f;
    g.setColour(colours::kHeader);
    g.fillEllipse(centre.x - knob_radius, centre.y - knob_radius, knob_radius * 2.0f, knob_radius * 2.0f);
    juce::Point<float> tip = centre.getPointOnCircumference(knob_radius * 0.85f, angle);
    g.setColour(colours::kText);
    g.drawLine(centre.x + (tip.x - centre.x) * 0.35f, centre.y + (tip.y - centre.y) * 0.35f, tip.x, tip.y, 2.0f);
  }

  void LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                                         bool highlighted, bool down) {
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    juce::Colour colour = background;
    if (button.getToggleState())
      colour = colours::kAccent.withAlpha(0.45f);
    if (down)
      colour = colour.brighter(0.2f);
    else if (highlighted)
      colour = colour.brighter(0.08f);
    g.setColour(colour);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(colours::kOutline);
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
  }

  juce::Font LookAndFeel::getTextButtonFont(juce::TextButton&, int height) {
    return juce::Font(juce::FontOptions(std::min(14.0f, height * 0.55f)));
  }

  juce::Font LookAndFeel::getLabelFont(juce::Label& label) {
    return label.getFont();
  }
} // namespace modulith::ui2
