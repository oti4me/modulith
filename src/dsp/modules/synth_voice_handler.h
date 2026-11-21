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

#pragma once

#include "synth_module.h"
#include "producers_module.h"
#include "voice_handler.h"
#include "wavetable.h"
#include "synth_types.h"
#include "line_generator.h"

#include <vector>

namespace modulith {
  class AudioRateEnvelope;
  class FiltersModule;
  class LegatoFilter;
  class LineMap;
  class LfoModule;
  class EnvelopeModule;
  class RandomLfoModule;
  class TriggerRandom;

  class SynthVoiceHandler : public VoiceHandler {
    public:
      SynthVoiceHandler(Output* beats_per_second);
      virtual ~SynthVoiceHandler() { }

      virtual Processor* clone() const override {
        MODULITH_ASSERT(false);
        return nullptr;
      }

      void init() override;
      void prepareDestroy();

      void process(int num_samples) override;
      void noteOn(int note, mono_float velocity, int sample, int channel) override;
      void noteOff(int note, mono_float lift, int sample, int channel) override;
      bool shouldAccumulate(Output* output) override;
      void correctToTime(double seconds) override;
      void disableUnnecessaryModSources();
      void disableModSource(const std::string& source);

      output_map& getPolyModulations() override;
      ModulationConnectionBank& getModulationBank() { return modulation_bank_; }

      // Wires the next kModulationConnectionChunk connections (their controls, processor and
      // readouts) into the voice graph. Message thread, audio paused. False when all
      // kMaxModulationConnections are wired.
      static constexpr int kModulationConnectionChunk = 64;
      bool growModulationBank();
      Wavetable* getWavetable(int index) { return producers_->getWavetable(index); }
      ProducersModule* getProducers() { return producers_; }
      // Registers voice readouts for poly modulations added (or re-created) after init, e.g.
      // an added oscillator's parameters (S10). Message thread, audio paused.
      void refreshPolyModulationReadouts();
      Sample* getSample() { return producers_->getSample(); }
      LineGenerator* getLfoSource(int index) { return &lfo_sources_[index]; }
      Output* getDirectOutput() { return getAccumulatedOutput(direct_output_->output()); }

      Output* note_retrigger() { return &note_retriggered_; }

      Output* midi_offset_output() { return midi_offset_output_; }

      void enableModulationConnection(ModulationConnectionProcessor* processor);
      void disableModulationConnection(ModulationConnectionProcessor* processor);
      CircularQueue<ModulationConnectionProcessor*>& enabledModulationConnection() {
        return enabled_modulation_processors_;
      }

    private:
      void createNoteArticulation();
      void createProducers();
      void createModulators();
      void createVoiceOutput();
      void createFilters(Output* keytrack);

      void setupPolyModulationReadouts();

      ModulationConnectionBank modulation_bank_;
      void wireModulationConnection(int index);
      void createModulationReadouts(int index);
      CircularQueue<ModulationConnectionProcessor*> enabled_modulation_processors_;
      ProducersModule* producers_;
      Output* beats_per_second_;

      Processor* note_from_reference_;
      Output* midi_offset_output_;
      Processor* bent_midi_;
      Processor* current_midi_note_;
      EnvelopeModule* amplitude_envelope_;
      Processor* amplitude_;
      Processor* pitch_wheel_;

      FiltersModule* filters_module_;

      LfoModule* lfos_[kNumLfos];
      EnvelopeModule* envelopes_[kNumEnvelopes];

      Output note_retriggered_;

      LineGenerator lfo_sources_[kNumLfos];

      TriggerRandom* random_;
      RandomLfoModule* random_lfos_[kNumRandomLfos];

      LineMap* note_mapping_;
      LineMap* velocity_mapping_;
      LineMap* aftertouch_mapping_;
      LineMap* slide_mapping_;
      LineMap* lift_mapping_;
      LineMap* mod_wheel_mapping_;
      LineMap* pitch_wheel_mapping_;

      cr::Value* stereo_;
      cr::Multiply* note_percentage_;

      Multiply* output_;
      Multiply* direct_output_;
      Output num_voices_;

      output_map poly_readouts_;

      output_map poly_readout_sources_; // name -> output each readout was registered for
      poly_mask last_active_voice_mask_;

      MODULITH_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthVoiceHandler)
  };
} // namespace modulith
