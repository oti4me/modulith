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

#include "generators_interface_test.h"

#include "full_interface.h"
#include "generators_interface.h"
#include "modulation_matrix.h"
#include "synth_gui_interface.h"

#include <random>

namespace {
  template <class T>
  T* findChildOfType(Component* root) {
    if (T* found = dynamic_cast<T*>(root))
      return found;
    for (Component* child : root->getChildren()) {
      if (T* found = findChildOfType<T>(child))
        return found;
    }
    return nullptr;
  }

  class RandomOscillatorEdits : public Timer {
    public:
      RandomOscillatorEdits(SynthBase* synth, GeneratorsInterface* generators) :
          synth_(synth), generators_(generators), random_(99) { }

      void timerCallback() override {
        if (generators_ == nullptr)
          return;
        std::vector<std::string> oscillators = synth_->oscillatorIds();
        std::vector<std::string> modulators = synth_->modulatorIds();
        const char* kinds[] = { "lfo", "env", "random" };
        switch (random_() % 4) {
          case 0: synth_->addOscillator(); break;
          case 1: synth_->addModulator(kinds[random_() % 3]); break;
          case 2:
            if (!oscillators.empty())
              synth_->removeOscillator(oscillators[random_() % oscillators.size()]);
            break;
          default:
            if (!modulators.empty()) {
              std::string id = modulators[random_() % modulators.size()];
              if (random_() % 2)
                synth_->connectModulation(id, "filter_1_cutoff");
              else
                synth_->removeModulator(id);
            }
        }
        generators_->syncWithSynth();
        edits_++;
      }

      int edits() const { return edits_; }

    private:
      SynthBase* synth_;
      Component::SafePointer<GeneratorsInterface> generators_;
      std::mt19937 random_;
      int edits_ = 0;
  };
} // namespace

void GeneratorsInterfaceTest::runTest() {
  createSynthEngine();
  SynthBase* synth = getSynthBase();
  SynthGuiData data(synth);
  MessageManager::getInstance();
  std::unique_ptr<MessageManagerLock> lock = std::make_unique<MessageManagerLock>();
  FullInterface* full_interface = new FullInterface(&data); // owned by the stress test window
  lock.reset();

  beginTest("The OSC+ tab exists and starts empty");
  GeneratorsInterface* generators = findChildOfType<GeneratorsInterface>(full_interface);
  expect(generators != nullptr);
  if (generators == nullptr)
    return;
  expect(full_interface->getAllSliders().count("osc_4_level") == 0);

  beginTest("An added oscillator gets a reachable, modulatable panel");
  std::string id = synth->addOscillator();
  expect(id == "osc_4");
  generators->syncWithSynth();
  std::map<std::string, SynthSlider*> sliders = full_interface->getAllSliders();
  expect(sliders.count("osc_4_level") == 1);
  // Engine -> GUI (GUI -> engine needs the window's SynthGuiInterface; the stress run below
  // moves controls through it).
  full_interface->setValue("osc_4_level", 0.3f, dontSendNotification);
  expectWithinAbsoluteError(static_cast<float>(sliders["osc_4_level"]->getValue()), 0.3f, 1e-6f);
  expect(synth->connectModulation("lfo_1", "osc_4_level"));
  full_interface->modulationChanged();

  beginTest("Removing the oscillator retires its panel");
  SynthSlider* removed = full_interface->getAllSliders()["osc_4_level"];
  expect(synth->removeOscillator(id));
  generators->syncWithSynth();
  full_interface->modulationChanged();
  expect(full_interface->getAllSliders().count("osc_4_level") == 0);
  synth->addOscillator();
  generators->syncWithSynth();
  expect(full_interface->getAllSliders()["osc_4_level"] != removed);

  beginTest("An added LFO gets a panel and a drag-to-modulate source");
  std::string lfo = synth->addModulator("lfo");
  expect(lfo == "lfo_9");
  generators->syncWithSynth();
  expect(full_interface->getAllSliders().count("lfo_9_frequency") == 1);
  expect(full_interface->getAllModulationButtons().count("lfo_9") == 1);
  ModulationMatrix* matrix = findChildOfType<ModulationMatrix>(full_interface);
  expect(matrix != nullptr);
  if (matrix) {
    const std::vector<String>& sources = matrix->sourceNames();
    const std::vector<String>& destinations = matrix->destinationNames();
    expect(std::find(sources.begin(), sources.end(), String("lfo_9")) != sources.end());
    expect(std::find(destinations.begin(), destinations.end(), String("lfo_9_frequency")) != destinations.end());
  }
  expect(synth->connectModulation("lfo_9", "filter_1_cutoff"));
  full_interface->modulationChanged();
  std::string envelope = synth->addModulator("env");
  std::string random = synth->addModulator("random");
  generators->syncWithSynth();
  expect(full_interface->getAllModulationButtons().count(envelope) == 1);
  expect(full_interface->getAllModulationButtons().count(random) == 1);
  expect(synth->removeModulator(lfo));
  generators->syncWithSynth();
  full_interface->modulationChanged();
  expect(full_interface->getAllModulationButtons().count("lfo_9") == 0);
  expect(full_interface->getAllSliders().count("lfo_9_frequency") == 0);

  beginTest("Loading Init removes added modules from the tab");
  synth->loadInitPreset();
  modulith::control_map controls = synth->getControls();
  full_interface->setAllValues(controls);
  full_interface->reset();
  expect(full_interface->getAllSliders().count("osc_4_level") == 0);

  RandomOscillatorEdits edits(synth, generators);
  for (int i = 0; i < 40; ++i)
    edits.timerCallback();
  edits.startTimer(200);
  runStressRandomTest(full_interface, full_interface);
  edits.stopTimer();
  logMessage("oscillator edits: " + String(edits.edits()));
  deleteSynthEngine();
}

static GeneratorsInterfaceTest generators_interface_test;
