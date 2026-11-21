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

#include "render_spec.h"

#include "effect_rack.h"
#include "engine_host.h"
#include "patch.h"
#include "sound_engine.h"
#include "synth_oscillator.h"
#include "tuning.h"
#include "utils.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <stdexcept>

#ifdef MODULITH_RTSAN
#include <sanitizer/rtsan_interface.h>
#endif

namespace modulith::headless {

  namespace {
    constexpr double kMinLength = 0.05;
    constexpr double kMaxLength = 30.0;
    constexpr int kMinSampleRate = 8000;
    constexpr int kMaxSampleRate = 192000;
    constexpr int kMaxBlockSize = 8192;

    // Baselines are stored at this gain so engine output above 0 dBFS survives the integer
    // FLAC format. 24 bits at -18 dB still leaves quantization noise near -130 dBFS.
    constexpr float kBaselineScale = 0.125f;

    [[noreturn]] void fail(const std::string& message) {
      throw std::runtime_error(message);
    }

    int parseNote(const json& value, const std::string& context) {
      if (value.is_number_integer()) {
        int note = value.get<int>();
        if (note < 0 || note > 127)
          fail(context + ": MIDI note out of range: " + std::to_string(note));
        return note;
      }
      if (value.is_string()) {
        std::string text = value.get<std::string>();
        int note = Tuning::noteToMidiKey(text);
        if (note < 0 || note > 127)
          fail(context + ": unknown note name: " + text);
        return note;
      }
      fail(context + ": note must be a MIDI number or a note name");
    }

    RenderEvent parseEvent(const json& data, int index) {
      std::string context = "render.events[" + std::to_string(index) + "]";
      if (!data.is_object())
        fail(context + ": must be an object");

      RenderEvent event;
      event.time = data.value("time", 0.0);
      event.channel = data.value("channel", 0);
      if (event.time < 0.0)
        fail(context + ": time must be >= 0");
      if (event.channel < 0 || event.channel > 15)
        fail(context + ": channel must be 0..15");

      std::string type = data.value("type", "");
      if (type == "note_on") {
        event.type = RenderEvent::Type::NoteOn;
        event.note = parseNote(data.at("note"), context);
        event.value = data.value("velocity", 0.7f);
      }
      else if (type == "note_off") {
        event.type = RenderEvent::Type::NoteOff;
        event.note = parseNote(data.at("note"), context);
        event.value = data.value("velocity", 0.5f);
      }
      else if (type == "mod_wheel") {
        event.type = RenderEvent::Type::ModWheel;
        event.value = data.at("value").get<float>();
      }
      else if (type == "pitch_bend") {
        event.type = RenderEvent::Type::PitchBend;
        event.value = data.at("value").get<float>();
      }
      else if (type == "aftertouch") {
        event.type = RenderEvent::Type::Aftertouch;
        event.note = parseNote(data.at("note"), context);
        event.value = data.at("value").get<float>();
      }
      else if (type == "channel_pressure") {
        event.type = RenderEvent::Type::ChannelPressure;
        event.value = data.at("value").get<float>();
      }
      else if (type == "slide") {
        event.type = RenderEvent::Type::Slide;
        event.value = data.at("value").get<float>();
      }
      else if (type == "sustain") {
        event.type = RenderEvent::Type::Sustain;
        event.value = data.at("value").get<float>();
      }
      else if (type == "param") {
        event.type = RenderEvent::Type::Param;
        event.name = data.at("name").get<std::string>();
        event.value = data.at("value").get<float>();
      }
      else {
        fail(context + ": unknown event type '" + type + "'");
      }
      return event;
    }

    void dispatch(OfflineSynth& synth, const RenderEvent& event, int sample_offset) {
      SoundEngine* engine = synth.getEngine();
      switch (event.type) {
        case RenderEvent::Type::NoteOn: engine->noteOn(event.note, event.value, sample_offset, event.channel); break;
        case RenderEvent::Type::NoteOff: engine->noteOff(event.note, event.value, sample_offset, event.channel); break;
        case RenderEvent::Type::ModWheel: engine->setModWheel(event.value, event.channel); break;
        case RenderEvent::Type::PitchBend: engine->setPitchWheel(event.value, event.channel); break;
        case RenderEvent::Type::Aftertouch:
          engine->setAftertouch(static_cast<mono_float>(event.note), event.value, sample_offset, event.channel);
          break;
        case RenderEvent::Type::ChannelPressure:
          engine->setChannelAftertouch(event.channel, event.value, sample_offset);
          break;
        case RenderEvent::Type::Slide: engine->setChannelSlide(event.channel, event.value, sample_offset); break;
        case RenderEvent::Type::Sustain:
          if (event.value >= 0.5f)
            engine->sustainOn(event.channel);
          else
            engine->sustainOff(sample_offset, event.channel);
          break;
        case RenderEvent::Type::Param: synth.getControls()[event.name]->set(event.value); break;
      }
    }

    double toDb(double linear) {
      return 20.0 * std::log10(std::max(linear, 1e-10));
    }

    double rms(const AudioBuffer<float>& audio) {
      double sum = 0.0;
      for (int c = 0; c < audio.getNumChannels(); ++c) {
        const float* data = audio.getReadPointer(c);
        for (int i = 0; i < audio.getNumSamples(); ++i)
          sum += static_cast<double>(data[i]) * data[i];
      }
      double count = static_cast<double>(audio.getNumChannels()) * audio.getNumSamples();
      return count > 0.0 ? std::sqrt(sum / count) : 0.0;
    }

    // Average power per third-octave band (20 Hz .. Nyquist) of the channel sum.
    std::vector<std::pair<double, double>> bandLevels(const AudioBuffer<float>& audio, int sample_rate) {
      constexpr int kOrder = 12;
      constexpr int kSize = 1 << kOrder;
      constexpr int kHop = kSize / 2;

      dsp::FFT fft(kOrder);
      dsp::WindowingFunction<float> window(kSize, dsp::WindowingFunction<float>::hann, false);
      std::vector<double> power(kSize / 2 + 1, 0.0);
      std::vector<float> frame(2 * kSize);

      int num_samples = audio.getNumSamples();
      int frames = 0;
      for (int start = 0; start == 0 || start + kSize <= num_samples; start += kHop) {
        std::fill(frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < kSize && start + i < num_samples; ++i) {
          float sum = 0.0f;
          for (int c = 0; c < audio.getNumChannels(); ++c)
            sum += audio.getSample(c, start + i);
          frame[i] = sum;
        }
        window.multiplyWithWindowingTable(frame.data(), kSize);
        fft.performFrequencyOnlyForwardTransform(frame.data(), true);
        for (int bin = 0; bin <= kSize / 2; ++bin)
          power[bin] += static_cast<double>(frame[bin]) * frame[bin];
        frames++;
      }

      std::vector<std::pair<double, double>> levels;
      double bin_hz = static_cast<double>(sample_rate) / kSize;
      double nyquist = sample_rate / 2.0;
      for (int k = -17;; ++k) { // 1000 * 2^(-17/3) is about 20 Hz
        double centre = 1000.0 * std::pow(2.0, k / 3.0);
        double low = centre * std::pow(2.0, -1.0 / 6.0);
        double high = centre * std::pow(2.0, 1.0 / 6.0);
        if (high > nyquist)
          break;
        int first = std::max(1, static_cast<int>(std::ceil(low / bin_hz)));
        int last = std::min(kSize / 2, static_cast<int>(std::floor(high / bin_hz)));
        double energy = 0.0;
        for (int bin = first; bin <= last; ++bin)
          energy += power[bin];
        energy /= std::max(frames, 1);
        levels.emplace_back(centre, 10.0 * std::log10(energy + 1e-20));
      }
      return levels;
    }

    File sidecarFor(const File& flac_file) {
      return flac_file.withFileExtension("json");
    }

    std::unique_ptr<AudioFormatWriter> createWriter(AudioFormat& format, const File& file, int sample_rate, int bits,
                                                    bool floating_point) {
      file.deleteFile();
      std::unique_ptr<OutputStream> stream = file.createOutputStream();
      if (stream == nullptr)
        return nullptr;
      auto options = AudioFormatWriterOptions{}
                         .withSampleRate(sample_rate)
                         .withNumChannels(2)
                         .withBitsPerSample(bits)
                         .withSampleFormat(floating_point ? AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                          : AudioFormatWriterOptions::SampleFormat::integral);
      return format.createWriterFor(stream, options);
    }
  } // namespace

  RenderSpec loadSpec(const File& file) {
    if (!file.existsAsFile())
      fail("spec not found: " + file.getFullPathName().toStdString());

    json data;
    try {
      data = json::parse(file.loadFileAsString().toStdString());
    }
    catch (const json::exception& e) {
      fail(file.getFileName().toStdString() + ": invalid JSON: " + e.what());
    }

    RenderSpec spec;
    spec.name = file.getFileNameWithoutExtension().toStdString();
    try {
      spec.description = data.value("description", "");
      if (data.count("preset"))
        spec.preset = file.getParentDirectory().getChildFile(String(data["preset"].get<std::string>()));
      spec.seed = data.value("seed", 0);
      if (data.count("patch")) {
        if (data.count("preset") || data.count("settings") || data.count("modulations") || data.count("effects"))
          fail("a spec with a \"patch\" cannot also have preset, settings, modulations or effects");
        const json& patch = data["patch"];
        if (patch.is_string()) {
          File patch_file = file.getParentDirectory().getChildFile(String(patch.get<std::string>()));
          if (!patch_file.existsAsFile())
            fail("patch not found: " + patch_file.getFullPathName().toStdString());
          spec.patch = json::parse(patch_file.loadFileAsString().toStdString());
        }
        else
          spec.patch = patch;
        spec.mpe_enabled = data.value("mpe_enabled", 0) != 0;
        modulith::patch::Patch parsed;
        std::string error;
        if (!modulith::patch::fromJson(spec.patch, parsed, &error))
          fail("patch: " + error);
      }
      if (data.count("settings"))
        spec.settings = data["settings"];
      if (data.count("modulations"))
        spec.modulations = data["modulations"];
      if (data.count("effects")) {
        for (const json& type : data["effects"]) {
          constants::Effect kind;
          std::string name = type.get<std::string>();
          if (!EffectRack::kindFromTypeName(name, kind))
            fail("unknown effect type in effects: " + name);
          spec.effects.push_back(name);
        }
        if (spec.effects.size() > static_cast<size_t>(EffectRack::kMaxInstances))
          fail("too many effects");
      }
      if (!spec.settings.is_object())
        fail("settings must be an object");
      if (!spec.modulations.is_array())
        fail("modulations must be an array");

      json render = data.value("render", json::object());
      spec.sample_rate = render.value("sample_rate", spec.sample_rate);
      spec.block_size = render.value("block_size", spec.block_size);
      spec.bpm = render.value("bpm", spec.bpm);
      spec.length = render.value("length", spec.length);
      if (spec.sample_rate < kMinSampleRate || spec.sample_rate > kMaxSampleRate)
        fail("render.sample_rate out of range");
      if (spec.block_size < 1 || spec.block_size > kMaxBlockSize)
        fail("render.block_size out of range");
      if (spec.length < kMinLength || spec.length > kMaxLength)
        fail("render.length out of range");

      json events = render.value("events", json::array());
      for (int i = 0; i < static_cast<int>(events.size()); ++i)
        spec.events.push_back(parseEvent(events[i], i));
      std::stable_sort(spec.events.begin(), spec.events.end(),
                       [](const RenderEvent& a, const RenderEvent& b) { return a.time < b.time; });
    }
    catch (const json::exception& e) {
      fail(file.getFileName().toStdString() + ": " + e.what());
    }
    catch (const std::runtime_error& e) {
      fail(file.getFileName().toStdString() + ": " + e.what());
    }
    return spec;
  }

  json applySpec(OfflineSynth& synth, const RenderSpec& spec) {
    if (spec.preset != File()) {
      std::string error;
      if (!synth.loadFromFile(spec.preset, error))
        fail("could not load preset " + spec.preset.getFullPathName().toStdString() + " " + error);
    }
    else {
      synth.loadInitPreset();
    }

    if (!spec.effects.empty()) {
      // Preset format v2 modules + lane; the first of a type keeps the classic id.
      json layout;
      json modules = json::array();
      json chain = json::array();
      std::map<std::string, int> count;
      for (const std::string& type : spec.effects) {
        constants::Effect kind;
        EffectRack::kindFromTypeName(type, kind);
        int number = ++count[type];
        std::string id = EffectRack::classicPrefix(kind);
        if (number > 1)
          id += "_" + std::to_string(number);
        modules.push_back({ { "id", id }, { "type", type } });
        chain.push_back(id);
      }
      layout["modules"] = modules;
      layout["lanes"] = json::array({ { { "id", "master" }, { "chain", chain } } });
      synth.applyEffectLayout(layout);
    }

    json state = synth.saveState();
    PresetSerializer::flattenControls(state); // overrides use engine control names
    json& settings = state["settings"];

    for (auto it = spec.settings.begin(); it != spec.settings.end(); ++it) {
      const std::string& key = it.key();
      const json& value = it.value();
      bool structured = key == "modulations" || key == "wavetables" || key == "lfos" || key == "sample";
      if (!structured && !settings.count(key))
        fail("unknown control in settings: " + key);
      settings[key] = value;
    }

    json& modulations = settings["modulations"];
    size_t slot = 0;
    for (const json& modulation : spec.modulations) {
      std::string source = modulation.at("source").get<std::string>();
      std::string destination = modulation.at("destination").get<std::string>();
      if (synth.getEngine()->getModulationSource(source) == nullptr)
        fail("unknown modulation source: " + source);
      if (synth.getEngine()->getMonoModulationDestination(destination) == nullptr)
        fail("unknown modulation destination: " + destination);

      while (slot < modulations.size() && !modulations[slot].value("source", std::string()).empty())
        slot++;
      if (slot >= modulations.size())
        fail("too many modulations");

      modulations[slot]["source"] = source;
      modulations[slot]["destination"] = destination;
      if (modulation.count("line_mapping"))
        modulations[slot]["line_mapping"] = modulation["line_mapping"];

      std::string prefix = "modulation_" + std::to_string(slot + 1) + "_";
      for (const char* field : { "amount", "bipolar", "stereo", "power", "bypass" }) {
        if (!modulation.count(field))
          continue;
        if (!settings.count(prefix + field))
          fail("unknown modulation control: " + prefix + field);
        settings[prefix + field] = modulation[field];
      }
      slot++;
    }

    if (!synth.loadState(state))
      fail("preset state was rejected (newer version?)");
    return state;
  }

  void resetRandomSeed(int seed) {
    // Lazily created singletons that construct a RandomGenerator take a value from the
    // global seed counter the first time they are used, which only happens in the first
    // synth of a process. Create them up front so every synth sees the same seed sequence.
    RandomValues::instance();
    utils::RandomGenerator::next_seed_ = seed;
  }

  AudioBuffer<float> render(OfflineSynth& synth, const RenderSpec& spec, BlockTiming* timing) {
    using Clock = std::chrono::steady_clock;

    ScopedLock lock(synth.getCriticalSection());
    SoundEngine* engine = synth.getEngine();

    synth.applyModulationChanges();
    engine->setSampleRate(spec.sample_rate);
    engine->setBpm(spec.bpm);
    engine->updateAllModulationSwitches();

    const double sample_time = 1.0 / spec.sample_rate;
    const int pre_roll = spec.sample_rate;
    double current_time = -pre_roll * sample_time;

    for (int done = 0; done < pre_roll;) {
      int chunk = std::min(kMaxBufferSize, pre_roll - done);
      engine->correctToTime(current_time);
      engine->process(chunk);
      current_time += chunk * sample_time;
      done += chunk;
    }

    const int total = static_cast<int>(std::lround(spec.length * spec.sample_rate));
    AudioBuffer<float> output(2, total);
    output.clear();
    const auto* engine_output = reinterpret_cast<const mono_float*>(engine->output(0)->buffer);

    if (timing) {
      timing->block_seconds.clear();
      timing->block_seconds.reserve(static_cast<size_t>(total / spec.block_size + 1));
    }

    size_t next_event = 0;
    for (int block_start = 0; block_start < total; block_start += spec.block_size) {
      int block_end = std::min(total, block_start + spec.block_size);
      Clock::time_point block_begin = Clock::now();

      for (int chunk_start = block_start; chunk_start < block_end; chunk_start += kMaxBufferSize) {
        int chunk_end = std::min(block_end, chunk_start + kMaxBufferSize);
        while (next_event < spec.events.size()) {
          const RenderEvent& event = spec.events[next_event];
          int sample = static_cast<int>(std::lround(event.time * spec.sample_rate));
          if (sample >= chunk_end)
            break;
          dispatch(synth, event, std::max(0, sample - chunk_start));
          next_event++;
        }

        int chunk = chunk_end - chunk_start;
        engine->correctToTime(current_time);
        engine->process(chunk);
        current_time += chunk * sample_time;

        for (int i = 0; i < chunk; ++i) {
          output.setSample(0, chunk_start + i, engine_output[poly_float::kSize * i]);
          output.setSample(1, chunk_start + i, engine_output[poly_float::kSize * i + 1]);
        }
      }

      if (timing)
        timing->block_seconds.push_back(std::chrono::duration<double>(Clock::now() - block_begin).count());
    }

    engine->allSoundsOff();
    return output;
  }

  namespace {
    MidiMessage toMidi(const RenderEvent& event) {
      int channel = event.channel + 1;
      auto to7Bit = [](float value) { return static_cast<int>(std::lround(utils::clamp(value, 0.0f, 1.0f) * 127.0f)); };
      switch (event.type) {
        case RenderEvent::Type::NoteOn: return MidiMessage::noteOn(channel, event.note, event.value);
        case RenderEvent::Type::NoteOff: return MidiMessage::noteOff(channel, event.note, event.value);
        case RenderEvent::Type::ModWheel: return MidiMessage::controllerEvent(channel, 1, to7Bit(event.value));
        case RenderEvent::Type::PitchBend: {
          int position = static_cast<int>(std::lround((utils::clamp(event.value, -1.0f, 1.0f) + 1.0f) * 8191.5f));
          return MidiMessage::pitchWheel(channel, std::min(position, 16383));
        }
        case RenderEvent::Type::Aftertouch:
          return MidiMessage::aftertouchChange(channel, event.note, to7Bit(event.value));
        case RenderEvent::Type::ChannelPressure:
          return MidiMessage::channelPressureChange(channel, to7Bit(event.value));
        case RenderEvent::Type::Slide: return MidiMessage::controllerEvent(channel, 74, to7Bit(event.value));
        case RenderEvent::Type::Sustain:
          return MidiMessage::controllerEvent(channel, 64, event.value >= 0.5f ? 127 : 0);
        case RenderEvent::Type::Param: break;
      }
      return MidiMessage();
    }
  } // namespace

  int renderThroughHost(OfflineSynth& synth, const RenderSpec& spec) {
    SoundEngine* engine = synth.getEngine();
    synth.applyModulationChanges();
    engine->setSampleRate(spec.sample_rate);
    engine->setBpm(spec.bpm);
    engine->updateAllModulationSwitches();

    // Everything is allocated before the first block so only the engine's own behaviour is
    // being checked.
    AudioBuffer<float> buffer(2, spec.block_size);
    MidiBuffer midi;
    midi.ensureSize(8192);
    double seconds_time = -1.0;
    const int pre_roll_blocks = (spec.sample_rate + spec.block_size - 1) / spec.block_size;
    {
      // Settling (e.g. buffers resized for a changed oversampling factor) is a state
      // transition, not steady state; real-time rules are enforced from the first note on.
#ifdef MODULITH_RTSAN
      __rtsan::ScopedDisabler settling;
#endif
      for (int i = 0; i < pre_roll_blocks; ++i)
        synth.hostBlock(buffer, midi, spec.block_size, spec.sample_rate, seconds_time);
    }

    const int total = static_cast<int>(std::lround(spec.length * spec.sample_rate));
    size_t next_event = 0;
    int blocks = 0;
    for (int block_start = 0; block_start < total; block_start += spec.block_size) {
      int block_samples = std::min(spec.block_size, total - block_start);
      midi.clear();
      while (next_event < spec.events.size()) {
        const RenderEvent& event = spec.events[next_event];
        int sample = static_cast<int>(std::lround(event.time * spec.sample_rate));
        if (sample >= block_start + block_samples)
          break;
        if (event.type == RenderEvent::Type::Param)
          synth.valueChanged(event.name, event.value); // host automation, between blocks
        else
          midi.addEvent(toMidi(event), std::max(0, sample - block_start));
        next_event++;
      }
      synth.hostBlock(buffer, midi, block_samples, spec.sample_rate, seconds_time);
      blocks++;
    }
    return blocks;
  }

  uint64_t hashAudio(const AudioBuffer<float>& audio) {
    uint64_t hash = 14695981039346656037ull;
    for (int i = 0; i < audio.getNumSamples(); ++i) {
      for (int c = 0; c < audio.getNumChannels(); ++c) {
        float sample = audio.getSample(c, i);
        uint32_t bits = 0;
        std::memcpy(&bits, &sample, sizeof(bits));
        for (int byte = 0; byte < 4; ++byte) {
          hash ^= (bits >> (8 * byte)) & 0xffu;
          hash *= 1099511628211ull;
        }
      }
    }
    return hash;
  }

  String hashToString(uint64_t hash) {
    return String::toHexString(static_cast<int64>(hash)).paddedLeft('0', 16);
  }

  CompareResult compare(const AudioBuffer<float>& render, const AudioBuffer<float>& reference, uint64_t reference_hash,
                        int sample_rate) {
    CompareResult result;
    result.length_matches =
        render.getNumSamples() == reference.getNumSamples() && render.getNumChannels() == reference.getNumChannels();
    if (!result.length_matches)
      return result;

    result.bit_exact = hashAudio(render) == reference_hash;

    AudioBuffer<float> residual(render);
    for (int c = 0; c < residual.getNumChannels(); ++c) {
      residual.addFrom(c, 0, reference, c, 0, reference.getNumSamples(), -1.0f);
      result.residual_peak =
          std::max(result.residual_peak, static_cast<double>(residual.getMagnitude(c, 0, residual.getNumSamples())));
    }
    result.reference_rms_db = toDb(rms(reference));
    result.residual_rms_db = toDb(rms(residual));

    auto render_bands = bandLevels(render, sample_rate);
    auto reference_bands = bandLevels(reference, sample_rate);
    double loudest = -400.0;
    for (const auto& band : reference_bands)
      loudest = std::max(loudest, band.second);
    for (size_t i = 0; i < reference_bands.size(); ++i) {
      // Ignore bands far below the loudest one: their level is dominated by noise floor.
      if (reference_bands[i].second < loudest - 80.0)
        continue;
      double delta = std::abs(render_bands[i].second - reference_bands[i].second);
      if (delta > result.max_band_delta_db) {
        result.max_band_delta_db = delta;
        result.max_band_frequency = reference_bands[i].first;
      }
    }
    return result;
  }

  bool writeAudioFile(const File& file, const AudioBuffer<float>& audio, int sample_rate) {
    std::unique_ptr<AudioFormatWriter> writer;
    if (file.hasFileExtension("flac")) {
      FlacAudioFormat flac;
      writer = createWriter(flac, file, sample_rate, 24, false);
    }
    else {
      WavAudioFormat wav;
      writer = createWriter(wav, file, sample_rate, 32, true);
    }
    return writer && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
  }

  String buildFingerprint() {
#ifdef MODULITH_BUILD_FINGERPRINT
    return MODULITH_BUILD_FINGERPRINT;
#else
    return "unknown";
#endif
  }

  bool writeBaseline(const File& flac_file, const AudioBuffer<float>& audio, const RenderSpec& spec) {
    float peak = audio.getMagnitude(0, audio.getNumSamples());
    if (peak * kBaselineScale >= 1.0f) {
      std::cerr << "Error: output peak " << peak << " is too loud to store as a baseline" << std::endl;
      return false;
    }

    AudioBuffer<float> scaled(audio);
    scaled.applyGain(kBaselineScale);
    flac_file.getParentDirectory().createDirectory();
    FlacAudioFormat flac;
    {
      std::unique_ptr<AudioFormatWriter> writer = createWriter(flac, flac_file, spec.sample_rate, 24, false);
      if (!writer || !writer->writeFromAudioSampleBuffer(scaled, 0, scaled.getNumSamples()))
        return false;
    }

    json sidecar;
    sidecar["spec"] = spec.name;
    sidecar["hash"] = hashToString(hashAudio(audio)).toStdString();
    sidecar["build"] = buildFingerprint().toStdString();
    sidecar["sample_rate"] = spec.sample_rate;
    sidecar["samples"] = audio.getNumSamples();
    sidecar["channels"] = audio.getNumChannels();
    sidecar["scale"] = kBaselineScale;
    sidecar["peak"] = peak;
    sidecar["rms_db"] = toDb(rms(audio));
    return sidecarFor(flac_file).replaceWithText(String(sidecar.dump(2)) + "\n");
  }

  bool readBaseline(const File& flac_file, Baseline& baseline, String& error) {
    File sidecar_file = sidecarFor(flac_file);
    if (!flac_file.existsAsFile() || !sidecar_file.existsAsFile()) {
      error = "baseline missing: " + flac_file.getFullPathName();
      return false;
    }

    json sidecar;
    try {
      sidecar = json::parse(sidecar_file.loadFileAsString().toStdString());
      baseline.hash = static_cast<uint64_t>(String(sidecar.at("hash").get<std::string>()).getHexValue64());
      baseline.build = sidecar.value("build", std::string());
    }
    catch (const json::exception& e) {
      error = String("bad baseline sidecar: ") + e.what();
      return false;
    }
    float scale = sidecar.value("scale", 1.0f);

    FlacAudioFormat flac;
    std::unique_ptr<AudioFormatReader> reader(flac.createReaderFor(new FileInputStream(flac_file), true));
    if (reader == nullptr) {
      error = "could not read " + flac_file.getFullPathName();
      return false;
    }
    baseline.audio.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
    reader->read(&baseline.audio, 0, baseline.audio.getNumSamples(), 0, true, true);
    baseline.audio.applyGain(1.0f / scale);
    return true;
  }

  // ---------------------------------------------------------------- engine v2

  namespace {
    std::unique_ptr<modulith::patch::EngineHost> makeHost(const RenderSpec& spec) {
      auto host = std::make_unique<modulith::patch::EngineHost>();
      if (!host->editor().loadJson(spec.patch))
        fail("patch rejected: " + host->editor().lastError());
      host->prepare(spec.sample_rate);
      host->setMpeEnabled(spec.mpe_enabled);
      host->setBpm(spec.bpm);
      host->idle();
      return host;
    }

    // Fills `midi` with the events in [start, end) and applies parameter events.
    void collectEvents(modulith::patch::EngineHost& host, const RenderSpec& spec, size_t& next_event, int start,
                       int end, MidiBuffer& midi) {
      midi.clear();
      while (next_event < spec.events.size()) {
        const RenderEvent& event = spec.events[next_event];
        int sample = static_cast<int>(std::lround(event.time * spec.sample_rate));
        if (sample >= end)
          break;
        if (event.type == RenderEvent::Type::Param) {
          size_t dot = event.name.rfind('.');
          if (dot == std::string::npos ||
              !host.editor().setParam(event.name.substr(0, dot), event.name.substr(dot + 1), event.value))
            fail("unknown parameter in param event: " + event.name);
        }
        else
          midi.addEvent(toMidi(event), std::max(0, sample - start));
        next_event++;
      }
    }
  } // namespace

  AudioBuffer<float> renderPatch(const RenderSpec& spec, BlockTiming* timing) {
    using Clock = std::chrono::steady_clock;
    auto host = makeHost(spec);
    MidiBuffer midi;

    AudioBuffer<float> pre_roll(2, spec.block_size);
    for (int done = 0; done < spec.sample_rate; done += spec.block_size)
      host->processBlock(pre_roll, midi);

    const int total = static_cast<int>(std::lround(spec.length * spec.sample_rate));
    AudioBuffer<float> output(2, total);
    output.clear();
    AudioBuffer<float> block(2, spec.block_size);
    if (timing) {
      timing->block_seconds.clear();
      timing->block_seconds.reserve(static_cast<size_t>(total / spec.block_size + 1));
    }

    size_t next_event = 0;
    for (int start = 0; start < total; start += spec.block_size) {
      int samples = std::min(spec.block_size, total - start);
      collectEvents(*host, spec, next_event, start, start + samples, midi);
      block.setSize(2, samples, false, false, true);
      Clock::time_point begin = Clock::now();
      host->processBlock(block, midi);
      if (timing)
        timing->block_seconds.push_back(std::chrono::duration<double>(Clock::now() - begin).count());
      for (int channel = 0; channel < 2; ++channel)
        output.copyFrom(channel, start, block, channel, 0, samples);
      host->idle();
    }
    return output;
  }

  int renderPatchThroughHost(const RenderSpec& spec) {
    auto host = makeHost(spec);
    AudioBuffer<float> buffer(2, spec.block_size);
    MidiBuffer midi;
    {
#ifdef MODULITH_RTSAN
      __rtsan::ScopedDisabler settling;
#endif
      for (int done = 0; done < spec.sample_rate; done += spec.block_size)
        host->processBlock(buffer, midi);
    }
    const int total = static_cast<int>(std::lround(spec.length * spec.sample_rate));
    size_t next_event = 0;
    int blocks = 0;
    for (int start = 0; start < total; start += spec.block_size) {
      collectEvents(*host, spec, next_event, start, start + spec.block_size, midi);
      host->processBlock(buffer, midi);
      blocks++;
    }
    return blocks;
  }
} // namespace modulith::headless
