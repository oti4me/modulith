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

#include "graph_engine.h"

#include "iir_halfband_decimator.h"
#include "utils.h"

#include <algorithm>
#include <chrono>

namespace modulith::graph {
  namespace {
    force_inline mono_float approach(mono_float value, mono_float target, mono_float delta) {
      if (value < target)
        return std::min(target, value + delta);
      return std::max(target, value - delta);
    }

    force_inline bool advance(Fade& fade, mono_float delta) {
      fade.start = fade.gain;
      fade.end = approach(fade.gain, fade.target, delta);
      fade.gain = fade.end;
      return fade.start != fade.end || fade.gain != fade.target;
    }

    // dest += source × gain, the gain ramping from start to end across the block.
    force_inline void addRamped(poly_float* dest, const poly_float* source, int num_samples, poly_float start,
                                poly_float end) {
      poly_float delta = (end - start) * (1.0f / num_samples);
      poly_float gain = start;
      for (int i = 0; i < num_samples; ++i) {
        gain += delta;
        dest[i] += source[i] * gain;
      }
    }
  } // namespace

  GraphEngine::GraphEngine() : output_(kMaxBufferSize, kMaxOversample) {
    beats_per_second_.buffer[0] = 2.0f;
    for (auto& stage : decimators_) {
      auto decimator = std::make_unique<IirHalfbandDecimator>();
      decimator->init();
      stage = std::move(decimator);
    }
    configureDecimator();
  }

  GraphEngine::~GraphEngine() {
    delete pending_.exchange(nullptr);
    delete current_;
    collectGarbage();
  }

  void GraphEngine::setSampleRate(int sample_rate) {
    sample_rate_ = sample_rate;
    setOversample(requested_oversample_);
  }

  void GraphEngine::setOversample(int oversample) {
    static constexpr int kBaseSampleRate = 44100;
    requested_oversample_ = utils::iclamp(oversample, 1, 1 << kMaxDecimatorStages);
    int effective = requested_oversample_;
    int sample_rate_mult = sample_rate_ / kBaseSampleRate;
    while (sample_rate_mult > 1 && effective > 1) {
      sample_rate_mult >>= 1;
      effective >>= 1;
    }
    oversample_ = effective;
    configureDecimator();
  }

  void GraphEngine::configureDecimator() {
    num_decimator_stages_ = 0;
    while ((1 << num_decimator_stages_) < oversample_)
      num_decimator_stages_++;
    for (int i = 0; i < kMaxDecimatorStages; ++i) {
      auto* stage = static_cast<IirHalfbandDecimator*>(decimators_[i].get());
      stage->output()->ensureBufferSize(kMaxBlockSamples);
      stage->setSharpCutoff(i == num_decimator_stages_ - 1);
      stage->reset(constants::kFullMask);
      if (i > 0)
        stage->plug(decimators_[i - 1]->output(), IirHalfbandDecimator::kAudio);
    }
  }

  PrepareInfo GraphEngine::prepareInfo() const {
    PrepareInfo info;
    info.sample_rate = sample_rate_;
    info.oversample = oversample_;
    info.voice = &voices_.signals();
    info.beats_per_second = &beats_per_second_;
    return info;
  }

  void GraphEngine::publish(std::unique_ptr<Program> program) {
    collectGarbage();
    latest_ = program.get();
    // A program replaced before the audio thread picked it up was never seen there.
    delete pending_.exchange(program.release(), std::memory_order_acq_rel);
  }

  void GraphEngine::collectGarbage() {
    Program* program = nullptr;
    while (garbage_.pop(program))
      delete program;
  }

  bool GraphEngine::needsCleanup() const {
    if (latest_ == nullptr || pending_.load(std::memory_order_acquire) != nullptr)
      return false;
    return latest_->has_departing && latest_->settled.load(std::memory_order_acquire);
  }

  void GraphEngine::acquireProgram() {
    if (pending_.load(std::memory_order_relaxed) == nullptr)
      return;
    // Only swap when the old program has somewhere to go.
    if (current_ && !garbage_.canPush())
      return;
    Program* next = pending_.exchange(nullptr, std::memory_order_acq_rel);
    if (next == nullptr)
      return;

    if (current_) {
      if (next->diffed_against == current_->serial)
        transferFades(*next, *current_);
      garbage_.push(current_);
    }
    current_ = next;
  }

  void GraphEngine::transferFades(Program& next, const Program& old) {
    for (InputRef& input : next.inputs) {
      if (input.previous >= 0 && input.previous < static_cast<int>(old.inputs.size()))
        input.fade.gain = old.inputs[input.previous].fade.gain;
    }
    for (SendRef& send : next.sends) {
      if (send.previous >= 0 && send.previous < static_cast<int>(old.sends.size()))
        send.fade.gain = old.sends[send.previous].fade.gain;
    }
    for (RoutingRef& ref : next.routing_refs) {
      if (ref.previous >= 0 && ref.previous < static_cast<int>(old.routing_refs.size()))
        ref.fade.gain = old.routing_refs[ref.previous].fade.gain;
    }
  }

  void GraphEngine::beginFades(Program& program, int num_samples) {
    mono_float delta = num_samples / (kEditFadeSeconds * sample_rate_ * oversample_);
    bool active = false;
    for (InputRef& input : program.inputs)
      active = advance(input.fade, delta) || active;
    for (SendRef& send : program.sends)
      active = advance(send.fade, delta) || active;
    for (RoutingRef& ref : program.routing_refs)
      active = advance(ref.fade, delta) || active;

    bool settled = !active;
    if (settled != program.settled_on_audio) {
      program.settled_on_audio = settled;
      program.settled.store(settled, std::memory_order_release);
    }
  }

  void GraphEngine::process(int num_samples) MODULITH_NONBLOCKING {
    MODULITH_ASSERT(num_samples > 0 && num_samples <= kMaxBufferSize);
    acquireProgram();

    Program* program = current_;
    double block_seconds = song_seconds_;
    song_seconds_ += static_cast<double>(num_samples) / sample_rate_;
    if (program == nullptr || program->output_bus < 0) {
      utils::zeroBuffer(output_.buffer, num_samples);
      return;
    }

    int voice_samples = num_samples * oversample_;
    beginFades(*program, voice_samples);
    for (const std::shared_ptr<Node>& node : program->nodes)
      node->correctToTime(block_seconds);

    // Meters: one block in eight is timed.
    constexpr int kMeterInterval = 8;
    constexpr float kMeterSmoothing = 0.2f;
    meter_counter_ = (meter_counter_ + 1) % kMeterInterval;
    bool measure_block = meter_counter_ == 0;
    measuring_ = measure_block && metering_.load(std::memory_order_relaxed);
    auto block_start = std::chrono::steady_clock::now();

    for (size_t b = 0; b < program->buses.size(); ++b) {
      Bus& bus = *program->buses[b];
      utils::zeroBuffer(bus.buffer.buffer, voice_samples);
      if (program->bus_voice_sends[b])
        utils::zeroBuffer(bus.voice_accumulator.buffer, voice_samples);
    }

    for (ParamEntry& entry : program->params)
      entry.slot->beginBlock(voice_samples, entry.modulated);

    runPhase(*program, Phase::kGlobal, kMonoSlot, voice_samples, 0, false);

    // Voice settings from other threads. setPolyphony every block also kills voices beyond
    // the polyphony (they fade out), as upstream did.
    int polyphony = polyphony_.load(std::memory_order_relaxed);
    voices_.setPolyphony(polyphony > 0 ? polyphony : voices_.polyphony());
    voices_.setLegato(legato_.load(std::memory_order_relaxed));
    voices_.setVoicePriority(static_cast<VoiceAllocator::VoicePriority>(priority_.load(std::memory_order_relaxed)));
    voices_.setVoiceOverride(static_cast<VoiceAllocator::VoiceOverride>(override_.load(std::memory_order_relaxed)));
    voices_.beginBlock();
    VoicePair* newest = voices_.newestPair();
    for (int i = 0; i < voices_.numActivePairs(); ++i) {
      VoicePair* pair = voices_.activePair(i);
      voices_.preparePair(pair, voice_samples, oversample_);
      computeVoiceGain(pair, voice_samples);
      bool is_newest = pair == newest;
      if (is_newest) {
        for (const CaptureRef& capture_ref : program->voice_captures)
          capture(*program, capture_ref, pair->index, voice_samples, true);
      }
      runPhase(*program, Phase::kVoice, pair->index, voice_samples, voices_.signals().resetMask(), is_newest);
      endVoices(*program, pair);
    }

    for (size_t b = 0; b < program->buses.size(); ++b) {
      if (!program->bus_voice_sends[b])
        continue;
      Bus& bus = *program->buses[b];
      poly_float* dest = bus.buffer.buffer;
      const poly_float* voices = bus.voice_accumulator.buffer;
      for (int i = 0; i < voice_samples; ++i)
        dest[i] += voices[i] + utils::swapVoices(voices[i]);
    }

    runPhase(*program, Phase::kPost, kMonoSlot, voice_samples, 0, false);

    if (measure_block) {
      double block_ns = 1e9 * num_samples / sample_rate_;
      double used_ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - block_start).count();
      float load = static_cast<float>(used_ns / block_ns);
      float smoothed = cpu_load_.load(std::memory_order_relaxed);
      cpu_load_.store(smoothed + (load - smoothed) * kMeterSmoothing, std::memory_order_relaxed);
      if (measuring_) {
        for (const std::shared_ptr<Node>& node : program->nodes) {
          float node_load = static_cast<float>(node->meter_ns / block_ns);
          node->setCpuLoad(node->cpuLoad() + (node_load - node->cpuLoad()) * kMeterSmoothing);
          node->meter_ns = 0;
        }
      }
    }

    // Everything runs at the voice rate; decimate the result to the host rate.
    const Output* result = &program->buses[program->output_bus]->buffer;
    if (num_decimator_stages_ == 0) {
      utils::copyBuffer(output_.buffer, result->buffer, num_samples);
      return;
    }
    decimators_[0]->input(IirHalfbandDecimator::kAudio)->source = result;
    for (int i = 0; i < num_decimator_stages_; ++i)
      decimators_[i]->process(num_samples << (num_decimator_stages_ - 1 - i));
    utils::copyBuffer(output_.buffer, decimators_[num_decimator_stages_ - 1]->output()->buffer, num_samples);
  }

  void GraphEngine::runPhase(Program& program, Phase phase, int slot, int num_samples, poly_mask reset_mask,
                             bool newest) {
    bool voice_phase = phase == Phase::kVoice;
    for (Step& step : program.phase(phase)) {
      if (!step.active || (step.departing && program.settled_on_audio))
        continue;

      for (int m = 0; m < step.num_mods; ++m)
        evaluateMod(program, program.mods[step.first_mod + m], slot, num_samples, reset_mask);

      Node* node = step.node;
      for (int i = 0; i < step.num_inputs; ++i) {
        InputRef& input = program.inputs[step.first_input + i];
        const Output* source = input.feedback ? input.feedback->buffer(slot) : input.source;
        if (input.previous_source == nullptr || (input.fade.start >= 1.0f && input.fade.end >= 1.0f)) {
          node->setAudioInput(input.index, source);
          continue;
        }
        // Crossfade from the old source to the new one.
        poly_float* mix = input.mix->buffer;
        const poly_float* from = input.previous_source->buffer;
        const poly_float* to = source->buffer;
        mono_float delta = (input.fade.end - input.fade.start) / num_samples;
        mono_float gain = input.fade.start;
        for (int s = 0; s < num_samples; ++s) {
          gain += delta;
          mix[s] = from[s] + (to[s] - from[s]) * gain;
        }
        node->setAudioInput(input.index, input.mix.get());
      }

      ProcessContext context;
      context.num_samples = num_samples;
      context.slot = slot;
      if (measuring_) {
        auto start = std::chrono::steady_clock::now();
        node->process(context);
        node->meter_ns += static_cast<uint64_t>(
            std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count());
      }
      else
        node->process(context);

      for (int c = 0; c < step.num_captures; ++c)
        capture(program, program.captures[step.first_capture + c], slot, num_samples, newest);

      for (int f = 0; f < step.num_feedback; ++f) {
        const FeedbackWrite& write = program.feedback_writes[step.first_feedback + f];
        utils::copyBuffer(write.store->buffer(slot)->buffer, write.source->buffer, num_samples);
      }

      for (int s = 0; s < step.num_sends; ++s) {
        SendRef& send = program.sends[step.first_send + s];
        const poly_float* source = node->audioOutput(send.output)->buffer;
        Bus& bus = *program.buses[send.bus];
        if (voice_phase) {
          poly_float start = voice_gain_start_ * send.fade.start;
          poly_float end = voice_gain_end_ * send.fade.end;
          poly_float* dest = bus.voice_accumulator.buffer;
          if (voice_gain_flat_ && send.fade.start == 1.0f && send.fade.end == 1.0f) {
            for (int i = 0; i < num_samples; ++i)
              dest[i] += source[i];
          }
          else
            addRamped(dest, source, num_samples, start, end);
        }
        else {
          poly_float* dest = bus.buffer.buffer;
          if (send.fade.start == 1.0f && send.fade.end == 1.0f) {
            for (int i = 0; i < num_samples; ++i)
              dest[i] += source[i];
          }
          else
            addRamped(dest, source, num_samples, send.fade.start, send.fade.end);
        }
      }
    }
  }

  void GraphEngine::evaluateMod(Program& program, const ParamMod& mod, int slot, int num_samples,
                                poly_mask reset_mask) {
    ParamSlot* param = mod.slot;
    poly_float* dest = param->output()->buffer;
    bool audio = param->audioRate();
    mono_float range = param->range();

    poly_float total = 0.0f;
    if (audio)
      param->writeBase(num_samples);
    else
      total = param->baseEnd();

    for (int r = 0; r < mod.num_routings; ++r) {
      RoutingRef& ref = program.routing_refs[mod.first_routing + r];
      Routing* routing = ref.routing;
      mono_float fade = ref.fade.end;

      poly_float source_value;
      if (ref.mode == SourceMode::kSnapshot)
        source_value = routing->snapshot(ref.snapshot_mono ? kMonoSlot : slot);
      else if (audio && !ref.source->isControlRate()) {
        routing->addAudioRate(dest, num_samples, slot, ref.source->buffer, range, fade, reset_mask);
        continue;
      }
      else
        source_value = ref.source->buffer[0];

      poly_float value = routing->controlValue(source_value, range, fade);
      if (audio)
        routing->addInterpolated(dest, num_samples, slot, value, reset_mask);
      else
        total += value;
    }

    if (!audio)
      dest[0] = param->scaled(total);
  }

  void GraphEngine::capture(Program& program, const CaptureRef& capture_ref, int slot, int num_samples, bool newest) {
    RoutingRef& ref = program.routing_refs[capture_ref.routing];
    const Output* source = ref.source;
    poly_float value = source->isControlRate() ? source->buffer[0] : source->buffer[num_samples - 1];
    if (capture_ref.newest_voice) {
      if (!newest)
        return;
      poly_float masked = value & voices_.newestVoiceMask();
      ref.routing->capture(kMonoSlot, masked + utils::swapVoices(masked));
      return;
    }
    ref.routing->capture(ref.snapshot_mono ? kMonoSlot : slot, value);
  }

  void GraphEngine::computeVoiceGain(VoicePair* pair, int num_samples) {
    mono_float delta = num_samples / (kVoiceEndFadeSeconds * sample_rate_ * oversample_);
    poly_float start = 1.0f;
    poly_float end = 1.0f;
    bool flat = true;
    for (Voice* voice : pair->voices) {
      poly_mask mask = voice->mask();
      if (voice->keyState() == Voice::kDead) {
        start = utils::maskLoad(start, 0.0f, mask);
        end = utils::maskLoad(end, 0.0f, mask);
        flat = false;
      }
      else if (voice->ending()) {
        mono_float from = voice->endGain();
        mono_float to = std::max(0.0f, from - delta);
        voice->setEndGain(to);
        start = utils::maskLoad(start, from, mask);
        end = utils::maskLoad(end, to, mask);
        flat = false;
      }
    }
    voice_gain_start_ = start;
    voice_gain_end_ = end;
    voice_gain_flat_ = flat;
  }

  void GraphEngine::endVoices(Program& program, VoicePair* pair) {
    bool has_lifetime = !program.lifetime_nodes.empty();
    poly_mask envelopes_active = 0;
    if (has_lifetime) {
      for (Node* node : program.lifetime_nodes)
        envelopes_active |= node->activeMask(pair->index);
    }

    poly_mask alive = constants::kFullMask;
    for (Voice* voice : pair->voices) {
      if (voice->keyState() == Voice::kDead)
        continue;
      VoiceEvent event = voice->state().event;
      bool killed = event == kVoiceKill;
      bool released = event == kVoiceOff;
      if (killed || (released && !has_lifetime)) {
        if (!voice->ending())
          voice->startEnding();
        else if (voice->endGain() <= 0.0f)
          alive &= ~voice->mask();
      }
      else if (released && (envelopes_active & voice->mask()).sum() == 0)
        alive &= ~voice->mask();
    }
    voices_.endPair(pair, alive);
  }
} // namespace modulith::graph
