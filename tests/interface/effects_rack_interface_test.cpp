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

#include "effects_rack_interface_test.h"

#include "drag_drop_effect_order.h"
#include "effect_rack.h"
#include "effects_interface.h"
#include "full_interface.h"
#include "sound_engine.h"
#include "synth_gui_interface.h"

#include <random>

namespace {
  template <class T>
  T* findChild(Component* root) {
    if (T* found = dynamic_cast<T*>(root))
      return found;
    for (Component* child : root->getChildren()) {
      if (T* found = findChild<T>(child))
        return found;
    }
    return nullptr;
  }

  // Random rack edits while the stress test's window renders: exercises OpenGL
  // initialisation of new panels and modulation registration under the render lock.
  class RandomRackEdits : public Timer {
    public:
      RandomRackEdits(EffectsInterface* effects, DragDropEffectOrder* list, SynthBase* synth = nullptr) :
          effects_(effects), list_(list), synth_(synth), random_(1234) { }

      void timerCallback() override {
        // The stress window deletes the interface when it closes; a last tick can follow.
        if (effects_ == nullptr || list_ == nullptr)
          return;
        int count = list_->numEffects();
        int choice = random_() % 6;
        if (choice >= 4) { // undo / redo (S13), then the view follows the restored patch
          if (synth_ && (choice == 4 ? synth_->undo() : synth_->redo()))
            effects_->syncWithRack();
          edits_++;
          return;
        }
        if (choice == 0 || count == 0)
          effects_->effectAddRequested(
              static_cast<modulith::constants::Effect>(random_() % modulith::constants::kNumEffects));
        else if (choice == 1)
          effects_->effectDuplicateRequested(list_->getEffectId(random_() % count));
        else if (choice == 2)
          effects_->effectMoveRequested(list_->getEffectId(random_() % count), random_() % count);
        else
          effects_->effectRemoveRequested(list_->getEffectId(random_() % count));
        edits_++;
      }

      int edits() const { return edits_; }

    private:
      Component::SafePointer<EffectsInterface> effects_;
      Component::SafePointer<DragDropEffectOrder> list_;
      SynthBase* synth_;
      std::mt19937 random_;
      int edits_ = 0;
  };
} // namespace

void EffectsRackInterfaceTest::runTest() {
  using namespace modulith::constants;

  createSynthEngine();
  SynthBase* synth = getSynthBase();
  SynthGuiData data(synth);
  MessageManager::getInstance();
  std::unique_ptr<MessageManagerLock> lock = std::make_unique<MessageManagerLock>();
  FullInterface* full_interface = new FullInterface(&data); // owned by the stress test window
  lock.reset();

  beginTest("The effects tab is built from the rack");
  EffectsInterface* effects = findChild<EffectsInterface>(full_interface);
  DragDropEffectOrder* list = findChild<DragDropEffectOrder>(full_interface);
  expect(effects != nullptr && list != nullptr);
  if (effects == nullptr || list == nullptr)
    return;

  beginTest("Adding an effect adds a row and a reachable panel");
  expectEquals(list->numEffects(), static_cast<int>(kNumEffects));
  effects->effectAddRequested(kReverb);
  expectEquals(list->numEffects(), static_cast<int>(kNumEffects) + 1);
  expect(list->getEffectId(kNumEffects) == "reverb_2");
  expect(list->effectEnabled(kNumEffects), "a new effect starts switched on");
  std::map<std::string, SynthSlider*> sliders = full_interface->getAllSliders();
  expect(sliders.count("reverb_2_dry_wet") == 1);
  expect(sliders["reverb_2_dry_wet"] != sliders["reverb_dry_wet"]);

  sliders["reverb_2_dry_wet"]->setValue(0.25, sendNotificationSync);
  expectWithinAbsoluteError(synth->getControls()["reverb_2_dry_wet"]->value(), 0.25f, 1e-6f);
  full_interface->setValue("reverb_2_size", 0.8f, dontSendNotification);
  expectWithinAbsoluteError(static_cast<float>(full_interface->getAllSliders()["reverb_2_size"]->getValue()), 0.8f,
                            1e-6f);

  beginTest("New instances are modulation destinations");
  expect(synth->connectModulation("lfo_1", "reverb_2_dry_wet"));
  full_interface->modulationChanged();
  expectEquals(synth->getNumModulations("reverb_2_dry_wet"), 1);

  beginTest("Duplicate, move and remove");
  effects->effectDuplicateRequested("reverb_2");
  expectEquals(list->numEffects(), static_cast<int>(kNumEffects) + 2);
  expect(list->getEffectId(kNumEffects + 1) == "reverb_3");
  effects->effectMoveRequested("reverb_3", 0);
  expect(list->getEffectId(0) == "reverb_3");
  SynthSlider* removed_slider = full_interface->getAllSliders()["reverb_2_dry_wet"];
  effects->effectRemoveRequested("reverb_2");
  full_interface->modulationChanged();
  expectEquals(synth->getNumModulations("reverb_2_dry_wet"), 0);
  expect(full_interface->getAllSliders().count("reverb_2_dry_wet") == 0);

  beginTest("Re-adding an id builds a fresh panel");
  effects->effectAddRequested(kReverb);
  std::map<std::string, SynthSlider*> after = full_interface->getAllSliders();
  expect(after.count("reverb_2_dry_wet") == 1);
  expect(after["reverb_2_dry_wet"] != removed_slider);

  beginTest("Retired panels get no value updates");
  effects->effectRemoveRequested("compressor"); // its editor reads compressor_* controls
  modulith::control_map without_compressor = synth->getControls();
  full_interface->setAllValues(without_compressor);
  full_interface->reset();
  expect(full_interface->getAllSliders().count("compressor_attack") == 0);

  beginTest("Loading a preset rebuilds the view");
  synth->loadInitPreset();
  modulith::control_map controls = synth->getControls();
  full_interface->setAllValues(controls);
  full_interface->reset();
  expectEquals(list->numEffects(), static_cast<int>(kNumEffects));
  expect(full_interface->getAllSliders().count("reverb_3_dry_wet") == 0);

  beginTest("Lanes: own chain, send/gain controls, back to master");
  std::string lane = synth->addLane();
  expect(lane == "lane_2");
  effects->selectLane(lane);
  expectEquals(list->numEffects(), 0);
  expect(full_interface->getAllSliders().count("lane_2_send") == 1);
  effects->effectAddRequested(kDelay);
  expectEquals(list->numEffects(), 1);
  std::string lane_delay = list->getEffectId(0);
  expect(synth->laneOfEffect(lane_delay) == lane);
  expect(full_interface->getAllSliders().count(lane_delay + "_feedback") == 1);
  effects->selectLane("master");
  expectEquals(list->numEffects(), static_cast<int>(synth->laneEffectIds("master").size()));
  expect(full_interface->getAllSliders().count(lane_delay + "_feedback") == 1); // kept while hidden
  expect(synth->removeLane(lane));
  effects->syncWithRack();
  expect(full_interface->getAllSliders().count(lane_delay + "_feedback") == 0);
  expect(full_interface->getAllSliders().count("lane_2_send") == 0);

  beginTest("Random rack edits keep the view consistent");
  RandomRackEdits edits(effects, list, synth);
  for (int i = 0; i < 200; ++i)
    edits.timerCallback();
  std::vector<std::string> engine_order;
  modulith::EffectRack* rack = synth->getEngine()->getEffectRack();
  for (int index : rack->order())
    engine_order.push_back(rack->instances()[index].id);
  expectEquals(list->numEffects(), static_cast<int>(engine_order.size()));
  for (int i = 0; i < list->numEffects(); ++i)
    expect(list->getEffectId(i) == engine_order[i]);

  // More edits while the window renders (how many depends on how long the shared test
  // harness keeps the window open).
  edits.startTimer(150);
  runStressRandomTest(full_interface, full_interface);
  edits.stopTimer();
  logMessage("rack edits during rendering: " + String(edits.edits() - 200));
  deleteSynthEngine();
}

static EffectsRackInterfaceTest effects_rack_interface_test;
