/* Copyright 2013-2019 Matt Tytel
 *
 * pylon is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * pylon is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with pylon.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "synth_plugin.h"
#include "synth_editor.h"
#include "sound_engine.h"
#include "effect_rack.h"
#include "preset_serializer.h"
#include "synth_parameters.h"

SynthPlugin::SynthPlugin() : AudioProcessor(BusesProperties().withOutput("Output", AudioChannelSet::stereo(), true)) {
  last_seconds_time_ = 0.0;

  const modulith::ParameterRegistry& parameters = getParameterRegistry();
  int num_params = parameters.getNumParameters();
  for (int i = 0; i < num_params; ++i) {
    const modulith::ValueDetails* details = parameters.getDetails(i);
    if (controls_.count(details->name) == 0)
      continue;

    ValueBridge* bridge = new ValueBridge(*details, controls_[details->name]);
    bridge->setListener(this);
    bridge_lookup_[details->name] = bridge;
    addParameter(bridge);
  }

  bypass_parameter_ = bridge_lookup_["bypass"];
}

SynthPlugin::~SynthPlugin() {
  midi_manager_ = nullptr;
  keyboard_state_ = nullptr;
}

SynthGuiInterface* SynthPlugin::getGuiInterface() {
  AudioProcessorEditor* editor = getActiveEditor();
  if (editor)
    return dynamic_cast<SynthGuiInterface*>(editor);
  return nullptr;
}

void SynthPlugin::beginChangeGesture(const std::string& name) {
  if (bridge_lookup_.count(name))
    bridge_lookup_[name]->beginChangeGesture();
}

void SynthPlugin::endChangeGesture(const std::string& name) {
  if (bridge_lookup_.count(name))
    bridge_lookup_[name]->endChangeGesture();
}

void SynthPlugin::setValueNotifyHost(const std::string& name, modulith::mono_float value) {
  if (bridge_lookup_.count(name)) {
    modulith::mono_float plugin_value = bridge_lookup_[name]->convertToPluginValue(value);
    bridge_lookup_[name]->setValueNotifyHost(plugin_value);
  }
}

void SynthPlugin::onControlsChanged() {
  for (auto& [name, bridge] : bridge_lookup_) {
    modulith::Value* target = nullptr;
    auto control = controls_.find(name);
    if (control != controls_.end())
      target = control->second;
    else {
      // "chorus_mix" -> the first remaining "chorus_<n>_mix".
      for (const std::string& prefix : modulith::ParameterRegistry::instancePrefixes()) {
        if (name.compare(0, prefix.size() + 1, prefix + "_") != 0)
          continue;
        std::string suffix = name.substr(prefix.size());
        for (int number = 2; number <= modulith::EffectRack::kMaxInstances && target == nullptr; ++number) {
          auto instance = controls_.find(prefix + "_" + std::to_string(number) + suffix);
          if (instance != controls_.end())
            target = instance->second;
        }
        break;
      }
    }
    bridge->setTarget(target ? target : &unbound_value_);
  }
}

const CriticalSection& SynthPlugin::getCriticalSection() {
  return getCallbackLock();
}

void SynthPlugin::pauseProcessing(bool pause) {
  suspendProcessing(pause);
}

const String SynthPlugin::getName() const {
  return JucePlugin_Name;
}

const String SynthPlugin::getInputChannelName(int channel_index) const {
  return String(channel_index + 1);
}

const String SynthPlugin::getOutputChannelName(int channel_index) const {
  return String(channel_index + 1);
}

bool SynthPlugin::isInputChannelStereoPair(int index) const {
  return true;
}

bool SynthPlugin::isOutputChannelStereoPair(int index) const {
  return true;
}

bool SynthPlugin::acceptsMidi() const {
#if JucePlugin_WantsMidiInput
  return true;
#else
  return false;
#endif
}

bool SynthPlugin::producesMidi() const {
#if JucePlugin_ProducesMidiOutput
  return true;
#else
  return false;
#endif
}

bool SynthPlugin::silenceInProducesSilenceOut() const {
  return false;
}

double SynthPlugin::getTailLengthSeconds() const {
  return 0.0;
}

const String SynthPlugin::getProgramName(int index) {
  SynthGuiInterface* editor = getGuiInterface();
  if (editor == nullptr || editor->getSynth() == nullptr)
    return "";

  return editor->getSynth()->getPresetName();
}

void SynthPlugin::prepareToPlay(double sample_rate, int buffer_size) {
  engine_->setSampleRate(sample_rate);
  engine_->updateAllModulationSwitches();
  midi_manager_->setSampleRate(sample_rate);
}

void SynthPlugin::releaseResources() { }

void SynthPlugin::processBlock(AudioSampleBuffer& buffer, MidiBuffer& midi_messages) {
  static constexpr double kSecondsPerMinute = 60.0f;

  if (bypass_parameter_->getValue()) {
    processBlockBypassed(buffer, midi_messages);
    return;
  }

  int total_samples = buffer.getNumSamples();
  int num_channels = getTotalNumOutputChannels();
  AudioPlayHead* play_head = getPlayHead();
  if (play_head) {
    if (auto position = play_head->getPosition()) {
      auto bpm = position->getBpm();
      if (bpm && *bpm > 0.0)
        engine_->setBpm(*bpm);

      auto ppq = position->getPpqPosition();
      if (position->getIsPlaying() && bpm && *bpm > 0.0 && ppq) {
        double bps = *bpm / kSecondsPerMinute;
        last_seconds_time_ = *ppq / bps;
      }
    }
  }

  processHostBlock(&buffer, num_channels, midi_messages, total_samples, AudioProcessor::getSampleRate(),
                   last_seconds_time_);
}

bool SynthPlugin::hasEditor() const {
  return true;
}

AudioProcessorEditor* SynthPlugin::createEditor() {
  return new SynthEditor(*this);
}

void SynthPlugin::parameterChanged(std::string name, modulith::mono_float value) {
  valueChangedExternal(name, value);
}

void SynthPlugin::getStateInformation(MemoryBlock& dest_data) {
  json data = PresetSerializer::stateToJson(this);
  data["tuning"] = getTuning()->stateToJson();

  String data_string = data.dump();
  MemoryOutputStream stream;
  stream.writeString(data_string);
  dest_data.append(stream.getData(), stream.getDataSize());
}

void SynthPlugin::setStateInformation(const void* data, int size_in_bytes) {
  MemoryInputStream stream(data, size_in_bytes, false);
  String data_string = stream.readEntireStreamAsString();

  pauseProcessing(true);
  try {
    json json_data = json::parse(data_string.toStdString());
    PresetSerializer::jsonToState(this, save_info_, json_data);

    if (json_data.count("tuning"))
      getTuning()->jsonToState(json_data["tuning"]);
  }
  catch (const json::exception& e) {
    std::string error = "There was an error open the preset. Preset file is corrupted.";
    AlertWindow::showNativeDialogBox("Error opening preset", error, false);
  }
  pauseProcessing(false);

  SynthGuiInterface* editor = getGuiInterface();
  if (editor)
    editor->updateFullGui();
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new SynthPlugin();
}

bool SynthPlugin::isBusesLayoutSupported(const BusesLayout& layouts) const {
  // Instrument: no audio input, one stereo output.
  return layouts.inputBuses.isEmpty() && layouts.outputBuses.size() == 1 &&
      layouts.getMainOutputChannelSet() == AudioChannelSet::stereo();
}
