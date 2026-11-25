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
#include "patch.h"
#include "render_spec.h"
#include "audition.h"
#include "engine_host.h"
#include "vital_import.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>

using namespace modulith::headless;
using json = nlohmann::json;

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
                 "  modulith-headless --spec case.json [options]\n"
                 "\n"
                 "A spec renders a format 3 patch with note events (see render_spec.h).\n"
                 "  -o, --output <file>          render to .wav (32-bit float) or .flac (24-bit)\n"
                 "  --write-baseline <file.flac> write a golden baseline (+ .json sidecar)\n"
                 "  --compare <file.flac>        compare against a baseline; exit 1 on failure,\n"
                 "                               77 when the baseline is missing\n"
                 "  --compare-mode <mode>        auto (default): exact if this binary has the\n"
                 "                               baseline's build fingerprint, else tolerance\n"
                 "  --tolerance-db <dB>          tolerance mode: max residual relative to the signal\n"
                 "  --band-tolerance-db <dB>     tolerance mode: max third-octave band change\n"
                 "  --roundtrip                  save -> load -> save must match and render identically\n"
                 "  --rt-check                   run the host audio path (in rtsan builds, any\n"
                 "                               allocation, lock or blocking call aborts)\n"
                 "  --bench <N>                  time N renders (after one warm-up); print JSON\n"
                 "  --bench-out <file.json>      also write the benchmark JSON to a file\n"
                 "  --dump-state <file.json>     write the patch as rendered\n"
                 "  --build-info                 print this binary's build fingerprint\n"
                 "\n"
                 "  modulith-headless --import-vital <folder> --import-out <folder> [--check] [--import-replace]\n"
                 "converts the .vital presets under a folder (subfolders kept); --check plays a\n"
                 "chord through each converted patch and reports silent or broken ones.\n"
                 "\n"
                 "  modulith-headless --import-wavetables <folder> --import-out <folder> [--import-replace]\n"
                 "copies the wavetables under a folder (subfolders kept) as .modtable files.\n"
                 "\n"
                 "  modulith-headless --audition factory|fm6-voices|<folder> [--audition-out <folder>] [--phrase keys|bass|lead|pad|pluck]\n"
                 "plays each preset (the built-in factory set, or a folder's) a phrase suited to it, writes\n"
                 "WAVs to listen to and reports loudness, peak, tail and CPU; exits 1 on any problem.\n";
  }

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

  AudioBuffer<float> renderFresh(const RenderSpec& spec, json* state_out = nullptr, BlockTiming* timing = nullptr) {
    resetRandomSeed(spec.seed);
    if (state_out)
      *state_out = spec.patch;
    return renderPatch(spec, timing);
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

  int runSpec(int argc, const char* argv[]) {
    RenderSpec spec = loadSpec(getFileArgument(argc, argv, "--spec", "--spec"));

    if (hasFlag(argc, argv, "--roundtrip", "--roundtrip"))
      return runPatchRoundtrip(spec);

    if (hasFlag(argc, argv, "--rt-check", "--rt-check")) {
      resetRandomSeed(spec.seed);
      int blocks = renderPatchThroughHost(spec);
#ifdef MODULITH_RTSAN
      std::cout << "PASS " << spec.name << ": " << blocks << " host blocks, no real-time violations\n";
#else
      std::cout << "PASS " << spec.name << ": " << blocks << " host blocks (not a RealtimeSanitizer build)\n";
#endif
      return kExitOk;
    }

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

namespace {
  // Plays a chord through a patch: true when it sounds and stays finite.
  bool checkPatch(const json& data, std::string& problem) {
    modulith::patch::EngineHost host(0);
    if (!host.editor().loadJson(data)) {
      problem = "rejected: " + host.editor().lastError();
      return false;
    }
    host.prepare(48000.0);
    host.idle();
    AudioBuffer<float> buffer(2, 512);
    double energy = 0.0;
    for (int block = 0; block < 120; ++block) {
      MidiBuffer midi;
      if (block == 0)
        for (int note : { 48, 55, 60, 64 })
          midi.addEvent(MidiMessage::noteOn(1, note, 0.8f), 0);
      if (block == 80)
        for (int note : { 48, 55, 60, 64 })
          midi.addEvent(MidiMessage::noteOff(1, note), 0);
      host.processBlock(buffer, midi);
      for (int c = 0; c < 2; ++c) {
        for (int i = 0; i < 512; ++i) {
          float sample = buffer.getSample(c, i);
          if (!std::isfinite(sample)) {
            problem = "non-finite output";
            return false;
          }
          energy += sample * sample;
        }
      }
    }
    if (energy < 1e-6) {
      problem = "silent";
      return false;
    }
    return true;
  }

  int runImport(int argc, const char* argv[]) {
    File source = getFileArgument(argc, argv, "--import-vital", "--import-vital");
    File destination = getFileArgument(argc, argv, "--import-out", "--import-out");
    if (!source.isDirectory() || destination == File()) {
      std::cerr << "--import-vital needs a folder and --import-out a destination folder\n";
      return kExitUsage;
    }
    modulith::patch::VitalImportSummary summary = modulith::patch::importVitalFolder(
        source, destination, nullptr, hasFlag(argc, argv, "--import-replace", "--import-replace"));
    std::cout << "converted " << summary.converted << ", up to date " << summary.skipped << ", failed "
              << summary.failures.size() << std::endl;
    for (const std::string& failure : summary.failures)
      std::cout << "  FAILED " << failure << std::endl;
    int exit_code = summary.failures.empty() ? kExitOk : 1;
    if (hasFlag(argc, argv, "--check", "--check")) {
      int checked = 0;
      for (const File& file : destination.findChildFiles(File::findFiles, true, "*.modulith")) {
        std::string problem;
        ++checked;
        if (!checkPatch(json::parse(file.loadFileAsString().toStdString()), problem)) {
          std::cout << "  CHECK " << file.getRelativePathFrom(destination) << ": " << problem << std::endl;
          exit_code = 1;
        }
      }
      std::cout << "checked " << checked << " patches" << std::endl;
    }
    return exit_code;
  }
} // namespace

int main(int argc, const char* argv[]) {
  if (hasFlag(argc, argv, "--audition", "--audition")) {
    try {
      return modulith::headless::runAudition(argc, argv);
    }
    catch (const std::exception& e) {
      std::cerr << "Error: " << e.what() << std::endl;
      return kExitUsage;
    }
  }
  if (hasFlag(argc, argv, "--import-vital", "--import-vital")) {
    return runImport(argc, argv);
  }
  if (hasFlag(argc, argv, "--import-wavetables", "--import-wavetables")) {
    File source = getFileArgument(argc, argv, "--import-wavetables", "--import-wavetables");
    File destination = getFileArgument(argc, argv, "--import-out", "--import-out");
    if (!source.isDirectory() || destination == File()) {
      std::cerr << "--import-wavetables needs a folder and --import-out a destination folder\n";
      return kExitUsage;
    }
    modulith::patch::VitalImportSummary summary = modulith::patch::importWavetableFolder(
        source, destination, hasFlag(argc, argv, "--import-replace", "--import-replace"));
    std::cout << "imported " << summary.converted << ", already there " << summary.skipped << ", failed "
              << summary.failures.size() << std::endl;
    for (const std::string& failure : summary.failures)
      std::cout << "  FAILED " << failure << std::endl;
    return summary.failures.empty() ? kExitOk : 1;
  }
  if (hasFlag(argc, argv, "-h", "--help") ||
      !hasFlag(argc, argv, "--spec", "--spec") && !hasFlag(argc, argv, "--build-info", "--build-info")) {
    printUsage();
    return hasFlag(argc, argv, "-h", "--help") ? kExitOk : kExitUsage;
  }
  if (hasFlag(argc, argv, "--build-info", "--build-info")) {
    std::cout << buildFingerprint() << std::endl;
    return kExitOk;
  }
  try {
    return runSpec(argc, argv);
  }
  catch (const std::exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return kExitUsage;
  }
}
