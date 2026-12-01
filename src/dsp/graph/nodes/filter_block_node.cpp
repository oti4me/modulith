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


// The Filter Block: two filters with a waveshaper between them, in one of eight layouts,
// with a feedback loop round the lot. It is Surge XT's filter section (its QuadFilterChain),
// built on that project's own filter and waveshaper libraries (third_party/sst, GPL-3.0),
// so that its patches keep the character of its filters. A per-voice insert.
//
// Our four lanes are two voices' left and right; Surge's quad units process four values at
// once, so one unit serves both voices and both sides.

// First: SIMDe (under the Surge headers) takes HUGE_VAL being defined to mean <cmath> is
// in, and calls std::floor and friends. With MSVC an intrinsics header defines it through
// <math.h> alone.
#include <cmath>

#include "sst/filters.h"
#include "sst/waveshapers.h"
#include "sst/basic-blocks/dsp/Clippers.h"

#include "node_library.h"

#include "synth_parameters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>

namespace modulith::graph {
  namespace {
    namespace sf = sst::filters;
    namespace sw = sst::waveshapers;

    enum BlockParam {
      kConfig,
      kFeedback,
      kBalance,
      kType1,
      kSubtype1,
      kCutoff1,
      kResonance1,
      kKeytrack1,
      kType2,
      kSubtype2,
      kCutoff2,
      kResonance2,
      kKeytrack2,
      kShaper,
      kDrive,
      kOffset2,
      kLinkResonance,
      kNumBlockParams
    };
    enum Config { kSerial1, kSerial2, kSerial3, kDual1, kDual2, kStereo, kRing, kWide };

    constexpr int kChunk = 8; // coefficients glide over this many samples
    constexpr int kDelay = sf::utilities::MAX_FB_COMB + sf::utilities::SincTable::FIRipol_N;

    const std::vector<ParamSpec>& blockParams() {
      static const std::vector<std::string> type_names = [] {
        std::vector<std::string> names;
        for (int i = 0; i < static_cast<int>(sf::num_filter_types); ++i)
          names.emplace_back(sf::filter_type_names[i]);
        return names;
      }();
      static const std::vector<std::string> shaper_names = [] {
        std::vector<std::string> names;
        for (int i = 0; i < static_cast<int>(sw::WaveshaperType::n_ws_types); ++i)
          names.emplace_back(sw::wst_names[i]);
        return names;
      }();
      static const std::vector<std::string> config_names = { "Serial 1", "Serial 2", "Serial 3", "Dual 1",
                                                             "Dual 2",   "Stereo",   "Ring",     "Wide" };
      static const std::vector<std::string> switch_names = { "Off", "On" };
      struct Row {
          const char* name;
          const char* label;
          float min, max, value, multiply;
          const char* units;
          const std::vector<std::string>* names;
      };
      static const float types = static_cast<float>(type_names.size() - 1);
      static const float shapers = static_cast<float>(shaper_names.size() - 1);
      static const Row rows[kNumBlockParams] = {
        { "config", "Layout", 0, 7, 0, 1, "", &config_names },
        { "feedback", "Feedback", -4, 4, 0, 100, "%", nullptr },
        { "balance", "Balance", -1, 1, 0, 100, "%", nullptr },
        { "type_1", "Filter 1", 0, types, 1, 1, "", &type_names },
        { "subtype_1", "Variant 1", 0, 15, 0, 1, "", nullptr },
        { "cutoff_1", "Cutoff 1", -60, 70, 70, 1, " semitones", nullptr },
        { "resonance_1", "Reso 1", 0, 1, 0, 100, "%", nullptr },
        { "keytrack_1", "Key Trk 1", 0, 1, 0, 100, "%", nullptr },
        { "type_2", "Filter 2", 0, types, 0, 1, "", &type_names },
        { "subtype_2", "Variant 2", 0, 15, 0, 1, "", nullptr },
        { "cutoff_2", "Cutoff 2", -60, 70, 70, 1, " semitones", nullptr },
        { "resonance_2", "Reso 2", 0, 1, 0, 100, "%", nullptr },
        { "keytrack_2", "Key Trk 2", 0, 1, 0, 100, "%", nullptr },
        { "shaper", "Shaper", 0, shapers, 0, 1, "", &shaper_names },
        { "drive", "Drive", -48, 48, 0, 1, " dB", nullptr },
        { "offset_2", "Cutoff 2 Follows 1", 0, 1, 0, 1, "", &switch_names },
        { "link_resonance", "Reso 2 Follows 1", 0, 1, 0, 1, "", &switch_names },
      };
      static const std::vector<ValueDetails> details = [] {
        std::vector<ValueDetails> all(kNumBlockParams);
        for (int i = 0; i < kNumBlockParams; ++i) {
          ValueDetails& d = all[static_cast<size_t>(i)];
          d.name = rows[i].name;
          d.min = rows[i].min;
          d.max = rows[i].max;
          d.default_value = rows[i].value;
          d.display_multiply = rows[i].multiply;
          d.display_units = rows[i].units;
          d.display_name = rows[i].label;
          bool whole = rows[i].names != nullptr || i == kSubtype1 || i == kSubtype2;
          d.value_scale = whole ? ValueDetails::kIndexed : ValueDetails::kLinear;
          if (rows[i].names)
            d.string_lookup = rows[i].names->data();
        }
        return all;
      }();
      static const std::vector<ParamSpec> params = [] {
        std::vector<ParamSpec> all;
        for (const ValueDetails& d : details) {
          ParamSpec spec;
          spec.name = d.name;
          spec.min = d.min;
          spec.max = d.max;
          spec.default_value = d.default_value;
          spec.rate = ParamRate::kControl;
          spec.details = &d;
          all.push_back(spec);
        }
        return all;
      }();
      return params;
    }

    // The libraries build their tables the first time each is needed. That must not happen
    // on the audio thread: every filter and every shaper is run once here, when the first
    // block is prepared.
    void warmUp() {
      static const bool done = [] {
        std::vector<float> delay(static_cast<size_t>(4 * kDelay), 0.0f);
        for (int type = 1; type < static_cast<int>(sf::num_filter_types); ++type) {
          for (int variant = 0; variant < std::max(1, sf::fut_subcount[type]); ++variant) {
            sf::FilterUnitQFPtr unit = sf::GetQFPtrFilterUnit(static_cast<sf::FilterType>(type), static_cast<sf::FilterSubType>(variant));
            if (!unit)
              continue;
            sf::FilterCoefficientMaker<> maker;
            maker.setSampleRateAndBlockSize(48000.0f, kChunk);
            maker.Reset();
            sf::QuadFilterUnitState state{};
            for (int lane = 0; lane < 4; ++lane) {
              state.DB[lane] = delay.data() + static_cast<size_t>(lane * kDelay);
              state.active[lane] = static_cast<int>(0xffffffff);
              state.WP[lane] = 0;
            }
            state.sampleRate = 48000.0f;
            state.sampleRateInv = 1.0f / 48000.0f;
            for (float cutoff : { -30.0f, 20.0f }) {
              maker.MakeCoeffs(cutoff, 0.5f, static_cast<sf::FilterType>(type), static_cast<sf::FilterSubType>(variant), nullptr, false);
              maker.updateState(state);
              for (int i = 0; i < kChunk; ++i)
                unit(&state, SIMD_MM(set1_ps)(0.1f));
              maker.updateCoefficients(state);
            }
          }
        }
        for (int type = 1; type < static_cast<int>(sw::WaveshaperType::n_ws_types); ++type) {
          sw::QuadWaveshaperPtr shape = sw::GetQuadWaveshaper(static_cast<sw::WaveshaperType>(type));
          if (!shape)
            continue;
          sw::QuadWaveshaperState state{};
          float registers[sw::n_waveshaper_registers];
          sw::initializeWaveshaperRegister(static_cast<sw::WaveshaperType>(type), registers);
          for (int i = 0; i < sw::n_waveshaper_registers; ++i)
            state.R[i] = SIMD_MM(set1_ps)(registers[i]);
          state.init = SIMD_MM(cmpeq_ps)(SIMD_MM(setzero_ps)(), SIMD_MM(setzero_ps)());
          for (float x : { -0.7f, 0.0f, 0.7f })
            shape(&state, SIMD_MM(set1_ps)(x), SIMD_MM(set1_ps)(2.0f));
        }
        sst::basic_blocks::dsp::softclip_ps(SIMD_MM(set1_ps)(0.5f));
        return true;
      }();
      (void)done;
    }

    class FilterBlockNode : public Node {
      public:
        using Node::Node;

        void prepare(const PrepareInfo& info) override {
          Node::prepare(info);
          warmUp();
          rate_ = static_cast<float>(info.sample_rate) * info.oversample;
          slots_.clear();
          slots_.resize(kNumStateSlots);
          for (Slot& slot : slots_) {
            slot.delay.assign(static_cast<size_t>(2 * 4 * kDelay), 0.0f);
            for (int f = 0; f < 2; ++f) {
              for (int v = 0; v < 2; ++v) {
                slot.maker[v][f].setSampleRateAndBlockSize(rate_, kChunk);
                slot.maker[v][f].Reset();
              }
            }
            clear(slot);
          }
        }

        void process(const ProcessContext& context) override {
          Slot& slot = slots_[static_cast<size_t>(context.slot)];
          int n = context.num_samples;
          const poly_float* in = audioInput(0)->buffer;
          poly_float* out = audioOutput(0)->buffer;
          // The note each voice plays, for key tracking.
          poly_float notes = audioInput(1) != Node::silence() ? audioInput(1)->buffer[0] : poly_float(60.0f);
          auto value = [this](int index) { return param(index).output()->buffer[0]; };

          int config = std::min(7, std::max(0, static_cast<int>(std::lround(value(kConfig)[0]))));
          int types[2] = { whole(value(kType1)[0], static_cast<int>(sf::num_filter_types) - 1),
                           whole(value(kType2)[0], static_cast<int>(sf::num_filter_types) - 1) };
          int subtypes[2] = { whole(value(kSubtype1)[0], 15), whole(value(kSubtype2)[0], 15) };
          int shaper = whole(value(kShaper)[0], static_cast<int>(sw::WaveshaperType::n_ws_types) - 1);
          for (int f = 0; f < 2; ++f)
            subtypes[f] = std::min(subtypes[f], std::max(0, sf::fut_subcount[types[f]] - 1));

          // A new voice starts from rest; so does everything when a type changes.
          poly_mask reset = prepareInfo().voice ? prepareInfo().voice->resetMask() : poly_mask(0);
          bool changed = types[0] != slot.type[0] || types[1] != slot.type[1] || subtypes[0] != slot.subtype[0] ||
              subtypes[1] != slot.subtype[1] || shaper != slot.shaper || config != slot.config;
          if (changed) {
            clear(slot);
            slot.type[0] = types[0];
            slot.type[1] = types[1];
            slot.subtype[0] = subtypes[0];
            slot.subtype[1] = subtypes[1];
            slot.shaper = shaper;
            slot.config = config;
            float registers[sw::n_waveshaper_registers];
            sw::initializeWaveshaperRegister(static_cast<sw::WaveshaperType>(shaper), registers);
            for (int i = 0; i < sw::n_waveshaper_registers; ++i)
              slot.shaper_state.R[i] = SIMD_MM(set1_ps)(registers[i]);
            slot.shaper_state.init = SIMD_MM(cmpeq_ps)(SIMD_MM(setzero_ps)(), SIMD_MM(setzero_ps)());
            for (int f = 0; f < 2; ++f)
              for (int v = 0; v < 2; ++v)
                slot.maker[v][f].Reset();
          } else {
            for (int v = 0; v < 2; ++v)
              if (reset[v * 2] != 0)
                clearVoice(slot, v);
          }

          sf::FilterUnitQFPtr unit[2] = {
            types[0] > 0 ? sf::GetQFPtrFilterUnit(static_cast<sf::FilterType>(types[0]), static_cast<sf::FilterSubType>(subtypes[0])) : nullptr,
            types[1] > 0 ? sf::GetQFPtrFilterUnit(static_cast<sf::FilterType>(types[1]), static_cast<sf::FilterSubType>(subtypes[1])) : nullptr,
          };
          sw::QuadWaveshaperPtr shape = shaper > 0 ? sw::GetQuadWaveshaper(static_cast<sw::WaveshaperType>(shaper)) : nullptr;

          // Per voice: cutoffs (key tracking round middle C, the second perhaps an offset from
          // the first), resonances, the mixes, the feedback and the drive.
          poly_float feedback = value(kFeedback), balance = value(kBalance), drive_db = value(kDrive);
          bool offset = value(kOffset2)[0] > 0.5f, link = value(kLinkResonance)[0] > 0.5f;
          float cutoff[2][2], resonance[2][2];
          alignas(16) float fb[4], mix1[4], mix2[4], drive[4];
          bool serial = config == kSerial1 || config == kSerial2 || config == kSerial3 || config == kRing || config == kWide;
          for (int v = 0; v < 2; ++v) {
            int lane = v * 2;
            float key = notes[lane] - 60.0f;
            cutoff[v][0] = value(kCutoff1)[lane] + value(kKeytrack1)[lane] * key;
            cutoff[v][1] = value(kCutoff2)[lane] + value(kKeytrack2)[lane] * key + (offset ? cutoff[v][0] : 0.0f);
            resonance[v][0] = std::min(1.0f, std::max(0.0f, value(kResonance1)[lane]));
            resonance[v][1] = link ? resonance[v][0] : std::min(1.0f, std::max(0.0f, value(kResonance2)[lane]));
            for (int side = 0; side < 2; ++side) {
              float b = std::min(1.0f, std::max(-1.0f, balance[lane]));
              fb[lane + side] = feedback[lane];
              mix1[lane + side] = serial ? std::min(1.0f, 1.0f - b) : 0.5f - 0.5f * b;
              mix2[lane + side] = serial ? std::min(1.0f, 1.0f + b) : 0.5f + 0.5f * b;
              drive[lane + side] = std::pow(10.0f, drive_db[lane] / 20.0f);
            }
          }
          const SIMD_M128 v_fb = SIMD_MM(load_ps)(fb), v_mix1 = SIMD_MM(load_ps)(mix1), v_mix2 = SIMD_MM(load_ps)(mix2);
          const SIMD_M128 v_drive = SIMD_MM(load_ps)(drive), one = SIMD_MM(set1_ps)(1.0f), half = SIMD_MM(set1_ps)(0.5f);
          const SIMD_M128 zero = SIMD_MM(setzero_ps)();
          bool a = unit[0] != nullptr, b = unit[1] != nullptr, ws = shape != nullptr;
          auto mix = [](SIMD_M128 dry, SIMD_M128 wet, SIMD_M128 amount, SIMD_M128 one_) {
            return SIMD_MM(add_ps)(SIMD_MM(mul_ps)(dry, SIMD_MM(sub_ps)(one_, amount)), SIMD_MM(mul_ps)(wet, amount));
          };

          for (int start = 0; start < n; start += kChunk) {
            int count = std::min(kChunk, n - start);
            for (int f = 0; f < 2; ++f) {
              if (!unit[f])
                continue;
              for (int v = 0; v < 2; ++v) {
                slot.maker[v][f].MakeCoeffs(cutoff[v][f], resonance[v][f], static_cast<sf::FilterType>(types[f]),
                                            static_cast<sf::FilterSubType>(subtypes[f]), nullptr, false);
                slot.maker[v][f].updateState(slot.unit[f], v * 2);
                slot.maker[v][f].updateState(slot.unit[f], v * 2 + 1);
              }
            }
            for (int i = start; i < start + count; ++i) {
              alignas(16) float lanes[4] = { in[i][0], in[i][1], in[i][2], in[i][3] };
              const SIMD_M128 dry = SIMD_MM(load_ps)(lanes);
              SIMD_M128 result;
              auto shaped = [&](SIMD_M128 x) {
                slot.shaper_lpf = SIMD_MM(mul_ps)(half, SIMD_MM(add_ps)(slot.shaper_lpf, x));
                return shape(&slot.shaper_state, slot.shaper_lpf, v_drive);
              };
              // Everything but Serial 1 has the feedback loop.
              SIMD_M128 fed = config == kSerial1 ? dry
                  : SIMD_MM(add_ps)(dry, sst::basic_blocks::dsp::softclip_ps(SIMD_MM(mul_ps)(v_fb, slot.feedback)));
              switch (config) {
                case kSerial1:
                case kSerial2:
                case kWide:
                case kSerial3: {
                  SIMD_M128 x = fed;
                  if (a)
                    x = unit[0](&slot.unit[0], x);
                  if (ws)
                    x = shaped(x);
                  if (a || ws)
                    x = mix(fed, x, v_mix1, one);
                  SIMD_M128 y = x;
                  if (b)
                    y = unit[1](&slot.unit[1], y);
                  if (config == kSerial3) {
                    // The second filter is heard only round the loop.
                    result = x;
                    slot.feedback = mix(x, y, v_mix2, one);
                  } else {
                    result = mix(x, y, v_mix2, one);
                    slot.feedback = result;
                  }
                  break;
                }
                case kDual1:
                case kDual2: {
                  SIMD_M128 x = fed, y = fed;
                  if (a)
                    x = unit[0](&slot.unit[0], x);
                  if (ws && config == kDual2)
                    x = shaped(x);
                  if (b)
                    y = unit[1](&slot.unit[1], y);
                  x = SIMD_MM(add_ps)(SIMD_MM(mul_ps)(x, v_mix1), SIMD_MM(mul_ps)(y, v_mix2));
                  if (ws && config == kDual1)
                    x = shaped(x);
                  result = x;
                  slot.feedback = result;
                  break;
                }
                case kRing: {
                  SIMD_M128 x = fed, y = fed;
                  if (a)
                    x = unit[0](&slot.unit[0], x);
                  if (b)
                    y = unit[1](&slot.unit[1], y);
                  x = SIMD_MM(mul_ps)(mix(y, x, v_mix1, one), mix(x, y, v_mix2, one));
                  if (ws)
                    x = shaped(x);
                  result = x;
                  slot.feedback = result;
                  break;
                }
                default: { // Stereo: the first filter on the left, the second on the right
                  SIMD_M128 x = fed, y = fed;
                  if (a)
                    x = unit[0](&slot.unit[0], x);
                  if (b)
                    y = unit[1](&slot.unit[1], y);
                  x = SIMD_MM(mul_ps)(x, v_mix1);
                  y = SIMD_MM(mul_ps)(y, v_mix2);
                  alignas(16) float left[4], right[4], both[4];
                  SIMD_MM(store_ps)(left, x);
                  SIMD_MM(store_ps)(right, y);
                  for (int lane = 0; lane < 4; ++lane)
                    both[lane] = (lane & 1) ? right[lane] : left[lane];
                  result = SIMD_MM(load_ps)(both);
                  if (ws)
                    result = shaped(result);
                  slot.feedback = result;
                  break;
                }
              }
              alignas(16) float done[4];
              SIMD_MM(store_ps)(done, result);
              bool sound = std::isfinite(done[0]) && std::isfinite(done[1]) && std::isfinite(done[2]) && std::isfinite(done[3]);
              if (!sound) {
                // A filter driven past what it can take: start it again from rest.
                clear(slot);
                slot.type[0] = slot.type[1] = -1; // (set up again on the next block)
                done[0] = done[1] = done[2] = done[3] = 0.0f;
              }
              out[i] = poly_float(done[0], done[1], done[2], done[3]);
              (void)zero;
            }
            for (int f = 0; f < 2; ++f) {
              if (!unit[f])
                continue;
              for (int v = 0; v < 2; ++v)
                slot.maker[v][f].updateCoefficients(slot.unit[f], v * 2);
            }
          }
        }

      private:
        struct Slot {
            sf::QuadFilterUnitState unit[2];
            sf::FilterCoefficientMaker<> maker[2][2]; // voice, filter
            sw::QuadWaveshaperState shaper_state;
            SIMD_M128 shaper_lpf, feedback;
            std::vector<float> delay; // the comb filters' delay lines: filter, lane
            int type[2] = { -1, -1 }, subtype[2] = { -1, -1 }, shaper = -1, config = -1;
        };

        static int whole(float value, int max) { return std::min(max, std::max(0, static_cast<int>(std::lround(value)))); }

        void clear(Slot& slot) {
          std::fill(slot.delay.begin(), slot.delay.end(), 0.0f);
          for (int f = 0; f < 2; ++f) {
            sf::QuadFilterUnitState& unit = slot.unit[f];
            for (auto& c : unit.C)
              c = SIMD_MM(setzero_ps)();
            for (auto& c : unit.dC)
              c = SIMD_MM(setzero_ps)();
            for (auto& r : unit.R)
              r = SIMD_MM(setzero_ps)();
            for (int lane = 0; lane < 4; ++lane) {
              unit.DB[lane] = slot.delay.data() + static_cast<size_t>((f * 4 + lane) * kDelay);
              unit.active[lane] = static_cast<int>(0xffffffff);
              unit.WP[lane] = 0;
            }
            unit.sampleRate = rate_;
            unit.sampleRateInv = 1.0f / rate_;
          }
          for (auto& r : slot.shaper_state.R)
            r = SIMD_MM(setzero_ps)();
          slot.shaper_state.init = SIMD_MM(cmpeq_ps)(SIMD_MM(setzero_ps)(), SIMD_MM(setzero_ps)());
          slot.shaper_lpf = SIMD_MM(setzero_ps)();
          slot.feedback = SIMD_MM(setzero_ps)();
        }

        // One voice's two lanes back to rest (the other voice keeps sounding).
        void clearVoice(Slot& slot, int voice) {
          auto zeroLanes = [voice](SIMD_M128& value) {
            alignas(16) float lanes[4];
            SIMD_MM(store_ps)(lanes, value);
            lanes[voice * 2] = lanes[voice * 2 + 1] = 0.0f;
            value = SIMD_MM(load_ps)(lanes);
          };
          for (int f = 0; f < 2; ++f) {
            for (auto& r : slot.unit[f].R)
              zeroLanes(r);
            for (int side = 0; side < 2; ++side) {
              int lane = voice * 2 + side;
              std::fill_n(slot.unit[f].DB[lane], kDelay, 0.0f);
              slot.unit[f].WP[lane] = 0;
            }
          }
          zeroLanes(slot.shaper_lpf);
          zeroLanes(slot.feedback);
        }

        float rate_ = 48000.0f;
        std::deque<Slot> slots_;
    };

    std::unique_ptr<Node> createBlock(const NodeType& type, std::string id) {
      return std::make_unique<FilterBlockNode>(type, std::move(id));
    }
  } // namespace

  const NodeType& filterBlockType() {
    static const NodeType type = { "insert.filters", Polyphony::kPoly, blockParams(), 2, 1, 0, kNoFlags, &createBlock };
    return type;
  }

  int filterBlockVariants(int type) {
    return type >= 0 && type < static_cast<int>(sf::num_filter_types) ? sf::fut_subcount[type] : 0;
  }
} // namespace modulith::graph
