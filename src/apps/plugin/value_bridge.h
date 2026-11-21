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

#pragma once

#include "juce_ui.h"
#include "value.h"
#include "synth_parameters.h"

#include <atomic>
#include <string>

class ValueBridge : public AudioProcessorParameter {
  public:
    class Listener {
      public:
        virtual ~Listener() { }
        virtual void parameterChanged(std::string name, modulith::mono_float value) = 0;
    };

    // What the parameter drives: a control name and its value (S8). Bindings are immutable and
    // owned by the processor for its lifetime, so the host can read and write from any
    // thread while the message thread swaps them. An empty name means "nothing to drive":
    // reads give the placeholder value, writes are dropped.
    struct Binding {
        std::string name;
        modulith::Value* value;
    };

    ValueBridge() = delete;

    ValueBridge(const modulith::ValueDetails& details, const Binding* binding) :
        AudioProcessorParameter(), name_(details.name), binding_(binding), listener_(nullptr), source_changed_(false) {
      details_ = details;
      span_ = details_.max - details_.min;
      if (details_.value_scale == modulith::ValueDetails::kIndexed)
        span_ = std::round(span_);
    }

    float getValue() const override {
      return convertToPluginValue(binding_.load(std::memory_order_acquire)->value->value());
    }

    // Re-points the bridge after an FX rack edit or preset load (S8). Message thread.
    void setBinding(const Binding* binding) { binding_.store(binding, std::memory_order_release); }
    const Binding* getBinding() const { return binding_.load(std::memory_order_acquire); }

    void setValue(float value) override {
      const Binding* binding = getBinding();
      if (listener_ && !source_changed_ && !binding->name.empty()) {
        source_changed_ = true;
        modulith::mono_float synth_value = convertToEngineValue(value);
        listener_->parameterChanged(binding->name, synth_value);
        source_changed_ = false;
      }
    }

    void setListener(Listener* listener) { listener_ = listener; }

    float getDefaultValue() const override { return convertToPluginValue(details_.default_value); }

    String getName(int maximumStringLength) const override {
      return String(details_.display_name).substring(0, maximumStringLength);
    }

    String getLabel() const override { return ""; }

    String getText(float value, int maximumStringLength) const override {
      float adjusted = convertToEngineValue(value);
      String result = "";
      if (details_.string_lookup)
        result = details_.string_lookup[std::max<int>(0, std::min(adjusted, details_.max))];
      else {
        float display_value = details_.display_multiply * skewValue(adjusted) + details_.post_offset;
        result = String(display_value) + details_.display_units;
      }
      return result.substring(0, maximumStringLength).trim();
    }

    float getValueForText(const String& text) const override {
      return unskewValue(text.getFloatValue() / details_.display_multiply);
    }

    bool isAutomatable() const override { return true; }

    int getNumSteps() const override {
      if (isDiscrete())
        return 1 + (int)span_;
      return AudioProcessorParameter::getNumSteps();
    }

    bool isDiscrete() const override {
      static constexpr int kMaxIndexedSteps = 300;
      return details_.value_scale == modulith::ValueDetails::kIndexed && span_ < kMaxIndexedSteps;
    }

    bool isBoolean() const override { return isDiscrete() && span_ == 1.0f; }

    // Converts internal value to value from 0.0 to 1.0.
    float convertToPluginValue(modulith::mono_float synth_value) const { return (synth_value - details_.min) / span_; }

    // Converts from value from 0.0 to 1.0 to internal engine value.
    float convertToEngineValue(modulith::mono_float plugin_value) const {
      float value = plugin_value * span_ + details_.min;

      if (details_.value_scale == modulith::ValueDetails::kIndexed)
        return std::round(value);

      return value;
    }

    void setValueNotifyHost(float new_value) {
      if (!source_changed_) {
        source_changed_ = true;
        setValueNotifyingHost(new_value);
        source_changed_ = false;
      }
    }

  private:
    float getSkewedValue() const { return skewValue(getBinding()->value->value()); }

    float skewValue(float value) const {
      switch (details_.value_scale) {
        case modulith::ValueDetails::kQuadratic: return value * value;
        case modulith::ValueDetails::kCubic: return value * value * value;
        case modulith::ValueDetails::kQuartic: value *= value; return value * value;
        case modulith::ValueDetails::kExponential:
          if (details_.display_invert)
            return 1.0f / powf(2.0f, value);
          return powf(2.0f, value);
        case modulith::ValueDetails::kSquareRoot: return sqrtf(value);
        default: return value;
      }
    }

    float unskewValue(float value) const {
      switch (details_.value_scale) {
        case modulith::ValueDetails::kQuadratic: return sqrtf(value);
        case modulith::ValueDetails::kCubic: return powf(value, 1.0f / 3.0f);
        case modulith::ValueDetails::kQuartic: return powf(value, 1.0f / 4.0f);
        case modulith::ValueDetails::kExponential:
          if (details_.display_invert)
            return log2(1.0f / value);
          return log2(value);
        default: return value;
      }
    }

    String name_;
    modulith::ValueDetails details_;
    modulith::mono_float span_;
    std::atomic<const Binding*> binding_;
    Listener* listener_;
    bool source_changed_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValueBridge)
};
