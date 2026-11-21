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
    juce::AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
  host_.editor().reset();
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
}

bool ModulithProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
  auto output = layouts.getMainOutputChannelSet();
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
      auto bpm = position->getBpm();
      if (bpm && *bpm > 0.0) {
        host_.setBpm(*bpm);
        // Tempo-synced phases follow the song (upstream behaviour); stopped, they run free.
        if (auto ppq = position->getPpqPosition(); ppq && position->getIsPlaying())
          host_.setSongPosition(*ppq * 60.0 / *bpm);
      }
    }
  }
  buffer.clear();
  host_.processBlock(buffer, midi);
  midi.clear();
}

void ModulithProcessor::getStateInformation(juce::MemoryBlock& dest) {
  std::string state = host_.editor().saveJson().dump();
  dest.replaceAll(state.data(), state.size());
}

void ModulithProcessor::setStateInformation(const void* data, int size) {
  try {
    json state = json::parse(std::string(static_cast<const char*>(data), static_cast<size_t>(size)));
    if (host_.editor().loadJson(state))
      reprepareIfNeeded();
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

void ModulithProcessor::timerCallback() {
  host_.idle();
  bool changed = false;
  for (HostParameter* parameter : parameters_)
    changed = parameter->refreshName() || changed;
  if (changed)
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withParameterInfoChanged(true));
}

juce::AudioProcessorEditor* ModulithProcessor::createEditor() {
  return new ModulithEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new ModulithProcessor();
}
