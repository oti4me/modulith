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


// Themes. The editor's drawing code is written in the colours of the default theme
// ("Modulith Dark"); every one of them goes through themed(), which gives the colour that
// plays the same part in the active theme: a neutral keeps its place between the theme's
// anchors (window, body, display, text...), an accent becomes the theme's accent for that
// kind of module. With the default theme active, colours come through untouched.
//
// One theme is active for the whole process: it is a preference of the person, not of a
// project. Themes are built in or read from files in a Themes folder beside the presets.

#pragma once

#include "juce_ui.h"
#include "json/json.h"

#include <map>
#include <string>
#include <vector>

namespace modulith::ui2 {
  using json = nlohmann::json;

  struct Theme {
      std::string name;
      bool dark = true;
      // Neutrals, from the darkest part they play in the default theme to the lightest.
      juce::Colour shadow, border, window, column, body, display, grid, disabled, dim, text, bright;
      // Accents by kind: "generator", "filter", "envelope", "lfo", "random", "macro",
      // "effect", "modulation", and optionally one per effect ("fx.chorus", "fx.delay"...).
      std::map<std::string, juce::Colour> accents;
  };

  // The built-in themes; the first is the default.
  const std::vector<Theme>& builtInThemes();
  const Theme& activeTheme();
  void setActiveTheme(const Theme& theme);
  // Raised whenever the active theme changes: editors compare it and rebuild themselves.
  int themeRevision();

  // The colour that plays `argb`'s part (a colour of the default theme) in the active theme.
  juce::Colour themed(juce::uint32 argb);
  // The same for an accent whose kind is known ("filter", "fx.chorus"...): `argb` is a shade
  // of that kind's default accent, and comes back as the same shade of the theme's.
  juce::Colour themedAccent(juce::uint32 argb, const std::string& kind);
  // The kind of accent a module type draws in.
  std::string accentKind(const std::string& module_type);

  // A named colour of the default theme that follows the active theme wherever it is used.
  struct Themed {
      juce::uint32 argb;
      const char* kind = nullptr; // an accent's kind, when it is one
      juce::Colour get() const { return kind ? themedAccent(argb, kind) : themed(argb); }
      operator juce::Colour() const { return get(); }
      juce::Colour withAlpha(float alpha) const { return get().withAlpha(alpha); }
      juce::Colour withMultipliedAlpha(float alpha) const { return get().withMultipliedAlpha(alpha); }
      juce::Colour brighter(float amount = 0.4f) const { return get().brighter(amount); }
      juce::Colour darker(float amount = 0.4f) const { return get().darker(amount); }
      juce::Colour interpolatedWith(juce::Colour other, float amount) const { return get().interpolatedWith(other, amount); }
      juce::Colour withMultipliedBrightness(float amount) const { return get().withMultipliedBrightness(amount); }
      juce::Colour withMultipliedSaturation(float amount) const { return get().withMultipliedSaturation(amount); }
      juce::Colour contrasting(float amount = 1.0f) const { return get().contrasting(amount); }
      float getFloatAlpha() const { return get().getFloatAlpha(); }
      bool isTransparent() const { return get().isTransparent(); }
      bool isOpaque() const { return get().isOpaque(); }
      juce::uint32 getARGB() const { return get().getARGB(); }
      juce::String toString() const { return get().toString(); }
  };

  // ---- Files ----
  json themeToJson(const Theme& theme);
  bool themeFromJson(const json& data, Theme& theme);
  // A theme from a skin file of the upstream synth (its colours and section overrides; its
  // sizes do not apply here). `name` names the result.
  bool themeFromSkin(const json& skin, const std::string& name, Theme& theme);
  // Built-in themes, then the theme files in `folder` (*.modulith-theme), by name.
  std::vector<Theme> availableThemes(const juce::File& folder);
  // The chosen theme's name is kept in the person's settings; this applies it once at start.
  void loadThemePreference(const juce::File& themes_folder);
  void saveThemePreference(const std::string& name);
  // An on/off choice about the editor kept for every project (beside the theme's).
  bool interfacePreference(const std::string& key, bool fallback);
  // `save` false: for this session only (tools that draw the editor a given way).
  void setInterfacePreference(const std::string& key, bool value, bool save = true);
} // namespace modulith::ui2
