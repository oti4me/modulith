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

// Preset format migrations (S6/F3, from upstream PresetMigrations::migrate).
// Each step is the original version-gated block, moved verbatim into a function over the
// same four values the original kept as locals (settings, modulations, sample, wavetables).
// Steps run in table order; conditions see the settings as earlier steps left them.

#include "preset_migrations.h"

#include "line_generator.h"
#include "synth_constants.h"
#include "synth_oscillator.h"
#include "wavetable.h"
#include "wavetable_creator.h"
#include "utils.h"

namespace {
  bool migrate_0_2_0_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.2.0") < 0 || settings.count("sub_octave");
  }

  void migrate_0_2_0(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    int sub_waveform = settings["sub_waveform"];
    if (sub_waveform == 4)
      sub_waveform = 5;
    else if (sub_waveform == 5)
      sub_waveform = 4;
    settings["sub_waveform"] = sub_waveform;

    int sub_octave = settings["sub_octave"];
    settings["sub_transpose"] = modulith::kNotesPerOctave * sub_octave;

    int osc_1_filter_routing = settings["osc_1_filter_routing"];
    int osc_2_filter_routing = settings["osc_2_filter_routing"];
    int sample_filter_routing = settings["sample_filter_routing"];
    int sub_filter_routing = settings["sub_filter_routing"];
    settings["filter_1_osc1_input"] = 1 - osc_1_filter_routing;
    settings["filter_1_osc2_input"] = 1 - osc_2_filter_routing;
    settings["filter_1_sample_input"] = 1 - sample_filter_routing;
    settings["filter_1_sub_input"] = 1 - sub_filter_routing;
    settings["filter_2_osc1_input"] = osc_1_filter_routing;
    settings["filter_2_osc2_input"] = osc_2_filter_routing;
    settings["filter_2_sample_input"] = sample_filter_routing;
    settings["filter_2_sub_input"] = sub_filter_routing;

    int filter_1_style = settings["filter_1_style"];
    if (filter_1_style == 2)
      filter_1_style = 3;
    else if (filter_1_style == 3)
      filter_1_style = 2;
    settings["filter_1_style"] = filter_1_style;

    int filter_2_style = settings["filter_2_style"];
    if (filter_2_style == 2)
      filter_2_style = 3;
    else if (filter_2_style == 3)
      filter_2_style = 2;
    settings["filter_2_style"] = filter_2_style;
  }

  bool migrate_0_2_1_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.2.1") < 0;
  }

  void migrate_0_2_1(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    std::string env_start = "env_";

    for (int i = 0; i < modulith::kNumEnvelopes; ++i) {
      std::string number = std::to_string(i + 1);
      std::string attack_string = env_start + number + "_attack";
      std::string decay_string = env_start + number + "_decay";
      std::string release_string = env_start + number + "_release";
      if (settings.count(attack_string) == 0)
        break;

      settings[attack_string] = std::pow(settings[attack_string], 1.0f / 1.5f);
      settings[decay_string] = std::pow(settings[decay_string], 1.0f / 1.5f);
      settings[release_string] = std::pow(settings[release_string], 1.0f / 1.5f);
    }

    if (settings.count("wave_tables"))
      settings["wavetables"] = settings["wave_tables"];

    // Unconditional in the original (after this block); only this step changes
    // settings["wavetables"] before it, so running it here is equivalent.
    wavetables = settings["wavetables"];
  }

  bool migrate_0_2_4_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.2.4") < 0;
  }

  void migrate_0_2_4(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    int portamento_type = settings["portamento_type"];
    settings["portamento_force"] = std::max(0, portamento_type - 1);

    if (portamento_type == 0)
      settings["portamento_time"] = -10.0f;
  }

  bool migrate_0_2_5_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.2.5") < 0;
  }

  void migrate_0_2_5(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    std::string env_start = "env_";

    for (int i = 0; i < modulith::kNumEnvelopes; ++i) {
      std::string number = std::to_string(i + 1);
      std::string attack_string = env_start + number + "_attack";
      std::string decay_string = env_start + number + "_decay";
      std::string release_string = env_start + number + "_release";
      if (settings.count(attack_string) == 0)
        break;

      float adjust_power = 3.0f / 4.0f;
      settings[attack_string] = std::pow(settings[attack_string], adjust_power);
      settings[decay_string] = std::pow(settings[decay_string], adjust_power);
      settings[release_string] = std::pow(settings[release_string], adjust_power);
    }
  }

  bool migrate_0_2_6_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.2.6") < 0;
  }

  void migrate_0_2_6(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    std::string lfo_start = "lfo_";

    for (int i = 0; i < modulith::kNumLfos; ++i) {
      std::string number = std::to_string(i + 1);
      std::string fade_string = lfo_start + number + "_fade_time";
      std::string delay_string = lfo_start + number + "_delay_time";
      settings[fade_string] = 0.0f;
      settings[delay_string] = 0.0f;
    }
  }

  bool migrate_0_2_7_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.2.7") < 0;
  }

  void migrate_0_2_7(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    static constexpr float adjustment = 0.70710678119f;
    float osc_1_level = settings["osc_1_level"];
    float osc_2_level = settings["osc_2_level"];
    float sub_level = settings["sub_level"];
    float sample_level = settings["sample_level"];
    osc_1_level = adjustment * osc_1_level * osc_1_level;
    osc_2_level = adjustment * osc_2_level * osc_2_level;
    sub_level = adjustment * sub_level * sub_level;
    sample_level = adjustment * sample_level * sample_level;

    settings["osc_1_level"] = sqrtf(osc_1_level);
    settings["osc_2_level"] = sqrtf(osc_2_level);
    settings["sub_level"] = sqrtf(sub_level);
    settings["sample_level"] = sqrtf(sample_level);
  }

  bool migrate_0_3_0_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.3.0") < 0;
  }

  void migrate_0_3_0(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float reverb_damping = settings["reverb_damping"];
    float reverb_feedback = settings["reverb_feedback"];
    settings["decay_time"] = (reverb_feedback - 0.8f) * 10.0f;
    settings["reverb_high_shelf_gain"] = -reverb_damping * 4.0f;
    settings["reverb_pre_high_cutoff"] = 128.0f;

    json new_modulations;
    for (json& modulation : modulations) {
      if (modulation["destination"] == "reverb_damping")
        modulation["destination"] = "reverb_high_shelf_gain";
      if (modulation["destination"] == "reverb_feedback")
        modulation["destination"] = "reverb_decay_time";

      new_modulations.push_back(modulation);
    }
    modulations = new_modulations;
  }

  bool migrate_0_3_1_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.3.1") < 0;
  }

  void migrate_0_3_1(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float sample_transpose = settings["sample_transpose"];
    float sample_keytrack = settings["sample_keytrack"];
    if (sample_keytrack)
      settings["sample_transpose"] = sample_transpose + 28.0f;
  }

  bool migrate_0_3_2_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.3.2") < 0;
  }

  void migrate_0_3_2(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float osc_1_transpose = settings["osc_1_transpose"];
    float osc_1_midi_track = settings["osc_1_midi_track"];
    if (osc_1_midi_track == 0.0f)
      settings["osc_1_transpose"] = osc_1_transpose - 48.0f;

    float osc_2_transpose = settings["osc_2_transpose"];
    float osc_2_midi_track = settings["osc_2_midi_track"];
    if (osc_2_midi_track == 0.0f)
      settings["osc_2_transpose"] = osc_2_transpose - 48.0f;
  }

  bool migrate_0_3_4_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.3.4") < 0;
  }

  void migrate_0_3_4(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float float_order = settings["effect_chain_order"];
    int effect_order[modulith::constants::kNumEffects];
    modulith::utils::decodeFloatToOrder(effect_order, float_order, modulith::constants::kNumEffects - 1);
    for (int i = 0; i < modulith::constants::kNumEffects - 1; ++i) {
      if (effect_order[i] >= modulith::constants::kFilterFx)
        effect_order[i] += 1;
    }
    effect_order[modulith::constants::kNumEffects - 1] = modulith::constants::kFilterFx;
    settings["effect_chain_order"] =
        modulith::utils::encodeOrderToFloat(effect_order, modulith::constants::kNumEffects);
  }

  bool migrate_0_3_5_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.3.5") < 0;
  }

  void migrate_0_3_5(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float osc_1_distortion_type = settings["osc_1_distortion_type"];
    float osc_2_distortion_type = settings["osc_2_distortion_type"];
    if (osc_1_distortion_type >= 10.0f)
      settings["osc_1_distortion_type"] = osc_1_distortion_type + 1.0f;
    if (osc_2_distortion_type >= 10.0f)
      settings["osc_2_distortion_type"] = osc_2_distortion_type + 1.0f;
  }

  bool migrate_0_3_6_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.3.6") < 0;
  }

  void migrate_0_3_6(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    std::string lfo_start = "lfo_";

    for (int i = 0; i < modulith::kNumLfos; ++i) {
      std::string sync_type_string = lfo_start + std::to_string(i + 1) + "_sync_type";
      if (settings.count(sync_type_string)) {
        float value = settings[sync_type_string];
        if (value >= 2.0f)
          settings[sync_type_string] = value - 1.0f;
      }
    }
  }

  bool migrate_0_3_7_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.3.7") < 0;
  }

  void migrate_0_3_7(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    PresetMigrations::convertBufferToPcm(sample, "samples");
    PresetMigrations::convertBufferToPcm(sample, "samples_stereo");
  }

  bool migrate_0_4_1_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.4.1") < 0;
  }

  void migrate_0_4_1(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    bool update = false;
    json new_modulations;
    for (json& modulation : modulations) {
      if (modulation["source"] == "perlin") {
        update = true;
        modulation["source"] = "random_1";
      }

      new_modulations.push_back(modulation);
    }

    if (update) {
      modulations = new_modulations;
      settings["random_1_sync"] = 0.0f;
      settings["random_1_frequency"] = 1.65149612947f;
      settings["random_1_stereo"] = 1.0f;
    }
  }

  bool migrate_0_4_3_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.4.3") < 0;
  }

  void migrate_0_4_3(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float osc_1_distortion_type = settings["osc_1_distortion_type"];
    float osc_1_distortion_amount = settings["osc_1_distortion_amount"];
    if (osc_1_distortion_type == modulith::SynthOscillator::kFormant) {
      settings["osc_1_distortion_amount"] = 0.5f + 0.5f * osc_1_distortion_amount;

      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "osc_1_distortion_amount") {
          std::string amount_string = "modulation_" + std::to_string(index) + "_amount";
          float last_amount = settings[amount_string];
          settings[amount_string] = 0.5f * last_amount;
        }

        index++;
      }
    }

    float osc_2_distortion_type = settings["osc_2_distortion_type"];
    float osc_2_distortion_amount = settings["osc_2_distortion_amount"];
    if (osc_2_distortion_type == modulith::SynthOscillator::kFormant) {
      settings["osc_2_distortion_amount"] = 0.5f + 0.5f * osc_2_distortion_amount;

      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "osc_2_distortion_amount") {
          std::string amount_string = "modulation_" + std::to_string(index) + "_amount";
          float last_amount = settings[amount_string];
          settings[amount_string] = 0.5f * last_amount;
        }

        index++;
      }
    }
  }

  bool migrate_0_4_4_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.4.4") < 0;
  }

  void migrate_0_4_4(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float osc_1_distortion_type = settings["osc_1_distortion_type"];
    float osc_1_distortion_amount = settings["osc_1_distortion_amount"];
    if (osc_1_distortion_type == modulith::SynthOscillator::kSync) {
      settings["osc_1_distortion_amount"] = 0.5f + 0.5f * osc_1_distortion_amount;

      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "osc_1_distortion_amount") {
          std::string amount_string = "modulation_" + std::to_string(index) + "_amount";
          float last_amount = settings[amount_string];
          settings[amount_string] = 0.5f * last_amount;
        }

        index++;
      }
    }

    float osc_2_distortion_type = settings["osc_2_distortion_type"];
    float osc_2_distortion_amount = settings["osc_2_distortion_amount"];
    if (osc_2_distortion_type == modulith::SynthOscillator::kSync) {
      settings["osc_2_distortion_amount"] = 0.5f + 0.5f * osc_2_distortion_amount;

      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "osc_2_distortion_amount") {
          std::string amount_string = "modulation_" + std::to_string(index) + "_amount";
          float last_amount = settings[amount_string];
          settings[amount_string] = 0.5f * last_amount;
        }

        index++;
      }
    }
  }

  bool migrate_0_4_5_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.4.5") < 0;
  }

  void migrate_0_4_5(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float compressor_low_band = settings["compressor_low_band"];
    float compressor_high_band = settings["compressor_high_band"];
    if (compressor_low_band && compressor_high_band)
      settings["compressor_enabled_bands"] = 0;
    else if (compressor_low_band)
      settings["compressor_enabled_bands"] = 1;
    else if (compressor_high_band)
      settings["compressor_enabled_bands"] = 2;
    else
      settings["compressor_enabled_bands"] = 3;
  }

  bool migrate_0_4_7_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.4.7") < 0 && settings.count("osc_1_distortion_type");
  }

  void migrate_0_4_7(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    static const int kRemapResolution = 32;

    float osc_1_distortion_type = settings["osc_1_distortion_type"];
    if (osc_1_distortion_type)
      settings["osc_1_distortion_type"] = osc_1_distortion_type - 1.0f;

    float osc_2_distortion_type = settings["osc_2_distortion_type"];
    if (osc_2_distortion_type)
      settings["osc_2_distortion_type"] = osc_2_distortion_type - 1.0f;

    if (osc_1_distortion_type == 1.0f)
      settings["osc_1_spectral_morph_type"] = modulith::SynthOscillator::kLowPass;

    if (osc_2_distortion_type == 1.0f)
      settings["osc_2_spectral_morph_type"] = modulith::SynthOscillator::kLowPass;

    json new_modulations;
    for (json& modulation : modulations) {
      if (osc_1_distortion_type == 1.0f && modulation["destination"] == "osc_1_distortion_amount")
        modulation["destination"] = "osc_1_spectral_morph_amount";
      else if (osc_2_distortion_type == 1.0f && modulation["destination"] == "osc_2_distortion_amount")
        modulation["destination"] = "osc_2_spectral_morph_amount";

      new_modulations.push_back(modulation);
    }

    osc_1_distortion_type = settings["osc_1_distortion_type"];
    osc_2_distortion_type = settings["osc_2_distortion_type"];
    if (osc_1_distortion_type == 7 || osc_1_distortion_type == 8 || osc_1_distortion_type == 9) {
      float original_fm_amount = settings["osc_1_distortion_amount"];
      float new_fm_amount = std::pow(original_fm_amount, 1.0f / 2.0f);
      settings["osc_1_distortion_amount"] = new_fm_amount;

      int index = 1;
      for (json& modulation : new_modulations) {
        if (modulation["destination"] == "osc_1_distortion_amount") {
          std::string number = std::to_string(index);
          std::string amount_string = "modulation_" + number + "_amount";
          float last_amount = settings[amount_string];
          if (last_amount == 0.0f)
            continue;

          bool bipolar = settings["modulation_" + number + "_bipolar"] != 0.0f;
          float min = std::min(original_fm_amount, original_fm_amount + last_amount);
          float max = std::max(original_fm_amount, original_fm_amount + last_amount);

          if (bipolar) {
            min = std::min(original_fm_amount + last_amount * 0.5f, original_fm_amount - last_amount * 0.5f);
            max = std::max(original_fm_amount + last_amount * 0.5f, original_fm_amount - last_amount * 0.5f);
          }

          float min_target = std::pow(min, 1.0f / 2.0f);
          float max_target = std::pow(max, 1.0f / 2.0f);
          float new_amount = max_target - min_target;
          if (bipolar)
            new_amount = 2.0f * std::max(new_fm_amount - min_target, max_target - new_fm_amount);
          settings[amount_string] = new_amount;

          LineGenerator scale;
          scale.initLinear();
          scale.setNumPoints(kRemapResolution);
          for (int i = 0; i < kRemapResolution; ++i) {
            float t = i / (kRemapResolution - 1.0f);
            float old_value = modulith::utils::interpolate(min, max, t);
            float adjusted_old_value = std::pow(old_value, 1.0f / 2.0f);
            float y = 1.0f - (adjusted_old_value - min_target) / new_amount;
            scale.setPoint(i, std::pair<float, float>(t, y));
          }
          modulation["line_mapping"] = scale.stateToJson();
        }
        index++;
      }
    }

    if (osc_2_distortion_type == 7 || osc_2_distortion_type == 8 || osc_2_distortion_type == 9) {
      float original_fm_amount = settings["osc_2_distortion_amount"];
      float new_fm_amount = std::pow(original_fm_amount, 1.0f / 2.0f);
      settings["osc_2_distortion_amount"] = new_fm_amount;

      int index = 1;
      for (json& modulation : new_modulations) {
        if (modulation["destination"] == "osc_2_distortion_amount") {
          std::string number = std::to_string(index);
          std::string amount_string = "modulation_" + number + "_amount";
          float last_amount = settings[amount_string];
          if (last_amount == 0.0f)
            continue;

          bool bipolar = settings["modulation_" + number + "_bipolar"] != 0.0f;
          float min = std::min(original_fm_amount, original_fm_amount + last_amount);
          float max = std::max(original_fm_amount, original_fm_amount + last_amount);

          if (bipolar) {
            min = std::min(original_fm_amount + last_amount * 0.5f, original_fm_amount - last_amount * 0.5f);
            max = std::max(original_fm_amount + last_amount * 0.5f, original_fm_amount - last_amount * 0.5f);
          }

          float min_target = std::pow(min, 1.0f / 2.0f);
          float max_target = std::pow(max, 1.0f / 2.0f);
          float new_amount = max_target - min_target;
          if (bipolar)
            new_amount = 2.0f * std::max(new_fm_amount - min_target, max_target - new_fm_amount);
          settings[amount_string] = new_amount;

          LineGenerator scale;
          scale.initLinear();
          scale.setNumPoints(kRemapResolution);
          for (int i = 0; i < kRemapResolution; ++i) {
            float t = i / (kRemapResolution - 1.0f);
            float old_value = modulith::utils::interpolate(min, max, t);
            float adjusted_old_value = std::pow(old_value, 1.0f / 2.0f);
            float y = 1.0f - (adjusted_old_value - min_target) / new_amount;
            scale.setPoint(i, std::pair<float, float>(t, y));
          }
          modulation["line_mapping"] = scale.stateToJson();
        }
        index++;
      }
    }

    modulations = new_modulations;
  }

  bool migrate_0_5_0_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.5.0") < 0 && settings.count("sub_on");
  }

  void migrate_0_5_0(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    settings["osc_3_on"] = settings["sub_on"];
    settings["osc_3_level"] = settings["sub_level"];
    settings["osc_3_pan"] = settings["sub_pan"];
    settings["osc_3_transpose"] = settings["sub_transpose"];

    if (settings.count("sub_transpose_quantize"))
      settings["osc_3_transpose_quantize"] = settings["sub_transpose_quantize"];

    settings["osc_3_tune"] = settings["sub_tune"];
    settings["osc_3_phase"] = 0.25f;
    settings["osc_3_random_phase"] = 0.0f;

    float sub_waveform = settings["sub_waveform"];
    settings["osc_3_wave_frame"] = sub_waveform * 257.0f / 6.0f;

    float sub_filter1 = settings["filter_1_sub_input"];
    float sub_filter2 = settings["filter_2_sub_input"];
    float sub_direct_out = settings["sub_direct_out"];
    if (sub_direct_out)
      settings["osc_3_destination"] = 4.0f;
    else if (sub_filter1 && sub_filter2)
      settings["osc_3_destination"] = 2.0f;
    else if (sub_filter2)
      settings["osc_3_destination"] = 1.0f;
    else if (sub_filter1)
      settings["osc_3_destination"] = 0.0f;
    else
      settings["osc_3_destination"] = 3.0f;

    float osc1_filter1 = settings["filter_1_osc1_input"];
    float osc1_filter2 = settings["filter_2_osc1_input"];
    if (osc1_filter1 && osc1_filter2)
      settings["osc_1_destination"] = 2.0f;
    else if (osc1_filter2)
      settings["osc_1_destination"] = 1.0f;
    else if (osc1_filter1)
      settings["osc_1_destination"] = 0.0f;
    else
      settings["osc_1_destination"] = 3.0f;

    float osc2_filter1 = settings["filter_1_osc2_input"];
    float osc2_filter2 = settings["filter_2_osc2_input"];
    if (osc2_filter1 && osc2_filter2)
      settings["osc_2_destination"] = 2.0f;
    else if (osc2_filter2)
      settings["osc_2_destination"] = 1.0f;
    else if (osc2_filter1)
      settings["osc_2_destination"] = 0.0f;
    else
      settings["osc_2_destination"] = 3.0f;

    float sample_filter1 = settings["filter_1_sample_input"];
    float sample_filter2 = settings["filter_2_sample_input"];
    if (sample_filter1 && sample_filter2)
      settings["sample_destination"] = 2.0f;
    else if (sample_filter2)
      settings["sample_destination"] = 1.0f;
    else if (sample_filter1)
      settings["sample_destination"] = 0.0f;
    else
      settings["sample_destination"] = 3.0f;

    modulith::Wavetable wavetable(modulith::kNumOscillatorWaveFrames);
    WavetableCreator wavetable_creator(&wavetable);
    wavetable_creator.initPredefinedWaves();
    wavetable_creator.setName("Sub");

    json new_wavetables;
    for (int i = (int)wavetables.size() - 1; i >= 0; --i)
      new_wavetables.push_back(wavetables[i]);

    new_wavetables.push_back(wavetable_creator.stateToJson());
    settings["wavetables"] = new_wavetables;

    json new_modulations;
    for (json& modulation : modulations) {
      if (modulation["destination"] == "sub_transpose")
        modulation["destination"] = "osc_3_transpose";
      else if (modulation["destination"] == "sub_tune")
        modulation["destination"] = "osc_3_tune";
      else if (modulation["destination"] == "sub_level")
        modulation["destination"] = "osc_3_level";
      else if (modulation["destination"] == "sub_pan")
        modulation["destination"] = "osc_3_pan";

      new_modulations.push_back(modulation);
    }

    modulations = new_modulations;
  }

  bool migrate_0_5_5_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.5.5") < 0;
  }

  void migrate_0_5_5(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float flanger_tempo = settings["flanger_tempo"];
    settings["flanger_tempo"] = flanger_tempo + 1.0f;

    float phaser_tempo = settings["phaser_tempo"];
    settings["phaser_tempo"] = phaser_tempo + 1.0f;

    float chorus_tempo = settings["chorus_tempo"];
    settings["chorus_tempo"] = chorus_tempo + 1.0f;

    float delay_tempo = settings["delay_tempo"];
    settings["delay_tempo"] = delay_tempo + 1.0f;

    std::string lfo_start = "lfo_";
    for (int i = 0; i < modulith::kNumLfos; ++i) {
      std::string tempo_string = lfo_start + std::to_string(i + 1) + "_tempo";
      if (settings.count(tempo_string)) {
        float tempo = settings[tempo_string];
        settings[tempo_string] = tempo + 1.0f;
      }
    }

    std::string random_start = "random_";
    for (int i = 0; i < modulith::kNumRandomLfos; ++i) {
      std::string tempo_string = random_start + std::to_string(i + 1) + "_tempo";
      if (settings.count(tempo_string)) {
        float tempo = settings[tempo_string];
        settings[tempo_string] = tempo + 1.0f;
      }
    }
  }

  bool migrate_0_5_7_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.5.7") < 0;
  }

  void migrate_0_5_7(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    settings["delay_aux_sync"] = settings["delay_sync"];
    settings["delay_aux_frequency"] = settings["delay_frequency"];
    settings["delay_aux_tempo"] = settings["delay_tempo"];

    float style = settings["delay_style"];
    if (style)
      settings["delay_style"] = style + 1.0f;
  }

  bool migrate_0_5_8_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.5.8") < 0;
  }

  void migrate_0_5_8(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    settings["chorus_damping"] = 1.0f;
  }

  bool migrate_0_6_5_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.6.5") < 0;
  }

  void migrate_0_6_5(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    settings["stereo_mode"] = 1.0f;
    float routing = settings["stereo_routing"];
    routing *= 0.125f;
    if (routing < 0.0f)
      settings["stereo_routing"] = 1.0f - routing;
    else
      settings["stereo_routing"] = routing;
  }

  bool migrate_0_6_6_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.6.6") < 0;
  }

  void migrate_0_6_6(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float stereo_mode = settings["stereo_mode"];
    float routing = settings["stereo_routing"];
    if (stereo_mode == 0.0f)
      settings["stereo_routing"] = 1.0f - routing;
  }

  bool migrate_0_6_7_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.6.7") < 0;
  }

  void migrate_0_6_7(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float chorus_damping = settings["chorus_damping"];
    settings["chorus_cutoff"] = 20.0f;
    settings["chorus_spread"] = chorus_damping;

    json new_modulations;
    for (json& modulation : modulations) {
      if (modulation["destination"] == "chorus_damping")
        modulation["destination"] = "chorus_spread";

      new_modulations.push_back(modulation);
    }
    modulations = new_modulations;
  }

  bool migrate_0_7_1_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.7.1") < 0;
  }

  void migrate_0_7_1(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float osc_1_spectral_morph_type = 0.0f;
    if (settings.count("osc_1_spectral_morph_type"))
      osc_1_spectral_morph_type = settings["osc_1_spectral_morph_type"];

    float osc_2_spectral_morph_type = 0.0f;
    if (settings.count("osc_2_spectral_morph_type"))
      osc_2_spectral_morph_type = settings["osc_2_spectral_morph_type"];

    if (osc_1_spectral_morph_type == 9.0f) {
      float osc_1_spectral_morph_amount = settings["osc_1_spectral_morph_amount"];
      settings["osc_1_spectral_morph_amount"] = -0.5f * osc_1_spectral_morph_amount + 0.5f;

      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "osc_1_spectral_morph_amount") {
          std::string name = "modulation_" + std::to_string(index) + "_amount";
          float modulation_amount = settings[name];
          settings[name] = modulation_amount * -0.5f;
        }

        index++;
      }
    }
    if (osc_2_spectral_morph_type == 9.0f) {
      float osc_2_spectral_morph_amount = settings["osc_2_spectral_morph_amount"];
      settings["osc_2_spectral_morph_amount"] = -0.5f * osc_2_spectral_morph_amount + 0.5f;

      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "osc_2_spectral_morph_amount") {
          std::string name = "modulation_" + std::to_string(index) + "_amount";
          float modulation_amount = settings[name];
          settings[name] = modulation_amount * -0.5f;
        }

        index++;
      }
    }
  }

  bool migrate_0_7_5_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.7.5") < 0;
  }

  void migrate_0_7_5(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    static constexpr float kFlangerCenterMultiply = 48.0f / 128.0f;
    static constexpr float kFlangerCenterOffset = 53.69f;
    static constexpr float kPhaserCenterMultiply = 48.0f / 128.0f;

    if (settings.count("flanger_center")) {
      float flanger_center = settings["flanger_center"];
      settings["flanger_center"] = flanger_center + kFlangerCenterOffset;
    }

    int index = 1;
    for (json& modulation : modulations) {
      if (modulation["destination"] == "flanger_center") {
        std::string name = "modulation_" + std::to_string(index) + "_amount";
        float modulation_amount = settings[name];
        settings[name] = modulation_amount * kFlangerCenterMultiply;
      }
      if (modulation["destination"] == "phaser_center") {
        std::string name = "modulation_" + std::to_string(index) + "_amount";
        float modulation_amount = settings[name];
        settings[name] = modulation_amount * kPhaserCenterMultiply;
      }

      index++;
    }
  }

  bool migrate_0_7_6_a_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.7.6") < 0;
  }

  void migrate_0_7_6_a(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    int filter_1_model = settings["filter_1_model"];
    int filter_2_model = settings["filter_2_model"];

    if (filter_1_model == 6) {
      int filter_1_style = settings["filter_1_style"];
      if (filter_1_style == 1)
        settings["filter_1_style"] = 3;
    }

    if (filter_2_model == 6) {
      int filter_2_style = settings["filter_2_style"];
      if (filter_2_style == 1)
        settings["filter_2_style"] = 3;
    }

    if (settings.count("filter_fx_model")) {
      int filter_fx_model = settings["filter_fx_model"];
      if (filter_fx_model == 6) {
        int filter_fx_style = settings["filter_fx_style"];
        if (filter_fx_style == 1)
          settings["filter_fx_style"] = 3;
      }
    }
  }

  bool migrate_0_7_6_b_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.7.6") < 0;
  }

  void migrate_0_7_6_b(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    if (settings.count("osc_1_spectral_morph_type")) {
      float osc_1_spectral_morph_type = settings["osc_1_spectral_morph_type"];
      if (osc_1_spectral_morph_type == 10.0f)
        settings["osc_1_spectral_morph_type"] = 7.0f;
    }

    if (settings.count("osc_2_spectral_morph_type")) {
      float osc_2_spectral_morph_type = settings["osc_2_spectral_morph_type"];
      if (osc_2_spectral_morph_type == 10.0f)
        settings["osc_2_spectral_morph_type"] = 7.0f;
    }

    if (settings.count("osc_3_spectral_morph_type")) {
      float osc_3_spectral_morph_type = settings["osc_3_spectral_morph_type"];
      if (osc_3_spectral_morph_type == 10.0f)
        settings["osc_3_spectral_morph_type"] = 7.0f;
    }
  }

  bool migrate_0_8_1_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.8.1") < 0;
  }

  void migrate_0_8_1(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    for (int i = 0; i < modulith::kNumLfos; ++i) {
      std::string name = "lfo_" + std::to_string(i) + "_smooth_mode";
      settings[name] = 0.0f;
    }
  }

  bool migrate_0_9_0_applies([[maybe_unused]] const std::string& version, [[maybe_unused]] const json& settings) {
    return PresetMigrations::compareVersionStrings(version, "0.9.0") < 0;
  }

  void migrate_0_9_0(PresetMigrations::State& state) {
    [[maybe_unused]] json& settings = state.settings;
    [[maybe_unused]] json& modulations = state.modulations;
    [[maybe_unused]] json& sample = state.sample;
    [[maybe_unused]] json& wavetables = state.wavetables;

    float filter_1_model = settings["filter_1_model"];
    if (filter_1_model == 4) {
      settings["filter_1_blend"] = 0.0f;
      settings["filter_1_style"] = 0.0f;
      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "filter_1_blend") {
          std::string name = "modulation_" + std::to_string(index) + "_amount";
          settings[name] = 0.0f;
        }

        index++;
      }
    }

    float filter_2_model = settings["filter_2_model"];
    if (filter_2_model == 4) {
      settings["filter_2_blend"] = 0.0f;
      settings["filter_2_style"] = 0.0f;
      int index = 1;
      for (json& modulation : modulations) {
        if (modulation["destination"] == "filter_2_blend") {
          std::string name = "modulation_" + std::to_string(index) + "_amount";
          settings[name] = 0.0f;
        }

        index++;
      }
    }
  }
} // namespace

const std::vector<PresetMigrations::Step>& PresetMigrations::steps() {
  static const std::vector<Step> kSteps = {
    { "0.2.0", "migrate_0_2_0", migrate_0_2_0_applies, migrate_0_2_0 },
    { "0.2.1", "migrate_0_2_1", migrate_0_2_1_applies, migrate_0_2_1 },
    { "0.2.4", "migrate_0_2_4", migrate_0_2_4_applies, migrate_0_2_4 },
    { "0.2.5", "migrate_0_2_5", migrate_0_2_5_applies, migrate_0_2_5 },
    { "0.2.6", "migrate_0_2_6", migrate_0_2_6_applies, migrate_0_2_6 },
    { "0.2.7", "migrate_0_2_7", migrate_0_2_7_applies, migrate_0_2_7 },
    { "0.3.0", "migrate_0_3_0", migrate_0_3_0_applies, migrate_0_3_0 },
    { "0.3.1", "migrate_0_3_1", migrate_0_3_1_applies, migrate_0_3_1 },
    { "0.3.2", "migrate_0_3_2", migrate_0_3_2_applies, migrate_0_3_2 },
    { "0.3.4", "migrate_0_3_4", migrate_0_3_4_applies, migrate_0_3_4 },
    { "0.3.5", "migrate_0_3_5", migrate_0_3_5_applies, migrate_0_3_5 },
    { "0.3.6", "migrate_0_3_6", migrate_0_3_6_applies, migrate_0_3_6 },
    { "0.3.7", "migrate_0_3_7", migrate_0_3_7_applies, migrate_0_3_7 },
    { "0.4.1", "migrate_0_4_1", migrate_0_4_1_applies, migrate_0_4_1 },
    { "0.4.3", "migrate_0_4_3", migrate_0_4_3_applies, migrate_0_4_3 },
    { "0.4.4", "migrate_0_4_4", migrate_0_4_4_applies, migrate_0_4_4 },
    { "0.4.5", "migrate_0_4_5", migrate_0_4_5_applies, migrate_0_4_5 },
    { "0.4.7", "migrate_0_4_7", migrate_0_4_7_applies, migrate_0_4_7 },
    { "0.5.0", "migrate_0_5_0", migrate_0_5_0_applies, migrate_0_5_0 },
    { "0.5.5", "migrate_0_5_5", migrate_0_5_5_applies, migrate_0_5_5 },
    { "0.5.7", "migrate_0_5_7", migrate_0_5_7_applies, migrate_0_5_7 },
    { "0.5.8", "migrate_0_5_8", migrate_0_5_8_applies, migrate_0_5_8 },
    { "0.6.5", "migrate_0_6_5", migrate_0_6_5_applies, migrate_0_6_5 },
    { "0.6.6", "migrate_0_6_6", migrate_0_6_6_applies, migrate_0_6_6 },
    { "0.6.7", "migrate_0_6_7", migrate_0_6_7_applies, migrate_0_6_7 },
    { "0.7.1", "migrate_0_7_1", migrate_0_7_1_applies, migrate_0_7_1 },
    { "0.7.5", "migrate_0_7_5", migrate_0_7_5_applies, migrate_0_7_5 },
    { "0.7.6", "migrate_0_7_6_a", migrate_0_7_6_a_applies, migrate_0_7_6_a },
    { "0.7.6", "migrate_0_7_6_b", migrate_0_7_6_b_applies, migrate_0_7_6_b },
    { "0.8.1", "migrate_0_8_1", migrate_0_8_1_applies, migrate_0_8_1 },
    { "0.9.0", "migrate_0_9_0", migrate_0_9_0_applies, migrate_0_9_0 },
  };
  return kSteps;
}

json PresetMigrations::migrate(json state) {
  State migration;
  migration.settings = state["settings"];
  migration.modulations = migration.settings["modulations"];
  migration.sample = migration.settings["sample"];
  migration.wavetables = migration.settings["wavetables"];

  std::string version = state["synth_version"];
  for (const Step& step : steps()) {
    if (step.applies(version, migration.settings))
      step.apply(migration);
  }

  migration.settings["modulations"] = migration.modulations;
  migration.settings["sample"] = migration.sample;
  state["settings"] = migration.settings;
  return state;
}

void PresetMigrations::convertBufferToPcm(json& data, const std::string& field) {
  if (data.count(field) == 0)
    return;

  MemoryOutputStream decoded;
  std::string wave_data = data[field];
  Base64::convertFromBase64(decoded, wave_data);
  int size = static_cast<int>(decoded.getDataSize()) / sizeof(float);
  std::unique_ptr<float[]> float_data = std::make_unique<float[]>(size);
  memcpy(float_data.get(), decoded.getData(), size * sizeof(float));
  std::unique_ptr<int16_t[]> pcm_data = std::make_unique<int16_t[]>(size);
  modulith::utils::floatToPcmData(pcm_data.get(), float_data.get(), size);

  String encoded = Base64::toBase64(pcm_data.get(), sizeof(int16_t) * size);
  data[field] = encoded.toStdString();
}

void PresetMigrations::convertPcmToFloatBuffer(json& data, const std::string& field) {
  if (data.count(field) == 0)
    return;

  MemoryOutputStream decoded;
  std::string wave_data = data[field];
  Base64::convertFromBase64(decoded, wave_data);
  int size = static_cast<int>(decoded.getDataSize()) / sizeof(int16_t);
  std::unique_ptr<int16_t[]> pcm_data = std::make_unique<int16_t[]>(size);
  memcpy(pcm_data.get(), decoded.getData(), size * sizeof(int16_t));
  std::unique_ptr<float[]> float_data = std::make_unique<float[]>(size);
  modulith::utils::pcmToFloatData(float_data.get(), pcm_data.get(), size);

  String encoded = Base64::toBase64(float_data.get(), sizeof(float) * size);
  data[field] = encoded.toStdString();
}

int PresetMigrations::compareFeatureVersionStrings(String a, String b) {
  a.trim();
  b.trim();

  return compareVersionStrings(a.upToLastOccurrenceOf(".", false, true), b.upToLastOccurrenceOf(".", false, true));
}

int PresetMigrations::compareVersionStrings(String a, String b) {
  a.trim();
  b.trim();

  if (a.isEmpty() && b.isEmpty())
    return 0;

  String major_version_a = a.upToFirstOccurrenceOf(".", false, true);
  String major_version_b = b.upToFirstOccurrenceOf(".", false, true);

  if (!major_version_a.containsOnly("0123456789"))
    major_version_a = "0";
  if (!major_version_b.containsOnly("0123456789"))
    major_version_b = "0";

  int major_value_a = major_version_a.getIntValue();
  int major_value_b = major_version_b.getIntValue();

  if (major_value_a > major_value_b)
    return 1;
  else if (major_value_a < major_value_b)
    return -1;
  return compareVersionStrings(a.fromFirstOccurrenceOf(".", false, true), b.fromFirstOccurrenceOf(".", false, true));
}
