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

// Engine v2: runs the current program on the audio thread. The message thread publishes new
// programs through a lock-free slot; the audio thread picks one up at a block boundary and
// hands the old one back through a queue, so it never allocates, frees or waits.

#pragma once

#include "program.h"
#include "spsc_queue.h"
#include "voice_allocator.h"
#include "voice_executor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>

namespace modulith::graph {
  class GraphEngine {
    public:
      GraphEngine();
      ~GraphEngine();
      GraphEngine(const GraphEngine&) = delete;
      GraphEngine& operator=(const GraphEngine&) = delete;

      // ---- Message thread, audio stopped ----
      void setSampleRate(int sample_rate);
      // Requested oversampling (1, 2, 4 or 8). Halved for each doubling of the sample rate
      // above 44.1 kHz, as upstream did. Every node must be prepared again afterwards.
      void setOversample(int oversample);
      int oversample() const { return oversample_; }
      int requestedOversample() const { return requested_oversample_; }
      // Voice contexts (1..kMaxContexts): set before any node is prepared, never changed
      // after. Each extra context gives every poly node a twin with its own buffers.
      void setNumContexts(int count) { num_contexts_ = std::clamp(count, 1, kMaxContexts); }
      int numContexts() const { return num_contexts_; }
      // What new nodes must be prepared with.
      PrepareInfo prepareInfo() const;
      ContextSignals voiceSignals() const;

      // ---- Any thread ----
      // Threads for the voice pass's contexts; null runs every context on the audio thread.
      // The executor must outlive the engine's use of it.
      void setExecutor(VoiceExecutor* executor) { executor_.store(executor, std::memory_order_release); }
      // Message thread, audio stopped: voice-pass cost (ns per block) above which contexts
      // run in parallel (tests set 0 to always use the executor).
      void setParallelThreshold(double nanoseconds) { parallel_threshold_ns_ = nanoseconds; }

      // ---- Message thread ----
      // The program a new compile must diff against: the one pending pickup, else the one
      // playing.
      const Program* latestProgram() const { return latest_; }
      void publish(std::unique_ptr<Program> program);
      // Frees programs the audio thread has finished with (and the nodes only they held).
      void collectGarbage();
      // True when the playing program has finished its fades and still schedules departing
      // nodes: recompile the same spec to drop them.
      bool needsCleanup() const;

      // ---- Audio thread ----
      // MIDI goes straight to the allocator (sample offsets at the host rate).
      VoiceAllocator& voices() { return voices_; }
      void process(int num_samples) MODULITH_NONBLOCKING;
      // Stereo result in lanes 0 and 1 (lanes 2 and 3 hold the same).
      const Output& output() const { return output_; }
      // Audio thread, before process(): the block of audio coming into the plugin.
      poly_float* audioInput() { return audio_input_.buffer; }
      int numActiveVoices() const { return voices_.numActiveVoices(); }
      // Share of real time the whole engine used (smoothed, measured one block in eight).
      float cpuLoad() const { return cpu_load_.load(std::memory_order_relaxed); }
      // Per-node meters cost a clock read per node; they run only while something shows them.
      void setMetering(bool enabled) { metering_.store(enabled, std::memory_order_relaxed); }
      // Live values for the editor's animation (modulated parameter totals, modulator phases,
      // meters) are published only while something shows them.
      void setLiveValues(bool enabled) { live_values_.store(enabled, std::memory_order_relaxed); }
      // Counts blocks while live values are on (starts at 1, so 0 means never published).
      uint32_t liveClock() const { return live_clock_.load(std::memory_order_relaxed); }
      void setBeatsPerSecond(mono_float beats_per_second) { beats_per_second_.buffer[0] = beats_per_second; }
      mono_float beatsPerSecond() const { return beats_per_second_.buffer[0][0]; }
      // A bar, in quarter notes (the host's time signature: 4 for 4/4, 3 for 3/4 and 6/8).
      void setBeatsPerBar(mono_float beats) { beats_per_bar_.buffer[0] = beats; }
      mono_float beatsPerBar() const { return beats_per_bar_.buffer[0][0]; }
      // The song position at the next block, in seconds. Between calls (transport stopped)
      // the engine keeps counting from the last one.
      void setSongPosition(double seconds) { song_seconds_ = seconds; }
      double songPosition() const { return song_seconds_; }

      // ---- Any thread: voice settings, applied at the next block ----
      void setPolyphony(int polyphony) { polyphony_.store(polyphony, std::memory_order_relaxed); }
      void setLegato(bool legato) { legato_.store(legato, std::memory_order_relaxed); }
      void setVoicePriority(int priority) { priority_.store(priority, std::memory_order_relaxed); }
      void setVoiceOverride(int override_mode) { override_.store(override_mode, std::memory_order_relaxed); }
      // Velocity tracking, -1 to 1 (see VoiceSettings); read once a block.
      void setVelocityTrack(mono_float track) { velocity_track_.store(track, std::memory_order_relaxed); }

    private:
      void acquireProgram();
      void transferFades(Program& next, const Program& old);
      void beginFades(Program& program, int num_samples);
      struct VoiceGain {
          poly_float start = 1.0f;
          poly_float end = 1.0f;
          bool flat = true;
      };

      void runPhase(Program& program, Phase phase, int slot, int num_samples, poly_mask reset_mask, bool newest,
                    int context = 0);
      // Returns the raw (unscaled) total it wrote: the last sample for audio-rate slots.
      poly_float evaluateMod(Program& program, const ParamMod& mod, int slot, int num_samples, poly_mask reset_mask,
                             int context);
      void capture(Program& program, const CaptureRef& capture, int slot, int num_samples, bool newest, int context);
      void computeVoiceGain(VoicePair* pair, int num_samples, VoiceGain& gain);
      void endVoices(Program& program, VoicePair* pair);
      // The voice pass: every active pair, grouped by context; contexts may run in parallel.
      void runVoices(Program& program, int num_samples);
      void runContext(int context);
      static void runContextJob(void* engine, int job);

      int sample_rate_ = kDefaultSampleRate;
      int oversample_ = 1;

      std::atomic<Program*> pending_{ nullptr };
      Program* current_ = nullptr; // audio thread
      Program* latest_ = nullptr; // message thread
      SpscQueue<Program*, 64> garbage_;

      VoiceAllocator voices_;
      int num_contexts_ = 1;
      std::atomic<VoiceExecutor*> executor_{ nullptr };
      // Per context: the pair being processed's per-lane gain ramp (voice end fades; dead
      // lanes are silent).
      std::array<VoiceGain, kMaxContexts> voice_gains_;
      // Voice pass scratch (audio thread).
      struct ContextWork {
          std::array<VoicePair*, kMaxVoicePairs> pairs = {};
          int num_pairs = 0;
      };
      std::array<ContextWork, kMaxContexts> context_work_;
      std::array<int, kMaxContexts> jobs_ = {};
      // Estimated single-thread cost of the voice pass (rises at once, decays slowly); the
      // pass goes parallel only above the threshold, where it repays the hand-off.
      double parallel_threshold_ns_ = 20000.0;
      double voice_work_ns_ = 0.0;
      std::array<double, kMaxContexts> job_ns_ = {};
      Program* pass_program_ = nullptr;
      int pass_samples_ = 0;
      VoicePair* pass_newest_ = nullptr;

      void configureDecimator();

      Output output_;
      cr::Output beats_per_second_;
      cr::Output beats_per_bar_;
      Output audio_input_;
      double song_seconds_ = 0.0;
      std::atomic<float> cpu_load_{ 0.0f };
      std::atomic<mono_float> velocity_track_{ 0.0f };
      std::atomic<bool> metering_{ false };
      std::atomic<bool> live_values_{ false };
      bool publishing_ = false; // this block's copy of live_values_
      std::atomic<uint32_t> live_clock_{ 1 };
      uint32_t block_clock_ = 1;
      bool measuring_ = false;
      int meter_counter_ = 0;
      int requested_oversample_ = 1;
      std::atomic<int> polyphony_{ -1 };
      std::atomic<bool> legato_{ false };
      std::atomic<int> priority_{ VoiceAllocator::kRoundRobin };
      std::atomic<int> override_{ VoiceAllocator::kKill };
      // Half-band stages from the voice rate down to the host rate (up to 8x).
      static constexpr int kMaxDecimatorStages = 3;
      std::array<std::unique_ptr<Processor>, kMaxDecimatorStages> decimators_;
      int num_decimator_stages_ = 0;
  };
} // namespace modulith::graph
