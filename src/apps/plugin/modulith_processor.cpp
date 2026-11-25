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

#include "modulith_processor.h"

#include "factory_presets.h"
#include "fx_presets.h"

#include "modulith_editor.h"

// A host parameter that forwards to the engine host. Its name follows what the slot or macro
// is assigned to.
class ModulithProcessor::HostParameter : public juce::AudioProcessorParameter {
  public:
    HostParameter(modulith::patch::EngineHost& host, int index) : host_(host), index_(index) { }

    float getValue() const override { return host_.hostParameter(index_); }
    void setValue(float value) override { host_.setHostParameter(index_, value); }
    float getDefaultValue() const override {
      return index_ == modulith::patch::EngineHost::kMasterVolumeParameter ? 0.5f : 0.0f;
    }
    juce::String getName(int maximum_length) const override {
      const juce::SpinLock::ScopedLockType lock(name_lock_);
      return name_.substring(0, maximum_length);
    }
    juce::String getLabel() const override { return {}; }
    float getValueForText(const juce::String& text) const override { return text.getFloatValue(); }
    juce::String getParameterID() const { return "p" + juce::String(index_); }

    // Message thread. Returns true when the name changed.
    bool refreshName() {
      juce::String name = host_.hostParameterName(index_);
      const juce::SpinLock::ScopedLockType lock(name_lock_);
      if (name == name_)
        return false;
      name_ = name;
      return true;
    }

  private:
    modulith::patch::EngineHost& host_;
    int index_;
    mutable juce::SpinLock name_lock_;
    juce::String name_;
};

ModulithProcessor::ModulithProcessor() :
#if MODULITH_FX
    // The effect's input, always on.
    juce::AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
  host_.editor().setEffect(true);
  bypass_[0].assign(1 << 16, 0.0f);
  bypass_[1].assign(1 << 16, 0.0f);
#else
    juce::AudioProcessor(BusesProperties()
                             // Off unless the host connects it: audio for the Input generator.
                             .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
#endif
  host_.editor().reset();
  // The presets, read now (off this thread) so they are listed the moment the browser opens.
  // Modulith FX keeps its own beside the synth's. Factory presets not written before are
  // written first (see installFactorySet).
  juce::File presets = modulith::patch::PresetLibrary::defaultRoot();
#if MODULITH_FX
  presets = presets.getSiblingFile("FX Presets");
#endif
  library_ = modulith::patch::PresetLibrary::shared(presets);
  if (!library_->hasScanned())
    library_scan_ = std::thread([library = library_, presets] {
#if MODULITH_FX
    modulith::patch::installFactoryFxPresets(presets);
#else
    modulith::patch::installFactorySynthPresets(presets);
#endif
    library->scan();
  });
  host_.prepare(sample_rate_);
  host_.idle();
  for (int i = 0; i < modulith::patch::EngineHost::kNumHostParameters; ++i) {
    auto parameter = std::make_unique<HostParameter>(host_, i);
    parameter->refreshName();
    parameters_.push_back(parameter.get());
    addParameter(parameter.release());
  }
  startTimerHz(30);
}

ModulithProcessor::~ModulithProcessor() {
  stopTimer();
  if (library_scan_.joinable())
    library_scan_.join();
}

bool ModulithProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
  auto output = layouts.getMainOutputChannelSet();
  auto input = layouts.getMainInputChannelSet();
  if (!input.isDisabled() && input != juce::AudioChannelSet::stereo() && input != juce::AudioChannelSet::mono())
    return false;
  return output == juce::AudioChannelSet::stereo() || output == juce::AudioChannelSet::mono();
}

void ModulithProcessor::prepareToPlay(double sample_rate, int) {
  sample_rate_ = sample_rate;
  host_.prepare(sample_rate);
  prepared_ = true;
}

void ModulithProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals no_denormals;
  if (auto* play_head = getPlayHead()) {
    if (auto position = play_head->getPosition()) {
      host_.setTransportPlaying(position->getIsPlaying());
      if (auto meter = position->getTimeSignature())
        host_.setTimeSignature(meter->numerator, meter->denominator);
      auto bpm = position->getBpm();
      if (bpm && *bpm > 0.0) {
        host_.setBpm(*bpm);
        // Tempo-synced phases follow the song (upstream behaviour); stopped, they run free.
        if (auto ppq = position->getPpqPosition(); ppq && position->getIsPlaying())
          host_.setSongPosition(*ppq * 60.0 / *bpm);
      }
    }
  }
  // The input (the effect's, or the synth's sidechain) is read from the buffer before the
  // output is written over it; with no input the buffer starts silent.
  bool input = getTotalNumInputChannels() > 0;
  if (!input)
    buffer.clear();
  else
    for (int channel = getTotalNumInputChannels(); channel < buffer.getNumChannels(); ++channel)
      buffer.clear(channel, 0, buffer.getNumSamples());
  host_.processBlock(buffer, midi, input);
  midi.clear();
}

#if MODULITH_FX
void ModulithProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
  int delay = juce::jlimit(0, (1 << 16) - 1, getLatencySamples());
  int channels = std::min(2, buffer.getNumChannels());
  int at = bypass_at_;
  for (int i = 0; i < buffer.getNumSamples(); ++i) {
    for (int c = 0; c < channels; ++c) {
      float* data = buffer.getWritePointer(c);
      bypass_[c][static_cast<size_t>(at)] = data[i];
      data[i] = bypass_[c][static_cast<size_t>((at - delay) & ((1 << 16) - 1))];
    }
    at = (at + 1) & ((1 << 16) - 1);
  }
  bypass_at_ = at;
}

double ModulithProcessor::getTailLengthSeconds() const {
  // As long as the longest-ringing effect in the patch (a generous guess for each kind).
  double tail = 0.1;
  const modulith::patch::Patch& patch = const_cast<ModulithProcessor*>(this)->host_.editor().patch();
  for (const modulith::patch::Module* module : patch.allModules()) {
    if (module->type == "fx.reverb")
      tail = std::max(tail, 12.0);
    else if (module->type == "fx.delay" || module->type == "fx.combs" || module->type == "fx.resonator" || module->type == "fx.airwindows")
      tail = std::max(tail, 6.0);
  }
  return tail;
}
#endif

namespace {
  constexpr const char* kLayoutKey = "editor_layout";
  constexpr const char* kMasterVolumeKey = "master_volume";
}

void ModulithProcessor::getStateInformation(juce::MemoryBlock& dest) {
  json patch = host_.editor().saveJson();
  // The editor's arrangement rides along under a key the patch format does not use.
  patch[kLayoutKey] = { { "width", layout_.width },
                        { "height", layout_.height },
                        { "modulator_height", layout_.modulator_height },
                        { "macro_width", layout_.macro_width },
                        { "macro_collapsed", layout_.macro_collapsed },
                        { "macro_page", layout_.macro_page },
                        { "voice_collapsed", layout_.voice_collapsed },
                        { "modulators_collapsed", layout_.modulators_collapsed },
                        { "sequencer_scale", layout_.sequencer_scale },
                        { "sequencer_advanced", layout_.sequencer_advanced },
                        { "sequencer_settings_folded", layout_.sequencer_settings_folded },
                        { "split", layout_.split },
                        { "collapsed_modulators", layout_.collapsed_modulators },
                        { "folded_inserts", layout_.folded_inserts },
                        { "collapsed_inserts", layout_.collapsed_inserts },
                        { "collapsed_generators", layout_.collapsed_generators },
                        { "open_envelopes", layout_.open_envelopes },
                        { "fm_drawers", layout_.fm_drawers },
                        { "folded_preset_folders", layout_.folded_preset_folders },
                        { "selected_lane", layout_.selected_lane } };
  // The master volume belongs to the project, not the patch (presets never carry it).
  patch[kMasterVolumeKey] = host_.hostParameter(modulith::patch::EngineHost::kMasterVolumeParameter);
  std::string state = patch.dump();
  dest.replaceAll(state.data(), state.size());
}

void ModulithProcessor::setStateInformation(const void* data, int size) {
  try {
    json state = json::parse(std::string(static_cast<const char*>(data), static_cast<size_t>(size)));
    json saved_layout;
    if (state.is_object() && state.count(kLayoutKey) > 0) {
      saved_layout = state[kLayoutKey];
      state.erase(kLayoutKey);
    }
    if (state.is_object() && state.count(kMasterVolumeKey) > 0) {
      if (state[kMasterVolumeKey].is_number())
        host_.setHostParameter(modulith::patch::EngineHost::kMasterVolumeParameter,
                               juce::jlimit(0.0f, 1.0f, state[kMasterVolumeKey].get<float>()));
      state.erase(kMasterVolumeKey);
    }
    if (host_.editor().loadJson(state)) {
      host_.syncSequencer();
      reprepareIfNeeded();
      if (saved_layout.is_object()) {
        modulith::ui2::EditorLayout layout;
        try {
          layout.width = saved_layout.value("width", 0);
          layout.height = saved_layout.value("height", 0);
          layout.modulator_height = saved_layout.value("modulator_height", layout.modulator_height);
          layout.macro_width = saved_layout.value("macro_width", layout.macro_width);
          layout.macro_collapsed = saved_layout.value("macro_collapsed", false);
          layout.macro_page = saved_layout.value("macro_page", 0);
          layout.voice_collapsed = saved_layout.value("voice_collapsed", false);
          layout.modulators_collapsed = saved_layout.value("modulators_collapsed", false);
          layout.sequencer_scale = juce::jlimit(1.0f, 2.0f, saved_layout.value("sequencer_scale", 1.4f));
          layout.sequencer_advanced = saved_layout.value("sequencer_advanced", false);
          layout.sequencer_settings_folded = saved_layout.value("sequencer_settings_folded", false);
          layout.split = juce::jlimit(0.3f, 0.7f, saved_layout.value("split", layout.split));
          layout.collapsed_modulators = saved_layout.value("collapsed_modulators", std::set<std::string>());
          layout.folded_inserts = saved_layout.value("folded_inserts", std::set<std::string>());
          layout.collapsed_inserts = saved_layout.value("collapsed_inserts", std::set<std::string>());
          layout.collapsed_generators = saved_layout.value("collapsed_generators", std::set<std::string>());
          layout.open_envelopes = saved_layout.value("open_envelopes", std::set<std::string>());
          layout.fm_drawers = saved_layout.value("fm_drawers", std::map<std::string, int>());
          layout.folded_preset_folders = saved_layout.value("folded_preset_folders", std::set<std::string>());
          layout.selected_lane = saved_layout.value("selected_lane", std::string());
        }
        catch (const std::exception&) {
          layout = modulith::ui2::EditorLayout(); // a damaged layout is not worth failing over
        }
        layout.revision = layout_.revision + 1;
        layout_ = layout;
      }
    }
  }
  catch (const std::exception&) {
    // Not a format 3 patch: keep the current one.
  }
}

void ModulithProcessor::reprepareIfNeeded() {
  if (!host_.builder().needsReprepare(host_.editor().patch()))
    return;
  suspendProcessing(true);
  host_.prepare(sample_rate_);
  suspendProcessing(false);
}

void ModulithProcessor::setOversampling(int oversample) {
  modulith::patch::VoiceSettings voice = host_.editor().patch().voice;
  voice.oversampling = oversample;
  if (!host_.editor().setVoice(voice))
    return;
  reprepareIfNeeded();
}

void ModulithProcessor::setMasterVolume(float normalized) {
  auto* parameter = parameters_[modulith::patch::EngineHost::kMasterVolumeParameter];
  parameter->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, normalized));
}

void ModulithProcessor::masterVolumeGesture(bool starting) {
  auto* parameter = parameters_[modulith::patch::EngineHost::kMasterVolumeParameter];
  if (starting)
    parameter->beginChangeGesture();
  else
    parameter->endChangeGesture();
}

void ModulithProcessor::timerCallback() {
  host_.idle();
  bool changed = false;
  for (HostParameter* parameter : parameters_)
    changed = parameter->refreshName() || changed;
  if (changed)
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withParameterInfoChanged(true));
  // Limiters and Table Filters delay the signal: the host is told the longest delay on
  // the way out, so it can line the instrument up with the other tracks.
  int latency = juce::roundToInt(modulith::patch::outputLatencyMs(host_.editor().patch(), getSampleRate()) * 0.001 * getSampleRate());
  if (latency != getLatencySamples())
    setLatencySamples(latency);
}

juce::AudioProcessorEditor* ModulithProcessor::createEditor() {
  return new ModulithEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new ModulithProcessor();
}
