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

#include <cmath>
#include "engine_host.h"

#include "node_library.h"

#include <cstdlib>

namespace modulith::patch {
  EngineHost::EngineHost(int voice_workers) : midi_(engine_.voices()), sequencer_(engine_.voices()) {
    if (voice_workers < 0) {
      voice_workers = VoiceWorkerPool::defaultWorkers();
      if (const char* forced = std::getenv("MODULITH_VOICE_WORKERS"))
        voice_workers = std::atoi(forced);
    }
    voice_workers = std::clamp(voice_workers, 0, graph::kMaxContexts - 1);
    // Contexts must be set before any node is prepared. Their number is fixed (not the
    // thread count), so a patch renders identically on every machine: random seeds and
    // per-pair state do not depend on how many threads run them.
    engine_.setNumContexts(graph::kMaxContexts);
    if (voice_workers > 0) {
      workers_ = std::make_unique<VoiceWorkerPool>(voice_workers);
      engine_.setExecutor(workers_.get());
    }
    builder_ = std::make_unique<PatchBuilder>(engine_);
    editor_ = std::make_unique<PatchEditor>(*builder_);
    for (auto& binding : bindings_)
      binding.store(nullptr);
    for (auto& value : values_)
      value.store(0.0f);
    values_[kMasterVolumeParameter].store(0.5f); // unity
    for (auto& dirty : dirty_)
      dirty.store(false);
    for (auto& binding : midi_bindings_)
      binding.store(nullptr);
    for (auto& value : midi_values_)
      value.store(-1);
  }

  EngineHost::~EngineHost() {
    engine_.setExecutor(nullptr);
  }

  void EngineHost::syncHostValues() {
    // Host values do not change the bindings; keep them current unless an edit is pending.
    bool bindings_current = bound_revision_ == editor_->revision();
    for (int i = 0; i < kNumHostParameters; ++i) {
      if (!dirty_[i].exchange(false))
        continue;
      const Binding* binding = live_[i].get();
      if (!binding)
        continue;
      float value = binding->min + values_[i].load() * (binding->max - binding->min);
      editor_->setParamFromHost(binding->module_id, binding->param_name, value);
    }
    // Controllers: the last value each mapped CC sent since the previous tick.
    for (int cc = 0; cc < kNumControllers; ++cc) {
      int value = midi_values_[cc].exchange(-1);
      const MidiBinding* binding = midi_live_[cc].get();
      if (value < 0 || !binding)
        continue;
      for (const Binding& target : binding->targets)
        editor_->setParamFromHost(target.module_id, target.param_name,
                                  target.min + (value / 127.0f) * (target.max - target.min));
    }
    if (bindings_current)
      bound_revision_ = editor_->revision();
  }

  void EngineHost::prepare(double sample_rate) {
    syncHostValues();
    scope_rate_.store(sample_rate, std::memory_order_relaxed);
    sample_rate_ = sample_rate;
    syncSequencer();
    engine_.setSampleRate(static_cast<int>(sample_rate));
    builder_->reprepare(editor_->patch());
    refreshBindings();
    applyMpe();
  }

  // The note sequencer plays a copy of the patch's pattern: handed over whenever the patch
  // has changed (and before audio starts, so an offline render has it from its first block).
  void EngineHost::syncSequencer() {
    if (sequencer_revision_ == editor_->revision())
      return;
    sequencer_revision_ = editor_->revision();
    sequencer_.setPattern(editor_->patch().sequencer);
  }

  void EngineHost::idle() {
    static constexpr int kRetireTicks = 60;
    tick_++;
    int learned = learned_cc_.exchange(-1);
    if (learned >= 0 && !learn_target_.empty()) {
      editor_->setMidiMapping(learned, learn_target_);
      learn_target_.clear();
    }
    syncHostValues();
    editor_->idle();
    if (bound_revision_ != editor_->revision()) {
      refreshBindings();
      applyMpe();
    }
    syncSequencer();
    retired_.erase(std::remove_if(retired_.begin(), retired_.end(),
                                  [this](const Retired& retired) { return tick_ - retired.tick > kRetireTicks; }),
                   retired_.end());
    midi_retired_.erase(std::remove_if(midi_retired_.begin(), midi_retired_.end(),
                                       [this](const RetiredMidi& retired) { return tick_ - retired.tick > kRetireTicks; }),
                        midi_retired_.end());
  }

  void EngineHost::publishBinding(int index, std::unique_ptr<Binding> binding) {
    bindings_[index].store(binding.get(), std::memory_order_release);
    if (live_[index])
      retired_.push_back({ std::move(live_[index]), tick_ });
    live_[index] = std::move(binding);
  }

  void EngineHost::refreshBindings() {
    const Patch& patch = editor_->patch();
    auto publish = [&](int index, const std::string& module_id, const std::string& param_name) {
      std::shared_ptr<graph::Node> node = builder_->nodeHandle(module_id);
      std::unique_ptr<Binding> binding;
      if (node) {
        int param = node->findParam(param_name);
        if (param >= 0) {
          binding = std::make_unique<Binding>();
          binding->node = node;
          binding->module_id = module_id;
          binding->param_name = param_name;
          binding->param = param;
          binding->min = node->type().params[param].min;
          binding->max = node->type().params[param].max;
          // Hosts read the value back; start from the patch's value.
          float range = binding->max - binding->min;
          values_[index].store(range > 0.0f ? (node->param(param).get() - binding->min) / range : 0.0f);
        }
      }
      publishBinding(index, std::move(binding));
    };

    // (The master volume is bound to nothing in the patch: it scales the output itself.)
    for (int i = 0; i < kNumMacros; ++i)
      publish(kFirstMacroParameter + i, patch.macros[i].id, "value");
    for (int i = 0; i < kNumAutomationSlots; ++i) {
      const std::string& target = patch.automation_slots[i];
      size_t dot = target.rfind('.');
      if (target.empty() || dot == std::string::npos)
        publishBinding(kFirstSlotParameter + i, nullptr);
      else
        publish(kFirstSlotParameter + i, target.substr(0, dot), target.substr(dot + 1));
    }
    refreshMidiBindings();
    bound_revision_ = editor_->revision();
  }

  void EngineHost::refreshMidiBindings() {
    std::array<std::unique_ptr<MidiBinding>, kNumControllers> next;
    for (const MidiMapping& mapping : editor_->patch().midi_map) {
      size_t dot = mapping.target.rfind('.');
      std::string module_id = mapping.target.substr(0, dot);
      std::string param_name = mapping.target.substr(dot + 1);
      std::shared_ptr<graph::Node> node = builder_->nodeHandle(module_id);
      int param = node ? node->findParam(param_name) : -1;
      if (param < 0)
        continue;
      if (!next[mapping.cc])
        next[mapping.cc] = std::make_unique<MidiBinding>();
      Binding target;
      target.node = node;
      target.module_id = module_id;
      target.param_name = param_name;
      target.param = param;
      target.min = node->type().params[param].min;
      target.max = node->type().params[param].max;
      next[mapping.cc]->targets.push_back(std::move(target));
    }
    for (int cc = 0; cc < kNumControllers; ++cc) {
      if (!next[cc] && !midi_live_[cc])
        continue;
      midi_bindings_[cc].store(next[cc].get(), std::memory_order_release);
      if (midi_live_[cc])
        midi_retired_.push_back({ std::move(midi_live_[cc]), tick_ });
      midi_live_[cc] = std::move(next[cc]);
    }
  }

  void EngineHost::startMidiLearn(const std::string& target) {
    learn_target_ = target;
    learned_cc_.store(-1);
    learning_.store(true);
  }

  void EngineHost::cancelMidiLearn() {
    learning_.store(false);
    learn_target_.clear();
  }

  void EngineHost::controlChange(int cc, int value) MODULITH_NONBLOCKING {
    if (learning_.load(std::memory_order_relaxed)) {
      learning_.store(false, std::memory_order_relaxed);
      learned_cc_.store(cc, std::memory_order_release);
    }
    const MidiBinding* binding = midi_bindings_[cc].load(std::memory_order_acquire);
    if (!binding)
      return;
    for (const Binding& target : binding->targets)
      target.node->param(target.param).set(target.min + (value / 127.0f) * (target.max - target.min));
    midi_values_[cc].store(value, std::memory_order_relaxed);
  }

  std::string EngineHost::hostParameterName(int index) const {
    const Patch& patch = editor_->patch();
    if (index == kMasterVolumeParameter)
      return "Master Volume";
    if (index < kFirstSlotParameter)
      return patch.macros[index - kFirstMacroParameter].name;
    int slot = index - kFirstSlotParameter;
    const std::string& target = patch.automation_slots[slot];
    std::string name = "Slot " + std::to_string(slot + 1);
    if (target.empty())
      return name;
    size_t dot = target.rfind('.');
    const Module* module = patch.findModule(target.substr(0, dot));
    return name + ": " + (module ? module->name : target.substr(0, dot)) + " " + target.substr(dot + 1);
  }

  float EngineHost::hostParameter(int index) const {
    return values_[index].load(std::memory_order_relaxed);
  }

  void EngineHost::setHostParameter(int index, float normalized) {
    normalized = std::clamp(normalized, 0.0f, 1.0f);
    values_[index].store(normalized, std::memory_order_relaxed);
    dirty_[index].store(true, std::memory_order_release);
    const Binding* binding = bindings_[index].load(std::memory_order_acquire);
    if (binding && binding->node)
      binding->node->param(binding->param).set(binding->min + normalized * (binding->max - binding->min));
  }

  void EngineHost::playKey(int note, float velocity, bool down) {
    if (note < 0 || note > 127)
      return;
    auto slot = key_fifo_.write(1);
    if (slot.blockSize1 == 0)
      return; // the audio thread has stopped reading; the key is dropped
    key_queue_[static_cast<size_t>(slot.startIndex1)] = {
      static_cast<uint8_t>(note), static_cast<uint8_t>(down ? std::clamp(juce::roundToInt(velocity * 127.0f), 1, 127) : 0)
    };
  }

  void EngineHost::handleMidi(const uint8_t* data, int num_bytes, int offset, bool sequencing) MODULITH_NONBLOCKING {
    int status = num_bytes >= 3 ? data[0] & 0xf0 : 0;
    int channel = num_bytes >= 1 ? data[0] & 0x0f : 0;
    if (status == 0xb0) {
      controlChange(data[1] & 0x7f, data[2] & 0x7f);
      // All sound off, all notes off: the sequencer's too.
      if (sequencing && ((data[1] & 0x7f) == 120 || (data[1] & 0x7f) == 123))
        sequencer_.allKeysUp(offset);
    }
    if (status == 0x90 && data[2] > 0)
      heard_[static_cast<size_t>((data[1] & 0x7f) % 12)].fetch_add(1, std::memory_order_relaxed);
    // The keys down, for the editor's keyboard.
    if (status == 0x90 || status == 0x80) {
      int note = data[1] & 0x7f;
      uint32_t bit = 1u << (note & 31);
      if (status == 0x90 && data[2] > 0)
        held_keys_[static_cast<size_t>(note >> 5)].fetch_or(bit, std::memory_order_relaxed);
      else
        held_keys_[static_cast<size_t>(note >> 5)].fetch_and(~bit, std::memory_order_relaxed);
    }
    else if (status == 0xb0 && ((data[1] & 0x7f) == 120 || (data[1] & 0x7f) == 123)) {
      for (auto& word : held_keys_)
        word.store(0, std::memory_order_relaxed);
    }
    if (sequencing && status == 0x90 && data[2] > 0)
      sequencer_.keyDown(data[1] & 0x7f, (data[2] & 0x7f) / 127.0f, channel, offset);
    else if (sequencing && (status == 0x80 || status == 0x90)) {
      if (!sequencer_.keyUp(data[1] & 0x7f, offset))
        midi_.process(data, num_bytes, offset);
    }
    else
      midi_.process(data, num_bytes, offset);
  }

  void EngineHost::processBlock(AudioBuffer<float>& buffer, const MidiBuffer& midi, bool read_input) MODULITH_NONBLOCKING {
    int total = buffer.getNumSamples();
    int channels = buffer.getNumChannels();
    auto event = midi.cbegin();
    for (int start = 0; start < total; start += kMaxBufferSize) {
      int samples = std::min(kMaxBufferSize, total - start);
      // While the note sequencer is on, the keys play its pattern, not the voices.
      bool sequencing = sequencer_.begin();
      // Switched on with keys down: what they were playing directly is let go (their
      // releases, when they come, pass straight through).
      if (sequencer_.takeSwitchedOn())
        engine_.voices().allNotesOff(0);
      // The editor's keys first, at the block's start.
      if (start == 0) {
        auto keys = key_fifo_.read(key_fifo_.getNumReady());
        auto play = [&](int first, int count) {
          for (int i = first; i < first + count; ++i) {
            const KeyEvent& key = key_queue_[static_cast<size_t>(i)];
            uint8_t data[3] = { static_cast<uint8_t>(key.velocity ? 0x90 : 0x80), key.note,
                                static_cast<uint8_t>(key.velocity ? key.velocity : 64) };
            handleMidi(data, 3, 0, sequencing);
          }
        };
        play(keys.startIndex1, keys.blockSize1);
        play(keys.startIndex2, keys.blockSize2);
      }
      for (; event != midi.cend() && (*event).samplePosition < start + samples; ++event) {
        const MidiMessageMetadata message = *event;
        handleMidi(message.data, message.numBytes, std::max(0, message.samplePosition - start), sequencing);
      }
      if (sequencing)
        sequencer_.process(samples, sample_rate_, engine_.beatsPerSecond(),
                           transport_playing_.load(std::memory_order_relaxed), engine_.songPosition(), engine_.beatsPerBar());
      // What came in, before the output is written over it.
      if (read_input && channels > 0) {
        const float* in_left = buffer.getReadPointer(0, start);
        const float* in_right = channels > 1 ? buffer.getReadPointer(1, start) : in_left;
        poly_float* in = engine_.audioInput();
        for (int i = 0; i < samples; ++i)
          in[i] = poly_float(in_left[i], in_right[i], in_left[i], in_right[i]);
        input_held_ = true;
      }
      else if (input_held_) {
        utils::zeroBuffer(engine_.audioInput(), kMaxBufferSize);
        input_held_ = false;
      }
      engine_.process(samples);
      // Lanes 0 and 1 of each sample are left and right; copy both in one pass, through the
      // master volume (gliding over the block when it moved).
      const poly_float* __restrict out = engine_.output().buffer;
      float* __restrict left = channels > 0 ? buffer.getWritePointer(0, start) : nullptr;
      float* __restrict right = channels > 1 ? buffer.getWritePointer(1, start) : nullptr;
      float target = masterVolumeGain(values_[kMasterVolumeParameter].load(std::memory_order_relaxed));
      float gain = output_gain_;
      float step = (target - gain) / static_cast<float>(samples);
      float loudest[2] = { 0.0f, 0.0f };
      for (int i = 0; i < samples; ++i) {
        gain += step;
        float l = out[i][0] * gain;
        float r = out[i][1] * gain;
        loudest[0] = std::max(loudest[0], std::abs(l));
        loudest[1] = std::max(loudest[1], std::abs(r));
        if (left)
          left[i] = l;
        if (right)
          right[i] = r;
      }
      output_gain_ = target;
      for (int channel = 2; channel < channels; ++channel)
        buffer.copyFrom(channel, start, buffer, 1, start, samples);
      // Peak meters (what leaves the plugin): the editor takes (and clears) the running maximum.
      for (int channel = 0; channel < 2; ++channel) {
        float held = peak_[channel].load(std::memory_order_relaxed);
        if (loudest[channel] > held)
          peak_[channel].store(loudest[channel], std::memory_order_relaxed);
      }
      if (scope_enabled_.load(std::memory_order_relaxed)) {
        int write = scope_write_.load(std::memory_order_relaxed);
        for (int i = 0; i < samples; ++i) {
          scope_[static_cast<size_t>(write)].store(0.5f * (out[i][0] + out[i][1]), std::memory_order_relaxed);
          write = (write + 1) & (kScopeSize - 1);
        }
        scope_write_.store(write, std::memory_order_release);
      }
    }
  }

  bool EngineHost::detectedKey(int& root, bool& minor) const {
    int counts[12], total = 0, distinct = 0;
    for (int i = 0; i < 12; ++i) {
      counts[i] = heard_[static_cast<size_t>(i)].load(std::memory_order_relaxed);
      total += counts[i];
      distinct += counts[i] > 0 ? 1 : 0;
    }
    if (total < 3 || distinct < 3)
      return false;
    // How well the notes sit in each major and minor key: notes of the key count for it,
    // others against, and the key's own note, third and fifth count a little more.
    static const int kMajor[] = { 0, 2, 4, 5, 7, 9, 11 }, kMinor[] = { 0, 2, 3, 5, 7, 8, 10 };
    double best = -1e9;
    for (int key = 0; key < 12; ++key) {
      for (int mode = 0; mode < 2; ++mode) {
        const int* scale = mode == 0 ? kMajor : kMinor;
        bool in_key[12] = {};
        for (int i = 0; i < 7; ++i)
          in_key[(key + scale[i]) % 12] = true;
        double score = 0.0;
        for (int note = 0; note < 12; ++note)
          score += in_key[note] ? counts[note] : -2.0 * counts[note];
        score += 0.6 * counts[key] + 0.25 * counts[(key + 7) % 12] + 0.3 * counts[(key + scale[2]) % 12];
        if (score > best + 1e-9) {
          best = score;
          root = key;
          minor = mode == 1;
        }
      }
    }
    return true;
  }

  void EngineHost::readScope(float* dest, int count) const {
    count = std::min(count, kScopeSize);
    int write = scope_write_.load(std::memory_order_acquire);
    int from = (write - count + kScopeSize) & (kScopeSize - 1);
    for (int i = 0; i < count; ++i)
      dest[i] = scope_[static_cast<size_t>((from + i) & (kScopeSize - 1))].load(std::memory_order_relaxed);
  }
} // namespace modulith::patch
