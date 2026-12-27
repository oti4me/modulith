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

// Engine v2 host: what a plugin, the standalone app or the headless renderer drives. Owns
// the engine, the patch builder and editor; takes host audio blocks and MIDI; exposes the
// host parameters (master volume, 16 macros, 128 automation slots, D-005).

#pragma once

#include "juce_engine.h"
#include "graph_engine.h"
#include "midi_dispatcher.h"
#include "note_sequencer.h"
#include "patch_builder.h"
#include "patch_editor.h"
#include "voice_worker_pool.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace modulith::patch {
  class EngineHost {
    public:
      // Host parameter layout. The master volume is the plugin's output level, after
      // everything (not part of the patch: a preset never changes it); 0.5 is unity, 1 is +6 dB.
      static constexpr int kMasterVolumeParameter = 0;
      static constexpr int kFirstMacroParameter = 1;
      static constexpr int kFirstSlotParameter = kFirstMacroParameter + kNumMacros;
      static constexpr int kNumHostParameters = kFirstSlotParameter + kNumAutomationSlots;

      // `voice_workers`: threads for the voice pass besides the audio thread; -1 picks from
      // the machine (and the MODULITH_VOICE_WORKERS environment variable, for benchmarks).
      explicit EngineHost(int voice_workers = -1);
      ~EngineHost();

      // ---- Message thread, audio stopped ----
      void prepare(double sample_rate);

      // ---- Message thread ----
      PatchEditor& editor() { return *editor_; }
      PatchBuilder& builder() { return *builder_; }
      graph::GraphEngine& engine() { return engine_; }
      // Timer: engine housekeeping, and host-parameter bindings after patch edits.
      void idle();
      std::string hostParameterName(int index) const;
      // Voice threads (0 when the machine or the caller chose none).
      int voiceWorkers() const { return workers_ ? workers_->concurrency() - 1 : 0; }
      // Any thread: run the voice pass on one thread (false) or on the workers (true).
      void setMultiCore(bool enabled) { engine_.setExecutor(enabled ? workers_.get() : nullptr); }
      // Audio thread: the host's audio workgroup, for the voice threads to join.
      void setWorkgroup(const AudioWorkgroup& workgroup) {
        if (workers_)
          workers_->setWorkgroup(workgroup);
      }

      // MIDI learn: the next controller moved is mapped to `target` ("<id>.<param>").
      void startMidiLearn(const std::string& target);
      void cancelMidiLearn();
      bool midiLearning() const { return learning_.load(std::memory_order_relaxed); }

      // ---- Analysis tap ----
      // The latest output (left and right mixed), kept for the editor's oscilloscope and
      // spectrum while one of them is on screen. Lock-free on both sides.
      static constexpr int kScopeSize = 8192;
      void setScopeEnabled(bool enabled) { scope_enabled_.store(enabled, std::memory_order_relaxed); }
      // Copies the newest `count` samples (oldest first); `count` <= kScopeSize.
      void readScope(float* dest, int count) const;
      double sampleRate() const { return scope_rate_.load(std::memory_order_relaxed); }
      // The loudest output sample of a channel since the last call (and starts over).
      float takePeak(int channel) { return peak_[channel & 1].exchange(0.0f, std::memory_order_relaxed); }
      const std::string& midiLearnTarget() const { return learn_target_; }
      // Forces MPE on whatever the patch says (the headless renderer's "mpe_enabled").
      void setMpeEnabled(bool enabled) {
        mpe_forced_ = enabled;
        applyMpe();
      }

      // ---- Any thread ----
      float hostParameter(int index) const;
      void setHostParameter(int index, float normalized);
      // The master volume as a gain (0 to 2; 1 at the default).
      static float masterVolumeGain(float normalized) { return 2.0f * std::clamp(normalized, 0.0f, 1.0f); }

      // ---- Audio thread ----
      // `read_input`: the buffer arrives holding audio (the plugin's sidechain) for the audio
      // input generator; otherwise its contents on entry are ignored.
      void processBlock(AudioBuffer<float>& buffer, const MidiBuffer& midi, bool read_input = false) MODULITH_NONBLOCKING;
      void setBpm(double bpm) {
        engine_.setBeatsPerSecond(static_cast<mono_float>(bpm / 60.0));
        bpm_.store(bpm, std::memory_order_relaxed);
      }
      // The host's time signature, each block: a bar is numerator x 4 / denominator quarter notes.
      void setTimeSignature(int numerator, int denominator) {
        numerator = std::clamp(numerator, 1, 64);
        denominator = denominator == 1 || denominator == 2 || denominator == 4 || denominator == 8 || denominator == 16 || denominator == 32
                          ? denominator
                          : 4;
        engine_.setBeatsPerBar(static_cast<mono_float>(numerator * 4.0 / denominator));
        meter_.store(numerator * 100 + denominator, std::memory_order_relaxed);
      }
      // What the host last said, for the editor. Any thread.
      double bpm() const { return bpm_.load(std::memory_order_relaxed); }
      int meterNumerator() const { return meter_.load(std::memory_order_relaxed) / 100; }
      int meterDenominator() const { return meter_.load(std::memory_order_relaxed) % 100; }
      // While the host transport plays: the song position, in seconds, of this block's start.
      void setSongPosition(double seconds) {
        engine_.setSongPosition(seconds);
        song_seconds_.store(seconds, std::memory_order_relaxed);
      }
      // Whether the host transport is running (the sequencer locks to the song while it is).
      void setTransportPlaying(bool playing) { transport_playing_.store(playing, std::memory_order_relaxed); }
      // What the host last said of its transport, for the editor. Any thread.
      bool transportPlaying() const { return transport_playing_.load(std::memory_order_relaxed); }
      double songPosition() const { return song_seconds_.load(std::memory_order_relaxed); }
      // Whether a key is down on the MIDI coming in (sequencer on or off). Any thread.
      bool keyHeld(int note) const {
        return note >= 0 && note < 128 && (held_keys_[static_cast<size_t>(note >> 5)].load(std::memory_order_relaxed) >> (note & 31)) & 1u;
      }
      // The editor's keyboard: a key goes down (velocity 0 to 1) or up. It plays at the start
      // of the next block, as a note on MIDI channel 1 would. Message thread.
      void playKey(int note, float velocity, bool down);
      // Whether the note sequencer is sounding a note now. Any thread.
      bool sequencerSounding(int note) const { return sequencer_.sounding(note); }
      // The keys the arpeggiator goes by, in the order they went down; how many. Any thread.
      int sequencerArpKeys(std::array<int, 16>& out) const { return sequencer_.arpKeys(out); }
      // Where the arpeggio is in its order, less the pattern's step (see NoteSequencer). Any thread.
      int sequencerArpOffset() const { return sequencer_.arpOffset(); }
      // The step of the note sequencer's pattern in play (-1: not running). Any thread.
      int sequencerStep() const { return sequencer_.playingStep(); }
      // Whether the sequencer is playing (a key held, or a latched run). Any thread.
      bool sequencerRunning() const { return sequencer_.running(); }
      // Ends a latched run. Message thread.
      void stopSequencer() { sequencer_.requestStop(); }
      // Key detection: forgets the notes heard, then counts every note played (by pitch
      // class) until asked. Any thread.
      void listenForKey() {
        for (auto& count : heard_)
          count.store(0, std::memory_order_relaxed);
      }
      // The key that fits what was played since: `root` (0 .. 11, C upward) and whether it is
      // minor. False when too little was played to say.
      bool detectedKey(int& root, bool& minor) const;
      // Hands the patch's pattern to the sequencer now (it is otherwise done on idle()): after
      // a project is loaded, so a render that starts at once has it. Message thread.
      void syncSequencer();

    private:
      bool input_held_ = false; // audio thread: the engine's input buffer holds a block
      std::atomic<double> song_seconds_{ 0.0 };
      std::array<std::atomic<uint32_t>, 4> held_keys_{}; // a bit per note, written by the audio thread
      // Where a host parameter writes: an immutable snapshot, swapped atomically.
      struct Binding {
          std::shared_ptr<graph::Node> node;
          std::string module_id;
          std::string param_name;
          int param = -1;
          mono_float min = 0.0f;
          mono_float max = 1.0f;
      };

      void refreshBindings();
      void refreshMidiBindings();
      // Audio thread: one MIDI message, at `offset` samples into the sub-block.
      void handleMidi(const uint8_t* data, int num_bytes, int offset, bool sequencing) MODULITH_NONBLOCKING;
      // The editor's keys, queued from the message thread to the audio thread.
      struct KeyEvent {
          uint8_t note = 0;
          uint8_t velocity = 0; // 0: the key went up
      };
      static constexpr int kKeyQueueSize = 256;
      juce::AbstractFifo key_fifo_{ kKeyQueueSize };
      std::array<KeyEvent, kKeyQueueSize> key_queue_{};
      // Audio thread: a controller moved.
      void controlChange(int cc, int value) MODULITH_NONBLOCKING;
      void applyMpe() { midi_.setMpeEnabled(mpe_forced_ || editor_->patch().voice.mpe); }
      // Writes values the host set into the patch, so rebuilds and saves keep them.
      void syncHostValues();
      void publishBinding(int index, std::unique_ptr<Binding> binding);

      std::unique_ptr<VoiceWorkerPool> workers_;
      graph::GraphEngine engine_;
      graph::MidiDispatcher midi_;
      NoteSequencer sequencer_;
      std::array<std::atomic<int>, 12> heard_ = {};
      int sequencer_revision_ = -1;
      std::atomic<bool> transport_playing_{ false };
      std::atomic<double> bpm_{ 120.0 };
      std::atomic<int> meter_{ 404 }; // numerator x 100 + denominator
      double sample_rate_ = 48000.0;
      std::unique_ptr<PatchBuilder> builder_;
      std::unique_ptr<PatchEditor> editor_;
      int bound_revision_ = -1;
      bool mpe_forced_ = false;

      std::array<std::atomic<const Binding*>, kNumHostParameters> bindings_;
      std::array<std::unique_ptr<Binding>, kNumHostParameters> live_;
      std::array<std::atomic<float>, kNumHostParameters> values_;
      float output_gain_ = 1.0f; // audio thread: the master volume as last applied
      std::array<std::atomic<bool>, kNumHostParameters> dirty_;
      // Replaced bindings, freed a couple of seconds later so a host thread that just read
      // one never sees it freed (setHostParameter holds the pointer for microseconds).
      struct Retired {
          std::unique_ptr<Binding> binding;
          int tick = 0;
      };
      std::vector<Retired> retired_;

      // MIDI learn bindings: per controller, the parameters it drives.
      struct MidiBinding {
          std::vector<Binding> targets;
      };
      static constexpr int kNumControllers = 128;
      std::array<std::atomic<const MidiBinding*>, kNumControllers> midi_bindings_;
      std::array<std::unique_ptr<MidiBinding>, kNumControllers> midi_live_;
      std::array<std::atomic<int>, kNumControllers> midi_values_; // last value, -1 = none pending
      struct RetiredMidi {
          std::unique_ptr<MidiBinding> binding;
          int tick = 0;
      };
      std::vector<RetiredMidi> midi_retired_;
      std::atomic<bool> learning_{ false };
      std::atomic<bool> scope_enabled_{ false };
      std::atomic<float> peak_[2] = { 0.0f, 0.0f };
      std::atomic<double> scope_rate_{ 44100.0 };
      std::atomic<int> scope_write_{ 0 };
      std::array<std::atomic<float>, kScopeSize> scope_{};
      std::atomic<int> learned_cc_{ -1 };
      std::string learn_target_;
      int tick_ = 0;
  };
} // namespace modulith::patch
