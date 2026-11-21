/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "juce_engine.h"
#include "preset_serializer.h"
#include "preset_migrations.h"
#include "preset_serializer.h"
#include "patch.h"
#include "render_spec.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "tuning.h"

#include <algorithm>
#if defined(__GNUC__) || defined(__clang__)
#include <cxxabi.h>
#endif
#include <typeinfo>
#include <chrono>
#include <map>
#include <cmath>
#include <iostream>
#include <numeric>

namespace {
  // Exit codes. 77 is CTest's conventional "skipped" code (SKIP_RETURN_CODE).
  constexpr int kExitOk = 0;
  constexpr int kExitFailed = 1;
  constexpr int kExitUsage = 2;
  constexpr int kExitSkipped = 77;

  // Tolerance mode (renders from a different build than the baseline's). Measured in S5:
  // Debug vs Release and LTO on vs off stay within -64 dB relative residual and 0.1 dB per
  // band; a real sound change (cutoff, gain, timing, routing) breaks one of the two.
  constexpr double kDefaultToleranceDb = -50.0; // residual RMS relative to the signal
  constexpr double kDefaultBandToleranceDb = 0.25; // third-octave band level change
  constexpr double kSilenceFloorDb = -120.0; // residual below this always passes

  void printUsage() {
    std::cout << "Usage:\n"
                 "  modulith-headless [preset] -o out.wav [-l seconds] [-m C3,E3,G3] [-b bpm] [-i]\n"
                 "  modulith-headless --spec case.json [options]\n"
                 "\n"
                 "Spec options (see src/headless/render_spec.h for the spec format):\n"
                 "  -o, --output <file>          render to .wav (32-bit float) or .flac (24-bit)\n"
                 "  --write-baseline <file.flac> write a golden baseline (+ .json sidecar)\n"
                 "  --compare <file.flac>        compare against a baseline; exit 1 on failure,\n"
                 "                               77 if the baseline does not exist\n"
                 "  --compare-mode <mode>        auto (default): exact if this binary has the\n"
                 "                               baseline's build fingerprint, else tolerance;\n"
                 "                               or exact / tolerance\n"
                 "  --tolerance-db <dB>          max residual RMS relative to the signal\n"
                 "                               (default -50)\n"
                 "  --band-tolerance-db <dB>     max third-octave band change (default 0.25)\n"
                 "  --build-info                 print this binary's build fingerprint\n"
                 "  --rt-check                   run the host audio path (processHostBlock) with\n"
                 "                               the events as MIDI; aborts on real-time\n"
                 "                               violations in rtsan builds\n"
                 "  --roundtrip                  save -> load -> save must match, and render\n"
                 "                               identically\n"
                 "  --bench <N>                  time N renders (after one warm-up); print JSON\n"
                 "  --bench-out <file.json>      also write the benchmark JSON to a file\n"
                 "  --bench-load <N>             time preset loading by phase (median of N)\n"
                 "  --profile                    time per processor type (MODULITH_PROFILE builds)\n"
                 "  --dump-state <file>          write the resulting preset JSON\n";
  }
} // namespace

String getArgumentValue(int argc, const char* argv[], const String& flag, const String& full_flag) {
  for (int i = 0; i < argc - 1; ++i) {
    std::string arg = argv[i];
    if (arg == flag || arg == full_flag)
      return argv[i + 1];
  }

  return "";
}

bool hasFlag(int argc, const char* argv[], const String& flag, const String& full_flag) {
  for (int i = 0; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == flag || arg == full_flag)
      return true;
  }

  return false;
}

File getFileArgument(int argc, const char* argv[], const String& flag, const String& full_flag) {
  String value = getArgumentValue(argc, argv, flag, full_flag);
  if (value.isEmpty())
    return File();
  return File::getCurrentWorkingDirectory().getChildFile(value);
}

float getRenderLength(int argc, const char* argv[]) {
  static constexpr float kDefaultRenderLength = 5.0f;
  static constexpr float kMaxRenderLength = 15.0f;

  String string_length = getArgumentValue(argc, argv, "-l", "--length");
  float length = kDefaultRenderLength;
  if (string_length.isEmpty())
    return kDefaultRenderLength;

  float float_val = string_length.getFloatValue();
  if (float_val > 0.0f)
    length = std::min(float_val, kMaxRenderLength);

  return length;
}

std::vector<int> getRenderMidiNotes(int argc, const char* argv[]) {
  static constexpr int kDefaultMidiNote = 48;

  String string_midi = getArgumentValue(argc, argv, "-m", "--midi");
  std::vector<int> midi_notes;
  if (!string_midi.isEmpty()) {
    StringArray midi_tokens;
    midi_tokens.addTokens(string_midi, ",", "");

    for (const String& midi_token : midi_tokens) {
      int midi = Tuning::noteToMidiKey(midi_token);
      if (midi >= 0)
        midi_notes.push_back(midi);
    }
  }

  if (midi_notes.empty())
    midi_notes.push_back(kDefaultMidiNote);

  return midi_notes;
}

float getRenderBpm(int argc, const char* argv[]) {
  static constexpr float kDefaultBpm = 120.0f;
  static constexpr float kMinBpm = 5.0f;
  static constexpr float kMaxBpm = 900.0f;

  String string_length = getArgumentValue(argc, argv, "-b", "--bpm");
  float bpm = kDefaultBpm;
  if (string_length.isEmpty())
    return kDefaultBpm;

  bpm = std::min(string_length.getFloatValue(), kMaxBpm);
  return std::max(bpm, kMinBpm);
}

void doRenderToFile(HeadlessSynth& headless_synth, int argc, const char* argv[]) {
  String string_output_file = getArgumentValue(argc, argv, "-o", "--output");
  bool render_images = hasFlag(argc, argv, "-i", "--render-images");

  if (string_output_file.isEmpty())
    return;

  if (!string_output_file.startsWith("/"))
    string_output_file = "./" + string_output_file;

  File output_file(string_output_file);
  if (!output_file.hasWriteAccess()) {
    std::cout << "Error: Don't have permission to write output file." << newLine;
    return;
  }

  float length = getRenderLength(argc, argv);
  float bpm = getRenderBpm(argc, argv);
  std::vector<int> midi_notes = getRenderMidiNotes(argc, argv);

  headless_synth.renderAudioToFile(output_file, length, bpm, midi_notes, render_images);
}

bool loadFromCommandLine(HeadlessSynth& synth, const String& command_line) {
  String file_path = command_line;
  if (file_path[0] == '"' && file_path[file_path.length() - 1] == '"')
    file_path = command_line.substring(1, command_line.length() - 1);
  File file = File::getCurrentWorkingDirectory().getChildFile(file_path);
  if (!file.exists())
    return false;

  std::string error;
  synth.loadFromFile(file, error);
  return true;
}

namespace {
  using namespace modulith::headless;

  // Every render of a spec starts from a fresh synth with the random seed counter reset,
  // so renders are reproducible within and across processes.
  AudioBuffer<float> renderFresh(const RenderSpec& spec, json* state_out = nullptr, BlockTiming* timing = nullptr) {
    resetRandomSeed(spec.seed);
    if (!spec.patch.is_null()) {
      if (state_out)
        *state_out = spec.patch;
      return renderPatch(spec, timing);
    }
    auto synth = std::make_unique<OfflineSynth>();
    applySpec(*synth, spec);
    if (state_out)
      *state_out = synth->saveState();
    return render(*synth, spec, timing);
  }

  AudioBuffer<float> renderFromState(const RenderSpec& spec, const json& state, json* state_out) {
    resetRandomSeed(spec.seed);
    auto synth = std::make_unique<OfflineSynth>();
    synth->loadInitPreset();
    if (!synth->loadState(state))
      throw std::runtime_error("saved state was rejected on reload");
    *state_out = synth->saveState();
    return render(*synth, spec);
  }

  int runRoundtrip(const RenderSpec& spec) {
    json saved;
    AudioBuffer<float> direct = renderFresh(spec, &saved);

    // Two identical renders in one process must match, or the comparison below is
    // meaningless (state leaking between synth instances).
    AudioBuffer<float> repeat = renderFresh(spec);
    if (hashAudio(repeat) != hashAudio(direct)) {
      CompareResult diff = compare(repeat, direct, hashAudio(direct), spec.sample_rate);
      std::cout << "FAIL " << spec.name << ": a second render in the same process differs (residual "
                << diff.residual_rms_db << " dBFS)\n";
      return kExitFailed;
    }

    // Through text, as a preset file would be.
    json reparsed = json::parse(saved.dump());
    json resaved;
    AudioBuffer<float> reloaded = renderFromState(spec, reparsed, &resaved);

    bool ok = true;
    if (resaved != saved) {
      ok = false;
      json patch = json::diff(saved, resaved);
      std::cout << "FAIL " << spec.name << ": state changed after save -> load -> save (" << patch.size()
                << " differences)\n";
      for (size_t i = 0; i < std::min<size_t>(patch.size(), 10); ++i)
        std::cout << "  " << patch[i].dump() << "\n";
    }

    uint64_t direct_hash = hashAudio(direct);
    uint64_t reloaded_hash = hashAudio(reloaded);
    if (direct_hash != reloaded_hash) {
      ok = false;
      CompareResult diff = compare(reloaded, direct, direct_hash, spec.sample_rate);
      std::cout << "FAIL " << spec.name << ": reloaded preset renders differently (residual " << diff.residual_rms_db
                << " dBFS, peak " << diff.residual_peak << ")\n";
    }

    if (ok)
      std::cout << "PASS " << spec.name << ": round trip is lossless (" << hashToString(direct_hash) << ")\n";
    return ok ? kExitOk : kExitFailed;
  }

  // Engine v2: save -> load -> save is identical, and two renders in one process match.
  int runPatchRoundtrip(const RenderSpec& spec) {
    modulith::patch::Patch parsed;
    std::string error;
    if (!modulith::patch::fromJson(spec.patch, parsed, &error)) {
      std::cout << "FAIL " << spec.name << ": " << error << "\n";
      return kExitFailed;
    }
    json saved = modulith::patch::toJson(parsed);
    modulith::patch::Patch reloaded;
    if (!modulith::patch::fromJson(saved, reloaded, &error) || modulith::patch::toJson(reloaded) != saved) {
      std::cout << "FAIL " << spec.name << ": format 3 save -> load -> save changed the patch\n";
      return kExitFailed;
    }
    RenderSpec resaved = spec;
    resaved.patch = saved;
    uint64_t first = hashAudio(renderFresh(spec));
    uint64_t second = hashAudio(renderFresh(resaved));
    bool ok = first == second;
    std::cout << (ok ? "PASS " : "FAIL ") << spec.name << ": patch round trip "
              << (ok ? "renders identically" : "renders differently") << "\n";
    return ok ? kExitOk : kExitFailed;
  }

  int runCompare(const RenderSpec& spec, const AudioBuffer<float>& audio, const File& baseline_file, int argc,
                 const char* argv[]) {
    if (!baseline_file.existsAsFile()) {
      std::cout << "SKIP " << spec.name << ": no baseline at " << baseline_file.getFullPathName() << "\n";
      return kExitSkipped;
    }
    Baseline baseline;
    String error;
    if (!readBaseline(baseline_file, baseline, error)) {
      std::cout << "FAIL " << spec.name << ": " << error << "\n";
      return kExitFailed;
    }

    String tolerance_arg = getArgumentValue(argc, argv, "--tolerance-db", "--tolerance-db");
    String band_arg = getArgumentValue(argc, argv, "--band-tolerance-db", "--band-tolerance-db");
    String mode = getArgumentValue(argc, argv, "--compare-mode", "--compare-mode");
    double tolerance_db = tolerance_arg.isEmpty() ? kDefaultToleranceDb : tolerance_arg.getDoubleValue();
    double band_tolerance_db = band_arg.isEmpty() ? kDefaultBandToleranceDb : band_arg.getDoubleValue();
    if (mode.isEmpty() || mode == "auto")
      mode = baseline.build == buildFingerprint() ? "exact" : "tolerance";
    if (mode != "exact" && mode != "tolerance") {
      std::cerr << "Error: unknown --compare-mode " << mode << std::endl;
      return kExitUsage;
    }

    CompareResult result = compare(audio, baseline.audio, baseline.hash, spec.sample_rate);
    if (!result.length_matches) {
      std::cout << "FAIL " << spec.name << ": length differs (" << audio.getNumSamples() << " vs "
                << baseline.audio.getNumSamples() << " samples)\n";
      return kExitFailed;
    }

    double relative_db = result.residual_rms_db - result.reference_rms_db;
    bool within = result.residual_rms_db <= kSilenceFloorDb ||
        (relative_db <= tolerance_db && result.max_band_delta_db <= band_tolerance_db);
    bool ok = result.bit_exact || (mode == "tolerance" && within);

    std::cout << (ok ? "PASS " : "FAIL ") << spec.name << " [" << mode
              << "]: " << (result.bit_exact ? "bit-exact" : "not bit-exact") << "; residual " << result.residual_rms_db
              << " dBFS = " << relative_db << " dB re signal (limit " << tolerance_db << "), peak diff "
              << result.residual_peak << ", band delta " << result.max_band_delta_db << " dB at "
              << result.max_band_frequency << " Hz (limit " << band_tolerance_db << ")\n";
    if (!ok && mode == "exact")
      std::cout << "  Same build as the baseline, so output must be bit-exact. If the change is "
                   "intended, regenerate with the golden-update target; for float-reordering "
                   "optimizations, check with --compare-mode tolerance.\n";
    return ok ? kExitOk : kExitFailed;
  }

  double percentile(std::vector<double> values, double fraction) {
    if (values.empty())
      return 0.0;
    std::sort(values.begin(), values.end());
    size_t index = static_cast<size_t>(std::ceil(fraction * values.size())) - 1;
    return values[std::min(index, values.size() - 1)];
  }

  int runBench(const RenderSpec& spec, int iterations, const File& out_file) {
    BlockTiming timing;
    renderFresh(spec, nullptr, &timing); // warm-up: caches, lazy tables

    std::vector<double> blocks;
    std::vector<double> iteration_means;
    double total_seconds = 0.0;
    for (int i = 0; i < iterations; ++i) {
      renderFresh(spec, nullptr, &timing);
      double seconds = std::accumulate(timing.block_seconds.begin(), timing.block_seconds.end(), 0.0);
      blocks.insert(blocks.end(), timing.block_seconds.begin(), timing.block_seconds.end());
      iteration_means.push_back(seconds / std::max<size_t>(1, timing.block_seconds.size()));
      total_seconds += seconds;
    }

    double mean = blocks.empty() ? 0.0 : total_seconds / blocks.size();
    double block_duration = static_cast<double>(spec.block_size) / spec.sample_rate;
    double audio_seconds = spec.length * iterations;
    double max_block = blocks.empty() ? 0.0 : *std::max_element(blocks.begin(), blocks.end());

    json result;
    result["spec"] = spec.name;
    result["sample_rate"] = spec.sample_rate;
    result["block_size"] = spec.block_size;
    result["iterations"] = iterations;
    result["blocks"] = blocks.size();
    result["mean_us"] = mean * 1e6;
    // Least-disturbed run: the most stable number for regression checks on a busy machine.
    result["best_mean_us"] = *std::min_element(iteration_means.begin(), iteration_means.end()) * 1e6;
    result["p50_us"] = percentile(blocks, 0.50) * 1e6;
    result["p99_us"] = percentile(blocks, 0.99) * 1e6;
    result["max_us"] = max_block * 1e6;
    result["cpu_pct"] = audio_seconds > 0.0 ? 100.0 * total_seconds / audio_seconds : 0.0;
    result["worst_block_pct"] = 100.0 * max_block / block_duration;
    result["build"] = buildFingerprint().toStdString();

    std::string text = result.dump(2);
    std::cout << text << std::endl;
    if (out_file != File() && !out_file.replaceWithText(String(text) + "\n")) {
      std::cerr << "Error: could not write " << out_file.getFullPathName() << std::endl;
      return kExitFailed;
    }
    return kExitOk;
  }

  // Preset load time by phase (P3): the steps PresetSerializer::jsonToState runs, timed
  // separately on the spec's preset, N times. Parse time is measured from the JSON text.
  int runBenchLoad(const RenderSpec& spec, int iterations) {
    using Clock = std::chrono::steady_clock;
    resetRandomSeed(spec.seed);
    auto synth = std::make_unique<OfflineSynth>();
    applySpec(*synth, spec);
    const json state = synth->saveState();
    const std::string text = state.dump();

    const char* phases[] = { "parse",  "migrate",    "controls", "modulations",
                             "sample", "wavetables", "lfos",     "oversampling" };
    constexpr int kNumPhases = 8;
    std::vector<std::vector<double>> times(kNumPhases);
    std::map<std::string, String> save_info;
    for (int i = 0; i < iterations; ++i) {
      double t[kNumPhases];
      auto start = Clock::now();
      auto lap = [&](int phase) {
        auto now = Clock::now();
        t[phase] = std::chrono::duration<double, std::milli>(now - start).count();
        start = now;
      };
      json data = json::parse(text);
      PresetSerializer::flattenControls(data);
      lap(0);
      data = PresetMigrations::migrate(data);
      lap(1);
      json& settings = data["settings"];
      PresetSerializer::loadControls(synth.get(), settings);
      lap(2);
      PresetSerializer::loadModulations(synth.get(), settings["modulations"]);
      lap(3);
      PresetSerializer::loadSample(synth.get(), settings["sample"]);
      lap(4);
      PresetSerializer::loadWavetables(synth.get(), settings["wavetables"]);
      lap(5);
      PresetSerializer::loadLfos(synth.get(), settings["lfos"]);
      lap(6);
      synth->checkOversampling();
      lap(7);
      for (int phase = 0; phase < kNumPhases; ++phase)
        times[phase].push_back(t[phase]);
    }

    json result;
    result["spec"] = spec.name;
    result["iterations"] = iterations;
    result["preset_bytes"] = text.size();
    double total = 0.0;
    for (int phase = 0; phase < kNumPhases; ++phase) {
      double median = percentile(times[phase], 0.5);
      result["median_ms"][phases[phase]] = median;
      total += median;
    }
    result["median_ms"]["total"] = total;
    std::cout << result.dump(2) << std::endl;
    return kExitOk;
  }

#if MODULITH_PROFILE
  std::string demangle(const char* name) {
#if defined(__GNUC__) || defined(__clang__)
    int status = 0;
    char* demangled = abi::__cxa_demangle(name, nullptr, nullptr, &status);
    if (status == 0 && demangled) {
      std::string result(demangled);
      std::free(demangled);
      return result;
    }
#endif
    return name;
  }
#endif

  // Per-processor-type time for one render of the spec (MODULITH_PROFILE builds).
  int runProfile(const RenderSpec& spec) {
#if MODULITH_PROFILE
    resetRandomSeed(spec.seed);
    auto synth = std::make_unique<OfflineSynth>();
    applySpec(*synth, spec);
    render(*synth, spec);

    struct Totals {
        double nanoseconds = 0.0;
        int instances = 0;
    };
    std::map<std::string, Totals> by_type;
    synth->getEngine()->visitProfiled([&](const modulith::Processor& processor, int) {
      Totals& totals = by_type[demangle(typeid(processor).name())];
      totals.nanoseconds += static_cast<double>(processor.profileNanoseconds());
      totals.instances++;
    });

    // Inclusive: a module's time includes the processors it runs, so rows overlap (the
    // engine and voice handler contain nearly everything). See docs/profiling.md.
    double audio_seconds = spec.length + 1.0; // includes the one-second pre-roll
    std::vector<std::pair<std::string, Totals>> rows(by_type.begin(), by_type.end());
    std::sort(rows.begin(), rows.end(),
              [](const auto& a, const auto& b) { return a.second.nanoseconds > b.second.nanoseconds; });
    std::cout << "Processor time for " << spec.name << ", inclusive, as % of real time (" << audio_seconds
              << " s of audio)\n";
    std::cout << String("incl %").paddedLeft(' ', 8) << "  instances  type\n";
    for (size_t i = 0; i < rows.size() && i < 30; ++i) {
      const Totals& totals = rows[i].second;
      std::cout << String(100.0 * totals.nanoseconds * 1e-9 / audio_seconds, 3).paddedLeft(' ', 8)
                << String(totals.instances).paddedLeft(' ', 11) << "  " << rows[i].first << "\n";
    }
    return kExitOk;
#else
    std::cerr << "Error: --profile needs a build with -DMODULITH_PROFILE=ON (see docs/profiling.md)\n";
    UNUSED(spec);
    return kExitUsage;
#endif
  }

  int runSpec(int argc, const char* argv[]) {
    RenderSpec spec = loadSpec(getFileArgument(argc, argv, "--spec", "--spec"));

    if (hasFlag(argc, argv, "--roundtrip", "--roundtrip"))
      return spec.patch.is_null() ? runRoundtrip(spec) : runPatchRoundtrip(spec);

    if (hasFlag(argc, argv, "--rt-check", "--rt-check") && !spec.patch.is_null()) {
      resetRandomSeed(spec.seed);
      int blocks = renderPatchThroughHost(spec);
#ifdef MODULITH_RTSAN
      std::cout << "PASS " << spec.name << ": " << blocks << " host blocks, no real-time violations\n";
#else
      std::cout << "PASS " << spec.name << ": " << blocks << " host blocks (not a RealtimeSanitizer build)\n";
#endif
      return kExitOk;
    }

    if (hasFlag(argc, argv, "--rt-check", "--rt-check")) {
      resetRandomSeed(spec.seed);
      auto synth = std::make_unique<OfflineSynth>();
      applySpec(*synth, spec);
      int blocks = renderThroughHost(*synth, spec);
#ifdef MODULITH_RTSAN
      std::cout << "PASS " << spec.name << ": " << blocks << " host blocks, no real-time violations\n";
#else
      std::cout << "PASS " << spec.name << ": " << blocks << " host blocks (not a RealtimeSanitizer build, "
                << "so nothing was checked; use the rtsan preset)\n";
#endif
      return kExitOk;
    }

    if (hasFlag(argc, argv, "--profile", "--profile"))
      return runProfile(spec);

    String bench_load = getArgumentValue(argc, argv, "--bench-load", "--bench-load");
    if (bench_load.isNotEmpty())
      return runBenchLoad(spec, std::max(1, bench_load.getIntValue()));

    String bench = getArgumentValue(argc, argv, "--bench", "--bench");
    if (bench.isNotEmpty())
      return runBench(spec, std::max(1, bench.getIntValue()),
                      getFileArgument(argc, argv, "--bench-out", "--bench-out"));

    json state;
    AudioBuffer<float> audio = renderFresh(spec, &state);
    int exit_code = kExitOk;

    File dump_file = getFileArgument(argc, argv, "--dump-state", "--dump-state");
    if (dump_file != File() && !dump_file.replaceWithText(String(state.dump(2)) + "\n")) {
      std::cerr << "Error: could not write " << dump_file.getFullPathName() << std::endl;
      exit_code = kExitFailed;
    }

    File output_file = getFileArgument(argc, argv, "-o", "--output");
    if (output_file != File() && !writeAudioFile(output_file, audio, spec.sample_rate)) {
      std::cerr << "Error: could not write " << output_file.getFullPathName() << std::endl;
      exit_code = kExitFailed;
    }

    File baseline_out = getFileArgument(argc, argv, "--write-baseline", "--write-baseline");
    if (baseline_out != File()) {
      if (writeBaseline(baseline_out, audio, spec))
        std::cout << "Wrote " << baseline_out.getFullPathName() << " (" << hashToString(hashAudio(audio)) << ")\n";
      else
        exit_code = kExitFailed;
    }

    File compare_file = getFileArgument(argc, argv, "--compare", "--compare");
    if (compare_file != File())
      exit_code = std::max(exit_code, runCompare(spec, audio, compare_file, argc, argv));

    return exit_code;
  }
} // namespace

int main(int argc, const char* argv[]) {
  if (hasFlag(argc, argv, "-h", "--help")) {
    printUsage();
    return kExitOk;
  }

  if (hasFlag(argc, argv, "--build-info", "--build-info")) {
    std::cout << modulith::headless::buildFingerprint() << std::endl;
    return kExitOk;
  }

  if (hasFlag(argc, argv, "--spec", "--spec")) {
    try {
      return runSpec(argc, argv);
    }
    catch (const std::exception& e) {
      std::cerr << "Error: " << e.what() << std::endl;
      return kExitUsage;
    }
  }

  HeadlessSynth headless_synth;

  bool last_arg_was_option = false;
  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg != "" && arg[0] != '-' && !last_arg_was_option && loadFromCommandLine(headless_synth, arg))
      break;

    last_arg_was_option = arg[0] == '-' && arg != "--headless";
  }

  doRenderToFile(headless_synth, argc, argv);
  return kExitOk;
}
