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

#include "audition.h"

#include "factory_presets.h"
#include "fm6/fm6_banks.h"
#include "patch.h"
#include "render_spec.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <numeric>

namespace modulith::headless {
  namespace {
    constexpr int kRate = 48000;

    String argumentAfter(int argc, const char* argv[], const char* flag) {
      for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == flag)
          return argv[i + 1];
      return {};
    }

    // ---------------------------------------------------------------- phrases
    struct Phrase {
        std::vector<RenderEvent> events;
        double length = 0.0;
        double last_release = 0.0;
    };

    void note(Phrase& phrase, double at, double length, int key, float velocity) {
      RenderEvent on;
      on.time = at;
      on.type = RenderEvent::Type::NoteOn;
      on.note = key;
      on.value = velocity;
      RenderEvent off = on;
      off.time = at + length;
      off.type = RenderEvent::Type::NoteOff;
      off.value = 0.5f;
      phrase.events.push_back(on);
      phrase.events.push_back(off);
      phrase.last_release = std::max(phrase.last_release, at + length);
    }

    void wheel(Phrase& phrase, double at, float value) {
      RenderEvent event;
      event.time = at;
      event.type = RenderEvent::Type::ModWheel;
      event.value = value;
      phrase.events.push_back(event);
    }

    // What each kind of instrument is heard playing: soft and hard notes, low and high, a
    // chord and a line, then time to ring out.
    Phrase phraseFor(const std::string& name) {
      Phrase p;
      if (name == "bass") {
        int line[] = { 36, 36, 43, 41, 31, 36 };
        float velocity[] = { 0.9f, 0.5f, 0.8f, 0.7f, 1.0f, 0.6f };
        for (int i = 0; i < 6; ++i)
          note(p, i * 0.45, 0.32, line[i], velocity[i]);
        note(p, 2.9, 1.2, 28, 0.85f);
        p.length = 6.0;
      }
      else if (name == "lead") {
        int line[] = { 60, 62, 64, 67, 69, 67, 64, 72 };
        for (int i = 0; i < 8; ++i)
          note(p, i * 0.3, i == 7 ? 1.6 : 0.32, line[i], 0.6f + 0.05f * i);
        wheel(p, 2.4, 0.0f);
        wheel(p, 3.0, 0.7f);
        wheel(p, 3.9, 0.0f);
        p.length = 7.0;
      }
      else if (name == "pad") {
        for (int key : { 48, 55, 60, 64, 67 })
          note(p, 0.0, 4.0, key, 0.7f);
        for (int key : { 45, 52, 57, 60, 64 })
          note(p, 4.5, 3.0, key, 0.6f);
        p.length = 13.0;
      }
      else if (name == "pluck") {
        int line[] = { 60, 64, 67, 72, 67, 64, 60, 55 };
        for (int i = 0; i < 8; ++i)
          note(p, i * 0.22, 0.18, line[i], i % 2 ? 0.55f : 0.9f);
        for (int key : { 48, 55, 64 })
          note(p, 2.0, 1.0, key, 0.8f);
        p.length = 7.0;
      }
      else { // keys
        for (int key : { 48, 52, 55, 60 })
          note(p, 0.0, 1.6, key, 0.7f);
        int line[] = { 60, 64, 67, 72, 76 };
        float velocity[] = { 0.4f, 0.6f, 0.8f, 1.0f, 0.5f };
        for (int i = 0; i < 5; ++i)
          note(p, 2.0 + i * 0.35, 0.3, line[i], velocity[i]);
        note(p, 4.0, 1.0, 36, 0.8f);
        note(p, 5.2, 0.6, 88, 0.8f);
        p.length = 10.0;
      }
      // Long enough for a long reverb to die away after the last key.
      p.length = std::max(p.length, p.last_release + 9.0);
      std::stable_sort(p.events.begin(), p.events.end(),
                       [](const RenderEvent& a, const RenderEvent& b) { return a.time < b.time; });
      return p;
    }

    std::string phraseForFolder(const std::string& folder) {
      String f = String(folder).toLowerCase();
      if (f.contains("bass"))
        return "bass";
      if (f.contains("lead") || f.contains("brass") || f.contains("wind"))
        return "lead";
      if (f.contains("pad") || f.contains("string") || f.contains("choir") || f.contains("atmos") || f.contains("nature"))
        return "pad";
      if (f.contains("pluck") || f.contains("mallet"))
        return "pluck";
      return "keys";
    }

    // ---------------------------------------------------------------- measures
    // Integrated loudness by ITU-R BS.1770-4 (K-weighting at 48 kHz, 400 ms blocks overlapping
    // by 75%, the absolute gate at -70 LUFS and the relative gate 10 LU below).
    double loudness(const AudioBuffer<float>& audio) {
      const int samples = audio.getNumSamples();
      std::vector<double> weighted[2];
      for (int c = 0; c < 2; ++c) {
        weighted[c].resize(static_cast<size_t>(samples));
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, z1 = 0, z2 = 0, w1 = 0, w2 = 0;
        for (int i = 0; i < samples; ++i) {
          double x = audio.getSample(c, i);
          double y = 1.53512485958697 * x - 2.69169618940638 * x1 + 1.19839281085285 * x2 + 1.69065929318241 * y1 -
              0.73248077421585 * y2;
          x2 = x1;
          x1 = x;
          y2 = y1;
          y1 = y;
          double z = y - 2.0 * z1 + z2 + 1.99004745483398 * w1 - 0.99007225036621 * w2;
          z2 = z1;
          z1 = y;
          w2 = w1;
          w1 = z;
          weighted[c][static_cast<size_t>(i)] = z;
        }
      }
      const int block = kRate * 4 / 10, hop = block / 4;
      std::vector<double> powers;
      for (int start = 0; start + block <= samples; start += hop) {
        double sum = 0.0;
        for (int c = 0; c < 2; ++c)
          for (int i = start; i < start + block; ++i)
            sum += weighted[c][static_cast<size_t>(i)] * weighted[c][static_cast<size_t>(i)];
        powers.push_back(sum / block);
      }
      auto lufs = [](double power) { return -0.691 + 10.0 * std::log10(std::max(power, 1e-20)); };
      auto gatedMean = [&](double gate) {
        double sum = 0.0;
        int count = 0;
        for (double power : powers)
          if (lufs(power) > gate) {
            sum += power;
            count++;
          }
        return count > 0 ? sum / count : 0.0;
      };
      double absolute = gatedMean(-70.0);
      if (absolute <= 0.0)
        return -100.0;
      return lufs(gatedMean(lufs(absolute) - 10.0));
    }

    struct Report {
        std::string folder, name, phrase;
        double lufs = -100.0, peak_db = -200.0, dc = 0.0, tail = 0.0, cpu = 0.0;
        bool finite = true, rings_past_end = false;
        std::vector<std::string> problems;
    };

    Report measure(const AudioBuffer<float>& audio, const Phrase& phrase, double seconds_spent) {
      Report r;
      float peak = 0.0f;
      double sum = 0.0;
      int last_loud = -1;
      const float floor = std::pow(10.0f, -80.0f / 20.0f);
      for (int c = 0; c < 2; ++c) {
        for (int i = 0; i < audio.getNumSamples(); ++i) {
          volatile float v = audio.getSample(c, i);
          float s = v;
          if (!(v == v) || std::abs(s) > 1e6f) {
            r.finite = false;
            continue;
          }
          peak = std::max(peak, std::abs(s));
          sum += s;
          if (std::abs(s) > floor)
            last_loud = std::max(last_loud, i);
        }
      }
      r.peak_db = 20.0 * std::log10(std::max(1e-10f, peak));
      r.dc = sum / std::max(1, 2 * audio.getNumSamples());
      r.lufs = r.finite ? loudness(audio) : -100.0;
      double end = static_cast<double>(last_loud) / kRate;
      r.tail = std::max(0.0, end - phrase.last_release);
      // A note that never ends: still above -60 dB over the last half second, nine seconds after
      // the last key (a long reverb has died below that by then).
      double end_power = 0.0;
      int end_count = 0;
      for (int c = 0; c < 2; ++c)
        for (int i = std::max(0, audio.getNumSamples() - kRate / 2); i < audio.getNumSamples(); ++i) {
          float sample = audio.getSample(c, i);
          end_power += static_cast<double>(sample) * sample;
          end_count++;
        }
      r.rings_past_end = end_count > 0 && 10.0 * std::log10(std::max(1e-20, end_power / end_count)) > -60.0;
      r.cpu = 100.0 * seconds_spent / phrase.length;
      if (!r.finite)
        r.problems.push_back("non-finite output");
      if (peak < 1e-4f)
        r.problems.push_back("silent");
      if (r.peak_db > -0.3)
        r.problems.push_back("clips");
      if (r.finite && peak >= 1e-4f && r.lufs < -30.0)
        r.problems.push_back("far too quiet");
      if (r.lufs > -8.0)
        r.problems.push_back("far too loud");
      if (std::abs(r.dc) > 0.01)
        r.problems.push_back("DC offset");
      if (r.rings_past_end)
        r.problems.push_back("still sounding at the end (a note that never ends?)");
      return r;
    }

    struct Candidate {
        std::string folder, name, phrase;
        json patch;
    };
  } // namespace

  int runAudition(int argc, const char* argv[]) {
    String source = argumentAfter(argc, argv, "--audition");
    File out = argumentAfter(argc, argv, "--audition-out").isEmpty()
                   ? File()
                   : File::getCurrentWorkingDirectory().getChildFile(argumentAfter(argc, argv, "--audition-out"));
    String forced_phrase = argumentAfter(argc, argv, "--phrase");

    std::vector<Candidate> candidates;
    if (source == "factory") {
      for (const patch::SynthPreset& preset : patch::factorySynthPresets())
        candidates.push_back({ preset.folder, preset.patch.name, preset.phrase, patch::toJson(preset.patch) });
    }
    else if (source == "fm6-voices") {
      // Our six-operator banks, each voice on its own (no effects).
      for (int bank = 0; bank < fm6::kFactoryBanks; ++bank) {
        for (int i = 0; i < fm6::kBankVoices; ++i) {
          const auto& voice = fm6::factoryVoice(bank, i);
          std::string name(voice.begin() + 145, voice.begin() + 155);
          while (!name.empty() && name.back() == ' ')
            name.pop_back();
          char numbered[64];
          std::snprintf(numbered, sizeof(numbered), "%02d %s", i + 1, name.c_str());
          candidates.push_back({ fm6::factoryBankName(bank), numbered, fm6::factoryVoicePhrase(bank, i),
                                 patch::toJson(patch::fm6VoicePatch(voice, name)) });
        }
      }
    }
    else {
      File folder = File::getCurrentWorkingDirectory().getChildFile(source);
      if (!folder.isDirectory()) {
        std::cerr << "--audition needs \"factory\", \"fm6-voices\" or a folder of presets\n";
        return 2;
      }
      Array<File> files = folder.findChildFiles(File::findFiles, true, "*.modulith");
      files.sort();
      for (const File& file : files) {
        json patch = json::parse(file.loadFileAsString().toStdString(), nullptr, false);
        std::string relative = file.getParentDirectory().getRelativePathFrom(folder).toStdString();
        candidates.push_back({ relative, file.getFileNameWithoutExtension().toStdString(), phraseForFolder(relative), patch });
      }
    }
    if (candidates.empty()) {
      std::cerr << "No presets to audition.\n";
      return 2;
    }

    int failures = 0;
    json reports = json::array();
    std::printf("%-40s %-6s %8s %8s %7s %6s  %s\n", "PRESET", "PHRASE", "LUFS", "PEAK dB", "TAIL s", "CPU %", "PROBLEMS");
    for (const Candidate& candidate : candidates) {
      std::string phrase_name = forced_phrase.isNotEmpty() ? forced_phrase.toStdString() : candidate.phrase;
      Phrase phrase = phraseFor(phrase_name);
      RenderSpec spec;
      spec.name = candidate.name;
      spec.patch = candidate.patch;
      spec.sample_rate = kRate;
      spec.block_size = 256;
      spec.length = phrase.length;
      spec.events = phrase.events;
      Report report;
      try {
        resetRandomSeed(0);
        BlockTiming timing;
        AudioBuffer<float> audio = renderPatch(spec, &timing);
        double spent = std::accumulate(timing.block_seconds.begin(), timing.block_seconds.end(), 0.0);
        report = measure(audio, phrase, spent);
        if (out != File()) {
          File wav = out.getChildFile(candidate.folder).getChildFile(File::createLegalFileName(candidate.name) + ".wav");
          wav.getParentDirectory().createDirectory();
          if (!writeAudioFile(wav, audio, kRate))
            report.problems.push_back("could not write " + wav.getFullPathName().toStdString());
        }
      }
      catch (const std::exception& e) {
        report.problems.push_back(std::string("did not load: ") + e.what());
      }
      report.folder = candidate.folder;
      report.name = candidate.name;
      report.phrase = phrase_name;
      std::string problems;
      for (const std::string& problem : report.problems)
        problems += (problems.empty() ? "" : "; ") + problem;
      std::string label = candidate.folder + "/" + candidate.name;
      std::printf("%-40.40s %-6s %8.1f %8.1f %7.2f %6.1f  %s\n", label.c_str(), phrase_name.c_str(), report.lufs,
                  report.peak_db, report.tail, report.cpu, problems.c_str());
      failures += report.problems.empty() ? 0 : 1;
      json entry = { { "folder", report.folder }, { "name", report.name },  { "phrase", report.phrase },
                     { "lufs", report.lufs },     { "peak_db", report.peak_db }, { "tail_seconds", report.tail },
                     { "cpu_percent", report.cpu }, { "dc", report.dc },      { "problems", report.problems } };
      reports.push_back(entry);
    }
    if (out != File()) {
      out.createDirectory();
      out.getChildFile("audition.json").replaceWithText(reports.dump(2));
    }
    std::printf("%d auditioned, %d with problems\n", static_cast<int>(candidates.size()), failures);
    return failures == 0 ? 0 : 1;
  }
} // namespace modulith::headless
