/* Copyright 2013-2019 Matt Tytel, 2026 Modulith contributors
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

#include "routing.h"

#include "futils.h"
#include "matrix.h"
#include "utils.h"

namespace modulith::graph {
  namespace {
    const ParamSpec kRoutingParams[Routing::kNumParams] = {
      { "amount", -1.0f, 1.0f, 0.0f },
      { "power", -10.0f, 10.0f, 0.0f },
    };

    force_inline poly_float stereoScale(bool stereo) {
      return poly_float(1.0f) - (constants::kRightOne * (stereo ? 2.0f : 0.0f));
    }
  } // namespace

  std::span<const ParamSpec> Routing::paramSpecs() {
    return kRoutingParams;
  }

  Routing::Routing(std::string id) : id_(std::move(id)), map_(std::make_shared<LineGenerator>()) {
    for (int i = 0; i < kNumParams; ++i)
      params_[i].init(kRoutingParams[i]);
    map_->initLinear();
  }

  void Routing::resetSlot(int slot) {
    amount_state_[slot] = 0.0f;
    power_state_[slot] = 0.0f;
    last_value_[slot] = 0.0f;
  }

  poly_float Routing::remap(poly_float value) {
    mono_float* buffer = map_->getCubicInterpolationBuffer();
    mono_float resolution = map_->resolution();
    poly_float boost = utils::clamp(value * resolution, 0.0f, resolution);
    poly_int indices = utils::clamp(utils::toInt(boost), 0, resolution - 1);
    poly_float t = boost - utils::toFloat(indices);
    matrix interpolation_matrix = utils::getCatmullInterpolationMatrix(t);
    matrix value_matrix = utils::getValueMatrix(buffer, indices);
    value_matrix.transpose();
    return utils::clamp(interpolation_matrix.multiplyAndSumRows(value_matrix), -1.0f, 1.0f);
  }

  poly_float Routing::controlValue(poly_float source_value, mono_float destination_range, mono_float fade) {
    if (bypass())
      return 0.0f;

    poly_float input = utils::clamp(source_value, 0.0f, 1.0f);
    if (!map_->linear())
      input = remap(input);

    poly_float polarity = bipolar() ? 1.0f : 0.0f;
    poly_float polarity_pre_scale = polarity + 1.0f;
    poly_float polarity_post_scale = (-polarity * 0.5f + 1.0f) * stereoScale(stereo());
    poly_float shift = input * polarity_pre_scale - polarity;
    poly_float magnitude = poly_float::abs(shift);
    poly_mask sign_mask = poly_float::sign_mask(shift);
    poly_float curve_power = -params_[kPower].output()->buffer[0];
    poly_float shaped = futils::powerScale(magnitude, curve_power);
    poly_float amount = utils::clamp(params_[kAmount].output()->buffer[0], -1.0f, 1.0f);
    poly_float raw = ((amount * shaped) ^ sign_mask) * polarity_post_scale;
    return raw * (destination_range * fade);
  }

  void Routing::addInterpolated(poly_float* dest, int num_samples, int slot, poly_float value, poly_mask reset_mask) {
    poly_float start = utils::maskLoad(last_value_[slot], value, reset_mask);
    last_value_[slot] = value;
    poly_float delta = (value - start) * (1.0f / num_samples);
    poly_float current = start;
    for (int i = 0; i < num_samples; ++i) {
      current += delta;
      dest[i] += current;
    }
  }

  void Routing::addAudioRate(poly_float* dest, int num_samples, int slot, const poly_float* source,
                             mono_float destination_range, mono_float fade, poly_mask reset_mask) {
    if (bypass()) {
      resetSlot(slot);
      return;
    }

    poly_float polarity = bipolar() ? 1.0f : 0.0f;
    poly_float stereo_scale = stereoScale(stereo());
    poly_float amount = utils::clamp(params_[kAmount].output()->buffer[0], -1.0f, 1.0f);
    poly_float power = -params_[kPower].output()->buffer[0];
    bool using_power = (poly_float::notEqual(0.0f, power) | poly_float::notEqual(0.0f, power_state_[slot])).anyMask();
    bool using_map = !map_->linear();
    float sample_inc = 1.0f / num_samples;

    if (!using_power) {
      poly_float bipolar_offset = -polarity * 0.5f;
      poly_float target = amount * stereo_scale * (destination_range * fade);
      poly_float current = utils::maskLoad(amount_state_[slot], target, reset_mask);
      poly_float delta = (target - current) * sample_inc;
      for (int i = 0; i < num_samples; ++i) {
        current += delta;
        poly_float value = using_map ? remap(source[i]) : source[i];
        dest[i] += (value + bipolar_offset) * current;
      }
      amount_state_[slot] = target;
      power_state_[slot] = power;
      return;
    }

    poly_float polarity_pre_scale = polarity + 1.0f;
    poly_float polarity_post_scale = (-polarity * 0.5f + 1.0f) * stereo_scale;
    poly_float target = amount * (destination_range * fade);
    poly_float current = utils::maskLoad(amount_state_[slot], target, reset_mask);
    poly_float current_power = utils::maskLoad(power_state_[slot], power, reset_mask);
    poly_float delta = (target - current) * sample_inc;
    poly_float delta_power = (power - current_power) * sample_inc;
    for (int i = 0; i < num_samples; ++i) {
      current += delta;
      current_power += delta_power;
      poly_float value = using_map ? remap(source[i]) : source[i];
      poly_float shift = value * polarity_pre_scale - polarity;
      poly_float magnitude = poly_float::abs(shift);
      poly_mask sign_mask = poly_float::sign_mask(shift);
      poly_float shaped = futils::powerScale(magnitude, current_power);
      dest[i] += ((current * shaped) ^ sign_mask) * polarity_post_scale;
    }
    amount_state_[slot] = target;
    power_state_[slot] = power;
  }
} // namespace modulith::graph
