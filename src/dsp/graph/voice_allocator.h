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

// Engine v2: note and voice allocation, ported from the upstream VoiceHandler without the
// processor-graph parts. Voices are processed in pairs (two stereo voices per poly_float);
// for each pair the allocator fills VoiceSignals, the per-voice inputs every node reads.

#pragma once

#include "circular_queue.h"
#include "graph_common.h"
#include "processor.h"
#include "tuning_table.h"

#include <array>
#include <atomic>

#include <memory>

namespace modulith::graph {
  // Per-voice inputs for the pair being processed. Trigger fields carry note events with
  // their sample offsets, exactly as upstream kernels expect.
  struct VoiceSignals {
      cr::Output voice_event;
      cr::Output retrigger;
      cr::Output reset;
      cr::Output note;
      // Tuned note / 127, the upstream "note" modulation source.
      cr::Output note_percentage;
      cr::Output last_note;
      cr::Output note_pressed;
      cr::Output note_count;
      cr::Output note_in_octave;
      cr::Output channel;
      cr::Output velocity;
      cr::Output lift;
      cr::Output aftertouch;
      cr::Output slide;
      cr::Output active_mask;
      // 1 while the key (or the sustain pedal) holds the note, 0 once it is let go.
      cr::Output held;
      cr::Output mod_wheel;
      // MIDI CC 11 (expression: 1 until a controller sends it) and CC 2 (breath: 0 until then).
      cr::Output expression;
      cr::Output breath;
      cr::Output pitch_wheel;
      cr::Output pitch_wheel_percent;
      cr::Output local_pitch_bend;
      // Fixed random value per note, 0..1.
      cr::Output random;

      poly_mask resetMask() const { return poly_float::equal(reset.trigger_value, kVoiceOn); }
  };

  // Every voice context's signals (index 0 is the node's own context).
  struct ContextSignals {
      int count = 1;
      std::array<const VoiceSignals*, kMaxContexts> voice = {};
  };

  // Modulation sources that come from the voice rather than from a module.
  enum class VoiceSource : uint8_t {
    kNone,
    kNote,
    kNoteInOctave,
    kVelocity,
    kLift,
    kAftertouch,
    kSlide,
    kModWheel,
    kPitchWheel,
    kRandom,
    kExpression,
    kBreath,
    kNumSources
  };

  const Output* voiceSourceOutput(const VoiceSignals& signals, VoiceSource source);

  struct VoicePair;

  class Voice {
    public:
      static constexpr mono_float kDefaultLiftVelocity = 0.5f;

      enum KeyState {
        kTriggering,
        kHeld,
        kSustained,
        kReleased,
        kDead,
        kNumStates
      };

      explicit Voice(VoicePair* pair, int index_in_pair);

      struct State {
          VoiceEvent event = kVoiceOff;
          int midi_note = 0;
          mono_float tuned_note = 0.0f;
          poly_float last_note = 0.0f;
          mono_float velocity = 0.0f;
          mono_float lift = 0.0f;
          mono_float local_pitch_bend = 0.0f;
          int note_pressed = 0;
          int note_count = 0;
          int channel = 0;
          bool sostenuto_pressed = false;
          mono_float random = 0.0f;
      };

      VoicePair* pair() const { return pair_; }
      const State& state() const { return state_; }
      KeyState keyState() const { return key_state_; }
      KeyState lastKeyState() const { return last_key_state_; }
      int indexInPair() const { return index_in_pair_; }
      poly_mask mask() const { return mask_; }
      int eventSample() const { return event_sample_; }
      mono_float aftertouch() const { return aftertouch_; }
      mono_float slide() const { return slide_; }

      void activate(int midi_note, mono_float tuned_note, mono_float velocity, poly_float last_note, int note_pressed,
                    int note_count, int sample, int channel, mono_float random);
      void setKeyState(KeyState key_state) {
        last_key_state_ = key_state_;
        key_state_ = key_state;
      }
      void sustain() { setKeyState(kSustained); }
      bool sustained() const { return key_state_ == kSustained; }
      bool held() const { return key_state_ == kHeld; }
      bool released() const { return key_state_ == kReleased; }
      bool sostenuto() const { return state_.sostenuto_pressed; }
      void setSostenuto(bool sostenuto) { state_.sostenuto_pressed = sostenuto; }
      void setLocalPitchBend(mono_float bend) { state_.local_pitch_bend = bend; }
      void setLiftVelocity(mono_float lift) { state_.lift = lift; }
      void deactivate(int sample = 0) {
        event_sample_ = sample;
        state_.event = kVoiceOff;
        setKeyState(kReleased);
      }
      void kill(int sample = 0) {
        event_sample_ = sample;
        state_.event = kVoiceKill;
      }
      void markDead() {
        setKeyState(kDead);
        ending_ = false;
        end_gain_ = 1.0f;
      }
      bool hasNewEvent() const { return event_sample_ >= 0; }
      void completeEvent() {
        event_sample_ = -1;
        if (key_state_ == kTriggering)
          setKeyState(kHeld);
      }
      void shiftEvent(int num_samples) { event_sample_ -= num_samples; }
      void setAftertouch(mono_float aftertouch, int sample = 0) {
        aftertouch_ = aftertouch;
        aftertouch_sample_ = sample;
      }
      void setSlide(mono_float slide, int sample = 0) {
        slide_ = slide;
        slide_sample_ = sample;
      }
      bool hasNewAftertouch() const { return aftertouch_sample_ >= 0; }
      bool hasNewSlide() const { return slide_sample_ >= 0; }
      int aftertouchSample() const { return aftertouch_sample_; }
      int slideSample() const { return slide_sample_; }
      void shiftAftertouch(int num_samples) { aftertouch_sample_ -= num_samples; }
      void shiftSlide(int num_samples) { slide_sample_ -= num_samples; }
      void clearAftertouchEvent() { aftertouch_sample_ = -1; }
      void clearSlideEvent() { slide_sample_ = -1; }

      // End fade: a voice that ends without an envelope, or is stolen, fades out first.
      bool ending() const { return ending_; }
      void startEnding() { ending_ = true; }
      mono_float endGain() const { return end_gain_; }
      void setEndGain(mono_float gain) { end_gain_ = gain; }

    private:
      VoicePair* pair_;
      int index_in_pair_;
      poly_mask mask_;
      int event_sample_ = -1;
      State state_;
      KeyState last_key_state_ = kDead;
      KeyState key_state_ = kDead;
      int aftertouch_sample_ = -1;
      mono_float aftertouch_ = 0.0f;
      int slide_sample_ = -1;
      mono_float slide_ = 0.0f;
      bool ending_ = false;
      mono_float end_gain_ = 1.0f;
  };

  struct VoicePair {
      int index = 0;
      Voice* voices[kVoicesPerPair] = {};
  };

  class VoiceAllocator {
    public:
      static constexpr mono_float kLocalPitchBendRange = 48.0f;

      enum VoiceOverride {
        kKill,
        kSteal,
        kNumVoiceOverrides
      };
      enum VoicePriority {
        kNewest,
        kOldest,
        kHighest,
        kLowest,
        kRoundRobin,
        kNumVoicePriorities
      };

      VoiceAllocator();
      ~VoiceAllocator();

      // Settings (audio thread).
      void setPolyphony(int polyphony);
      int polyphony() const { return polyphony_; }
      void setLegato(bool legato) { legato_ = legato; }
      bool legato() const { return legato_; }
      void setVoicePriority(VoicePriority priority) { voice_priority_ = priority; }
      void setVoiceOverride(VoiceOverride override_mode) { voice_override_ = override_mode; }
      // Any thread; the table must outlive its use (callers retire replaced tables late).
      void setTuning(const TuningTable* tuning) { tuning_.store(tuning, std::memory_order_release); }

      // MIDI (audio thread). Sample offsets are at the host rate.
      void noteOn(int note, mono_float velocity, int sample, int channel);
      void noteOff(int note, mono_float lift, int sample, int channel);
      void setAftertouch(int note, mono_float aftertouch, int sample, int channel);
      void setChannelAftertouch(int channel, mono_float aftertouch, int sample);
      void setChannelRangeAftertouch(int from_channel, int to_channel, mono_float aftertouch, int sample);
      void setChannelSlide(int channel, mono_float slide, int sample);
      void setChannelRangeSlide(int from_channel, int to_channel, mono_float slide, int sample);
      void sustainOn(int channel);
      void sustainOff(int sample, int channel);
      void sostenutoOn(int channel);
      void sostenutoOff(int sample, int channel);
      void sustainOnRange(int from_channel, int to_channel);
      void sustainOffRange(int sample, int from_channel, int to_channel);
      void sostenutoOnRange(int from_channel, int to_channel);
      void sostenutoOffRange(int sample, int from_channel, int to_channel);
      void allSoundsOff();
      void allNotesOff(int sample);
      void allNotesOff(int sample, int channel);
      void allNotesOffRange(int sample, int from_channel, int to_channel);
      void setModWheel(mono_float value, int channel);
      void setModWheelAllChannels(mono_float value);
      // Expression and breath, like the wheel: one value per channel.
      void setExpression(mono_float value, int channel) { expression_values_[channel] = value; }
      void setBreath(mono_float value, int channel) { breath_values_[channel] = value; }
      void setPitchWheel(mono_float value, int channel);
      void setZonedPitchWheel(mono_float value, int from_channel, int to_channel);

      // Block processing (audio thread).
      // Collects the pairs that have a sounding voice; the newest voice's pair is last.
      void beginBlock();
      int numActivePairs() const { return active_pairs_.size(); }
      VoicePair* activePair(int index) { return active_pairs_.at(index); }
      // Fills signals() for this pair. num_samples and oversample describe the block at the
      // voice rate (host samples × oversample).
      // Pairs in different contexts may be prepared on different threads at once.
      void preparePair(VoicePair* pair, int num_samples, int oversample, int context = 0);
      const VoiceSignals& signals(int context = 0) const { return signals_[context]; }
      // Frees the pair's released voices that are no longer alive.
      void endPair(VoicePair* pair, poly_mask alive_mask);
      // The voice mask of the newest voice (in the last active pair), for mono readouts.
      poly_mask newestVoiceMask() const;
      VoicePair* newestPair() const { return active_pairs_.size() ? active_pairs_.back() : nullptr; }

      int numActiveVoices() const { return active_voices_.size(); }
      int numPressedNotes() const { return pressed_notes_.size(); }
      bool isNotePlaying(int note) const;
      bool isNotePlaying(int note, int channel) const;
      mono_float lastActiveNote() const;

      // For the engine's voice-lifetime pass.
      const CircularQueue<Voice*>& activeVoices() const { return active_voices_; }

    private:
      Voice* grabVoice();
      Voice* grabFreeVoice();
      Voice* grabFreeParallelVoice();
      Voice* grabVoiceOfType(Voice::KeyState key_state);
      Voice* getVoiceToKill(int max_voices);
      int grabNextUnplayedPressedNote();
      void sortVoicePriority();
      void addPair();
      mono_float nextRandom();

      int polyphony_ = 0;
      bool legato_ = false;
      VoicePriority voice_priority_ = kRoundRobin;
      VoiceOverride voice_override_ = kKill;
      std::atomic<const TuningTable*> tuning_{ nullptr };
      int total_notes_ = 0;
      poly_float last_played_note_ = -1.0f;
      uint32_t random_state_ = 0x9e3779b9u;

      bool sustain_[kNumMidiChannels] = {};
      bool sostenuto_[kNumMidiChannels] = {};
      mono_float mod_wheel_values_[kNumMidiChannels] = {};
      mono_float expression_values_[kNumMidiChannels] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                                          1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
      mono_float breath_values_[kNumMidiChannels] = {};
      mono_float pitch_wheel_values_[kNumMidiChannels] = {};
      mono_float zoned_pitch_wheel_values_[kNumMidiChannels] = {};
      mono_float pressure_values_[kNumMidiChannels] = {};
      mono_float slide_values_[kNumMidiChannels] = {};

      CircularQueue<int> pressed_notes_;
      CircularQueue<std::unique_ptr<Voice>> all_voices_;
      CircularQueue<Voice*> free_voices_;
      CircularQueue<Voice*> active_voices_;
      CircularQueue<std::unique_ptr<VoicePair>> all_pairs_;
      CircularQueue<VoicePair*> active_pairs_;

      std::array<VoiceSignals, kMaxContexts> signals_;
  };
} // namespace modulith::graph
