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
#include "oscillator_module.h"
#include "sample_module.h"

namespace modulith {
  class ProducersModule : public SynthModule {
    public:
      enum {
        kReset,
        kRetrigger,
        kMidi,
        kActiveVoices,
        kNoteCount,
        kNumInputs
      };

      enum {
        kToFilter1,
        kToFilter2,
        kRawOut,
        kDirectOut,
        kNumOutputs
      };

      static force_inline int getFirstModulationIndex(int index) { return index == 0 ? 1 : 0; }

      static force_inline int getSecondModulationIndex(int index) {
        return index == 1 ? 2 : (getFirstModulationIndex(index) + 1);
      }

      // S10: wavetable oscillators beyond the classic three ("osc_4", ...), up to this many
      // in all. Index = oscillator number - 1.
      static constexpr int kMaxOscillators = 16;

      ProducersModule();
      virtual ~ProducersModule() { }

      void process(int num_samples) override;
      void init() override;
      virtual Processor* clone() const override { return new ProducersModule(*this); }

      Wavetable* getWavetable(int index) {
        OscillatorModule* oscillator = oscillatorAt(index);
        return oscillator ? oscillator->getWavetable() : nullptr;
      }

      // Oscillator slots (classic three plus added ones; removed ones are nullptr).
      int numOscillatorSlots() const { return static_cast<int>(oscillators_->size()); }
      OscillatorModule* oscillatorAt(int index) const {
        return index >= 0 && index < numOscillatorSlots() ? (*oscillators_)[index] : nullptr;
      }
      // Adds "osc_<index + 1>" (index >= kNumOscillators, free slot) / removes an added one.
      // FM sources of an added oscillator are osc_1 and osc_2. Message thread, audio paused.
      bool addOscillator(int index);
      bool removeOscillator(int index);

      Sample* getSample() { return sampler_->getSample(); }
      Output* samplePhaseOutput() { return sampler_->getPhaseOutput(); }
      void setFilter1On(const Value* on) { filter1_on_ = on; }
      void setFilter2On(const Value* on) { filter2_on_ = on; }

    protected:
      bool isFilter1On() { return filter1_on_ == nullptr || filter1_on_->value() != 0.0f; }
      bool isFilter2On() { return filter2_on_ == nullptr || filter2_on_->value() != 0.0f; }
      // Shared by the voices' copies of this module, so oscillators added later reach every
      // voice. Reserved to kMaxOscillators; changed only with audio paused.
      std::shared_ptr<std::vector<OscillatorModule*>> oscillators_;
      std::shared_ptr<std::vector<Value*>> oscillator_destinations_;
      std::shared_ptr<std::vector<std::unique_ptr<OscillatorModule>>> retired_;
      Value* sample_destination_;
      SampleModule* sampler_;

      const Value* filter1_on_;
      const Value* filter2_on_;

      MODULITH_LEAK_DETECTOR(ProducersModule)
  };
} // namespace modulith
