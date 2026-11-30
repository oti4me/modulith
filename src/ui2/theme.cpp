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


#include "theme.h"

#include <map>

#include <algorithm>
#include <array>
#include <cmath>

namespace modulith::ui2 {
  namespace {
    juce::Colour rgb(juce::uint32 value) {
      return juce::Colour(0xff000000u | value);
    }

    // Derived neutrals: the grid line and the switched-off grey sit between display and dim.
    Theme finish(Theme theme) {
      if (theme.grid.isTransparent())
        theme.grid = theme.display.interpolatedWith(theme.dim, 0.25f);
      if (theme.disabled.isTransparent())
        theme.disabled = theme.display.interpolatedWith(theme.dim, 0.62f);
      if (theme.shadow.isTransparent())
        theme.shadow = theme.dark ? juce::Colour(0xff000000) : theme.text.interpolatedWith(theme.border, 0.35f);
      return theme;
    }

    Theme make(const char* name, bool dark, juce::uint32 border, juce::uint32 window, juce::uint32 column,
               juce::uint32 body, juce::uint32 display, juce::uint32 dim, juce::uint32 text, juce::uint32 bright,
               std::map<std::string, juce::Colour> accents) {
      Theme theme;
      theme.name = name;
      theme.dark = dark;
      theme.border = rgb(border);
      theme.window = rgb(window);
      theme.column = rgb(column);
      theme.body = rgb(body);
      theme.display = rgb(display);
      theme.dim = rgb(dim);
      theme.text = rgb(text);
      theme.bright = rgb(bright);
      theme.accents = std::move(accents);
      return finish(theme);
    }

    // The default theme: the colours the drawing code is written in.
    Theme defaultTheme() {
      Theme theme = make("Modulith Dark", true, 0x141516, 0x1b1c1e, 0x222428, 0x25272c, 0x2c2f33, 0x808286, 0xbbbbbb,
                         0xe4e5e7,
                         { { "generator", rgb(0xd07f14) },     { "filter", rgb(0xff5800) },
                           { "envelope", rgb(0xc41244) },      { "lfo", rgb(0x08ac00) },
                           { "random", rgb(0x1067be) },        { "macro", rgb(0x10bcce) },
                           { "effect", rgb(0x3aa684) },        { "modulation", rgb(0xbe7012) },
                           { "fx.chorus", rgb(0x80bc2e) },     { "fx.compressor", rgb(0x10f0a8) },
                           { "fx.delay", rgb(0xff96f0) },      { "fx.distortion", rgb(0xff1810) },
                           { "fx.eq", rgb(0x7a54ff) },         { "fx.flanger", rgb(0xffdc10) },
                           { "fx.phaser", rgb(0xb04cd0) },     { "fx.reverb", rgb(0xd27e5c) },
                           { "fx.filter", rgb(0xff5800) } });
      theme.grid = rgb(0x3f4145);
      theme.disabled = rgb(0x606265);
      theme.shadow = rgb(0x000000);
      return theme;
    }

    std::vector<Theme> makeBuiltIn() {
      std::vector<Theme> themes;
      themes.push_back(defaultTheme());
      themes.push_back(make("Graphite", true, 0x080808, 0x111111, 0x171717, 0x1e1e1e, 0x262626, 0x777777, 0xc9c9c9,
                            0xf0f0f0,
                            { { "generator", rgb(0x4fb8c9) }, { "filter", rgb(0xe0a23a) }, { "envelope", rgb(0xe0607a) },
                              { "lfo", rgb(0x7fc56b) }, { "random", rgb(0x8f8cf0) }, { "macro", rgb(0x4fb8c9) },
                              { "effect", rgb(0x4fb8c9) }, { "modulation", rgb(0xe0a23a) } }));
      themes.push_back(make("Midnight", true, 0x080b14, 0x0c101c, 0x111627, 0x172035, 0x1d2843, 0x6f7a99, 0xc3cbe0,
                            0xeef2ff,
                            { { "generator", rgb(0x6ea8ff) }, { "filter", rgb(0xff7a59) }, { "envelope", rgb(0xff5c93) },
                              { "lfo", rgb(0x3ddc97) }, { "random", rgb(0xb98cff) }, { "macro", rgb(0x3dd6d0) },
                              { "effect", rgb(0x3dd6d0) }, { "modulation", rgb(0xffc857) } }));
      themes.push_back(make("Paper", false, 0xb3ac9c, 0xcfc9bb, 0xdcd7cb, 0xf1eee6, 0xe4e0d4, 0x8a8478, 0x3a3731,
                            0x1c1a16,
                            { { "generator", rgb(0xb5651d) }, { "filter", rgb(0xc8401c) }, { "envelope", rgb(0xa61e4d) },
                              { "lfo", rgb(0x2f7d32) }, { "random", rgb(0x1f5fa8) }, { "macro", rgb(0x1a7f8c) },
                              { "effect", rgb(0x5b7f1e) }, { "modulation", rgb(0xb5651d) } }));
      themes.push_back(make("Daylight", false, 0xa9b0ba, 0xc4cad2, 0xd6dbe1, 0xf4f6f8, 0xe3e7ec, 0x7b838e, 0x2b3038,
                            0x0f1318,
                            { { "generator", rgb(0x0f7ad6) }, { "filter", rgb(0xe2571c) }, { "envelope", rgb(0xd42a5b) },
                              { "lfo", rgb(0x1f9d4d) }, { "random", rgb(0x7a4fd6) }, { "macro", rgb(0x0b9a8f) },
                              { "effect", rgb(0x0b9a8f) }, { "modulation", rgb(0xe08a00) } }));

      // Two-tone hardware themes: light metal decks, dark displays set into them, dark caps.
      auto surface = [](Theme theme) { return std::make_shared<const Theme>(std::move(theme)); };
      {
        Theme steel = make("Steel Deck", false, 0x6c7781, 0x8e99a3, 0x9ea9b2, 0xadb7c0, 0x98a3ad, 0x46525c, 0x1b2227,
                           0x0b0f12,
                           { { "generator", rgb(0x3d9a1f) }, { "filter", rgb(0xe2601a) }, { "envelope", rgb(0xd42a62) },
                             { "lfo", rgb(0x2f9a33) }, { "random", rgb(0x2f62d6) }, { "macro", rgb(0x0e86c4) },
                             { "effect", rgb(0x0e86c4) }, { "modulation", rgb(0xd97a06) }, { "fx.chorus", rgb(0x4a8a10) }, { "fx.compressor", rgb(0x0b8f6c) },
                             { "fx.delay", rgb(0xb0369e) }, { "fx.distortion", rgb(0xc41d13) }, { "fx.eq", rgb(0x5a3fd6) },
                             { "fx.flanger", rgb(0x9a7c00) }, { "fx.phaser", rgb(0x8a36a8) }, { "fx.reverb", rgb(0xa8522f) },
                             { "fx.filter", rgb(0xd2521a) } });
        std::map<std::string, juce::Colour> lit = { { "generator", rgb(0x9fe05a) }, { "filter", rgb(0xff8a3d) },
                                                    { "envelope", rgb(0xef4f86) },  { "lfo", rgb(0x7fd04f) },
                                                    { "random", rgb(0x6b97ff) },    { "macro", rgb(0x36b6ea) },
                                                    { "effect", rgb(0x36b6ea) },    { "modulation", rgb(0xf0a23a) } };
        steel.well = surface(make("Steel Deck display", true, 0x05080a, 0x0b1115, 0x0d1418, 0x0f171c, 0x101a20, 0x6f8794,
                                  0xcfe0ea, 0xeef6fb, lit));
        steel.caps = surface(make("Steel Deck caps", true, 0x07090b, 0x101316, 0x15191d, 0x1c2228, 0x252c33, 0x8d99a3,
                                  0xdfe6ec, 0xf4f7f9, lit));
        steel.inset_displays = true;
        themes.push_back(steel);
      }
      {
        Theme metal = make("Modern Metal", false, 0x5c6976, 0x7f8d9a, 0x91a0ad, 0x9eacb9, 0x8d9ba8, 0x36414b, 0x12181d,
                           0x070a0d,
                           { { "generator", rgb(0x3f9c22) }, { "filter", rgb(0xe86a1f) }, { "envelope", rgb(0xd93268) },
                             { "lfo", rgb(0x2e9c3a) }, { "random", rgb(0x3366e0) }, { "macro", rgb(0x1a8fd6) },
                             { "effect", rgb(0x1a8fd6) }, { "modulation", rgb(0xdc7d0a) }, { "fx.chorus", rgb(0x4a8a10) }, { "fx.compressor", rgb(0x0b8f6c) },
                             { "fx.delay", rgb(0xb0369e) }, { "fx.distortion", rgb(0xc41d13) }, { "fx.eq", rgb(0x5a3fd6) },
                             { "fx.flanger", rgb(0x9a7c00) }, { "fx.phaser", rgb(0x8a36a8) }, { "fx.reverb", rgb(0xa8522f) },
                             { "fx.filter", rgb(0xd2521a) } });
        std::map<std::string, juce::Colour> lit = { { "generator", rgb(0xa8e35e) }, { "filter", rgb(0xff9246) },
                                                    { "envelope", rgb(0xff5f90) },  { "lfo", rgb(0x62d85a) },
                                                    { "random", rgb(0x6ea3ff) },    { "macro", rgb(0x3fbaff) },
                                                    { "effect", rgb(0x3fbaff) },    { "modulation", rgb(0xffb34c) } };
        metal.well = surface(make("Modern Metal display", true, 0x05080b, 0x0e151b, 0x121b22, 0x151e26, 0x18222b, 0x6f8696,
                                  0xd8e8f4, 0xf0f7fc, lit));
        metal.caps = surface(make("Modern Metal caps", true, 0x040608, 0x0d1115, 0x12171c, 0x1b2229, 0x252e37, 0x83909c,
                                  0xe4ebf1, 0xf6f9fb, lit));
        metal.knob_rim = true;
        metal.inset_displays = true;
        metal.condensed_labels = true;
        themes.push_back(metal);
      }
      return themes;
    }

    float luminance(juce::Colour colour) {
      return 0.299f * colour.getFloatRed() + 0.587f * colour.getFloatGreen() + 0.114f * colour.getFloatBlue();
    }

    // The neutral ladder of one surface: the default theme's luminances against the colours
    // that play those parts there.
    struct Ladder {
        std::array<float, 12> keys{};
        std::array<juce::Colour, 12> colours{};
        bool dark = true;
        juce::Colour body;
        const Theme* theme = nullptr; // the surface's colours (its accents, when it has any)
    };

    struct State {
        Theme theme = defaultTheme();
        Theme reference = defaultTheme();
        bool is_default = true;
        int revision = 0;
        std::array<Ladder, 3> ladders; // by Surface

        State() { rebuild(); }

        const Theme& surfaceTheme(Surface surface) const {
          if (surface == Surface::kDisplay && theme.well)
            return *theme.well;
          if (surface == Surface::kCap && theme.caps)
            return *theme.caps;
          return theme;
        }

        void rebuild() {
          const Theme& d = reference;
          const juce::Colour from[] = { d.shadow, d.border, d.window, d.column, d.body, d.display,
                                        d.grid,   d.disabled, d.dim, d.text, d.bright, juce::Colour(0xffffffff) };
          for (Surface surface : { Surface::kDeck, Surface::kDisplay, Surface::kCap }) {
            const Theme& t = surfaceTheme(surface);
            Ladder& ladder = ladders[static_cast<size_t>(surface)];
            // Past "bright" the default theme goes to white; a light theme goes on to black.
            juce::Colour beyond = t.dark ? juce::Colour(0xffffffff) : t.bright.interpolatedWith(juce::Colour(0xff000000), 0.6f);
            const juce::Colour to[] = { t.shadow, t.border, t.window, t.column, t.body, t.display,
                                        t.grid,   t.disabled, t.dim, t.text, t.bright, beyond };
            for (size_t i = 0; i < ladder.keys.size(); ++i) {
              ladder.keys[i] = luminance(from[i]);
              ladder.colours[i] = to[i];
            }
            ladder.dark = t.dark;
            ladder.body = t.body;
            ladder.theme = &t;
          }
        }
    };

    State& state() {
      static State instance;
      return instance;
    }

    thread_local Surface g_surface = Surface::kDeck;

    const Ladder& ladder() {
      return state().ladders[static_cast<size_t>(g_surface)];
    }

    // The accents a surface draws with: its own, else the theme's.
    const Theme& accentTheme() {
      const Theme* surface = ladder().theme;
      return surface && !surface->accents.empty() ? *surface : state().theme;
    }

    // The theme's accent for a kind. Effects without a colour of their own take the default
    // theme's hue for that effect, in the strength of the theme's "effect" accent.
    juce::Colour accentOf(const Theme& theme, const Theme& reference, const std::string& kind) {
      auto found = theme.accents.find(kind);
      if (found != theme.accents.end())
        return found->second;
      auto base = theme.accents.find(kind.rfind("fx.", 0) == 0 ? "effect" : "generator");
      juce::Colour fallback = base != theme.accents.end() ? base->second : juce::Colour(0xff808080);
      auto own = reference.accents.find(kind);
      if (own == reference.accents.end() || kind.rfind("fx.", 0) != 0)
        return fallback;
      return juce::Colour::fromHSV(own->second.getHue(), fallback.getSaturation(), fallback.getBrightness(), 1.0f);
    }

    juce::Colour neutral(const Ladder& s, juce::Colour colour) {
      float key = luminance(colour);
      size_t upper = 1;
      while (upper < s.keys.size() - 1 && s.keys[upper] < key)
        ++upper;
      float low = s.keys[upper - 1], high = s.keys[upper];
      float t = high > low ? juce::jlimit(0.0f, 1.0f, (key - low) / (high - low)) : 0.0f;
      return s.colours[upper - 1].interpolatedWith(s.colours[upper], t).withAlpha(colour.getFloatAlpha());
    }

    bool isAccent(juce::Colour colour) {
      return colour.getSaturation() > 0.35f && colour.getBrightness() > 0.2f;
    }

    // WCAG relative luminance, for contrast.
    float relativeLuminance(juce::Colour colour) {
      auto channel = [](float c) { return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
      return 0.2126f * channel(colour.getFloatRed()) + 0.7152f * channel(colour.getFloatGreen()) +
             0.0722f * channel(colour.getFloatBlue());
    }

    float contrast(juce::Colour a, juce::Colour b) {
      float x = relativeLuminance(a), y = relativeLuminance(b);
      return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
    }

    // A two-tone theme's light deck: a solid accent darkened until it reads against the deck.
    juce::Colour readableOnDeck(juce::Colour colour, juce::Colour body) {
      for (int i = 0; i < 12 && contrast(colour, body) < 3.0f; ++i)
        colour = colour.withMultipliedBrightness(0.86f);
      return colour;
    }

    // `colour` is a shade of `from`: the same shade of `to`.
    juce::Colour reshade(juce::Colour colour, juce::Colour from, juce::Colour to) {
      float hue = to.getHue() + (colour.getHue() - from.getHue());
      hue -= std::floor(hue);
      float saturation = from.getSaturation() > 0.01f ? to.getSaturation() * colour.getSaturation() / from.getSaturation()
                                                      : to.getSaturation();
      float brightness = from.getBrightness() > 0.01f ? to.getBrightness() * colour.getBrightness() / from.getBrightness()
                                                      : to.getBrightness();
      float alpha = colour.getFloatAlpha();
      // A much darker shade of an accent is a tinted backing in the default theme: on a
      // light theme it is a light tint of the accent instead of a dark block.
      const Ladder& surface = ladder();
      if (!surface.dark && from.getBrightness() > 0.01f && colour.getBrightness() / from.getBrightness() < 0.6f)
        return surface.body.interpolatedWith(to, 0.28f).withAlpha(alpha);
      // Over a light body a see-through accent washes out: it is drawn more solid there.
      if (!surface.dark && alpha >= 0.5f)
        alpha = 1.0f - (1.0f - alpha) * (1.0f - alpha);
      juce::Colour result = juce::Colour::fromHSV(hue, juce::jlimit(0.0f, 1.0f, saturation), juce::jlimit(0.0f, 1.0f, brightness), alpha);
      // On a two-tone theme's light deck a mostly solid accent (a heading, an arc) is drawn
      // solid, and dark enough to read.
      if (!surface.dark && alpha >= 0.5f && (state().theme.well || state().theme.caps))
        result = readableOnDeck(result.withAlpha(1.0f), surface.body);
      return result;
    }

    float hueDistance(float a, float b) {
      float d = std::abs(a - b);
      return std::min(d, 1.0f - d);
    }
  } // namespace

  const std::vector<Theme>& builtInThemes() {
    static const std::vector<Theme> themes = makeBuiltIn();
    return themes;
  }

  const Theme& activeTheme() {
    return state().theme;
  }

  int themeRevision() {
    return state().revision;
  }

  Surface currentSurface() {
    return g_surface;
  }

  void setSurface(Surface surface) {
    g_surface = surface;
  }

  bool surfaceIsDark() {
    return ladder().dark;
  }

  bool themeHasSurfaces() {
    const Theme& theme = state().theme;
    return theme.well != nullptr || theme.caps != nullptr;
  }

  void setActiveTheme(const Theme& theme) {
    State& s = state();
    s.theme = finish(theme);
    s.is_default = s.theme.name == s.reference.name;
    s.rebuild();
    ++s.revision;
  }

  juce::Colour themedAccent(juce::uint32 argb, const std::string& kind) {
    const State& s = state();
    juce::Colour colour(argb);
    if (s.is_default)
      return colour;
    if (!isAccent(colour))
      return neutral(ladder(), colour);
    return reshade(colour, accentOf(s.reference, s.reference, kind), accentOf(accentTheme(), s.reference, kind));
  }

  juce::Colour themed(juce::uint32 argb) {
    const State& s = state();
    juce::Colour colour(argb);
    if (s.is_default || colour.isTransparent())
      return colour;
    if (!isAccent(colour))
      return neutral(ladder(), colour);
    // Pure reds are warnings (clipping): they stay red in every theme.
    float hue = colour.getHue();
    if (hueDistance(hue, 0.0f) < 0.012f)
      return colour;
    // An accent written without its kind: the kind whose default accent it is nearest in hue.
    static const char* const kKinds[] = { "generator", "filter", "envelope", "lfo", "random", "macro", "effect" };
    const char* best = kKinds[0];
    float best_distance = 2.0f;
    for (const char* kind : kKinds) {
      float distance = hueDistance(hue, s.reference.accents.at(kind).getHue());
      if (distance < best_distance) {
        best_distance = distance;
        best = kind;
      }
    }
    return reshade(colour, s.reference.accents.at(best), accentOf(accentTheme(), s.reference, best));
  }

  std::string accentKind(const std::string& type) {
    if (type.rfind("gen.", 0) == 0 || type == "mix.gain" || type == "mix.amp")
      return "generator";
    if (type.rfind("fx.filter.", 0) == 0 || type.find("tablefilter") != std::string::npos)
      return "fx.filter";
    if (type.find("tableshaper") != std::string::npos)
      return "fx.distortion";
    if (type.rfind("filter.", 0) == 0 || type == "insert.filters")
      return "filter";
    if (type == "mod.envelope")
      return "envelope";
    if (type.rfind("mod.lfo", 0) == 0)
      return "lfo";
    if (type.rfind("mod.random", 0) == 0)
      return "random";
    if (type == "mod.macro")
      return "macro";
    if (type.rfind("insert.", 0) == 0)
      return "fx." + type.substr(7);
    if (type.rfind("fx.", 0) == 0 && type != "fx.gain")
      return type;
    return "effect";
  }

  // ---------------------------------------------------------------- files

  namespace {
    const char* const kNeutralNames[] = { "shadow", "border", "window", "column", "body", "display",
                                          "grid",   "disabled", "dim", "text", "bright" };
    juce::Colour Theme::* const kNeutralFields[] = { &Theme::shadow, &Theme::border, &Theme::window, &Theme::column,
                                                     &Theme::body,   &Theme::display, &Theme::grid, &Theme::disabled,
                                                     &Theme::dim,    &Theme::text,   &Theme::bright };

    std::string hex(juce::Colour colour) {
      return ("#" + juce::String::toHexString(static_cast<int>(colour.getARGB() & 0xffffff)).paddedLeft('0', 6)).toStdString();
    }

    bool readHex(const json& value, juce::Colour& colour) {
      if (!value.is_string())
        return false;
      juce::String text = juce::String(value.get<std::string>()).trim().trimCharactersAtStart("#");
      if (text.length() != 6 || !text.containsOnly("0123456789abcdefABCDEF"))
        return false;
      colour = juce::Colour(0xff000000u | static_cast<juce::uint32>(text.getHexValue32()));
      return true;
    }

    // A skin's colours are ARGB hex without leading zeros ("8ffffff", "0").
    bool readSkinColour(const json& object, const char* key, juce::Colour& colour) {
      if (!object.is_object() || object.count(key) == 0 || !object.at(key).is_string())
        return false;
      juce::String text(object.at(key).get<std::string>());
      if (text.isEmpty() || !text.containsOnly("0123456789abcdefABCDEF"))
        return false;
      colour = juce::Colour(static_cast<juce::uint32>(text.getHexValue64()));
      return true;
    }

    juce::File preferenceFile() {
      return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
          .getChildFile("Modulith")
          .getChildFile("interface.json");
    }
  } // namespace

  namespace {
    json coloursToJson(const Theme& theme) {
      json data;
      data["dark"] = theme.dark;
      json colours = json::object();
      for (size_t i = 0; i < std::size(kNeutralNames); ++i)
        colours[kNeutralNames[i]] = hex(theme.*kNeutralFields[i]);
      data["colours"] = colours;
      json accents = json::object();
      for (const auto& [kind, colour] : theme.accents)
        accents[kind] = hex(colour);
      data["accents"] = accents;
      return data;
    }

    // Neutrals (and accents) from `data`: false when a needed colour is missing or unreadable.
    bool coloursFromJson(const json& data, Theme& result) {
      if (!data.is_object() || !(data.count("colours") > 0) || !data.at("colours").is_object())
        return false;
      const json& colours = data.at("colours");
      // The seven a theme cannot do without; the rest are derived when missing.
      for (const char* needed : { "border", "window", "column", "body", "display", "dim", "text", "bright" }) {
        if (!(colours.count(needed) > 0))
          return false;
      }
      for (size_t i = 0; i < std::size(kNeutralNames); ++i) {
        if ((colours.count(kNeutralNames[i]) > 0) && !readHex(colours.at(kNeutralNames[i]), result.*kNeutralFields[i]))
          return false;
      }
      result.dark = data.value("dark", luminance(result.body) < 0.5f);
      if ((data.count("accents") > 0) && data.at("accents").is_object()) {
        for (auto it = data.at("accents").begin(); it != data.at("accents").end(); ++it) {
          juce::Colour colour;
          if (readHex(it.value(), colour))
            result.accents[it.key()] = colour;
        }
      }
      return true;
    }
  } // namespace

  json themeToJson(const Theme& theme) {
    json data = coloursToJson(theme);
    data["modulith_theme"] = 1;
    data["name"] = theme.name;
    if (theme.well || theme.caps) {
      json surfaces = json::object();
      if (theme.well)
        surfaces["well"] = coloursToJson(*theme.well);
      if (theme.caps)
        surfaces["caps"] = coloursToJson(*theme.caps);
      data["surfaces"] = surfaces;
    }
    if (theme.knob_rim)
      data["knob_rim"] = true;
    if (theme.inset_displays)
      data["inset_displays"] = true;
    if (theme.condensed_labels)
      data["condensed_labels"] = true;
    return data;
  }

  bool themeFromJson(const json& data, Theme& theme) {
    if (!data.is_object() || data.value("modulith_theme", 0) != 1 || !(data.count("colours") > 0) ||
        !data.at("colours").is_object())
      return false;
    Theme result;
    result.name = data.value("name", std::string());
    if (result.name.empty() || !coloursFromJson(data, result))
      return false;
    if ((data.count("surfaces") > 0) && data.at("surfaces").is_object()) {
      const json& surfaces = data.at("surfaces");
      for (const char* key : { "well", "caps" }) {
        if (!(surfaces.count(key) > 0))
          continue;
        Theme surface;
        surface.name = result.name + " " + key;
        if (!coloursFromJson(surfaces.at(key), surface))
          return false;
        (std::string(key) == "well" ? result.well : result.caps) = std::make_shared<const Theme>(finish(surface));
      }
    }
    result.knob_rim = data.value("knob_rim", false);
    result.inset_displays = data.value("inset_displays", false);
    result.condensed_labels = data.value("condensed_labels", false);
    theme = finish(result);
    return true;
  }

  bool themeFromSkin(const json& skin, const std::string& name, Theme& theme) {
    if (!skin.is_object() || !(skin.count("Body") > 0) || !(skin.count("Background") > 0))
      return false;
    Theme result;
    result.name = name;
    auto solid = [](juce::Colour colour, juce::Colour over) { return over.overlaidWith(colour).withAlpha(1.0f); };
    juce::Colour body, window, colour;
    if (!readSkinColour(skin, "Body", body) || !readSkinColour(skin, "Background", window))
      return false;
    result.body = body.withAlpha(1.0f);
    result.window = window.withAlpha(1.0f);
    result.dark = luminance(result.body) < 0.5f;
    result.column = result.window.interpolatedWith(result.body, 0.6f);
    result.display = readSkinColour(skin, "Widget Background", colour) ? solid(colour, result.body) : result.body;
    result.text = readSkinColour(skin, "Body Text", colour) ? solid(colour, result.body)
                                                            : result.body.contrasting(0.7f);
    result.bright = readSkinColour(skin, "Heading Text", colour) ? solid(colour, result.body)
                                                                 : result.body.contrasting(0.9f);
    result.dim = result.body.interpolatedWith(result.text, 0.55f);
    // Borders in skins are often a faint overlay: a firm edge is derived instead.
    result.border = result.dark ? result.window.darker(0.35f) : result.window.darker(0.18f);

    json overrides = skin.value("overrides", json::object());
    auto accent = [&](const char* section, juce::Colour& out) {
      const json section_values = overrides.is_object() && (overrides.count(section) > 0) ? overrides.at(section) : json();
      for (const char* key : { "Widget Primary 1", "Rotary Arc" }) {
        juce::Colour found;
        if (readSkinColour(section_values, key, found) && isAccent(found.withAlpha(1.0f))) {
          out = found.withAlpha(1.0f);
          return true;
        }
      }
      return false;
    };
    juce::Colour general = juce::Colour(0xff808080);
    for (const char* key : { "Rotary Arc", "Widget Primary 1" }) {
      if (readSkinColour(skin, key, colour) && isAccent(colour.withAlpha(1.0f))) {
        general = colour.withAlpha(1.0f);
        break;
      }
    }
    const std::pair<const char*, const char*> kSections[] = {
      { "Oscillator", "generator" }, { "Filter", "filter" },          { "Envelope", "envelope" },
      { "Lfo", "lfo" },              { "RandomLfo", "random" },       { "Macro", "macro" },
      { "All Effects", "effect" },   { "Chorus", "fx.chorus" },       { "Compressor", "fx.compressor" },
      { "Delay", "fx.delay" },       { "Distortion", "fx.distortion" }, { "Equalizer", "fx.eq" },
      { "Flanger", "fx.flanger" },   { "Phaser", "fx.phaser" },       { "Reverb", "fx.reverb" },
      { "Effects Filter", "fx.filter" },
    };
    for (const auto& [section, kind] : kSections) {
      juce::Colour found;
      if (accent(section, found))
        result.accents[kind] = found;
    }
    // The kinds every theme needs fall back to the skin's general accent.
    for (const char* kind : { "generator", "filter", "envelope", "lfo", "random", "macro", "effect" }) {
      if (result.accents.count(kind) == 0)
        result.accents[kind] = general;
    }
    result.accents["modulation"] = readSkinColour(skin, "Modulation Meter", colour) && isAccent(colour.withAlpha(1.0f))
        ? colour.withAlpha(1.0f)
        : general;
    theme = finish(result);
    return true;
  }

  std::vector<Theme> availableThemes(const juce::File& folder) {
    std::vector<Theme> themes = builtInThemes();
    juce::Array<juce::File> files = folder.findChildFiles(juce::File::findFiles, false, "*.modulith-theme");
    files.sort();
    for (const juce::File& file : files) {
      Theme theme;
      try {
        if (!themeFromJson(json::parse(file.loadFileAsString().toStdString()), theme))
          continue;
      }
      catch (const json::exception&) {
        continue;
      }
      bool taken = false;
      for (const Theme& other : themes)
        taken = taken || other.name == theme.name;
      if (!taken)
        themes.push_back(theme);
    }
    return themes;
  }

  void loadThemePreference(const juce::File& themes_folder) {
    static bool loaded = false;
    if (loaded)
      return;
    loaded = true;
    // Until one is chosen, the editor opens in Graphite.
    std::string name = "Graphite";
    try {
      json data = json::parse(preferenceFile().loadFileAsString().toStdString());
      name = data.value("theme", name);
    }
    catch (const json::exception&) {
    }
    for (const Theme& theme : availableThemes(themes_folder)) {
      if (theme.name == name && name != builtInThemes()[0].name)
        setActiveTheme(theme);
    }
  }

  namespace {
    // What the preference file holds, read once (layouts ask on every resize).
    std::map<std::string, bool>& interfacePreferences() {
      static std::map<std::string, bool> preferences = [] {
        std::map<std::string, bool> read;
        try {
          json data = json::parse(preferenceFile().loadFileAsString().toStdString());
          if (data.is_object())
            for (auto it = data.begin(); it != data.end(); ++it)
              if (it.value().is_boolean())
                read[it.key()] = it.value().get<bool>();
        }
        catch (const json::exception&) {
        }
        return read;
      }();
      return preferences;
    }
  } // namespace

  bool interfacePreference(const std::string& key, bool fallback) {
    auto& preferences = interfacePreferences();
    auto found = preferences.find(key);
    return found == preferences.end() ? fallback : found->second;
  }

  void setInterfacePreference(const std::string& key, bool value, bool save) {
    interfacePreferences()[key] = value;
    if (!save)
      return;
    juce::File file = preferenceFile();
    json data = json::object();
    try {
      json existing = json::parse(file.loadFileAsString().toStdString());
      if (existing.is_object())
        data = existing;
    }
    catch (const json::exception&) {
    }
    data[key] = value;
    file.getParentDirectory().createDirectory();
    file.replaceWithText(data.dump(2));
  }

  void saveThemePreference(const std::string& name) {
    juce::File file = preferenceFile();
    json data = json::object();
    try {
      json existing = json::parse(file.loadFileAsString().toStdString());
      if (existing.is_object())
        data = existing;
    }
    catch (const json::exception&) {
    }
    data["theme"] = name;
    file.getParentDirectory().createDirectory();
    file.replaceWithText(data.dump(2));
  }
} // namespace modulith::ui2
