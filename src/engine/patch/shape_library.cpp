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

#include "shape_library.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>

namespace modulith::patch {
  namespace {
    constexpr float kTwoPi = 6.28318530718f;
    float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
    float tri(float t) {
      float p = t - std::floor(t);
      return 1.0f - std::abs(2.0f * p - 1.0f);
    }

    // A line through (x, value) points, the value 1 at the top (as an LFO's highest).
    json lineFrom(const std::string& name, std::vector<std::pair<float, float>> points) {
      // Points that add nothing (the same as the one before) go; the ends are at 0 and 1.
      std::vector<std::pair<float, float>> kept;
      for (const auto& point : points) {
        if (!kept.empty() && std::abs(kept.back().first - point.first) < 1e-6f && std::abs(kept.back().second - point.second) < 1e-6f)
          continue;
        kept.push_back(point);
      }
      if (kept.size() > 100)
        kept.resize(100);
      json xy = json::array(), powers = json::array();
      for (const auto& [x, value] : kept) {
        xy.push_back(clamp01(x));
        xy.push_back(1.0f - clamp01(value));
        powers.push_back(0.0f);
      }
      return { { "num_points", static_cast<int>(kept.size()) }, { "points", xy }, { "powers", powers }, { "name", name }, { "smooth", false } };
    }
    // A curve, sampled evenly (`n` lines).
    json sampled(const std::string& name, const std::function<float(float)>& f, int n = 48) {
      std::vector<std::pair<float, float>> points;
      for (int i = 0; i <= n; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(n);
        points.push_back({ t, f(std::min(t, 0.99999f)) });
      }
      return lineFrom(name, points);
    }
    // Levels held a step each (each step's edge straight up or down); `soft` rounds the end of
    // a step falling to silence (as a share of a step).
    json steps(const std::string& name, const std::vector<float>& levels, float soft = 0.0f) {
      std::vector<std::pair<float, float>> points;
      int n = static_cast<int>(levels.size());
      for (int i = 0; i < n; ++i) {
        float x0 = static_cast<float>(i) / n, x1 = static_cast<float>(i + 1) / n;
        float v = levels[static_cast<size_t>(i)];
        float next = levels[static_cast<size_t>((i + 1) % n)];
        points.push_back({ x0, v });
        if (soft > 0.0f && v > 0.0f && next < v) {
          points.push_back({ x1 - soft / n, v });
          points.push_back({ x1, next });
        }
        else
          points.push_back({ x1, v });
      }
      return lineFrom(name, points);
    }
    std::vector<float> pattern(std::initializer_list<int> on, float level = 1.0f) {
      std::vector<float> out;
      for (int v : on)
        out.push_back(v ? level : 0.0f);
      return out;
    }
    std::vector<float> repeated(std::vector<float> part, int times) {
      std::vector<float> out;
      for (int i = 0; i < times; ++i)
        out.insert(out.end(), part.begin(), part.end());
      return out;
    }
    std::vector<float> randomLevels(int n, unsigned seed, float power = 1.0f) {
      std::mt19937 random(seed);
      std::uniform_real_distribution<float> unit(0.0f, 1.0f);
      std::vector<float> out;
      for (int i = 0; i < n; ++i)
        out.push_back(std::pow(unit(random), power));
      return out;
    }
    std::function<float(float)> smoothRandom(int n, unsigned seed) {
      std::vector<float> v = randomLevels(n + 1, seed);
      return [v, n](float t) {
        float x = t * n;
        int i = std::min(n - 1, static_cast<int>(x));
        float u = x - i;
        u = u * u * (3.0f - 2.0f * u);
        return v[static_cast<size_t>(i)] * (1.0f - u) + v[static_cast<size_t>(i + 1)] * u;
      };
    }

    std::vector<ShapeEntry> buildFactory() {
      std::vector<ShapeEntry> out;
      auto add = [&out](const std::string& folder, json line, const std::string& note = {}) {
        ShapeEntry entry;
        entry.name = line["name"].get<std::string>();
        entry.folder = folder;
        entry.id = "factory/" + folder + "/" + entry.name;
        entry.note = note;
        entry.author = "Modulith";
        entry.factory = true;
        entry.line = std::move(line);
        out.push_back(std::move(entry));
      };
      // ---- Classic
      std::string f = "Classic";
      add(f, sampled("Sine", [](float t) { return 0.5f + 0.5f * std::sin(kTwoPi * t); }), "#smooth");
      add(f, lineFrom("Triangle", { { 0, 0 }, { 0.5f, 1 }, { 1, 0 } }));
      add(f, lineFrom("Saw Up", { { 0, 0 }, { 1, 1 } }));
      add(f, lineFrom("Saw Down", { { 0, 1 }, { 1, 0 } }));
      add(f, steps("Square", { 1, 0 }));
      add(f, steps("Pulse Quarter", { 1, 0, 0, 0 }));
      add(f, steps("Pulse Narrow", { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
      add(f, sampled("Half Sine", [](float t) { return std::abs(std::sin(3.14159265f * t)); }), "#smooth");
      add(f, sampled("Rise Curve", [](float t) { return std::pow(t, 2.6f); }));
      add(f, sampled("Fall Curve", [](float t) { return std::pow(1.0f - t, 2.6f); }));
      add(f, lineFrom("Trapezoid", { { 0, 0 }, { 0.25f, 1 }, { 0.75f, 1 }, { 1, 0 } }));
      add(f, steps("Stairs Four", { 0, 0.33f, 0.66f, 1 }));
      add(f, sampled("Rounded Square", [](float t) { return clamp01(0.5f + 0.9f * std::sin(kTwoPi * t)); }));
      add(f, sampled("Shark Fin", [](float t) { return t < 0.5f ? std::sqrt(t * 2.0f) : std::pow(2.0f - t * 2.0f, 2.0f); }));
      // ---- Gates
      f = "Gates";
      add(f, steps("Half Gate", { 1, 0 }, 0.08f), "#gate");
      add(f, steps("Three Quarters", { 1, 1, 1, 0 }, 0.05f), "#gate");
      add(f, steps("Eighths", repeated({ 1, 0 }, 4), 0.15f), "#gate #rhythm");
      add(f, steps("Sixteenths", repeated({ 1, 0 }, 8), 0.2f), "#gate #rhythm");
      add(f, steps("Dotted", pattern({ 1, 1, 0, 1, 1, 0, 1, 0 }), 0.1f), "#gate #rhythm");
      add(f, steps("Swung", repeated(pattern({ 1, 1, 0, 1, 0, 0 }), 2), 0.1f), "#gate #swing");
      add(f, steps("Stutter", pattern({ 1, 0, 1, 0, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 1, 0 }), 0.1f), "#gate #rhythm");
      add(f, steps("Trance A", pattern({ 1, 0, 1, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1 }), 0.1f), "#gate #trance");
      add(f, steps("Trance B", pattern({ 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0 }), 0.1f), "#gate #trance");
      add(f, steps("Long Short", pattern({ 1, 1, 1, 0, 1, 0 }), 0.08f), "#gate");
      add(f, steps("Off Beat", repeated({ 0, 1 }, 4), 0.12f), "#gate #offbeat");
      add(f, steps("Fading Gate", { 1, 0, 0.8f, 0, 0.6f, 0, 0.4f, 0 }, 0.1f), "#gate");
      add(f, steps("Triplet Gate", repeated({ 1, 0, 1 }, 4), 0.1f), "#gate #triplet");
      add(f, steps("Half Time", { 1, 1, 1, 0, 0, 0, 1, 0 }, 0.08f), "#gate");
      add(f, steps("Build Up", { 1, 0, 0, 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 1, 1, 1 }, 0.1f), "#gate #riser");
      add(f, steps("Ping Pong Gate", { 1, 0, 0.5f, 0, 1, 0, 0.5f, 0 }, 0.1f), "#gate");
      // ---- Ducking
      f = "Ducking";
      add(f, sampled("Soft Duck", [](float t) { return std::pow(clamp01(t * 1.4f), 0.6f); }), "#sidechain");
      add(f, sampled("Hard Duck", [](float t) { return t > 0.05f ? std::pow(clamp01((t - 0.05f) * 3.0f), 0.5f) : 0.0f; }), "#sidechain");
      add(f, sampled("Pump", [](float t) { return std::pow(clamp01(t / 0.7f), 1.8f); }), "#sidechain #pump");
      add(f, sampled("Quick Pump", [](float t) { return std::pow(clamp01(t / 0.35f), 0.7f); }), "#sidechain #pump");
      add(f, sampled("Breathing", [](float t) { return 0.15f + 0.85f * (0.5f - 0.5f * std::cos(kTwoPi * t)); }), "#sidechain #smooth");
      add(f, sampled("Double Duck", [](float t) { float u = t * 2.0f - std::floor(t * 2.0f); return std::pow(clamp01(u / 0.6f), 0.9f); }), "#sidechain");
      add(f, sampled("Late Duck", [](float t) { return 1.0f - clamp01((t - 0.6f) * 6.0f) * (1.0f - clamp01((t - 0.75f) * 4.0f)); }), "#sidechain");
      add(f, sampled("Swell Back", [](float t) { return t * t * t; }), "#sidechain");
      add(f, sampled("Pump Eighths", [](float t) { float u = t * 2.0f - std::floor(t * 2.0f); return std::pow(clamp01(u / 0.7f), 1.6f); }), "#sidechain #pump");
      add(f, sampled("Duck Long", [](float t) { return std::pow(clamp01((t - 0.1f) / 0.9f), 2.4f); }), "#sidechain");
      add(f, sampled("Light Duck", [](float t) { return 0.55f + 0.45f * std::pow(clamp01(t / 0.6f), 1.2f); }), "#sidechain");
      add(f, sampled("Pump Sixteenths", [](float t) { float u = t * 4.0f - std::floor(t * 4.0f); return std::pow(clamp01(u / 0.8f), 1.3f); }), "#sidechain #pump");
      // ---- One-Shots (for the LFO's envelope modes)
      f = "One-Shots";
      add(f, lineFrom("Rise", { { 0, 0 }, { 1, 1 } }), "#envelope");
      add(f, lineFrom("Fall", { { 0, 1 }, { 1, 0 } }), "#envelope");
      add(f, sampled("Swell Up", [](float t) { return t * t * t; }), "#envelope");
      add(f, sampled("Pluck", [](float t) { return std::exp(-6.0f * t); }), "#envelope");
      add(f, sampled("Drop", [](float t) { return 1.0f - std::pow(t, 0.35f); }), "#envelope");
      add(f, sampled("Bounce Down", [](float t) { return std::abs(std::cos(3.0f * 3.14159265f * t)) * (1.0f - t); }, 72), "#envelope");
      add(f, sampled("Fade In", [](float t) { return std::sin(3.14159265f * t / 2.0f); }), "#envelope");
      add(f, sampled("Spike", [](float t) { return std::exp(-40.0f * (t - 0.2f) * (t - 0.2f)); }), "#envelope");
      add(f, sampled("Rise Fast", [](float t) { return std::pow(t, 0.4f); }), "#envelope");
      add(f, sampled("Fall Slow", [](float t) { return 1.0f - t * t; }), "#envelope");
      add(f, sampled("Hump", [](float t) { return std::sin(3.14159265f * t); }), "#envelope #smooth");
      add(f, sampled("Tremolo Fade", [](float t) { return (0.5f + 0.5f * std::cos(kTwoPi * 6.0f * t)) * (1.0f - t); }, 96), "#envelope");
      // ---- Steps
      f = "Steps";
      add(f, steps("Climb Four", { 0, 0.33f, 0.66f, 1 }), "#steps");
      add(f, steps("Climb Eight", { 0, 1 / 7.f, 2 / 7.f, 3 / 7.f, 4 / 7.f, 5 / 7.f, 6 / 7.f, 1 }), "#steps");
      add(f, steps("Descend Eight", { 1, 6 / 7.f, 5 / 7.f, 4 / 7.f, 3 / 7.f, 2 / 7.f, 1 / 7.f, 0 }), "#steps");
      add(f, steps("Up and Down", { 0, 0.25f, 0.5f, 0.75f, 1, 0.75f, 0.5f, 0.25f }), "#steps");
      add(f, steps("Thirds", { 0, 0.3f, 0.55f, 0.3f, 0, 0.3f, 0.55f, 0.8f }), "#steps #arp");
      add(f, steps("Fifths", { 0, 0.58f, 0, 0.58f, 1, 0.58f, 1, 0.58f }), "#steps #arp");
      add(f, steps("Octaves", repeated({ 0, 1 }, 4)), "#steps #arp");
      add(f, steps("Random Steps", randomLevels(8, 3)), "#steps #random");
      add(f, steps("Arp Bounce", { 0, 0.4f, 0.7f, 1, 0.7f, 0.4f }), "#steps #arp");
      add(f, steps("Swing Stairs", { 0, 0, 0.5f, 0.5f, 0.5f, 1 }), "#steps #swing");
      add(f, steps("Pentatonic Run", { 0, 0.17f, 0.33f, 0.58f, 0.75f, 1, 0.75f, 0.58f }), "#steps #arp");
      add(f, steps("Minor Arp", { 0, 0.25f, 0.58f, 1, 0.58f, 0.25f, 0, 0.58f }), "#steps #arp");
      // ---- Wobbles
      f = "Wobbles";
      add(f, sampled("Wobble Two", [](float t) { return 0.5f + 0.5f * std::cos(2.0f * kTwoPi * t); }), "#wobble #smooth");
      add(f, sampled("Wobble Three", [](float t) { return 0.5f + 0.5f * std::cos(3.0f * kTwoPi * t); }, 72), "#wobble #smooth");
      add(f, sampled("Wobble Four", [](float t) { return tri(t * 4.0f); }, 64), "#wobble");
      add(f, sampled("Yoyo", [](float t) { return std::abs(std::sin(kTwoPi * t * 1.5f)); }, 72), "#wobble");
      add(f, sampled("Ripple", [](float t) { return 0.5f + 0.35f * std::sin(kTwoPi * t) + 0.15f * std::sin(7.0f * kTwoPi * t); }, 96), "#wobble");
      add(f, sampled("Damped", [](float t) { return 0.5f + 0.5f * std::exp(-4.0f * t) * std::cos(5.0f * kTwoPi * t); }, 96), "#wobble");
      add(f, sampled("Speed Up", [](float t) { return 0.5f + 0.5f * std::cos(6.0f * kTwoPi * t * t); }, 96), "#wobble #riser");
      add(f, sampled("Slow Down", [](float t) { return 0.5f + 0.5f * std::cos(6.0f * kTwoPi * std::sqrt(t)); }, 96), "#wobble");
      add(f, sampled("Triplet Wobble", [](float t) { return 0.5f + 0.5f * std::cos(1.5f * kTwoPi * t); }), "#wobble #triplet");
      add(f, sampled("Wobble Eight", [](float t) { return 0.5f + 0.5f * std::cos(8.0f * kTwoPi * t); }, 96), "#wobble");
      add(f, sampled("Lurch", [](float t) { return std::pow(0.5f + 0.5f * std::cos(2.0f * kTwoPi * t), 3.0f); }, 72), "#wobble");
      add(f, sampled("Bounce", [](float t) { return std::abs(std::sin(2.0f * kTwoPi * t)) * (0.6f + 0.4f * tri(t)); }, 72), "#wobble");
      // ---- Complex
      f = "Complex";
      add(f, sampled("Comb", [](float t) { float u = t * 6.0f - std::floor(t * 6.0f); return u * (0.4f + 0.6f * tri(t)); }, 96));
      add(f, sampled("Spiral", [](float t) { return 0.5f + 0.5f * t * std::sin(7.0f * kTwoPi * t); }, 96));
      add(f, steps("Glitch", randomLevels(12, 9, 0.7f)), "#glitch");
      add(f, steps("Morse", pattern({ 1, 0, 1, 1, 1, 0, 1, 0, 0, 1, 1, 1, 0, 1, 0, 0 }), 0.05f), "#gate");
      add(f, sampled("Tide", [](float t) { return 0.5f + 0.3f * std::sin(kTwoPi * t) + 0.2f * std::sin(5.0f * kTwoPi * t + 1.0f); }, 72));
      add(f, sampled("Heartbeat", [](float t) { return clamp01(std::exp(-300.0f * (t - 0.2f) * (t - 0.2f)) + 0.6f * std::exp(-300.0f * (t - 0.32f) * (t - 0.32f))); }, 96));
      add(f, sampled("Saw Stack", [](float t) { float u = t * 3.0f - std::floor(t * 3.0f); return u * 0.6f + t * 0.4f; }, 96));
      add(f, sampled("Sine Stack", [](float t) { return 0.5f + 0.25f * std::sin(kTwoPi * t) + 0.25f * std::sin(3.0f * kTwoPi * t); }, 72));
      add(f, steps("Skyline", randomLevels(10, 21)));
      add(f, sampled("Waves", [](float t) { return 0.5f + 0.5f * std::sin(3.0f * kTwoPi * t + 2.0f * std::sin(kTwoPi * t)); }, 96));
      add(f, sampled("Pinball", [](float t) { return std::abs(std::sin(kTwoPi * std::pow(t * 2.0f, 1.5f))); }, 96));
      add(f, sampled("Zigzag", [](float t) { return tri(t * 3.0f) * 0.7f + t * 0.3f; }, 72));
      add(f, sampled("Clockwork", [](float t) { return 0.5f + 0.5f * std::sin(kTwoPi * t) * (std::fmod(t * 8.0f, 1.0f) < 0.5f ? 1.0f : 0.6f); }, 96));
      add(f, steps("Ladder", { 0, 1, 0.15f, 0.85f, 0.3f, 0.7f, 0.45f, 0.55f }));
      // ---- Random
      f = "Random";
      add(f, sampled("Drift", smoothRandom(4, 2)), "#random #smooth");
      add(f, steps("Sample and Hold", randomLevels(16, 5)), "#random");
      add(f, sampled("Jitter", smoothRandom(24, 8), 96), "#random");
      add(f, sampled("Wander", smoothRandom(8, 11), 72), "#random #smooth");
      add(f, steps("Sparks", randomLevels(32, 4, 6.0f)), "#random");
      add(f, steps("Noise Steps", randomLevels(32, 13)), "#random");
      add(f, sampled("Drift Slow", smoothRandom(2, 17)), "#random #smooth");
      add(f, steps("Glints", randomLevels(24, 31, 4.0f)), "#random");
      return out;
    }

    std::string lower(std::string s) {
      std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return s;
    }
  } // namespace

  const std::vector<ShapeEntry>& factoryShapes() {
    static const std::vector<ShapeEntry> shapes = buildFactory();
    return shapes;
  }

  const std::vector<std::string>& factoryShapeFolders() {
    static const std::vector<std::string> folders = [] {
      std::vector<std::string> out;
      for (const ShapeEntry& entry : factoryShapes())
        if (std::find(out.begin(), out.end(), entry.folder) == out.end())
          out.push_back(entry.folder);
      return out;
    }();
    return folders;
  }

  ShapeLibrary::ShapeLibrary(File root) : root_(std::move(root)) { load(); }

  void ShapeLibrary::load() {
    File settings = root_.getChildFile(".browser.json");
    if (!settings.existsAsFile())
      return;
    try {
      json data = json::parse(settings.loadFileAsString().toStdString());
      if (data.count("favorites") && data["favorites"].is_array())
        for (const json& id : data["favorites"])
          if (id.is_string())
            favorites_.push_back(id.get<std::string>());
      if (data.count("locations") && data["locations"].is_array())
        for (const json& path : data["locations"])
          if (path.is_string() && File::isAbsolutePath(path.get<std::string>()))
            locations_.push_back(File(path.get<std::string>()));
      if (data.count("compact") && data["compact"].is_boolean())
        compact_ = data["compact"].get<bool>();
    }
    catch (const std::exception&) {
      // A damaged file is not worth failing over: start again.
    }
  }

  void ShapeLibrary::store() const {
    json locations = json::array();
    for (const File& folder : locations_)
      locations.push_back(folder.getFullPathName().toStdString());
    json data = { { "favorites", favorites_ }, { "locations", locations }, { "compact", compact_ } };
    if (root_.createDirectory())
      root_.getChildFile(".browser.json").replaceWithText(data.dump(2));
  }

  std::optional<ShapeEntry> ShapeLibrary::read(const File& file, const File& base) {
    try {
      json data = json::parse(file.loadFileAsString().toStdString());
      if (!data.is_object() || data.count("line") == 0 || !data["line"].is_object())
        return std::nullopt;
      const json& line = data["line"];
      if (!line.count("num_points") || !line.count("points") || !line.count("powers"))
        return std::nullopt;
      ShapeEntry entry;
      entry.id = file.getFullPathName().toStdString();
      entry.name = data.value("name", file.getFileNameWithoutExtension().toStdString());
      entry.note = data.value("note", std::string());
      entry.author = data.value("author", std::string());
      entry.folder = file.getParentDirectory() == base ? std::string() : file.getParentDirectory().getRelativePathFrom(base).toStdString();
      entry.line = line;
      entry.line["name"] = entry.name;
      return entry;
    }
    catch (const std::exception&) {
      return std::nullopt;
    }
  }

  std::vector<ShapeEntry> ShapeLibrary::shapesIn(const File& folder) const {
    std::vector<ShapeEntry> out;
    if (!folder.isDirectory())
      return out;
    Array<File> files = folder.findChildFiles(File::findFiles, true, String("*") + kExtension);
    files.sort();
    for (const File& file : files)
      if (auto entry = read(file, folder))
        out.push_back(*entry);
    return out;
  }

  std::vector<ShapeEntry> ShapeLibrary::userShapes() const { return shapesIn(root_); }

  void ShapeLibrary::addLocation(const File& folder) {
    if (!folder.isDirectory() || folder == root_ || std::find(locations_.begin(), locations_.end(), folder) != locations_.end())
      return;
    locations_.push_back(folder);
    store();
  }

  void ShapeLibrary::removeLocation(const File& folder) {
    auto found = std::find(locations_.begin(), locations_.end(), folder);
    if (found == locations_.end())
      return;
    locations_.erase(found);
    store();
  }

  std::vector<ShapeEntry> ShapeLibrary::all() const {
    std::vector<ShapeEntry> out = factoryShapes();
    for (const ShapeEntry& entry : userShapes())
      out.push_back(entry);
    for (const File& folder : locations_)
      for (const ShapeEntry& entry : shapesIn(folder))
        out.push_back(entry);
    return out;
  }

  std::optional<ShapeEntry> ShapeLibrary::find(const std::string& id) const {
    if (id.rfind("factory/", 0) == 0) {
      for (const ShapeEntry& entry : factoryShapes())
        if (entry.id == id)
          return entry;
      return std::nullopt;
    }
    File file(id);
    if (!File::isAbsolutePath(id) || !file.existsAsFile())
      return std::nullopt;
    File base = root_;
    for (const File& folder : locations_)
      if (file.isAChildOf(folder))
        base = folder;
    return read(file, base);
  }

  std::vector<ShapeEntry> ShapeLibrary::siblings(const std::string& id) const {
    std::vector<ShapeEntry> out;
    if (id.rfind("factory/", 0) == 0) {
      auto found = find(id);
      if (!found)
        return out;
      for (const ShapeEntry& entry : factoryShapes())
        if (entry.folder == found->folder)
          out.push_back(entry);
      return out;
    }
    File file(id);
    if (!File::isAbsolutePath(id))
      return out;
    File base = root_;
    for (const File& folder : locations_)
      if (file.isAChildOf(folder))
        base = folder;
    for (const ShapeEntry& entry : shapesIn(base))
      if (File(entry.id).getParentDirectory() == file.getParentDirectory())
        out.push_back(entry);
    return out;
  }

  bool ShapeLibrary::isFavorite(const std::string& id) const {
    return std::find(favorites_.begin(), favorites_.end(), id) != favorites_.end();
  }

  void ShapeLibrary::setFavorite(const std::string& id, bool favorite) {
    if (favorite == isFavorite(id) || id.empty())
      return;
    if (favorite)
      favorites_.push_back(id);
    else
      favorites_.erase(std::find(favorites_.begin(), favorites_.end(), id));
    store();
  }

  std::vector<ShapeEntry> ShapeLibrary::favorites() const {
    std::vector<ShapeEntry> out;
    for (const std::string& id : favorites_)
      if (auto entry = find(id))
        out.push_back(*entry);
    return out;
  }

  std::vector<ShapeEntry> ShapeLibrary::search(const std::string& query) const {
    std::vector<std::string> words;
    std::string word;
    for (char c : query + " ") {
      if (c == ' ') {
        if (!word.empty())
          words.push_back(lower(word));
        word.clear();
      }
      else
        word += c;
    }
    std::vector<ShapeEntry> out;
    if (words.empty())
      return out;
    for (const ShapeEntry& entry : all()) {
      std::string text = lower(entry.name + " " + entry.note + " " + entry.folder);
      std::string author = lower(entry.author);
      bool every = true;
      for (const std::string& w : words) {
        if (w.rfind("by:", 0) == 0)
          every = every && author.find(w.substr(3)) != std::string::npos;
        else if (w[0] == '#')
          every = every && lower(entry.note).find(w) != std::string::npos;
        else
          every = every && text.find(w) != std::string::npos;
      }
      if (every)
        out.push_back(entry);
    }
    return out;
  }

  File ShapeLibrary::save(const std::string& name, const std::string& note, const json& line, const std::string& subfolder) {
    String safe = File::createLegalFileName(String(name)).trim();
    if (safe.isEmpty())
      return {};
    File folder = subfolder.empty() ? root_ : root_.getChildFile(File::createLegalFileName(String(subfolder)));
    if (!folder.createDirectory())
      return {};
    File file = folder.getChildFile(safe + kExtension);
    json shape = line;
    shape["name"] = name;
    json data = { { "modulith_shape", 1 }, { "name", name }, { "note", note }, { "author", "" }, { "line", shape } };
    if (!file.replaceWithText(data.dump(2)))
      return {};
    return file;
  }

  bool ShapeLibrary::rename(const std::string& id, const std::string& name) {
    auto entry = find(id);
    File file(id);
    if (!entry || entry->factory || !file.existsAsFile())
      return false;
    String safe = File::createLegalFileName(String(name)).trim();
    if (safe.isEmpty())
      return false;
    File target = file.getSiblingFile(safe + kExtension);
    if (target != file && target.exists())
      return false;
    json data = json::parse(file.loadFileAsString().toStdString());
    data["name"] = name;
    data["line"]["name"] = name;
    if (!file.replaceWithText(data.dump(2)) || (target != file && !file.moveFileTo(target)))
      return false;
    bool favorite = isFavorite(id);
    if (favorite) {
      setFavorite(id, false);
      setFavorite(target.getFullPathName().toStdString(), true);
    }
    return true;
  }

  bool ShapeLibrary::remove(const std::string& id) {
    auto entry = find(id);
    if (!entry || entry->factory)
      return false;
    setFavorite(id, false);
    return File(id).moveToTrash() || File(id).deleteFile();
  }

  void ShapeLibrary::setCompact(bool compact) {
    if (compact == compact_)
      return;
    compact_ = compact;
    store();
  }
} // namespace modulith::patch
