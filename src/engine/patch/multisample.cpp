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

#include "multisample.h"

#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <mutex>

namespace modulith::patch {
  namespace {
    constexpr int kMaxRegions = 2048;
    // About a gigabyte of audio at most.
    constexpr juce::int64 kMaxFrames = 260 * 1000 * 1000;

    using Opcodes = std::map<std::string, std::string>;

    // "c4", "f#3", "eb2" or a number.
    int noteNumber(const std::string& text, int fallback) {
      if (text.empty())
        return fallback;
      if (std::isdigit(static_cast<unsigned char>(text[0])) || text[0] == '-')
        return std::atoi(text.c_str());
      static const int kSteps[] = { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
      char letter = static_cast<char>(std::tolower(static_cast<unsigned char>(text[0])));
      if (letter < 'a' || letter > 'g')
        return fallback;
      int note = kSteps[letter - 'a'];
      size_t at = 1;
      if (at < text.size() && text[at] == '#') {
        note++;
        at++;
      }
      else if (at < text.size() && text[at] == 'b') {
        note--;
        at++;
      }
      int octave = std::atoi(text.c_str() + at);
      return (octave + 1) * 12 + note; // c4 = 60
    }

    float number(const Opcodes& opcodes, const char* name, float fallback) {
      auto found = opcodes.find(name);
      return found == opcodes.end() ? fallback : static_cast<float>(std::atof(found->second.c_str()));
    }

    SfzRegion makeRegion(const Opcodes& opcodes, const std::string& default_path) {
      SfzRegion region;
      MultisampleData::Zone& zone = region.zone;
      auto text = [&](const char* name) {
        auto found = opcodes.find(name);
        return found == opcodes.end() ? std::string() : found->second;
      };
      std::string sample = text("sample");
      std::replace(sample.begin(), sample.end(), '\\', '/');
      region.sample = default_path + sample;
      zone.low_key = noteNumber(text("lokey"), 0);
      zone.high_key = noteNumber(text("hikey"), 127);
      int root = noteNumber(text("pitch_keycenter"), 60);
      if (opcodes.count("key")) {
        // One key: its range and (unless stated) its pitch.
        zone.low_key = zone.high_key = noteNumber(text("key"), 60);
        if (!opcodes.count("pitch_keycenter"))
          root = zone.low_key;
      }
      zone.low_velocity = static_cast<int>(number(opcodes, "lovel", 0.0f));
      zone.high_velocity = static_cast<int>(number(opcodes, "hivel", 127.0f));
      // A recording tuned up plays as if its root were lower.
      zone.root = root - number(opcodes, "tune", 0.0f) / 100.0f - number(opcodes, "transpose", 0.0f);
      zone.gain = std::pow(10.0f, std::min(12.0f, number(opcodes, "volume", 0.0f)) / 20.0f);
      zone.pan = std::clamp(number(opcodes, "pan", 0.0f) / 100.0f, -1.0f, 1.0f);
      zone.offset = std::max(0, static_cast<int>(number(opcodes, "offset", 0.0f)));
      std::string mode = text("loop_mode");
      region.loop_stated = !mode.empty();
      zone.loop = mode == "loop_continuous" || mode == "loop_sustain";
      zone.loop_start = std::max(0, static_cast<int>(number(opcodes, "loop_start", 0.0f)));
      zone.loop_end = std::max(0, static_cast<int>(number(opcodes, "loop_end", 0.0f)));
      if (!region.loop_stated && opcodes.count("loop_end"))
        zone.loop = true; // loop points with no mode: sfz's default for them is to loop
      zone.sequence_length = std::max(1, static_cast<int>(number(opcodes, "seq_length", 1.0f)));
      zone.sequence_position = std::max(1, static_cast<int>(number(opcodes, "seq_position", 1.0f)));
      return region;
    }

    std::mutex g_cache_lock;
    std::map<std::string, std::weak_ptr<const MultisampleData>> g_cache;
  } // namespace

  std::vector<SfzRegion> parseSfz(const std::string& source) {
    // Comments out, then a walk over "<header>" and "opcode=value" (a value runs to the next
    // opcode or header, so sample names may hold spaces).
    std::string text;
    {
      std::istringstream lines(source);
      std::string line;
      while (std::getline(lines, line)) {
        size_t comment = line.find("//");
        if (comment != std::string::npos)
          line.erase(comment);
        if (!line.empty() && line[0] == '#')
          continue; // #define and #include are not followed
        text += line + "\n";
      }
    }
    std::vector<SfzRegion> regions;
    Opcodes control, global, master, group, region;
    std::string header;
    bool in_region = false;
    auto finish = [&] {
      if (!in_region)
        return;
      Opcodes all = global;
      for (const Opcodes* level : { &master, &group, &region })
        for (const auto& [name, value] : *level)
          all[name] = value;
      std::string path = control.count("default_path") ? control.at("default_path") : std::string();
      std::replace(path.begin(), path.end(), '\\', '/');
      if (all.count("sample") && static_cast<int>(regions.size()) < kMaxRegions)
        regions.push_back(makeRegion(all, path));
      in_region = false;
    };
    size_t at = 0;
    while (at < text.size()) {
      if (std::isspace(static_cast<unsigned char>(text[at]))) {
        ++at;
        continue;
      }
      if (text[at] == '<') {
        size_t end = text.find('>', at);
        if (end == std::string::npos)
          break;
        finish();
        header = text.substr(at + 1, end - at - 1);
        if (header == "global") {
          global.clear();
          master.clear();
          group.clear();
        }
        else if (header == "master") {
          master.clear();
          group.clear();
        }
        else if (header == "group")
          group.clear();
        else if (header == "region") {
          region.clear();
          in_region = true;
        }
        at = end + 1;
        continue;
      }
      size_t equals = text.find('=', at);
      size_t stop = text.find_first_of("<\n", at);
      if (equals == std::string::npos || (stop != std::string::npos && stop < equals)) {
        at = stop == std::string::npos ? text.size() : stop + (text[stop] == '\n' ? 1 : 0);
        continue;
      }
      std::string name = text.substr(at, equals - at);
      // The value ends at the line's end, a header, or the word before the next "=".
      size_t line_end = text.find_first_of("<\n", equals);
      if (line_end == std::string::npos)
        line_end = text.size();
      size_t value_end = line_end;
      size_t next_equals = text.find('=', equals + 1);
      if (next_equals != std::string::npos && next_equals < line_end) {
        size_t space = text.find_last_of(" \t", next_equals);
        if (space != std::string::npos && space > equals)
          value_end = space;
      }
      std::string value = text.substr(equals + 1, value_end - equals - 1);
      while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())))
        value.pop_back();
      Opcodes& into = header == "control" ? control
                      : header == "global" ? global
                      : header == "master" ? master
                      : header == "group" ? group
                                          : region;
      into[name] = value;
      at = value_end;
    }
    finish();
    return regions;
  }

  std::shared_ptr<const MultisampleData> loadSfz(const juce::File& file, std::string* error, std::string* warning) {
    auto fail = [&](const std::string& why) {
      if (error)
        *error = why;
      return std::shared_ptr<const MultisampleData>();
    };
    if (!file.existsAsFile())
      return fail("Could not find " + file.getFullPathName().toStdString());
    std::string key = file.getFullPathName().toStdString() + "@" +
        std::to_string(file.getLastModificationTime().toMilliseconds());
    {
      std::lock_guard<std::mutex> lock(g_cache_lock);
      auto found = g_cache.find(key);
      if (found != g_cache.end())
        if (auto cached = found->second.lock())
          return cached;
    }

    std::vector<SfzRegion> regions = parseSfz(file.loadFileAsString().toStdString());
    if (regions.empty())
      return fail(file.getFileName().toStdString() + " has no regions with samples");
    auto data = std::make_shared<MultisampleData>();
    data->name = file.getFileNameWithoutExtension().toStdString();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    // Several regions often share one recording: read each file once.
    std::map<std::string, std::shared_ptr<juce::AudioBuffer<float>>> audio;
    std::map<std::string, int> rates;
    juce::int64 frames = 0;
    int missing = 0;
    bool full = false;
    for (SfzRegion& region : regions) {
      juce::File source = file.getParentDirectory().getChildFile(region.sample);
      std::string path = source.getFullPathName().toStdString();
      if (audio.count(path) == 0) {
        audio[path] = nullptr;
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
        if (reader && reader->lengthInSamples > 0) {
          if (frames + reader->lengthInSamples > kMaxFrames) {
            full = true;
            continue;
          }
          int length = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 1 << 28));
          auto buffer = std::make_shared<juce::AudioBuffer<float>>(reader->numChannels > 1 ? 2 : 1, length);
          reader->read(buffer.get(), 0, length, 0, true, reader->numChannels > 1);
          frames += length;
          audio[path] = buffer;
          rates[path] = static_cast<int>(reader->sampleRate);
          if (!region.loop_stated && reader->metadataValues.getValue("Loop0Start", "").isNotEmpty()) {
            // A loop marked in the recording itself.
            region.zone.loop = true;
            region.zone.loop_start = reader->metadataValues.getValue("Loop0Start", "0").getIntValue();
            region.zone.loop_end = reader->metadataValues.getValue("Loop0End", "0").getIntValue();
          }
        }
      }
      std::shared_ptr<juce::AudioBuffer<float>> buffer = audio[path];
      if (!buffer) {
        missing++;
        continue;
      }
      MultisampleData::Zone zone = region.zone;
      zone.length = buffer->getNumSamples();
      zone.sample_rate = rates[path];
      if (zone.loop_end <= zone.loop_start)
        zone.loop_end = zone.length - 1;
      zone.loop_end = std::min(zone.loop_end, zone.length - 1);
      // One zero before and a few after, for the interpolation.
      auto copy = [&](int channel, std::vector<mono_float>& into) {
        into.assign(static_cast<size_t>(zone.length) + 5, 0.0f);
        std::copy(buffer->getReadPointer(channel), buffer->getReadPointer(channel) + zone.length, into.begin() + 1);
      };
      copy(0, zone.left);
      if (buffer->getNumChannels() > 1)
        copy(1, zone.right);
      data->zones.push_back(std::move(zone));
    }
    if (data->zones.empty())
      return fail("None of the samples " + file.getFileName().toStdString() + " names could be read");
    // The most velocity layers under any one key.
    for (int key_number = 0; key_number < 128; key_number += 4) {
      std::set<int> layers;
      for (const MultisampleData::Zone& zone : data->zones)
        if (key_number >= zone.low_key && key_number <= zone.high_key)
          layers.insert(zone.low_velocity);
      data->layers = std::max(data->layers, static_cast<int>(layers.size()));
    }
    if (warning) {
      if (full)
        *warning = "The instrument is larger than this generator holds: some samples were left out";
      else if (missing > 0)
        *warning = std::to_string(missing) + " regions' samples could not be read";
    }
    std::lock_guard<std::mutex> lock(g_cache_lock);
    g_cache[key] = data;
    return data;
  }
} // namespace modulith::patch
