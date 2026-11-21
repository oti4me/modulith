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

#include "common.h"

#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace modulith {

  struct ValueDetails {
      enum ValueScale {
        kIndexed,
        kLinear,
        kQuadratic,
        kCubic,
        kQuartic,
        kSquareRoot,
        kExponential
      };

      std::string name;
      int version_added = 0;
      mono_float min = 0.0f;
      mono_float max = 1.0f;
      mono_float default_value = 0.0f;

      // post_offset used to offset quadratic and exponential scaling.
      mono_float post_offset = 0.0f;

      mono_float display_multiply = 1.0f;
      ValueScale value_scale = kLinear;
      bool display_invert = false;
      std::string display_units;
      std::string display_name;
      const std::string* string_lookup = nullptr;
      std::string local_description;
  } typedef ValueDetails;

  // The parameters a synth exposes: name -> ValueDetails, plus a stable index order (used
  // for host automation). Instance-based so a synth can own its registry; today every
  // engine uses classic(), the fixed upstream parameter set. Modular stages (M2) extend an
  // engine's registry with per-module parameters (S6/F7).
  // Parameters added by Modulith (version_added >= this) are not host parameters; the host
  // sees the classic list plus automation slots (S9, D-005).
  constexpr int kFirstModulithParameterVersion = 0x010007;

  class ParameterRegistry {
    public:
      ParameterRegistry();

      // The built-in parameter set (constructed on first use).
      static const ParameterRegistry& classic();
      const bool isParameter(const std::string& name) const {
        return details_lookup_.count(name) || findInstanceDetails(name) != nullptr;
      }

      const ValueDetails& getDetails(const std::string& name) const {
        auto details = details_lookup_.find(name);
        if (details != details_lookup_.end())
          return details->second;
        const ValueDetails* instance = findInstanceDetails(name);
        MODULITH_ASSERT(instance != nullptr);
        return *instance;
      }

      // Extra effect instances (S8): the second chorus uses "chorus_2_<param>", and so on.
      // Their details are the classic "chorus_<param>" with the name and display name
      // adjusted. Returns false if `name` is not such a name.
      static bool splitInstanceName(const std::string& name, std::string& classic_name, int& instance);
      // Numbered groups beyond their classic count (S10/S12): "osc_4_level" derives from
      // "osc_1_level" (instance 4). Classic numbers ("osc_2_level") are not instances.
      static bool splitNumberedName(const std::string& name, std::string& template_name, int& instance);
      struct NumberedGroup {
          std::string prefix;
          int classic_count;
      };
      static const std::vector<NumberedGroup>& numberedGroups();

      const ValueDetails* getDetails(int index) const { return details_list_[index]; }

      std::string getDisplayName(const std::string& name) const { return getDetails(name).display_name; }

      int getNumParameters() const { return static_cast<int>(details_list_.size()); }

      // Also covers numbered effect instances (getDetails() derives them).
      mono_float getParameterRange(const std::string& name) const {
        MODULITH_ASSERT(isParameter(name));
        const ValueDetails& details = getDetails(name);
        return details.max - details.min;
      }

      std::map<std::string, ValueDetails> getAllDetails() const { return details_lookup_; }

      // Classic effect name prefixes that can have numbered instances.
      static const std::vector<std::string>& instancePrefixes();

      void addParameterGroup(const ValueDetails* list, int num_parameters, int index, std::string id_prefix,
                             std::string name_prefix, int version = -1);

      void addParameterGroup(const ValueDetails* list, int num_parameters, std::string id, std::string id_prefix,
                             std::string name_prefix, int version = -1);

      static const ValueDetails parameter_list[];
      static const ValueDetails env_parameter_list[];
      static const ValueDetails lfo_parameter_list[];
      static const ValueDetails random_lfo_parameter_list[];
      static const ValueDetails filter_parameter_list[];
      static const ValueDetails osc_parameter_list[];
      static const ValueDetails mod_parameter_list[];
      static const ValueDetails lane_parameter_list[];

    private:
      // Derived on first use and kept (stable addresses), guarded for concurrent lookups.
      const ValueDetails* findInstanceDetails(const std::string& name) const;

      std::map<std::string, ValueDetails> details_lookup_;
      std::vector<const ValueDetails*> details_list_;
      mutable std::mutex instance_mutex_;
      mutable std::map<std::string, ValueDetails> instance_details_;

      MODULITH_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterRegistry)
  };

  // Static access to ParameterRegistry::classic(), for code that has no synth to ask
  // (DSP module constructors, UI widgets created by name). Code that can reach a synth
  // should use SynthBase::getParameterRegistry() / SoundEngine::parameters() instead.
  class Parameters {
    public:
      static const ValueDetails& getDetails(const std::string& name) {
        return ParameterRegistry::classic().getDetails(name);
      }

      static int getNumParameters() { return ParameterRegistry::classic().getNumParameters(); }

      static const ValueDetails* getDetails(int index) { return ParameterRegistry::classic().getDetails(index); }

      static std::string getDisplayName(const std::string& name) {
        return ParameterRegistry::classic().getDisplayName(name);
      }

      static const mono_float getParameterRange(const std::string& name) {
        return ParameterRegistry::classic().getParameterRange(name);
      }

      static const bool isParameter(const std::string& name) { return ParameterRegistry::classic().isParameter(name); }

      static std::map<std::string, ValueDetails> getAllDetails() {
        return ParameterRegistry::classic().getAllDetails();
      }

    private:
      Parameters() { }
  };
} // namespace modulith
