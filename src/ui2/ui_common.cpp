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
  }

  void LookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                     float start_angle, float end_angle, juce::Slider& slider) {
    // Measured from the reference: a flat body one step lighter than the panel, a drop shadow
    // that starts at the bottom rim and fades over about two thirds of the radius, a thin warm
    // dark ring, the value as a thin arc on it, and a thin pointer from near the centre to
    // the rim.
    auto bounds = juce::Rectangle<float>(x, y, width, height).reduced(2.0f);
    float room = std::min(bounds.getWidth(), bounds.getHeight() / 1.12f); // leave space for the shadow
    float radius = room * 0.5f;
    juce::Point<float> centre(bounds.getCentreX(), bounds.getY() + radius);
    if (bounds.getHeight() > room * 1.12f)
      centre.y = bounds.getCentreY() - radius * 0.06f;
    float line = juce::jlimit(1.5f, 3.2f, radius * 0.06f);
    float arc_radius = radius - line;
    float body_radius = radius - line * 2.4f;
    float angle = start_angle + position * (end_angle - start_angle);
    juce::Colour value_colour = slider.findColour(juce::Slider::rotarySliderFillColourId);
    bool enabled = slider.isEnabled();

    // Drop shadow: darkest under the rim, fading downwards.
    {
      juce::Graphics::ScopedSaveState state(g);
      juce::Path below;
      below.addEllipse(centre.x - radius * 1.15f, centre.y - radius * 0.75f, radius * 2.3f, radius * 2.0f);
      juce::Point<float> focus(centre.x, centre.y + radius * 0.15f);
      juce::ColourGradient shadow(juce::Colour(0xff1a1611).withAlpha(0.95f), focus.x, focus.y,
                                  juce::Colour(0x001a1611), focus.x, focus.y + radius * 1.12f, true);
      shadow.addColour(0.78, juce::Colour(0xff1a1611).withAlpha(0.9f));
      shadow.addColour(0.9, juce::Colour(0xff1a1611).withAlpha(0.35f));
      g.setGradientFill(shadow);
      g.fillPath(below);
    }

    // Ring: dark and slightly warm, with a faint light edge outside it.
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, start_angle, end_angle, true);
    g.setColour(juce::Colour(0xff302b28).withAlpha(0.8f));
    g.strokePath(track, juce::PathStrokeType(line * 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    g.setColour(juce::Colour(0xff1f1b18));
    g.strokePath(track, juce::PathStrokeType(line * 1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    double minimum = slider.getMinimum();
    double maximum = slider.getMaximum();
    bool centred = slider.getProperties()["bipolar"].toString() == "1";
    float origin = centred ? 0.5f : minimum < 0.0 && maximum > 0.0 ? static_cast<float>(-minimum / (maximum - minimum)) : 0.0f;
    float origin_angle = start_angle + origin * (end_angle - start_angle);
    if (std::abs(angle - origin_angle) > 0.02f) {
      juce::Path value;
      value.addCentredArc(centre.x, centre.y, arc_radius, arc_radius, 0.0f, std::min(origin_angle, angle),
                          std::max(origin_angle, angle), true);
      g.setColour(enabled ? value_colour : colours::kDisabled);
      g.strokePath(value, juce::PathStrokeType(line * 1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    g.setColour(juce::Colour(0xff26272c));
    g.fillEllipse(juce::Rectangle<float>(body_radius * 2.0f, body_radius * 2.0f).withCentre(centre));

    bool white = slider.getProperties()["pointer"].toString() == "white";
    juce::Colour pointer = !enabled ? colours::kDisabled : white ? juce::Colour(0xffbbbbbd) : value_colour;
    juce::Point<float> tip = centre.getPointOnCircumference(body_radius * 0.99f, angle);
    juce::Point<float> base = centre.getPointOnCircumference(body_radius * (white ? 0.1f : 0.35f), angle);
    g.setColour(pointer);
    g.drawLine(juce::Line<float>(base, tip), juce::jlimit(1.8f, 3.5f, radius * (white ? 0.05f : 0.085f)));
  }

  void LookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                     float, float, juce::Slider::SliderStyle style, juce::Slider& slider) {
    juce::String kind = slider.getProperties()["style"].toString();
    auto bounds = juce::Rectangle<float>(x, y, width, height);
    juce::Colour colour = slider.findColour(juce::Slider::rotarySliderFillColourId);
    if (kind == "value") {
      // Draggable value text ("16v", "180", "100%").
      g.setColour(slider.isMouseOverOrDragging() ? colours::kBrightText : juce::Colour(0xffbcbdc2));
      g.setFont(fonts::label(juce::jlimit(12.5f, 20.0f, bounds.getHeight() * 0.62f)));
      g.drawText(slider.getTextFromValue(slider.getValue()), bounds, juce::Justification::centred, false);
      return;
    }
    bool vertical = style == juce::Slider::LinearVertical || style == juce::Slider::LinearBarVertical;
    // A flat bar one step lighter than the panel, with a narrow marker.
    g.setColour(juce::Colour(0xff2a2b2f));
    g.fillRect(bounds);
    double range = slider.getMaximum() - slider.getMinimum();
    float t = range > 0.0 ? static_cast<float>((slider.getValue() - slider.getMinimum()) / range) : 0.0f;
    g.setColour(colour);
    if (vertical) {
      float length = std::max(4.0f, bounds.getHeight() * 0.06f);
      g.fillRect(bounds.withHeight(length).withY(bounds.getBottom() - length - t * (bounds.getHeight() - length)));
    } else {
      float length = std::max(4.0f, bounds.getWidth() * 0.035f);
      g.fillRect(bounds.withWidth(length).withX(bounds.getX() + t * (bounds.getWidth() - length)));
    }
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
      return juce::Font(juce::FontOptions(face).withHeight(size));
    }

    juce::Font light(float size) {
      static juce::Typeface::Ptr face =
          typeface(BinaryData::MontserratLight_otf, BinaryData::MontserratLight_otfSize);
      return juce::Font(juce::FontOptions(face).withHeight(size));
    }
  } // namespace fonts

  namespace skin {
    juce::Colour sectionColour(const std::string& type) {
      static const std::map<std::string, juce::Colour> colours_by_type = {
        { "mod.envelope", colours::kEnvelope },     { "mod.lfo", colours::kLfo },
        { "mod.lfo.global", colours::kLfo },        { "mod.random", juce::Colour(0xffb9812c) },
        { "mod.random.global", juce::Colour(0xffb9812c) }, { "mod.macro", juce::Colour(0xffb9812c) },
        { "fx.chorus", juce::Colour(0xff9a5fc4) },  { "fx.compressor", juce::Colour(0xff3aa684) },
        { "fx.delay", juce::Colour(0xffb072b6) },   { "fx.distortion", juce::Colour(0xffc9523e) },
        { "insert.distortion", juce::Colour(0xffc9523e) }, { "fx.eq", juce::Colour(0xff4b86cc) },
        { "insert.eq", juce::Colour(0xff4b86cc) },  { "fx.flanger", juce::Colour(0xffc49b38) },
        { "fx.phaser", juce::Colour(0xff4fabc4) },  { "fx.reverb", juce::Colour(0xff5873c9) },
        { "mix.gain", colours::kAccent },           { "fx.gain", colours::kEffect },
      };
      auto found = colours_by_type.find(type);
      if (found != colours_by_type.end())
        return found->second;
      if (type.rfind("filter.", 0) == 0 || type.rfind("fx.filter.", 0) == 0)
        return colours::kFilter;
      return colours::kAccent;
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
      g.setColour(on ? colour : colours::kDisabled);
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
} // namespace modulith::ui2
