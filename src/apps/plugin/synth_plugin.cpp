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
    if (controls_.count(details->name) == 0 || details->version_added >= modulith::kFirstModulithParameterVersion)
      continue; // Modulith-only parameters reach the host through automation slots

    ValueBridge* bridge = new ValueBridge(*details, getBinding(details->name, controls_[details->name]));
    bridge->setListener(this);
    bridge_lookup_[details->name] = bridge;
    addParameter(bridge);
  }

  bypass_parameter_ = bridge_lookup_["bypass"];

  // Automation slots go last, so the classic parameters keep their host indices.
  for (int slot = 0; slot < modulith::kNumAutomationSlots; ++slot) {
    slot_bridges_[slot] = new AutomationSlotBridge(slot, getSlotBinding(slot, ""));
    slot_bridges_[slot]->setListener(this);
    addParameter(slot_bridges_[slot]);
  }
}

const AutomationSlotBridge::Binding* SynthPlugin::getSlotBinding(int slot, const std::string& control_name) {
  String display = "Slot " + String(slot + 1);
  modulith::Value* value = &unbound_value_;
  modulith::ValueDetails details;
  if (!control_name.empty()) {
    auto control = controls_.find(control_name);
    if (control == controls_.end())
      return getSlotBinding(slot, "");
    value = control->second;
    details = getParameterRegistry().getDetails(control_name);
    display += ": " + String(details.display_name);
  }
  for (const AutomationSlotBridge::Binding& binding : slot_bindings_) {
    if (binding.name == control_name && binding.value == value && binding.display_name == display)
      return &binding;
  }
  slot_bindings_.push_back({ control_name, value, details, display });
  return &slot_bindings_.back();
}

void SynthPlugin::onAutomationSlotsChanged() {
  bool changed = false;
  for (int slot = 0; slot < modulith::kNumAutomationSlots; ++slot) {
    if (slot_bridges_[slot] == nullptr)
      return; // still constructing
    const AutomationSlotBridge::Binding* binding = getSlotBinding(slot, getAutomationSlot(slot));
    if (binding == slot_bridges_[slot]->getBinding())
      continue;
    slot_bridges_[slot]->setBinding(binding);
    changed = true;
  }
  if (changed)
    updateHostDisplay(ChangeDetails().withParameterInfoChanged(true));
}

void SynthPlugin::automationSlotChanged(const std::string& control_name, modulith::mono_float value) {
  valueChangedExternal(control_name, value);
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

const ValueBridge::Binding* SynthPlugin::getBinding(const std::string& name, modulith::Value* value) {
  for (const ValueBridge::Binding& binding : bindings_) {
    if (binding.name == name && binding.value == value)
      return &binding;
  }
  bindings_.push_back({ name, value });
  return &bindings_.back();
}

// Any thread (GUI, MIDI learn on the audio thread): reads only the fixed bridge table and
// the bridges' atomic bindings.
ValueBridge* SynthPlugin::findBridgeFor(const std::string& name) {
  std::string classic_name = name;
  int instance = 0;
  if (!bridge_lookup_.count(name) && !modulith::ParameterRegistry::splitInstanceName(name, classic_name, instance))
    return nullptr;

  auto bridge = bridge_lookup_.find(classic_name);
  if (bridge == bridge_lookup_.end() || bridge->second->getBinding()->name != name)
    return nullptr;
  return bridge->second;
}

// Slots: scan the atomic bindings (any thread, no shared mutable tables).
void SynthPlugin::beginChangeGesture(const std::string& name) {
  if (ValueBridge* bridge = findBridgeFor(name))
    bridge->beginChangeGesture();
  for (AutomationSlotBridge* slot : slot_bridges_) {
    if (slot && slot->getBinding()->name == name)
      slot->beginChangeGesture();
  }
}

void SynthPlugin::endChangeGesture(const std::string& name) {
  if (ValueBridge* bridge = findBridgeFor(name))
    bridge->endChangeGesture();
  for (AutomationSlotBridge* slot : slot_bridges_) {
    if (slot && slot->getBinding()->name == name)
      slot->endChangeGesture();
  }
}

void SynthPlugin::setValueNotifyHost(const std::string& name, modulith::mono_float value) {
  if (ValueBridge* bridge = findBridgeFor(name))
    bridge->setValueNotifyHost(bridge->convertToPluginValue(value));
  for (AutomationSlotBridge* slot : slot_bridges_) {
    if (slot && slot->getBinding()->name == name)
      slot->notifyHost(value);
  }
}

void SynthPlugin::onControlsChanged() {
  for (auto& [name, bridge] : bridge_lookup_) {
    std::string target = hostParameterTarget(name);
    auto control = controls_.find(target);
    const ValueBridge::Binding* binding =
        control == controls_.end() ? getBinding("", &unbound_value_) : getBinding(target, control->second);
    if (binding == bridge->getBinding())
      continue;
    bridge->setBinding(binding);
    // The parameter now drives another control: tell the host its value.
    bridge->setValueNotifyHost(bridge->getValue());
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
