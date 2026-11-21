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

#include "synth_voice_handler.h"

#include "envelope.h"
#include "envelope_module.h"
#include "filters_module.h"
#include "line_map.h"
#include "operators.h"
#include "portamento_slope.h"
#include "random_lfo_module.h"
#include "synth_constants.h"
#include "lfo_module.h"
#include "trigger_random.h"
#include "value_switch.h"
#include "modulation_connection_processor.h"

namespace modulith {

  SynthVoiceHandler::SynthVoiceHandler(Output* beats_per_second) :
      VoiceHandler(0, kMaxPolyphony), producers_(nullptr), beats_per_second_(beats_per_second),
      note_from_reference_(nullptr), midi_offset_output_(nullptr), bent_midi_(nullptr), current_midi_note_(nullptr),
      amplitude_envelope_(nullptr), amplitude_(nullptr), pitch_wheel_(nullptr), filters_module_(nullptr), lfos_(),
      envelopes_(), lfo_sources_(), random_(nullptr), random_lfos_(), note_mapping_(nullptr),
      velocity_mapping_(nullptr), aftertouch_mapping_(nullptr), slide_mapping_(nullptr), lift_mapping_(nullptr),
      mod_wheel_mapping_(nullptr), pitch_wheel_mapping_(nullptr), stereo_(nullptr), note_percentage_(nullptr),
      last_active_voice_mask_(0) {
    output_ = new Multiply();
    registerOutput(output_->output());

    direct_output_ = new Multiply();
    registerOutput(direct_output_->output());

    note_from_reference_ = new cr::Add();
    midi_offset_output_ = registerControlRateOutput(note_from_reference_->output(), true);

    enabled_modulation_processors_.ensureCapacity(kMaxModulationConnections);
  }

  void SynthVoiceHandler::init() {
    createNoteArticulation();
    createProducers();
    createModulators();
    createFilters(note_from_reference_->output());
    createVoiceOutput();

    Add* voice_sum = new Add();
    voice_sum->plug(filters_module_, 0);
    voice_sum->plug(producers_->output(ProducersModule::kRawOut), 1);
    output_->plug(voice_sum, 0);
    output_->plug(amplitude_, 1);
    direct_output_->plug(producers_->output(ProducersModule::kDirectOut), 0);
    direct_output_->plug(amplitude_, 1);

    addProcessor(voice_sum);
    addProcessor(output_);
    addProcessor(direct_output_);

    Output* macros[kNumMacros];
    for (int i = 0; i < kNumMacros; ++i)
      macros[i] = createMonoModControl("macro_control_" + std::to_string(i + 1));

    setVoiceKiller(amplitude_->output());

    for (int i = 0; i < kModulationConnectionChunk; ++i)
      wireModulationConnection(i);
    modulation_bank_.setNumActive(kModulationConnectionChunk);

    VoiceHandler::init();
    producers_->setFilter1On(filters_module_->getFilter1OnValue());
    producers_->setFilter2On(filters_module_->getFilter2OnValue());
    setupPolyModulationReadouts();

    for (int i = 0; i < kNumMacros; ++i) {
      std::string name = "macro_control_" + std::to_string(i + 1);
      data_->mod_sources[name] = macros[i];
      createStatusOutput(name, macros[i]);
    }

    for (int i = 0; i < kNumRandomLfos; ++i) {
      std::string name = "random_" + std::to_string(i + 1);
      data_->mod_sources[name] = random_lfos_[i]->output();
      createStatusOutput(name, random_lfos_[i]->output());
    }

    data_->mod_sources["random"] = random_->output();
    data_->mod_sources["stereo"] = stereo_->output();

    createStatusOutput("random", random_->output());
    createStatusOutput("stereo", stereo_->output());
    createStatusOutput("sample_phase", producers_->samplePhaseOutput());
    createStatusOutput("num_voices", &num_voices_);

    for (int i = 0; i < modulation_bank_.numActive(); ++i)
      createModulationReadouts(i);
  }

  void SynthVoiceHandler::wireModulationConnection(int i) {
    ModulationConnectionProcessor* processor = modulation_bank_.atIndex(i)->modulation_processor.get();

    processor->plug(reset(), ModulationConnectionProcessor::kReset);

    std::string number = std::to_string(i + 1);
    std::string amount_name = "modulation_" + number + "_amount";
    Output* modulation_amount = createPolyModControl(amount_name);
    processor->plug(modulation_amount, ModulationConnectionProcessor::kModulationAmount);
    processor->initializeBaseValue(data_->controls[amount_name]);

    Output* modulation_power = createPolyModControl("modulation_" + number + "_power");
    processor->plug(modulation_power, ModulationConnectionProcessor::kModulationPower);

    addProcessor(processor);
    addSubmodule(processor);
    processor->enable(false);
  }

  void SynthVoiceHandler::createModulationReadouts(int index) {
    ModulationConnectionProcessor* processor = modulation_bank_.atIndex(index)->modulation_processor.get();
    std::string number = std::to_string(index + 1);
    createStatusOutput("modulation_source_" + number,
                       processor->output(ModulationConnectionProcessor::kModulationSource));
    createStatusOutput("modulation_amount_" + number,
                       processor->output(ModulationConnectionProcessor::kModulationPreScale));
  }

  bool SynthVoiceHandler::growModulationBank() {
    int active = modulation_bank_.numActive();
    if (active >= kMaxModulationConnections)
      return false;
    int target = std::min(active + kModulationConnectionChunk, kMaxModulationConnections);
    for (int i = active; i < target; ++i) {
      wireModulationConnection(i);
      modulation_bank_.atIndex(i)->modulation_processor->init(); // creates its bipolar/stereo/bypass controls
      createModulationReadouts(i);
    }
    modulation_bank_.setNumActive(target);
    return true;
  }

  void SynthVoiceHandler::prepareDestroy() {
    for (int i = 0; i < modulation_bank_.numActive(); ++i) {
      ModulationConnectionProcessor* processor = modulation_bank_.atIndex(i)->modulation_processor.get();
      removeProcessor(processor);
    }
  }

  void SynthVoiceHandler::createProducers() {
    producers_ = new ProducersModule();
    producers_->plug(reset(), ProducersModule::kReset);
    producers_->plug(retrigger(), ProducersModule::kRetrigger);
    producers_->plug(bent_midi_, ProducersModule::kMidi);
    producers_->plug(note_count(), ProducersModule::kNoteCount);
    producers_->plug(active_mask(), ProducersModule::kActiveVoices);
    addSubmodule(producers_);
    addProcessor(producers_);
  }

  void SynthVoiceHandler::createModulators() {
    for (int i = 0; i < kNumLfos; ++i) {
      lfo_sources_[i].setLoop(false);
      lfo_sources_[i].initTriangle();
      std::string prefix = std::string("lfo_") + std::to_string(i + 1);
      LfoModule* lfo = new LfoModule(prefix, &lfo_sources_[i], beats_per_second_);
      addSubmodule(lfo);
      addProcessor(lfo);
      lfos_[i] = lfo;
      lfo->plug(retrigger(), LfoModule::kNoteTrigger);
      lfo->plug(note_count(), LfoModule::kNoteCount);
      lfo->plug(bent_midi_, LfoModule::kMidi);

      data_->mod_sources[prefix] = lfo->output(LfoModule::kValue);
      createStatusOutput(prefix, lfo->output(LfoModule::kValue));
      createStatusOutput(prefix + "_phase", lfo->output(LfoModule::kOscPhase));
      createStatusOutput(prefix + "_frequency", lfo->output(LfoModule::kOscFrequency));
    }

    for (int i = 0; i < kNumEnvelopes; ++i) {
      std::string prefix = std::string("env_") + std::to_string(i + 1);
      EnvelopeModule* envelope = new EnvelopeModule(prefix, i == 0);
      envelope->plug(retrigger(), EnvelopeModule::kTrigger);
      addSubmodule(envelope);
      addProcessor(envelope);
      envelopes_[i] = envelope;

      data_->mod_sources[prefix] = envelope->output();
      createStatusOutput(prefix, envelope->output(EnvelopeModule::kValue));
      createStatusOutput(prefix + "_phase", envelope->output(EnvelopeModule::kPhase));
    }

    random_ = new TriggerRandom();
    random_->plug(retrigger());
    addProcessor(random_);

    for (int i = 0; i < kNumRandomLfos; ++i) {
      std::string name = "random_" + std::to_string(i + 1);
      random_lfos_[i] = new RandomLfoModule(name, beats_per_second_);
      random_lfos_[i]->plug(retrigger(), RandomLfoModule::kNoteTrigger);
      random_lfos_[i]->plug(bent_midi_, RandomLfoModule::kMidi);
      addSubmodule(random_lfos_[i]);
      addProcessor(random_lfos_[i]);
    }

    stereo_ = new cr::Value(constants::kLeftOne);
    addIdleMonoProcessor(stereo_);

    data_->mod_sources["note"] = note_percentage_->output();
    data_->mod_sources["note_in_octave"] = note_in_octave();
    data_->mod_sources["aftertouch"] = aftertouch();
    data_->mod_sources["velocity"] = velocity();
    data_->mod_sources["slide"] = slide();
    data_->mod_sources["lift"] = lift();
    data_->mod_sources["mod_wheel"] = mod_wheel();
    data_->mod_sources["pitch_wheel"] = pitch_wheel_percent();

    createStatusOutput("note", note_percentage_->output());
    createStatusOutput("note_in_octave", note_in_octave());
    createStatusOutput("aftertouch", aftertouch());
    createStatusOutput("velocity", velocity());
    createStatusOutput("slide", slide());
    createStatusOutput("lift", lift());
    createStatusOutput("mod_wheel", mod_wheel());
    createStatusOutput("pitch_wheel", pitch_wheel_percent());
  }

  LineGenerator* SynthVoiceHandler::getLfoSource(int index) {
    if (index >= 0 && index < kNumLfos)
      return &lfo_sources_[index];
    std::string id = "lfo_" + std::to_string(index + 1);
    for (AddedModulator& modulator : added_modulators_) {
      if (modulator.id == id)
        return modulator.source.get();
    }
    return nullptr;
  }

  std::vector<std::string> SynthVoiceHandler::modulatorIds() const {
    // Canonical order (LFOs, envelopes, randoms, each by number), so presets and the patch
    // model do not depend on the order modulators were added in.
    auto rank = [](const std::string& id) {
      std::string kind = id.substr(0, id.find('_'));
      int group = kind == "lfo" ? 0 : (kind == "env" ? 1 : 2);
      return std::make_pair(group, std::atoi(id.c_str() + kind.size() + 1));
    };
    std::vector<std::string> ids;
    for (const AddedModulator& modulator : added_modulators_)
      ids.push_back(modulator.id);
    std::sort(ids.begin(), ids.end(),
              [&rank](const std::string& a, const std::string& b) { return rank(a) < rank(b); });
    return ids;
  }

  SynthModule* SynthVoiceHandler::modulatorModule(const std::string& id) const {
    for (const AddedModulator& modulator : added_modulators_) {
      if (modulator.id == id)
        return modulator.module;
    }
    return nullptr;
  }

  std::string SynthVoiceHandler::addModulator(const std::string& kind) {
    int classic = 0;
    int maximum = 0;
    if (kind == "lfo") {
      classic = kNumLfos;
      maximum = kMaxLfos;
    }
    else if (kind == "env") {
      classic = kNumEnvelopes;
      maximum = kMaxEnvelopes;
    }
    else if (kind == "random") {
      classic = kNumRandomLfos;
      maximum = kMaxRandomLfos;
    }
    else
      return "";

    std::string id;
    for (int number = classic + 1; number <= maximum && id.empty(); ++number) {
      std::string candidate = kind + "_" + std::to_string(number);
      if (modulatorModule(candidate) == nullptr)
        id = candidate;
    }
    if (id.empty())
      return "";

    AddedModulator added{ id, nullptr, nullptr };
    if (kind == "lfo") {
      added.source = std::make_unique<LineGenerator>();
      added.source->setLoop(false);
      added.source->initTriangle();
      LfoModule* lfo = new LfoModule(id, added.source.get(), beats_per_second_);
      addSubmodule(lfo);
      addProcessor(lfo);
      lfo->plug(retrigger(), LfoModule::kNoteTrigger);
      lfo->plug(note_count(), LfoModule::kNoteCount);
      lfo->plug(bent_midi_, LfoModule::kMidi);
      added.module = lfo;
    }
    else if (kind == "env") {
      EnvelopeModule* envelope = new EnvelopeModule(id, false);
      envelope->plug(retrigger(), EnvelopeModule::kTrigger);
      addSubmodule(envelope);
      addProcessor(envelope);
      added.module = envelope;
    }
    else {
      RandomLfoModule* random = new RandomLfoModule(id, beats_per_second_);
      random->plug(retrigger(), RandomLfoModule::kNoteTrigger);
      random->plug(bent_midi_, RandomLfoModule::kMidi);
      addSubmodule(random);
      addProcessor(random);
      added.module = random;
    }

    SynthModule* module = added.module;
    module->init();
    module->setOversampleAmount(getOversampleAmount());
    module->setSampleRate(getSampleRate());

    if (kind == "lfo") {
      data_->mod_sources[id] = module->output(LfoModule::kValue);
      createStatusOutput(id, module->output(LfoModule::kValue));
      createStatusOutput(id + "_phase", module->output(LfoModule::kOscPhase));
      createStatusOutput(id + "_frequency", module->output(LfoModule::kOscFrequency));
    }
    else if (kind == "env") {
      data_->mod_sources[id] = module->output();
      createStatusOutput(id, module->output(EnvelopeModule::kValue));
      createStatusOutput(id + "_phase", module->output(EnvelopeModule::kPhase));
    }
    else {
      data_->mod_sources[id] = module->output();
      createStatusOutput(id, module->output());
    }
    module->enable(false); // enabled when something modulates from it, like the classic ones
    added_modulators_.push_back(std::move(added));
    return id;
  }

  bool SynthVoiceHandler::removeModulator(const std::string& id) {
    auto found = std::find_if(added_modulators_.begin(), added_modulators_.end(),
                              [&id](const AddedModulator& modulator) { return modulator.id == id; });
    if (found == added_modulators_.end())
      return false;

    SynthModule* module = found->module;
    module->enable(false);
    data_->mod_sources.erase(id);
    data_->status_outputs.erase(id);
    data_->status_outputs.erase(id + "_phase");
    data_->status_outputs.erase(id + "_frequency");
    removeSubmodule(module);
    removeProcessor(module); // releases ownership to us
    retired_modulators_.emplace_back(module); // voices' copies may still point at it until their next block
    if (found->source)
      retired_lfo_sources_.push_back(std::move(found->source));
    added_modulators_.erase(found);
    return true;
  }

  void SynthVoiceHandler::createFilters(Output* keytrack) {
    filters_module_ = new FiltersModule();
    addSubmodule(filters_module_);
    addProcessor(filters_module_);

    filters_module_->plug(producers_->output(ProducersModule::kToFilter1), FiltersModule::kFilter1Input);
    filters_module_->plug(producers_->output(ProducersModule::kToFilter2), FiltersModule::kFilter2Input);
    filters_module_->plug(reset(), FiltersModule::kReset);
    filters_module_->plug(keytrack, FiltersModule::kKeytrack);
    filters_module_->plug(bent_midi_, FiltersModule::kMidi);
  }

  void SynthVoiceHandler::createNoteArticulation() {
    Output* portamento = createPolyModControl("portamento_time");
    Output* portamento_slope = createPolyModControl("portamento_slope");
    Value* portamento_force = createBaseControl("portamento_force");
    Value* portamento_scale = createBaseControl("portamento_scale");

    current_midi_note_ = new PortamentoSlope();
    current_midi_note_->plug(last_note(), PortamentoSlope::kSource);
    current_midi_note_->plug(note(), PortamentoSlope::kTarget);
    current_midi_note_->plug(portamento_force, PortamentoSlope::kPortamentoForce);
    current_midi_note_->plug(portamento_scale, PortamentoSlope::kPortamentoScale);
    current_midi_note_->plug(portamento, PortamentoSlope::kRunSeconds);
    current_midi_note_->plug(portamento_slope, PortamentoSlope::kSlopePower);
    current_midi_note_->plug(voice_event(), PortamentoSlope::kReset);
    current_midi_note_->plug(note_pressed(), PortamentoSlope::kNumNotesPressed);
    setVoiceMidi(current_midi_note_->output());
    addProcessor(current_midi_note_);

    Output* pitch_bend_range = createPolyModControl("pitch_bend_range");
    Output* voice_tune = createPolyModControl("voice_tune");
    Output* voice_transpose = createPolyModControl("voice_transpose");
    cr::Multiply* pitch_bend = new cr::Multiply();
    pitch_bend->plug(pitch_wheel(), 0);
    pitch_bend->plug(pitch_bend_range, 1);
    bent_midi_ = new cr::VariableAdd();
    bent_midi_->plugNext(current_midi_note_);
    bent_midi_->plugNext(pitch_bend);
    bent_midi_->plugNext(local_pitch_bend());
    bent_midi_->plugNext(voice_tune);
    bent_midi_->plugNext(voice_transpose);

    static const cr::Value max_midi_invert(1.0f / (kMidiSize - 1));
    note_percentage_ = new cr::Multiply();
    note_percentage_->plug(&max_midi_invert, 0);
    note_percentage_->plug(bent_midi_, 1);
    addProcessor(note_percentage_);

    static const cr::Value reference_adjust(-kMidiTrackCenter);
    note_from_reference_->plug(&reference_adjust, 0);
    note_from_reference_->plug(bent_midi_, 1);
    addProcessor(note_from_reference_);

    addProcessor(pitch_bend);
    addProcessor(bent_midi_);
  }

  void SynthVoiceHandler::createVoiceOutput() {
    Output* velocity_track_amount = createPolyModControl("velocity_track");
    cr::Interpolate* velocity_track_mult = new cr::Interpolate();
    velocity_track_mult->plug(&constants::kValueOne, Interpolate::kFrom);
    velocity_track_mult->plug(velocity(), Interpolate::kTo);
    velocity_track_mult->plug(velocity_track_amount, Interpolate::kFractional);
    addProcessor(velocity_track_mult);

    Output* voice_amplitude = createPolyModControl("voice_amplitude");
    cr::Multiply* amplitude = new cr::Multiply();
    amplitude->plug(velocity_track_mult, 0);
    amplitude->plug(voice_amplitude, 1);
    addProcessor(amplitude);

    amplitude_envelope_ = envelopes_[0];
    amplitude_envelope_->setControlRate(false);

    Processor* control_amplitude = new SmoothMultiply();
    control_amplitude->plug(amplitude_envelope_->output(Envelope::kValue), SmoothMultiply::kAudioRate);
    control_amplitude->plug(amplitude, SmoothMultiply::kControlRate);
    control_amplitude->plug(reset(), SmoothMultiply::kReset);

    amplitude_ = new Square();
    amplitude_->plug(control_amplitude);

    addProcessor(control_amplitude);
    addProcessor(amplitude_);
  }

  void SynthVoiceHandler::process(int num_samples) {
    poly_mask reset_mask = reset()->trigger_mask;
    if (reset_mask.anyMask())
      resetFeedbacks(reset_mask);

    VoiceHandler::process(num_samples);
    int num_voices = getNumActiveVoices();
    num_voices_.buffer[0] = num_voices;
    note_retriggered_.clearTrigger();

    if (num_voices == 0) {
      for (auto& status_source : data_->status_outputs)
        status_source.second->clear();
    }
    else {
      last_active_voice_mask_ = getCurrentVoiceMask();
      for (auto& status_source : data_->status_outputs)
        status_source.second->update(last_active_voice_mask_);

      for (ModulationConnectionProcessor* processor : enabled_modulation_processors_) {
        poly_float* buffer = processor->output()->buffer;
        if (processor->isControlRate() || processor->isPolyphonicModulation()) {
          poly_float masked_value = buffer[0] & last_active_voice_mask_;
          buffer[0] = masked_value + utils::swapVoices(masked_value);
        }
        else {
          for (int i = 0; i < num_samples; ++i) {
            poly_float masked_value = buffer[i] & last_active_voice_mask_;
            buffer[i] = masked_value + utils::swapVoices(masked_value);
          }
        }
      }
    }
  }

  void SynthVoiceHandler::noteOn(int note, mono_float velocity, int sample, int channel) {
    if (getNumPressedNotes() < polyphony() || !legato())
      note_retriggered_.trigger(constants::kFullMask, note, sample);
    VoiceHandler::noteOn(note, velocity, sample, channel);
  }

  void SynthVoiceHandler::noteOff(int note, mono_float lift, int sample, int channel) {
    if (getNumPressedNotes() > polyphony() && isNotePlaying(note) && !legato())
      note_retriggered_.trigger(constants::kFullMask, note, sample);

    VoiceHandler::noteOff(note, lift, sample, channel);
  }

  bool SynthVoiceHandler::shouldAccumulate(Output* output) {
    if (output->owner == amplitude_envelope_)
      return false;

    return VoiceHandler::shouldAccumulate(output);
  }

  void SynthVoiceHandler::correctToTime(double seconds) {
    for (int i = 0; i < kNumLfos; ++i)
      lfos_[i]->correctToTime(seconds);

    for (int i = 0; i < kNumRandomLfos; ++i)
      random_lfos_[i]->correctToTime(seconds);
  }

  void SynthVoiceHandler::disableUnnecessaryModSources() {
    for (int i = 0; i < kNumLfos; ++i)
      lfos_[i]->enable(false);

    for (int i = 1; i < kNumEnvelopes; ++i)
      envelopes_[i]->enable(false);

    for (int i = 0; i < kNumRandomLfos; ++i)
      random_lfos_[i]->enable(false);

    random_->enable(false);
  }

  void SynthVoiceHandler::disableModSource(const std::string& source) {
    Output* output = getModulationSource(source);
    if (source != "env_1" && output) // an added modulator may already be gone (S12)
      output->owner->enable(false);
  }

  void SynthVoiceHandler::enableModulationConnection(ModulationConnectionProcessor* processor) {
    enabled_modulation_processors_.push_back(processor);
  }

  void SynthVoiceHandler::disableModulationConnection(ModulationConnectionProcessor* processor) {
    enabled_modulation_processors_.remove(processor);
  }

  void SynthVoiceHandler::setupPolyModulationReadouts() {
    output_map& poly_mods = SynthModule::getPolyModulations();

    for (auto& mod : poly_mods) {
      poly_readouts_[mod.first] = registerControlRateOutput(mod.second, mod.second->owner->enabled());
      poly_readout_sources_[mod.first] = mod.second;
    }
  }

  void SynthVoiceHandler::refreshPolyModulationReadouts() {
    output_map& poly_mods = SynthModule::getPolyModulations();
    for (auto& mod : poly_mods) {
      auto source = poly_readout_sources_.find(mod.first);
      if (source != poly_readout_sources_.end() && source->second == mod.second)
        continue;
      poly_readouts_[mod.first] = registerControlRateOutput(mod.second, mod.second->owner->enabled());
      poly_readout_sources_[mod.first] = mod.second;
    }
  }

  output_map& SynthVoiceHandler::getPolyModulations() {
    return poly_readouts_;
  }
} // namespace modulith
