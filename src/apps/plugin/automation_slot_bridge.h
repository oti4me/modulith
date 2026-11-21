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

#pragma once

#include "juce_ui.h"
#include "synth_parameters.h"
#include "value.h"

#include <atomic>
#include <string>

// One host automation slot (D-005): a fixed host parameter that drives whichever control is
// assigned to it. The assignment is an immutable Binding owned by the processor and swapped
// atomically, so the host can read and write from any thread while the message thread
// reassigns. Unassigned slots read 0 and ignore writes.
class AutomationSlotBridge : public AudioProcessorParameter {
  public:
    class Listener {
      public:
        virtual ~Listener() { }
        virtual void automationSlotChanged(const std::string& control_name, modulith::mono_float value) = 0;
    };

    struct Binding {
        std::string name; // control name; empty: unassigned
        modulith::Value* value; // the control's value, or a placeholder
        modulith::ValueDetails details;
        String display_name; // what the host shows
    };

    AutomationSlotBridge(int index, const Binding* binding) :
        index_(index), binding_(binding), listener_(nullptr), source_changed_(false) { }

    void setListener(Listener* listener) { listener_ = listener; }
    void setBinding(const Binding* binding) { binding_.store(binding, std::memory_order_release); }
    const Binding* getBinding() const { return binding_.load(std::memory_order_acquire); }
    int index() const { return index_; }

    float getValue() const override {
      const Binding* binding = getBinding();
      if (binding->name.empty())
        return 0.0f;
      return toPlugin(*binding, binding->value->value());
    }

    void setValue(float value) override {
      const Binding* binding = getBinding();
      if (listener_ == nullptr || source_changed_ || binding->name.empty())
        return;
      source_changed_ = true;
      listener_->automationSlotChanged(binding->name, toEngine(*binding, value));
      source_changed_ = false;
    }

    // Engine-side change of the assigned control: tell the host without echoing back.
    void notifyHost(modulith::mono_float engine_value) {
      const Binding* binding = getBinding();
      if (source_changed_ || binding->name.empty())
        return;
      source_changed_ = true;
      setValueNotifyingHost(toPlugin(*binding, engine_value));
      source_changed_ = false;
    }

    float getDefaultValue() const override {
      const Binding* binding = getBinding();
      return binding->name.empty() ? 0.0f : toPlugin(*binding, binding->details.default_value);
    }

    String getName(int maximum_length) const override {
      return getBinding()->display_name.substring(0, maximum_length);
    }
    String getLabel() const override { return ""; }

    String getText(float value, int maximum_length) const override {
      const Binding* binding = getBinding();
      if (binding->name.empty())
        return "-";
      const modulith::ValueDetails& details = binding->details;
      float engine_value = toEngine(*binding, value);
      String text;
      if (details.string_lookup)
        text = details.string_lookup[std::max<int>(0, std::min<float>(engine_value, details.max))];
      else
        text = String(details.display_multiply * engine_value + details.post_offset) + details.display_units;
      return text.substring(0, maximum_length).trim();
    }

    float getValueForText(const String& text) const override {
      const Binding* binding = getBinding();
      if (binding->name.empty())
        return 0.0f;
      const modulith::ValueDetails& details = binding->details;
      float engine_value = (text.getFloatValue() - details.post_offset) / details.display_multiply;
      return toPlugin(*binding, engine_value);
    }

    bool isAutomatable() const override { return true; }

  private:
    static float toPlugin(const Binding& binding, modulith::mono_float engine_value) {
      float span = binding.details.max - binding.details.min;
      if (span <= 0.0f)
        return 0.0f;
      return std::max(0.0f, std::min(1.0f, (engine_value - binding.details.min) / span));
    }

    static modulith::mono_float toEngine(const Binding& binding, float plugin_value) {
      const modulith::ValueDetails& details = binding.details;
      float value = details.min + plugin_value * (details.max - details.min);
      if (details.value_scale == modulith::ValueDetails::kIndexed)
        value = std::round(value);
      return value;
    }

    int index_;
    std::atomic<const Binding*> binding_;
    Listener* listener_;
    bool source_changed_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutomationSlotBridge)
};
