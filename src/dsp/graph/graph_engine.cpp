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
    beats_per_bar_.buffer[0] = 4.0f;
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
    info.num_contexts = num_contexts_;
    for (int c = 0; c < num_contexts_; ++c)
      info.context_voice[c] = &voices_.signals(c);
    info.beats_per_second = &beats_per_second_;
    info.beats_per_bar = &beats_per_bar_;
    info.audio_input = &audio_input_;
    return info;
  }

  ContextSignals GraphEngine::voiceSignals() const {
    ContextSignals signals;
    signals.count = num_contexts_;
    for (int c = 0; c < num_contexts_; ++c)
      signals.voice[c] = &voices_.signals(c);
    return signals;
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
    for (const std::shared_ptr<Node>& node : program->nodes) {
      for (int c = 0; c < node->numContexts(); ++c)
        node->twin(c)->correctToTime(block_seconds);
    }

    // Meters: one block in eight is timed.
    constexpr int kMeterInterval = 8;
    constexpr float kMeterSmoothing = 0.2f;
    meter_counter_ = (meter_counter_ + 1) % kMeterInterval;
    bool measure_block = meter_counter_ == 0;
    measuring_ = measure_block && metering_.load(std::memory_order_relaxed);
    publishing_ = live_values_.load(std::memory_order_relaxed);
    if (publishing_) {
      block_clock_ = live_clock_.load(std::memory_order_relaxed) + 1;
      live_clock_.store(block_clock_, std::memory_order_relaxed);
    }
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
    runVoices(*program, voice_samples);

    runPhase(*program, Phase::kPost, kMonoSlot, voice_samples, 0, false);

    if (measure_block) {
      double block_ns = 1e9 * num_samples / sample_rate_;
      double used_ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - block_start).count();
      float load = static_cast<float>(used_ns / block_ns);
      float smoothed = cpu_load_.load(std::memory_order_relaxed);
      cpu_load_.store(smoothed + (load - smoothed) * kMeterSmoothing, std::memory_order_relaxed);
      if (measuring_) {
        for (const std::shared_ptr<Node>& node : program->nodes) {
          uint64_t used = 0;
          for (int c = 0; c < node->numContexts(); ++c) {
            used += node->twin(c)->meter_ns;
            node->twin(c)->meter_ns = 0;
          }
          float node_load = static_cast<float>(used / block_ns);
          node->setCpuLoad(node->cpuLoad() + (node_load - node->cpuLoad()) * kMeterSmoothing);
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
                             bool newest, int context) {
    bool voice_phase = phase == Phase::kVoice;
    for (Step& step : program.phase(phase)) {
      if (!step.active || (step.departing && program.settled_on_audio))
        continue;

      // Live values follow the newest voice (mono nodes always publish).
      bool publish = publishing_ && (!voice_phase || newest);
      poly_mask newest_mask = publish && voice_phase ? voices_.newestVoiceMask() : poly_mask(0);
      for (int m = 0; m < step.num_mods; ++m) {
        const ParamMod& mod = program.mods[step.first_mod + m];
        poly_float total = evaluateMod(program, mod, slot, num_samples, reset_mask, context);
        if (publish) {
          if (voice_phase) {
            poly_float masked = total & newest_mask;
            total = masked + utils::swapVoices(masked);
          }
          mod.slots[context]->publishLive(total[0], total[1]);
        }
      }

      Node* node = step.node->twin(voice_phase ? context : 0);
      for (int i = 0; i < step.num_inputs; ++i) {
        InputRef& input = program.inputs[step.first_input + i];
        const Output* source = input.feedback ? input.feedback->buffer(slot) : input.sources[context];
        const Output* previous_source = input.previous_sources[context];
        if (previous_source == nullptr || (input.fade.start >= 1.0f && input.fade.end >= 1.0f)) {
          node->setAudioInput(input.index, source);
          continue;
        }
        // Crossfade from the old source to the new one.
        poly_float* mix = input.mixes[context]->buffer;
        const poly_float* from = previous_source->buffer;
        const poly_float* to = source->buffer;
        mono_float delta = (input.fade.end - input.fade.start) / num_samples;
        mono_float gain = input.fade.start;
        for (int s = 0; s < num_samples; ++s) {
          gain += delta;
          mix[s] = from[s] + (to[s] - from[s]) * gain;
        }
        node->setAudioInput(input.index, input.mixes[context].get());
      }

      ProcessContext process_context;
      process_context.num_samples = num_samples;
      process_context.slot = slot;
      if (measuring_) {
        auto start = std::chrono::steady_clock::now();
        node->process(process_context);
        node->meter_ns += static_cast<uint64_t>(
            std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count());
      }
      else
        node->process(process_context);
      if (publish)
        step.node->publishLive(*node, slot, voice_phase, newest_mask, block_clock_);

      for (int c = 0; c < step.num_captures; ++c)
        capture(program, program.captures[step.first_capture + c], slot, num_samples, newest, context);

      for (int f = 0; f < step.num_feedback; ++f) {
        const FeedbackWrite& write = program.feedback_writes[step.first_feedback + f];
        utils::copyBuffer(write.store->buffer(slot)->buffer, write.sources[context]->buffer, num_samples);
      }

      for (int s = 0; s < step.num_sends; ++s) {
        SendRef& send = program.sends[step.first_send + s];
        const poly_float* source = node->audioOutput(send.output)->buffer;
        Bus& bus = *program.buses[send.bus];
        if (voice_phase) {
          const VoiceGain& gain = voice_gains_[context];
          poly_float start = gain.start * send.fade.start;
          poly_float end = gain.end * send.fade.end;
          poly_float* dest = bus.pair_accumulators[slot]->buffer;
          if (gain.flat && send.fade.start == 1.0f && send.fade.end == 1.0f) {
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

  poly_float GraphEngine::evaluateMod(Program& program, const ParamMod& mod, int slot, int num_samples,
                                      poly_mask reset_mask, int context) {
    ParamSlot* param = mod.slots[context];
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
      else if (audio && !ref.sources[context]->isControlRate()) {
        routing->addAudioRate(dest, num_samples, slot, ref.sources[context]->buffer, range, fade, reset_mask);
        continue;
      }
      else
        source_value = ref.sources[context]->buffer[0];

      poly_float value = routing->controlValue(source_value, range, fade);
      if (audio)
        routing->addInterpolated(dest, num_samples, slot, value, reset_mask);
      else
        total += value;
    }

    if (audio)
      return dest[num_samples - 1];
    dest[0] = param->scaled(total);
    return total;
  }

  void GraphEngine::capture(Program& program, const CaptureRef& capture_ref, int slot, int num_samples, bool newest,
                            int context) {
    RoutingRef& ref = program.routing_refs[capture_ref.routing];
    const Output* source = ref.sources[context];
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

  void GraphEngine::computeVoiceGain(VoicePair* pair, int num_samples, VoiceGain& gain) {
    mono_float delta = num_samples / (kVoiceEndFadeSeconds * sample_rate_ * oversample_);
    poly_float start = 1.0f;
    poly_float end = 1.0f;
    bool flat = true;
    mono_float track = velocity_track_.load(std::memory_order_relaxed);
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
    // Velocity tracking: each voice's gain is the square of a blend from 1 to its velocity
    // (the reference's voice amplitude). At zero tracking the gains are untouched.
    if (track != 0.0f) {
      for (Voice* voice : pair->voices) {
        if (voice->keyState() == Voice::kDead)
          continue;
        mono_float blend = 1.0f + (voice->state().velocity - 1.0f) * track;
        mono_float scale = blend * blend;
        poly_mask mask = voice->mask();
        start = utils::maskLoad(start, start * scale, mask);
        end = utils::maskLoad(end, end * scale, mask);
        flat = flat && scale == 1.0f;
      }
    }
    gain.start = start;
    gain.end = end;
    gain.flat = flat;
  }

  void GraphEngine::runVoices(Program& program, int num_samples) {
    pass_program_ = &program;
    pass_samples_ = num_samples;
    pass_newest_ = voices_.newestPair();
    int contexts = program.num_contexts;
    for (int c = 0; c < contexts; ++c)
      context_work_[c].num_pairs = 0;
    // Pairs keep their order within a context; endPair below may change the active list.
    std::array<VoicePair*, kMaxVoicePairs> pairs;
    int num_pairs = voices_.numActivePairs();
    for (int i = 0; i < num_pairs; ++i) {
      VoicePair* pair = voices_.activePair(i);
      pairs[i] = pair;
      ContextWork& work = context_work_[pair->index % contexts];
      work.pairs[work.num_pairs++] = pair;
    }

    int num_jobs = 0;
    for (int c = 0; c < contexts; ++c) {
      if (context_work_[c].num_pairs > 0)
        jobs_[num_jobs++] = c;
    }
    VoiceExecutor* executor = executor_.load(std::memory_order_acquire);
    bool parallel = executor && program.parallel_ok && num_jobs > 1 && executor->concurrency() > 1 &&
                    voice_work_ns_ >= parallel_threshold_ns_;
    if (parallel)
      executor->run(num_jobs, &GraphEngine::runContextJob, this);
    else {
      for (int j = 0; j < num_jobs; ++j)
        runContextJob(this, j);
    }
    double work = 0.0;
    for (int j = 0; j < num_jobs; ++j)
      work += job_ns_[j];
    voice_work_ns_ = std::max(work, voice_work_ns_ * 0.97);

    for (int i = 0; i < num_pairs; ++i)
      endVoices(program, pairs[i]);

    // Sum the pairs in voice order, then fold the two voice halves into the bus.
    for (size_t b = 0; b < program.buses.size(); ++b) {
      if (!program.bus_voice_sends[b])
        continue;
      Bus& bus = *program.buses[b];
      poly_float* voices = bus.voice_accumulator.buffer;
      utils::zeroBuffer(voices, num_samples);
      for (int i = 0; i < num_pairs; ++i) {
        const poly_float* pair = bus.pair_accumulators[pairs[i]->index]->buffer;
        for (int s = 0; s < num_samples; ++s)
          voices[s] += pair[s];
      }
      poly_float* dest = bus.buffer.buffer;
      for (int s = 0; s < num_samples; ++s)
        dest[s] += voices[s] + utils::swapVoices(voices[s]);
    }
  }

  void GraphEngine::runContextJob(void* engine, int job) {
    auto* self = static_cast<GraphEngine*>(engine);
    auto start = std::chrono::steady_clock::now();
    self->runContext(self->jobs_[job]);
    self->job_ns_[job] = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
  }

  void GraphEngine::runContext(int context) {
    Program& program = *pass_program_;
    int num_samples = pass_samples_;
    ContextWork& work = context_work_[context];
    if (context > 0) {
      for (ParamEntry& entry : program.context_params[context])
        entry.slot->beginBlock(num_samples, entry.modulated);
    }
    for (int i = 0; i < work.num_pairs; ++i) {
      VoicePair* pair = work.pairs[i];
      voices_.preparePair(pair, num_samples, oversample_, context);
      computeVoiceGain(pair, num_samples, voice_gains_[context]);
      for (size_t b = 0; b < program.buses.size(); ++b) {
        if (program.bus_voice_sends[b])
          utils::zeroBuffer(program.buses[b]->pair_accumulators[pair->index]->buffer, num_samples);
      }
      bool is_newest = pair == pass_newest_;
      if (is_newest) {
        for (const CaptureRef& capture_ref : program.voice_captures)
          capture(program, capture_ref, pair->index, num_samples, true, context);
      }
      runPhase(program, Phase::kVoice, pair->index, num_samples, voices_.signals(context).resetMask(), is_newest,
               context);
    }
  }

  void GraphEngine::endVoices(Program& program, VoicePair* pair) {
    bool has_lifetime = !program.lifetime_nodes.empty();
    poly_mask envelopes_active = 0;
    if (has_lifetime) {
      for (Node* node : program.lifetime_nodes)
        envelopes_active |= node->twin(pair->index % node->numContexts())->activeMask(pair->index);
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
