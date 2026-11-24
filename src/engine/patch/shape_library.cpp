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

#include "line_generator.h"
#include "synth_constants.h"
#include "vital_import.h"
#include "wave_frame.h"
#include "wave_line_source.h"
#include "wave_source.h"
#include "wavetable.h"
#include "wavetable_creator.h"
#include "wavetable_group.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>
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

  // ---------------------------------------------------------------- factory wavetables
  namespace {
    using Wave = std::function<float(float phase, float morph)>; // -1 to 1
    using Partials = std::function<float(int harmonic, float morph)>; // a sine's amplitude

    // A frame from a formula: its DC taken out and its peak brought to 0.99.
    void fill(modulith::WaveFrame* frame, const std::function<float(float)>& f) {
      constexpr int n = modulith::WaveFrame::kWaveformSize;
      double mean = 0.0;
      for (int i = 0; i < n; ++i) {
        frame->time_domain[i] = f(static_cast<float>(i) / n);
        mean += frame->time_domain[i];
      }
      mean /= n;
      float peak = 1e-6f;
      for (int i = 0; i < n; ++i) {
        frame->time_domain[i] -= static_cast<float>(mean);
        peak = std::max(peak, std::abs(frame->time_domain[i]));
      }
      for (int i = 0; i < n; ++i)
        frame->time_domain[i] *= 0.99f / peak;
      frame->toFrequencyDomain();
    }

    json finish(WavetableCreator& creator, const std::string& name) {
      creator.setName(name);
      creator.setAuthor("Modulith");
      return creator.stateToJson();
    }

    // `keys` frames of a formula spread across the table, morphing in time or in frequency.
    json waveTable(const std::string& name, int keys, const Wave& wave, WaveSource::InterpolationMode mode) {
      modulith::Wavetable table(modulith::kNumOscillatorWaveFrames);
      WavetableCreator creator(&table);
      creator.clear();
      auto* group = new WavetableGroup();
      auto* source = new WaveSource();
      source->setInterpolationMode(mode);
      for (int k = 0; k < keys; ++k) {
        float morph = keys > 1 ? static_cast<float>(k) / static_cast<float>(keys - 1) : 0.0f;
        int position = juce::roundToInt(morph * (modulith::kNumOscillatorWaveFrames - 1));
        auto* key = dynamic_cast<WaveSourceKeyframe*>(source->insertNewKeyframe(position));
        if (key)
          fill(key->wave_frame(), [&](float phase) { return wave(phase, morph); });
      }
      group->addComponent(source);
      creator.addGroup(group);
      return finish(creator, name);
    }

    // A sum of harmonics (sines in phase), morphing in frequency.
    json partialTable(const std::string& name, int keys, int harmonics, const Partials& amplitude) {
      return waveTable(name, keys, [harmonics, amplitude](float phase, float morph) {
        float sum = 0.0f;
        for (int h = 1; h <= harmonics; ++h) {
          float a = amplitude(h, morph);
          if (a != 0.0f)
            sum += a * std::sin(kTwoPi * static_cast<float>(h) * phase);
        }
        return sum;
      }, WaveSource::kFrequency);
    }

    // A line (x, value 0 at the bottom to 1 at the top) at each key, its points moving between
    // them: every key has the same number of points.
    json lineTable(const std::string& name, const std::vector<std::vector<std::pair<float, float>>>& keys) {
      modulith::Wavetable table(modulith::kNumOscillatorWaveFrames);
      WavetableCreator creator(&table);
      creator.clear();
      auto* group = new WavetableGroup();
      auto* source = new WaveLineSource();
      int points = static_cast<int>(keys.front().size());
      source->setNumPoints(points);
      for (size_t k = 0; k < keys.size(); ++k) {
        float morph = keys.size() > 1 ? static_cast<float>(k) / static_cast<float>(keys.size() - 1) : 0.0f;
        int position = juce::roundToInt(morph * (modulith::kNumOscillatorWaveFrames - 1));
        source->insertNewKeyframe(position);
        json xy = json::array(), powers = json::array();
        for (const auto& [x, value] : keys[k]) {
          xy.push_back(clamp01(x));
          xy.push_back(1.0f - clamp01(value));
          powers.push_back(0.0f);
        }
        json line = { { "num_points", points }, { "points", xy }, { "powers", powers }, { "name", name }, { "smooth", false } };
        source->getKeyframe(static_cast<int>(k))->getLineGenerator()->jsonToState(line);
      }
      group->addComponent(source);
      creator.addGroup(group);
      return finish(creator, name);
    }

    // The basic shapes as the oscillator's menu has always made them (same names, same tables).
    json basicTable(int shape) {
      static const char* const names[] = { "Sine", "Triangle", "Saw Up", "Saw Down", "Square" };
      LineGenerator line;
      switch (shape) {
        case 0: line.initSin(); break;
        case 1: line.initTriangle(); break;
        case 2: line.initSawUp(); break;
        case 3: line.initSawDown(); break;
        default: line.initSquare(); break;
      }
      line.render();
      modulith::Wavetable table(modulith::kNumOscillatorWaveFrames);
      WavetableCreator creator(&table);
      creator.initFromLineGenerator(&line);
      json state = creator.stateToJson();
      state["name"] = names[shape];
      return state;
    }

    float saw(float p) { return 1.0f - 2.0f * (p - std::floor(p)); }
    float lerp(float a, float b, float t) { return a + (b - a) * t; }
    // A vowel's three formants (Hz, relative level, width).
    struct Formant {
        float f, a, b;
    };
    const Formant kVowels[5][3] = {
      { { 800, 1.0f, 90 }, { 1150, 0.5f, 100 }, { 2900, 0.25f, 130 } }, // A
      { { 400, 1.0f, 70 }, { 1700, 0.45f, 100 }, { 2600, 0.3f, 120 } }, // E
      { { 300, 1.0f, 60 }, { 2200, 0.35f, 100 }, { 3000, 0.3f, 120 } }, // I
      { { 450, 1.0f, 80 }, { 800, 0.6f, 90 }, { 2830, 0.15f, 120 } }, // O
      { { 325, 1.0f, 60 }, { 700, 0.4f, 80 }, { 2530, 0.1f, 120 } }, // U
    };
    float vowel(int which, float hz) {
      float level = 0.0f;
      for (const Formant& formant : kVowels[which]) {
        float d = (hz - formant.f) / formant.b;
        level += formant.a * std::exp(-d * d);
      }
      return level;
    }
    // A table of vowels: each key one vowel of `order`, on a fundamental of `f0` Hz.
    json vowelTable(const std::string& name, std::vector<int> order, float f0, float tilt) {
      int keys = static_cast<int>(order.size());
      return partialTable(name, keys, 96, [order, f0, tilt, keys](int h, float morph) {
        int key = juce::jlimit(0, keys - 1, juce::roundToInt(morph * (keys - 1)));
        return vowel(order[static_cast<size_t>(key)], f0 * h) * std::pow(static_cast<float>(h), -tilt) + (h == 1 ? 0.15f : 0.0f);
      });
    }

    struct FactoryTable {
        ShapeEntry entry;
        std::function<json()> build;
    };

    const std::vector<FactoryTable>& wavetableTables() {
      static const std::vector<FactoryTable> tables = [] {
        std::vector<FactoryTable> out;
        auto add = [&out](const std::string& folder, const std::string& name, const std::string& note, std::function<json()> build) {
          FactoryTable table;
          table.entry.id = "factory/" + folder + "/" + name;
          table.entry.folder = folder;
          table.entry.name = name;
          table.entry.note = note;
          table.entry.author = "Modulith";
          table.entry.factory = true;
          table.build = std::move(build);
          out.push_back(std::move(table));
        };
        // ---- Basic: the oscillator's own saw, then the basic shapes.
        std::string f = "Basic";
        add(f, "Init", "#saw", [] { return json(); });
        const char* const basics[] = { "Sine", "Triangle", "Saw Up", "Saw Down", "Square" };
        for (int shape = 0; shape < 5; ++shape)
          add(f, basics[shape], "", [shape] { return basicTable(shape); });

        // ---- Analog: classic shapes that move.
        f = "Analog";
        add(f, "PWM", "#pulse #morph", [] {
          auto pulse = [](float w) { return std::vector<std::pair<float, float>>{ { 0, 1 }, { w, 1 }, { w, 0 }, { 1, 0 } }; };
          return lineTable("PWM", { pulse(0.5f), pulse(0.04f) });
        });
        add(f, "Saw to Square", "#morph", [] {
          return lineTable("Saw to Square", { { { 0, 1 }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 1, 0 } }, { { 0, 1 }, { 0.5f, 1 }, { 0.5f, 0 }, { 1, 0 } } });
        });
        add(f, "Triangle to Ramp", "#morph", [] {
          return lineTable("Triangle to Ramp", { { { 0, 0.5f }, { 0.25f, 1 }, { 0.75f, 0 }, { 1, 0.5f } }, { { 0, 0.5f }, { 0.49f, 1 }, { 0.51f, 0 }, { 1, 0.5f } } });
        });
        add(f, "Square to Triangle", "#morph", [] {
          auto trapezoid = [](float a) {
            return std::vector<std::pair<float, float>>{ { 0, 0.5f }, { a, 1 }, { 0.5f - a, 1 }, { 0.5f + a, 0 }, { 1 - a, 0 }, { 1, 0.5f } };
          };
          return lineTable("Square to Triangle", { trapezoid(0.002f), trapezoid(0.25f) });
        });
        add(f, "Sync Saw", "#sync", [] {
          return waveTable("Sync Saw", 16, [](float p, float m) { return saw(p * (1.0f + 7.0f * m)); }, WaveSource::kTime);
        });
        add(f, "Sync Square", "#sync", [] {
          return waveTable("Sync Square", 16, [](float p, float m) { return std::sin(kTwoPi * p * (1.0f + 7.0f * m)) >= 0.0f ? 1.0f : -1.0f; },
                           WaveSource::kTime);
        });
        add(f, "Soft Saw", "#filtered #warm", [] {
          return partialTable("Soft Saw", 8, 128, [](int h, float m) {
            float cutoff = 2.0f * std::pow(32.0f, m);
            float r = static_cast<float>(h) / cutoff;
            return (1.0f / h) / (1.0f + r * r * r * r);
          });
        });
        add(f, "Sine to Saw", "#morph", [] {
          return partialTable("Sine to Saw", 8, 96, [](int h, float m) { return h == 1 ? 1.0f : (1.0f / h) * std::pow(m, 1.0f + 0.12f * (h - 2)); });
        });

        // ---- Harmonic: spectra built up a partial at a time.
        f = "Harmonic";
        add(f, "Odd Harmonics", "#additive #hollow", [] {
          return partialTable("Odd Harmonics", 8, 63, [](int h, float m) {
            if (h % 2 == 0)
              return 0.0f;
            float count = 1.0f + m * 31.0f;
            return (1.0f / h) * clamp01(count - static_cast<float>(h / 2));
          });
        });
        add(f, "All Harmonics", "#additive #bright", [] {
          return partialTable("All Harmonics", 8, 64, [](int h, float m) { return (1.0f / h) * clamp01(1.0f + m * 63.0f - static_cast<float>(h - 1)); });
        });
        add(f, "Even Harmonics", "#additive", [] {
          return partialTable("Even Harmonics", 8, 64, [](int h, float m) { return h == 1 ? 1.0f : h % 2 == 0 ? m * 1.4f / h : 0.0f; });
        });
        add(f, "Organ", "#drawbars #keys", [] {
          // Four registrations, each a level for the drawbar harmonics 1, 2, 3, 4, 6, 8.
          static const float sets[4][6] = { { 1, 0.6f, 0, 0, 0, 0 }, { 1, 0.8f, 0.6f, 0.4f, 0, 0 }, { 1, 0.4f, 0.8f, 0.6f, 0.5f, 0 }, { 1, 1, 1, 0.8f, 0.7f, 0.6f } };
          static const int bars[6] = { 1, 2, 3, 4, 6, 8 };
          return partialTable("Organ", 4, 8, [](int h, float m) {
            int set = juce::jlimit(0, 3, juce::roundToInt(m * 3.0f));
            for (int b = 0; b < 6; ++b)
              if (bars[b] == h)
                return sets[set][b];
            return 0.0f;
          });
        });
        add(f, "Hollow", "#soft", [] {
          return partialTable("Hollow", 6, 9, [](int h, float m) {
            return h == 1 ? 1.0f : h == 3 ? 0.8f * m : h == 5 ? 0.5f * m * m : h == 7 ? 0.3f * m * m * m : 0.0f;
          });
        });
        add(f, "Formant Sweep", "#formant #sweep", [] {
          return partialTable("Formant Sweep", 12, 96, [](int h, float m) {
            float centre = 2.0f + m * 46.0f;
            float d = (static_cast<float>(h) - centre) / (1.5f + centre * 0.12f);
            return 0.2f / std::sqrt(static_cast<float>(h)) + std::exp(-d * d) + (h == 1 ? 0.5f : 0.0f);
          });
        });
        add(f, "Comb", "#phaser #notch", [] {
          return partialTable("Comb", 8, 96, [](int h, float m) {
            float spacing = 3.0f + m * 9.0f;
            return (1.0f / h) * (0.5f + 0.5f * std::cos(kTwoPi * static_cast<float>(h) / spacing));
          });
        });
        add(f, "Dark to Bright", "#sweep", [] {
          return partialTable("Dark to Bright", 8, 128, [](int h, float m) { return std::pow(static_cast<float>(h), -(3.0f - 2.4f * m)); });
        });

        // ---- Digital: folding, distorting and crushing.
        f = "Digital";
        add(f, "Fold", "#wavefold", [] {
          return waveTable("Fold", 12, [](float p, float m) {
            float x = (1.0f + 5.0f * m) * std::sin(kTwoPi * p);
            return std::asin(std::sin(x * 1.5707963f)) / 1.5707963f;
          }, WaveSource::kTime);
        });
        add(f, "Phase Distort", "#pd #casio", [] {
          return waveTable("Phase Distort", 8, [](float p, float m) {
            float knee = 0.5f - 0.47f * m;
            float bent = p < knee ? 0.5f * p / knee : 0.5f + 0.5f * (p - knee) / (1.0f - knee);
            return -std::cos(kTwoPi * bent);
          }, WaveSource::kFrequency);
        });
        add(f, "FM 1:1", "#fm", [] {
          return waveTable("FM 1:1", 8, [](float p, float m) { return std::sin(kTwoPi * p + 5.0f * m * std::sin(kTwoPi * p)); }, WaveSource::kFrequency);
        });
        add(f, "FM 2:1", "#fm #bell", [] {
          return waveTable("FM 2:1", 8, [](float p, float m) { return std::sin(kTwoPi * p + 4.0f * m * std::sin(kTwoPi * 2.0f * p)); }, WaveSource::kFrequency);
        });
        add(f, "FM 3:2", "#fm #metallic", [] {
          return waveTable("FM 3:2", 8, [](float p, float m) { return std::sin(kTwoPi * 2.0f * p + 4.0f * m * std::sin(kTwoPi * 3.0f * p)); },
                           WaveSource::kFrequency);
        });
        add(f, "Bitcrush", "#lofi", [] {
          return waveTable("Bitcrush", 12, [](float p, float m) {
            float levels = std::round(32.0f * std::pow(3.0f / 32.0f, m));
            return std::round(std::sin(kTwoPi * p) * levels) / levels;
          }, WaveSource::kTime);
        });
        add(f, "Downsample", "#lofi", [] {
          return waveTable("Downsample", 12, [](float p, float m) {
            float steps = std::round(64.0f * std::pow(4.0f / 64.0f, m));
            return std::sin(kTwoPi * (std::floor(p * steps) + 0.5f) / steps);
          }, WaveSource::kTime);
        });
        add(f, "Wrap", "#digital", [] {
          return waveTable("Wrap", 12, [](float p, float m) {
            float x = (2.0f * p - 1.0f) * (1.0f + 3.0f * m);
            float u = (x + 1.0f) * 0.5f;
            return (u - std::floor(u)) * 2.0f - 1.0f;
          }, WaveSource::kTime);
        });

        // ---- Vocal: vowels from formants over a harmonic series.
        f = "Vocal";
        add(f, "Vowels", "#formant #voice", [] { return vowelTable("Vowels", { 0, 1, 2, 3, 4 }, 110.0f, 0.6f); });
        add(f, "Vowels High", "#formant #voice", [] { return vowelTable("Vowels High", { 0, 1, 2, 3, 4 }, 220.0f, 0.3f); });
        add(f, "Wah", "#formant", [] { return vowelTable("Wah", { 4, 3, 0, 3, 4 }, 130.0f, 0.5f); });
        return out;
      }();
      return tables;
    }

    // ---- the Table Shaper's curves
    // A frame per key of a curve y = f(x, morph), x from -1 to 1 across the frame.
    json curveTable(const std::string& name, int keys, const std::function<float(float, float)>& curve) {
      return waveTable(name, keys, [curve](float phase, float morph) { return curve(2.0f * phase - 1.0f, morph); }, WaveSource::kTime);
    }
    float sgn(float x) { return x < 0.0f ? -1.0f : 1.0f; }
    float clampf(float x, float lo, float hi) { return std::max(lo, std::min(hi, x)); }
    float foldOf(float x, float t) {
      float v = (1.0f + 3.2f * t) * x * 1.5707963f;
      return std::asin(std::sin(v)) / 1.5707963f;
    }
    float cheb(int n, float x) { return std::cos(static_cast<float>(n) * std::acos(clampf(x, -1.0f, 1.0f))); }

    const std::vector<FactoryTable>& curveTables() {
      static const std::vector<FactoryTable> tables = [] {
        std::vector<FactoryTable> out;
        auto add = [&out](const std::string& folder, const std::string& name, const std::string& note, std::function<float(float, float)> f,
                          int keys = 8) {
          FactoryTable table;
          table.entry.id = "factory/" + folder + "/" + name;
          table.entry.folder = folder;
          table.entry.name = name;
          table.entry.note = note;
          table.entry.author = "Modulith";
          table.entry.factory = true;
          table.build = [name, f, keys] { return curveTable(name, keys, f); };
          out.push_back(std::move(table));
        };
        std::string d = "Saturate";
        add(d, "Soft Clip", "#warm #tanh", [](float x, float t) { float g = 1.0f + 5.0f * t; return std::tanh(g * x) / std::tanh(g); });
        add(d, "Hard Clip", "#clip", [](float x, float t) { return clampf(x * (1.0f + 7.0f * t), -1.0f, 1.0f); });
        add(d, "Tube", "#warm #asym", [](float x, float t) {
          float g = 1.0f + 4.0f * t;
          return x >= 0.0f ? std::tanh(g * x) / std::tanh(g) : std::tanh(0.6f * g * x) / std::tanh(0.6f * g);
        });
        add(d, "Tape", "#warm", [](float x, float t) {
          float v = x * (1.0f + 3.0f * t);
          return std::abs(v) < 1.0f ? 1.5f * (v - v * v * v / 3.0f) : sgn(v);
        });
        add(d, "Diode", "#asym", [](float x, float t) {
          float g = 1.0f + 6.0f * t;
          return x >= 0.0f ? (1.0f - std::exp(-g * x)) / (1.0f - std::exp(-g)) : x * (1.0f - 0.7f * t);
        });
        add(d, "Warm", "#even", [](float x, float t) { return x + 0.45f * t * (x * x - 0.33f); });
        add(d, "Overdrive", "#drive", [](float x, float t) { float g = 1.0f + 11.0f * t; return std::atan(g * x) / std::atan(g); });
        add(d, "Sine Clip", "#soft", [](float x, float t) { float v = std::min(1.0f, std::abs(x) * (1.0f + 2.0f * t)); return sgn(x) * std::sin(v * 1.5707963f); });

        d = "Fold";
        add(d, "Foldback", "#fold", [](float x, float t) { return foldOf(x, t); });
        add(d, "Fold Twice", "#fold", [](float x, float t) { return foldOf(x, 0.5f + 0.5f * t); });
        add(d, "Sine Fold", "#fold #smooth", [](float x, float t) { return std::sin((1.0f + 2.0f * t) * x * 1.5707963f); });
        add(d, "Tri Fold", "#fold", [](float x, float t) { return std::asin(std::sin((1.0f + 2.5f * t) * x * 1.5707963f + 0.4f * t)) / 1.5707963f; });
        add(d, "Soft Fold", "#fold #smooth", [](float x, float t) {
          float g = 1.0f + 3.0f * t;
          return std::tanh(g * x) / std::tanh(g) * (1.0f - 0.3f * t) + 0.3f * t * std::sin(3.0f * 3.14159265f * x);
        });
        add(d, "Wrap Around", "#wrap", [](float x, float t) {
          float u = (x * (1.0f + 2.0f * t) + 1.0f) * 0.5f;
          return (u - std::floor(u)) * 2.0f - 1.0f;
        });
        add(d, "Fold Asym", "#fold #asym", [](float x, float t) { return x < 0.0f ? foldOf(x, t) : std::tanh(2.0f * x * (1.0f + t)); });
        add(d, "Bounce", "#fold", [](float x, float t) { return std::abs(foldOf(x, t)) * 2.0f - 1.0f; });

        d = "Rectify";
        add(d, "Half Wave", "#rectify", [](float x, float t) { return x < 0.0f ? x * (1.0f - t) : x; });
        add(d, "Full Wave", "#rectify #octave", [](float x, float t) { return x + (std::abs(x) - x) * t; });
        add(d, "Rectify Fold", "#rectify #fold", [](float x, float t) { return std::abs(foldOf(x, t)); });
        add(d, "Octaver", "#octave", [](float x, float t) { return x + (2.0f * std::abs(x) - 1.0f - x) * t; });
        add(d, "Clip Rectify", "#rectify #clip", [](float x, float t) { return std::max(x, -1.0f + 0.9f * t); });

        d = "Asymmetric";
        add(d, "Asym Soft", "#asym #warm", [](float x, float t) {
          float g = x >= 0.0f ? 1.0f + 4.0f * t : 1.0f + 0.5f * t;
          return std::tanh(g * x) / std::tanh(g);
        });
        add(d, "Asym Hard", "#asym #clip", [](float x, float t) { return clampf(x * (1.0f + 4.0f * t), -1.0f, 1.0f - 0.6f * t); });
        add(d, "Tilt", "#asym", [](float x, float t) { return x + 0.5f * t * x * x; });
        add(d, "Lopsided", "#asym", [](float x, float t) {
          return x >= 0.0f ? std::pow(x, 1.0f / (1.0f + 2.0f * t)) : -std::pow(-x, 1.0f + 2.0f * t);
        });
        add(d, "Even Boost", "#even", [](float x, float t) { return x + t * (x * x - 0.33f); });

        d = "Crush";
        add(d, "Steps", "#lofi", [](float x, float t) {
          float levels = std::round(16.0f * std::pow(3.0f / 16.0f, t));
          return std::round(x * levels) / levels;
        }, 12);
        add(d, "Bit Steps", "#lofi #bits", [](float x, float t) {
          float levels = std::pow(2.0f, std::round(5.0f - 4.0f * t));
          return std::round(x * levels) / levels;
        }, 12);
        add(d, "Stair Fold", "#lofi #fold", [](float x, float t) { return std::round(foldOf(x, t) * 6.0f) / 6.0f; });
        add(d, "Dead Zone", "#gate", [](float x, float t) {
          float threshold = 0.6f * t;
          return std::abs(x) < threshold ? 0.0f : (x - sgn(x) * threshold) / (1.0f - threshold);
        });
        add(d, "Grit", "#noise", [](float x, float t) { return x + 0.08f * t * std::sin(60.0f * x); });
        add(d, "Jagged", "#digital", [](float x, float t) { return x + 0.15f * t * (2.0f * tri(4.0f * x) - 1.0f); });

        d = "Creative";
        add(d, "Chebyshev 3", "#harmonic", [](float x, float t) { return x + (cheb(3, x) - x) * t; });
        add(d, "Chebyshev 5", "#harmonic", [](float x, float t) { return x + (cheb(5, x) - x) * t; });
        add(d, "Cheby Sweep", "#harmonic", [](float x, float t) { return cheb(1 + static_cast<int>(std::round(t * 6.0f)), x); }, 7);
        add(d, "Ripple", "#ripple", [](float x, float t) { return x + 0.25f * (0.3f + t) * std::sin(6.0f * 3.14159265f * x); });
        add(d, "Expand", "#dynamics", [](float x, float t) { return sgn(x) * std::pow(std::abs(x), 1.0f + 3.0f * t); });
        add(d, "Compress", "#dynamics", [](float x, float t) { return sgn(x) * std::pow(std::abs(x), 1.0f / (1.0f + 3.0f * t)); });
        add(d, "Spiky", "#harsh", [](float x, float t) { float s = std::sin(3.0f * 3.14159265f * x); return x + 0.5f * t * s * s * s * s * s * s * s; });
        add(d, "Wavy", "#ripple", [](float x, float t) { return 0.5f * std::sin(3.14159265f * x * (1.0f + 3.0f * t)) + 0.5f * x; });
        return out;
      }();
      return tables;
    }

    // ---- the Table Filter's responses
    // A frame per key whose harmonic h has the level response(h / 24, morph): 1 is the cutoff.
    json responseTable(const std::string& name, int keys, const std::function<float(float, float)>& response) {
      modulith::Wavetable table(modulith::kNumOscillatorWaveFrames);
      WavetableCreator creator(&table);
      creator.clear();
      auto* group = new WavetableGroup();
      auto* source = new WaveSource();
      source->setInterpolationMode(WaveSource::kFrequency);
      constexpr int n = modulith::WaveFrame::kWaveformSize;
      for (int k = 0; k < keys; ++k) {
        float morph = keys > 1 ? static_cast<float>(k) / static_cast<float>(keys - 1) : 0.0f;
        int position = juce::roundToInt(morph * (modulith::kNumOscillatorWaveFrames - 1));
        auto* key = dynamic_cast<WaveSourceKeyframe*>(source->insertNewKeyframe(position));
        if (!key)
          continue;
        modulith::WaveFrame* frame = key->wave_frame();
        frame->frequency_domain[0] = 0.0f;
        for (int h = 1; h <= n / 2; ++h)
          frame->frequency_domain[h] = std::complex<float>(std::max(0.0f, response(static_cast<float>(h) / 24.0f, morph)), 0.0f);
        for (int h = n / 2 + 1; h < n; ++h)
          frame->frequency_domain[h] = 0.0f;
        frame->toTimeDomain();
        float peak = 1e-9f;
        for (int i = 0; i < n; ++i)
          peak = std::max(peak, std::abs(frame->time_domain[i]));
        for (int i = 0; i < n; ++i)
          frame->time_domain[i] *= 0.99f / peak;
        frame->toFrequencyDomain();
      }
      group->addComponent(source);
      creator.addGroup(group);
      return finish(creator, name);
    }
    float lowpass(float r, float q) { return 1.0f / std::sqrt((1.0f - r * r) * (1.0f - r * r) + (r / q) * (r / q)); }
    float highpass(float r, float q) { return r * r * lowpass(r, q); }
    float bandpass(float r, float q) { return 1.0f / std::sqrt(1.0f + q * q * (r - 1.0f / r) * (r - 1.0f / r)); }
    float notchOf(float r, float q) { float a = std::abs(1.0f - r * r); return a / std::sqrt(a * a + (r / q) * (r / q)); }
    float bump(float r, float centre, float width) { float d = std::log2(r / centre) / width; return std::exp(-d * d); }
    float voiced(int which, float r, float widen) {
      float hz = r * 1000.0f, level = 0.0f;
      for (const Formant& formant : kVowels[which]) {
        float d = (hz - formant.f) / (formant.b * widen);
        level += formant.a * std::exp(-d * d);
      }
      return level;
    }
    float seeded(int seed, int i) {
      uint32_t v = static_cast<uint32_t>(seed * 7919 + i * 104729 + 17);
      v ^= v << 13;
      v ^= v >> 17;
      v ^= v << 5;
      return static_cast<float>(v % 10000) / 10000.0f;
    }

    const std::vector<FactoryTable>& filterTables() {
      static const std::vector<FactoryTable> tables = [] {
        std::vector<FactoryTable> out;
        auto add = [&out](const std::string& folder, const std::string& name, const std::string& note, std::function<float(float, float)> f,
                          int keys = 8) {
          FactoryTable table;
          table.entry.id = "factory/" + folder + "/" + name;
          table.entry.folder = folder;
          table.entry.name = name;
          table.entry.note = note;
          table.entry.author = "Modulith";
          table.entry.factory = true;
          table.build = [name, f, keys] { return responseTable(name, keys, f); };
          out.push_back(std::move(table));
        };
        std::string d = "Classic";
        add(d, "Lowpass", "#lowpass #reso", [](float r, float t) { return lowpass(r, 0.707f * std::pow(8.0f, t)); });
        add(d, "Lowpass Steep", "#lowpass", [](float r, float t) { return 1.0f / std::sqrt(1.0f + std::pow(r, 2.0f * (2.0f + 6.0f * t))); });
        add(d, "Highpass", "#highpass #reso", [](float r, float t) { return highpass(r, 0.707f * std::pow(8.0f, t)); });
        add(d, "Bandpass", "#bandpass", [](float r, float t) { return bandpass(r, 0.7f * std::pow(10.0f, t)); });
        add(d, "Notch", "#notch", [](float r, float t) { return notchOf(r, 0.5f * std::pow(6.0f, t)); });
        add(d, "Peak", "#peak", [](float r, float t) { return 0.2f + 0.8f * bandpass(r, 1.0f + 8.0f * t); });
        add(d, "Low Shelf", "#shelf", [](float r, float t) {
          float g = std::pow(10.0f, -18.0f * t / 20.0f);
          return 1.0f - (1.0f - g) * (1.0f / std::sqrt(1.0f + r * r * r * r));
        });
        add(d, "High Shelf", "#shelf", [](float r, float t) {
          float g = std::pow(10.0f, -18.0f * t / 20.0f);
          return 1.0f - (1.0f - g) * (r * r / std::sqrt(1.0f + r * r * r * r));
        });
        add(d, "Tilt", "#tilt", [](float r, float t) { return std::pow(r, (t - 0.5f) * 1.2f); });
        add(d, "Band Reject", "#notch", [](float r, float t) { return 1.0f - 0.95f * bump(r, 1.0f, 0.6f - 0.5f * t); });

        d = "Formants";
        add(d, "Vowels", "#vowel #voice", [](float r, float t) { return voiced(juce::jlimit(0, 4, juce::roundToInt(t * 4.0f)), r, 1.0f) + 0.03f; }, 5);
        add(d, "Formant Morph", "#vowel #morph", [](float r, float t) {
          float hz = r * 1000.0f, lf = std::log10(std::max(1.0f, hz));
          float peaks[3][3] = { { 320 + 480 * t, 1.0f, 0.16f }, { 700 + 550 * t, 0.7f, 0.14f }, { 2400 + 400 * t, 0.45f, 0.12f } };
          float v = 0.03f;
          for (auto& p : peaks) {
            float dd = (lf - std::log10(p[0])) / p[2];
            v += p[1] * std::exp(-dd * dd);
          }
          return v;
        });
        add(d, "Talk Box", "#vowel", [](float r, float t) {
          static const int order[] = { 4, 3, 0, 1, 2 };
          return voiced(order[juce::jlimit(0, 4, juce::roundToInt(t * 4.0f))], r, 0.6f) + 0.02f;
        }, 5);
        add(d, "Choir", "#vowel #soft", [](float r, float t) {
          return (voiced(3, r, 1.6f) * (1.0f - t) + voiced(0, r, 1.6f) * t) * std::pow(r, -0.3f) + 0.05f;
        });
        add(d, "Nasal", "#vowel", [](float r, float t) { return voiced(2, r, 1.0f) * (1.0f - 0.9f * bump(r, 0.8f + 0.6f * t, 0.15f)) + 0.03f; });
        add(d, "Throat", "#low", [](float r, float t) { return bump(r, 0.3f + 0.3f * t, 0.3f) + 0.6f * bump(r, 0.9f + 0.3f * t, 0.25f) + 0.03f; });
        add(d, "Wah Sweep", "#wah", [](float r, float t) { return bump(r, 0.4f * std::pow(5.5f, t), 0.18f) + 0.04f; });
        add(d, "Robot", "#metallic", [](float r, float t) {
          float comb = 0.5f + 0.5f * std::cos(6.2831853f * r / (0.15f + 0.1f * t));
          return voiced(0, r, 1.0f) * (0.3f + 0.7f * comb * comb) + 0.02f;
        });

        d = "Combs";
        add(d, "Comb", "#comb", [](float r, float t) { float c = 0.5f + 0.5f * std::cos(6.2831853f * r / (0.25f + 0.75f * t)); return c * c * c * c + 0.02f; });
        add(d, "Comb Notch", "#comb #notch", [](float r, float t) {
          float c = 0.5f + 0.5f * std::cos(6.2831853f * r / (0.25f + 0.75f * t));
          return 1.0f - 0.95f * std::pow(c, 8.0f);
        });
        add(d, "Flange", "#flanger", [](float r, float t) { return 0.5f + 0.5f * std::cos(6.2831853f * r / (0.1f * std::pow(12.0f, t))); });
        add(d, "Phaser", "#phaser #notch", [](float r, float t) {
          float v = 1.0f;
          for (int i = 0; i < 4; ++i)
            v *= notchOf(r / (std::pow(2.0f, static_cast<float>(i) - 1.5f) * std::pow(2.0f, (t - 0.5f) * 2.0f)), 2.0f);
          return v + 0.01f;
        });
        add(d, "Harmonic Comb", "#harmonic", [](float r, float t) {
          float d2 = (r - std::round(r)) / (0.05f + 0.15f * t);
          return r < 0.5f ? 0.05f : std::exp(-d2 * d2) + 0.02f;
        });
        add(d, "Odd Comb", "#harmonic #hollow", [](float r, float t) {
          float k = std::round((r - 1.0f) / 2.0f) * 2.0f + 1.0f;
          float d2 = (r - k) / (0.05f + 0.2f * t);
          return r < 0.5f ? 0.05f : std::exp(-d2 * d2) + 0.02f;
        });

        d = "Peaks";
        add(d, "Twin Peaks", "#peak", [](float r, float t) { return bump(r, 0.5f * std::pow(2.0f, t), 0.25f) + bump(r, 2.0f * std::pow(2.0f, -t), 0.25f) + 0.05f; });
        add(d, "Triple Peak", "#peak", [](float r, float t) {
          float spread = 1.0f + 2.0f * t;
          return bump(r, 1.0f / spread, 0.2f) + bump(r, 1.0f, 0.2f) + bump(r, spread, 0.2f) + 0.04f;
        });
        add(d, "Resonant Sweep", "#reso #sweep", [](float r, float t) { return lowpass(r / (0.25f * std::pow(16.0f, t)), 6.0f) * 0.4f; });
        add(d, "Peak Cluster", "#peak", [](float r, float t) {
          float v = 0.04f;
          for (int i = 0; i < 7; ++i)
            v += 0.6f * bump(r, std::pow(2.0f, (seeded(3, i) * 4.0f - 2.0f) * (0.4f + 0.6f * t)), 0.08f);
          return v;
        });
        add(d, "Bell", "#bell", [](float r, float t) { return 0.1f + bump(r, 1.0f, 1.2f - 0.9f * t); });

        d = "Spectral";
        add(d, "Random Bands", "#random", [](float r, float t) {
          float band = std::log2(std::max(1e-3f, r)) * 3.0f + 18.0f;
          int b = juce::jlimit(0, 47, static_cast<int>(band));
          return 0.05f + seeded(11, b) * (1.0f - t) + seeded(23, b) * t;
        });
        add(d, "Steps", "#stairs", [](float r, float t) {
          float level = juce::jlimit(0.0f, 1.0f, std::floor(std::log2(std::max(1e-3f, r)) * 2.0f + 6.0f) / 12.0f);
          return 0.05f + (t < 0.5f ? level : 1.0f - level) * std::abs(2.0f * t - 1.0f) + (1.0f - std::abs(2.0f * t - 1.0f)) * 0.5f;
        });
        add(d, "Sparkle", "#air", [](float r, float t) {
          float band = std::log2(std::max(1e-3f, r)) * 4.0f;
          int b = juce::jlimit(0, 63, static_cast<int>(band + 32.0f));
          return 0.15f + (r > 2.0f * (1.0f - 0.5f * t) ? seeded(5, b) : 0.0f);
        });
        add(d, "Teeth", "#bands", [](float r, float t) {
          float band = std::log2(std::max(1e-3f, r)) * 3.0f + t * 2.0f;
          return (static_cast<int>(std::floor(band + 100.0f)) % 2 == 0) ? 1.0f : 0.2f;
        });
        add(d, "Fade Out", "#dark", [](float r, float t) { return std::pow(std::max(r, 0.04f), -0.5f - 1.5f * t); });
        add(d, "Holes", "#notch", [](float r, float t) {
          float v = 1.0f;
          for (int i = 0; i < 5; ++i)
            v *= 1.0f - 0.9f * bump(r, std::pow(2.0f, seeded(7, i) * 6.0f - 3.0f + t), 0.06f);
          return v;
        });

        d = "Morphs";
        add(d, "LP to HP", "#morph", [](float r, float t) {
          float lp = lowpass(r, 0.9f), bp = bandpass(r, 1.5f), hp = highpass(r, 0.9f);
          return t < 0.5f ? lp + (bp - lp) * 2.0f * t : bp + (hp - bp) * (2.0f * t - 1.0f);
        });
        add(d, "BP Sweep", "#sweep #bandpass", [](float r, float t) { return bandpass(r / (0.25f * std::pow(16.0f, t)), 3.0f); });
        add(d, "Notch Sweep", "#sweep #notch", [](float r, float t) { return notchOf(r / (0.25f * std::pow(16.0f, t)), 1.5f); });
        add(d, "Open Up", "#sweep #lowpass", [](float r, float t) { return lowpass(r / (0.125f * std::pow(16.0f, t)), 0.9f); });
        add(d, "Formant to Comb", "#morph", [](float r, float t) {
          float comb = 0.5f + 0.5f * std::cos(6.2831853f * r / 0.5f);
          return voiced(0, r, 1.0f) * (1.0f - t) + comb * comb * t + 0.03f;
        });
        return out;
      }();
      return tables;
    }

    const std::vector<FactoryTable>& tablesOf(LibraryKind kind) {
      static const std::vector<FactoryTable> none;
      switch (kind) {
        case LibraryKind::kWavetables: return wavetableTables();
        case LibraryKind::kCurves: return curveTables();
        case LibraryKind::kFilters: return filterTables();
        default: return none;
      }
    }
  } // namespace

  const std::vector<ShapeEntry>& factoryEntries(LibraryKind kind) {
    if (kind == LibraryKind::kShapes)
      return factoryShapes();
    static std::mutex lock;
    static std::map<LibraryKind, std::vector<ShapeEntry>> all;
    std::lock_guard<std::mutex> guard(lock);
    auto found = all.find(kind);
    if (found == all.end()) {
      std::vector<ShapeEntry> entries;
      for (const FactoryTable& table : tablesOf(kind))
        entries.push_back(table.entry);
      found = all.emplace(kind, std::move(entries)).first;
    }
    return found->second;
  }

  const std::vector<std::string>& factoryFoldersOf(LibraryKind kind) {
    if (kind == LibraryKind::kShapes)
      return factoryShapeFolders();
    static std::mutex lock;
    static std::map<LibraryKind, std::vector<std::string>> all;
    const std::vector<ShapeEntry>& entries = factoryEntries(kind);
    std::lock_guard<std::mutex> guard(lock);
    auto found = all.find(kind);
    if (found == all.end()) {
      std::vector<std::string> folders;
      for (const ShapeEntry& entry : entries)
        if (std::find(folders.begin(), folders.end(), entry.folder) == folders.end())
          folders.push_back(entry.folder);
      found = all.emplace(kind, std::move(folders)).first;
    }
    return found->second;
  }

  std::optional<json> factoryTableState(LibraryKind kind, const std::string& id) {
    // Built once each (some take a few milliseconds).
    static std::mutex lock;
    static std::map<std::pair<LibraryKind, std::string>, json> built;
    std::lock_guard<std::mutex> guard(lock);
    auto found = built.find({ kind, id });
    if (found != built.end())
      return std::optional<json>(std::in_place, found->second);
    for (const FactoryTable& table : tablesOf(kind))
      if (table.entry.id == id) {
        json state = table.build();
        if (state.is_object())
          state["name"] = table.entry.name;
        return std::optional<json>(std::in_place, built.emplace(std::make_pair(kind, id), state).first->second);
      }
    return std::nullopt;
  }

  const char* defaultTableId(LibraryKind kind) {
    return kind == LibraryKind::kCurves ? "factory/Saturate/Soft Clip" : kind == LibraryKind::kFilters ? "factory/Classic/Lowpass" : "";
  }

  const std::vector<ShapeEntry>& factoryWavetables() { return factoryEntries(LibraryKind::kWavetables); }
  const std::vector<std::string>& factoryWavetableFolders() { return factoryFoldersOf(LibraryKind::kWavetables); }
  std::optional<json> factoryWavetableState(const std::string& id) { return factoryTableState(LibraryKind::kWavetables, id); }

  ShapeLibrary::ShapeLibrary(File root, LibraryKind kind) : root_(std::move(root)), kind_(kind) { load(); }

  const std::vector<ShapeEntry>& ShapeLibrary::factory() const { return factoryEntries(kind_); }

  const std::vector<std::string>& ShapeLibrary::factoryFolders() const { return factoryFoldersOf(kind_); }

  String ShapeLibrary::patterns() const { return kind_ == LibraryKind::kShapes ? String("*") + kExtension : String("*.modtable;*.vitaltable"); }

  std::optional<ShapeEntry> ShapeLibrary::entryFor(const File& file, const File& base) const {
    if (kind_ == LibraryKind::kShapes)
      return read(file, base);
    // A wavetable: listed by its file's name; read when it is put on an oscillator.
    if (!file.existsAsFile())
      return std::nullopt;
    ShapeEntry entry;
    entry.id = file.getFullPathName().toStdString();
    entry.name = file.getFileNameWithoutExtension().toStdString();
    entry.folder = file.getParentDirectory() == base ? std::string() : file.getParentDirectory().getRelativePathFrom(base).toStdString();
    return entry;
  }

  std::optional<json> ShapeLibrary::stateOf(const ShapeEntry& entry) const {
    if (kind_ == LibraryKind::kShapes)
      return std::optional<json>(std::in_place, entry.line);
    if (entry.factory)
      return factoryTableState(kind_, entry.id);
    json state;
    if (!readWavetableFile(File(entry.id), state))
      return std::nullopt;
    return std::optional<json>(std::in_place, state);
  }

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
      if (data.count("last") && data["last"].is_string())
        last_ = data["last"].get<std::string>();
    }
    catch (const std::exception&) {
      // A damaged file is not worth failing over: start again.
    }
  }

  void ShapeLibrary::store() const {
    json locations = json::array();
    for (const File& folder : locations_)
      locations.push_back(folder.getFullPathName().toStdString());
    json data = { { "favorites", favorites_ }, { "locations", locations }, { "compact", compact_ }, { "last", last_ } };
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
    Array<File> files = folder.findChildFiles(File::findFiles, true, patterns());
    files.sort();
    for (const File& file : files)
      if (auto entry = entryFor(file, folder))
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
    std::vector<ShapeEntry> out = factory();
    for (const ShapeEntry& entry : userShapes())
      out.push_back(entry);
    for (const File& folder : locations_)
      for (const ShapeEntry& entry : shapesIn(folder))
        out.push_back(entry);
    return out;
  }

  std::optional<ShapeEntry> ShapeLibrary::find(const std::string& id) const {
    if (id.rfind("factory/", 0) == 0) {
      for (const ShapeEntry& entry : factory())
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
    return entryFor(file, base);
  }

  std::vector<ShapeEntry> ShapeLibrary::siblings(const std::string& id) const {
    std::vector<ShapeEntry> out;
    if (id.rfind("factory/", 0) == 0) {
      auto found = find(id);
      if (!found)
        return out;
      for (const ShapeEntry& entry : factory())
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
    if (kind_ != LibraryKind::kShapes) {
      // A wavetable: its creator state, named (the oscillator's own saw when it has none).
      json state = line;
      if (!state.is_object()) {
        modulith::Wavetable table(modulith::kNumOscillatorWaveFrames);
        WavetableCreator creator(&table);
        creator.init();
        state = creator.stateToJson();
      }
      state.erase("library");
      state["name"] = name;
      File file = folder.getChildFile(safe + ".modtable");
      return file.replaceWithText(state.dump()) ? file : File();
    }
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
    File target = file.getSiblingFile(safe + (kind_ == LibraryKind::kShapes ? String(kExtension) : file.getFileExtension()));
    if (target != file && target.exists())
      return false;
    if (kind_ == LibraryKind::kShapes) {
      json data = json::parse(file.loadFileAsString().toStdString());
      data["name"] = name;
      data["line"]["name"] = name;
      if (!file.replaceWithText(data.dump(2)))
        return false;
    }
    // A wavetable is named after its file (as it is read), so the file is all that moves.
    if (target != file && !file.moveFileTo(target))
      return false;
    bool favorite = isFavorite(id);
    if (favorite) {
      setFavorite(id, false);
      setFavorite(target.getFullPathName().toStdString(), true);
    }
    if (last_ == id)
      setLast(target.getFullPathName().toStdString());
    return true;
  }

  bool ShapeLibrary::remove(const std::string& id) {
    auto entry = find(id);
    if (!entry || entry->factory)
      return false;
    setFavorite(id, false);
    return File(id).moveToTrash() || File(id).deleteFile();
  }

  void ShapeLibrary::setLast(const std::string& id) {
    if (id == last_)
      return;
    last_ = id;
    store();
  }

  void ShapeLibrary::setCompact(bool compact) {
    if (compact == compact_)
      return;
    compact_ = compact;
    store();
  }
} // namespace modulith::patch
