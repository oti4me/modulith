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

#include "voice_allocator.h"

#include "futils.h"
#include "utils.h"

namespace modulith::graph {
  namespace {
    constexpr int kChannelShift = 8;
    constexpr int kNoteMask = (1 << kChannelShift) - 1;
    constexpr int kMaxVoices = kMaxVoicePairs * kVoicesPerPair;

    force_inline int combineNoteChannel(int note, int channel) {
      return (channel << kChannelShift) + note;
    }
    force_inline int getChannel(int value) {
      return value >> kChannelShift;
    }
    force_inline int getNote(int value) {
      return value & kNoteMask;
    }

    force_inline int voiceCompareNewestFirst(Voice* left, Voice* right) {
      return left->state().note_count - right->state().note_count;
    }
    force_inline int voiceCompareLowestFirst(Voice* left, Voice* right) {
      return right->state().midi_note - left->state().midi_note;
    }
    force_inline int voiceCompareHighestFirst(Voice* left, Voice* right) {
      return left->state().midi_note - right->state().midi_note;
    }
    force_inline int pressedCompareLowestFirst(int left, int right) {
      return getNote(right) - getNote(left);
    }
    force_inline int pressedCompareHighestFirst(int left, int right) {
      return getNote(left) - getNote(right);
    }

    void prepareOutput(cr::Output& output) {
      output.clearTrigger();
      output.trigger_value = 0.0f;
    }
  } // namespace

  const Output* voiceSourceOutput(const VoiceSignals& signals, VoiceSource source) {
    switch (source) {
      case VoiceSource::kNote: return &signals.note_percentage;
      case VoiceSource::kNoteInOctave: return &signals.note_in_octave;
      case VoiceSource::kVelocity: return &signals.velocity;
      case VoiceSource::kLift: return &signals.lift;
      case VoiceSource::kAftertouch: return &signals.aftertouch;
      case VoiceSource::kSlide: return &signals.slide;
      case VoiceSource::kModWheel: return &signals.mod_wheel;
      case VoiceSource::kPitchWheel: return &signals.pitch_wheel_percent;
      case VoiceSource::kRandom: return &signals.random;
      case VoiceSource::kExpression: return &signals.expression;
      case VoiceSource::kBreath: return &signals.breath;
      default: return nullptr;
    }
  }

  Voice::Voice(VoicePair* pair, int index_in_pair) : pair_(pair), index_in_pair_(index_in_pair) {
    poly_float voice_value = 0.0f;
    for (int i = 0; i < kVoicesPerPair; ++i) {
      voice_value.set(2 * i, i);
      voice_value.set(2 * i + 1, i);
    }
    mask_ = poly_float::equal(voice_value, index_in_pair);
  }

  void Voice::activate(int midi_note, mono_float tuned_note, mono_float velocity, poly_float last_note,
                       int note_pressed, int note_count, int sample, int channel, mono_float random) {
    event_sample_ = sample;
    state_.event = kVoiceOn;
    state_.midi_note = midi_note;
    state_.tuned_note = tuned_note;
    state_.velocity = velocity;
    state_.lift = kDefaultLiftVelocity;
    state_.local_pitch_bend = 0.0f;
    state_.last_note = last_note;
    state_.note_pressed = note_pressed;
    state_.note_count = note_count;
    state_.channel = channel;
    state_.sostenuto_pressed = false;
    state_.random = random;
    aftertouch_ = 0.0f;
    aftertouch_sample_ = 0;
    slide_ = 0.0f;
    slide_sample_ = 0;
    ending_ = false;
    end_gain_ = 1.0f;
    setKeyState(kTriggering);
  }

  VoiceAllocator::VoiceAllocator() {
    pressed_notes_.reserve(kMidiSize);
    all_voices_.reserve(kMaxVoices);
    free_voices_.reserve(kMaxVoices);
    active_voices_.reserve(kMaxVoices);
    all_pairs_.reserve(kMaxVoicePairs);
    active_pairs_.reserve(kMaxVoicePairs);
    // Every pair exists up front so changing polyphony never allocates.
    while (all_pairs_.size() < kMaxVoicePairs)
      addPair();
    setPolyphony(1);
  }

  VoiceAllocator::~VoiceAllocator() = default;

  void VoiceAllocator::addPair() {
    auto pair = std::make_unique<VoicePair>();
    pair->index = all_pairs_.size();
    for (int i = 0; i < kVoicesPerPair; ++i) {
      auto voice = std::make_unique<Voice>(pair.get(), i);
      pair->voices[i] = voice.get();
      free_voices_.push_back(voice.get());
      all_voices_.push_back(std::move(voice));
    }
    all_pairs_.push_back(std::move(pair));
  }

  mono_float VoiceAllocator::nextRandom() {
    random_state_ ^= random_state_ << 13;
    random_state_ ^= random_state_ >> 17;
    random_state_ ^= random_state_ << 5;
    return (random_state_ >> 8) * (1.0f / 16777216.0f);
  }

  void VoiceAllocator::setPolyphony(int polyphony) {
    polyphony = utils::iclamp(polyphony, 1, kMaxActivePolyphony);
    int num_voices_to_kill = active_voices_.size() - polyphony;
    for (int i = 0; i < num_voices_to_kill; ++i) {
      Voice* sacrifice = getVoiceToKill(polyphony);
      if (sacrifice)
        sacrifice->kill();
    }
    polyphony_ = polyphony;
  }

  void VoiceAllocator::beginBlock() {
    active_pairs_.clear();
    VoicePair* last_pair = nullptr;
    for (Voice* voice : active_voices_) {
      if (!active_pairs_.contains(voice->pair()))
        active_pairs_.push_back(voice->pair());
      last_pair = voice->pair();
    }
    if (last_pair) {
      active_pairs_.remove(last_pair);
      active_pairs_.push_back(last_pair);
    }
  }

  void VoiceAllocator::preparePair(VoicePair* pair, int num_samples, int oversample, int context) {
    VoiceSignals& s = signals_[context];
    s.note.clearTrigger();
    s.last_note.clearTrigger();
    s.channel.clearTrigger();
    s.velocity.clearTrigger();
    s.lift.clearTrigger();
    s.voice_event.clearTrigger();
    s.retrigger.clearTrigger();
    s.reset.clearTrigger();
    s.aftertouch.clearTrigger();
    s.slide.clearTrigger();

    for (Voice* voice : pair->voices) {
      if (voice->hasNewEvent()) {
        int offset = voice->eventSample() * oversample;
        if (num_samples <= offset)
          voice->shiftEvent(num_samples / oversample);
        else {
          poly_mask mask = voice->mask();
          s.voice_event.trigger(mask, voice->state().event, offset);
          if (voice->state().event == kVoiceOn) {
            s.note.trigger(mask, voice->state().tuned_note, offset);
            s.last_note.trigger(mask, voice->state().last_note, offset);
            s.velocity.trigger(mask, voice->state().velocity, offset);
            s.channel.trigger(mask, voice->state().channel, offset);
            if (voice->lastKeyState() == Voice::kDead)
              s.reset.trigger(mask, kVoiceOn, offset);
          }
          else if (voice->state().event == kVoiceOff)
            s.lift.trigger(mask, voice->state().lift, offset);

          if (!legato_ || voice->lastKeyState() != Voice::kHeld || voice->state().event != kVoiceOn)
            s.retrigger.trigger(mask, voice->state().event, offset);

          voice->completeEvent();
        }
      }

      if (voice->hasNewAftertouch()) {
        int sample = voice->aftertouchSample() * oversample;
        if (num_samples <= sample)
          voice->shiftAftertouch(num_samples / oversample);
        else {
          s.aftertouch.trigger(voice->mask(), voice->aftertouch(), sample);
          voice->clearAftertouchEvent();
        }
      }

      if (voice->hasNewSlide()) {
        int sample = voice->slideSample() * oversample;
        if (num_samples <= sample)
          voice->shiftSlide(num_samples / oversample);
        else {
          s.slide.trigger(voice->mask(), voice->slide(), sample);
          voice->clearSlideEvent();
        }
      }
    }

    for (Voice* voice : pair->voices) {
      poly_mask mask = voice->mask();
      int channel = voice->state().channel;
      poly_float note = utils::maskLoad(s.note.trigger_value, voice->state().tuned_note, mask);
      s.note.trigger_value = note;
      s.last_note.trigger_value = utils::maskLoad(s.last_note.trigger_value, voice->state().last_note, mask);
      s.note_pressed.trigger_value = utils::maskLoad(s.note_pressed.trigger_value, voice->state().note_pressed, mask);
      s.note_count.trigger_value = utils::maskLoad(s.note_count.trigger_value, voice->state().note_count, mask);
      s.note_in_octave.trigger_value = utils::mod(note * (1.0f / kNotesPerOctave));
      s.note_percentage.trigger_value = note * (1.0f / (kMidiSize - 1));
      s.channel.trigger_value = utils::maskLoad(s.channel.trigger_value, channel, mask);
      s.velocity.trigger_value = utils::maskLoad(s.velocity.trigger_value, voice->state().velocity, mask);

      mono_float lift = voice->released() ? voice->state().lift : 0.0f;
      s.lift.trigger_value = utils::maskLoad(s.lift.trigger_value, lift, mask);
      s.aftertouch.trigger_value = utils::maskLoad(s.aftertouch.trigger_value, voice->aftertouch(), mask);
      s.slide.trigger_value = utils::maskLoad(s.slide.trigger_value, voice->slide(), mask);

      poly_float active_value = voice->keyState() == Voice::kDead ? 0.0f : 1.0f;
      s.active_mask.trigger_value = utils::maskLoad(s.active_mask.trigger_value, active_value, mask);
      Voice::KeyState key = voice->keyState();
      poly_float held_value = key == Voice::kTriggering || key == Voice::kHeld || key == Voice::kSustained ? 1.0f : 0.0f;
      s.held.trigger_value = utils::maskLoad(s.held.trigger_value, held_value, mask);

      mono_float mod_wheel = mod_wheel_values_[channel];
      s.mod_wheel.trigger_value = utils::maskLoad(s.mod_wheel.trigger_value, mod_wheel, mask);
      s.expression.trigger_value = utils::maskLoad(s.expression.trigger_value, expression_values_[channel], mask);
      s.breath.trigger_value = utils::maskLoad(s.breath.trigger_value, breath_values_[channel], mask);
      mono_float pitch_wheel = zoned_pitch_wheel_values_[channel];
      s.pitch_wheel.trigger_value = utils::maskLoad(s.pitch_wheel.trigger_value, pitch_wheel, mask);
      s.pitch_wheel_percent.trigger_value =
          utils::maskLoad(s.pitch_wheel_percent.trigger_value, pitch_wheel * 0.5f + 0.5f, mask);
      mono_float local_pitch_bend = voice->state().local_pitch_bend * kLocalPitchBendRange;
      s.local_pitch_bend.trigger_value = utils::maskLoad(s.local_pitch_bend.trigger_value, local_pitch_bend, mask);
      s.random.trigger_value = utils::maskLoad(s.random.trigger_value, voice->state().random, mask);
    }
  }

  void VoiceAllocator::endPair(VoicePair* pair, poly_mask alive_mask) {
    for (Voice* voice : pair->voices) {
      bool released = voice->state().event == kVoiceOff || voice->state().event == kVoiceKill;
      bool alive = (voice->mask() & alive_mask).sum();
      if (released && !alive && active_voices_.contains(voice)) {
        active_voices_.remove(voice);
        free_voices_.push_back(voice);
        voice->markDead();
      }
    }
  }

  poly_mask VoiceAllocator::newestVoiceMask() const {
    if (active_voices_.size() == 0)
      return 0;
    return active_voices_.back()->mask();
  }

  bool VoiceAllocator::isNotePlaying(int note) const {
    for (Voice* voice : active_voices_) {
      if (voice->state().event != kVoiceKill && voice->state().midi_note == note)
        return true;
    }
    return false;
  }

  bool VoiceAllocator::isNotePlaying(int note, int channel) const {
    for (Voice* voice : active_voices_) {
      if (voice->state().event != kVoiceKill && voice->state().midi_note == note && voice->state().channel == channel)
        return true;
    }
    return false;
  }

  mono_float VoiceAllocator::lastActiveNote() const {
    if (active_voices_.size())
      return active_voices_.back()->state().tuned_note;
    return 0.0f;
  }

  void VoiceAllocator::setModWheel(mono_float value, int channel) {
    mod_wheel_values_[channel] = value;
  }

  void VoiceAllocator::setModWheelAllChannels(mono_float value) {
    for (mono_float& wheel : mod_wheel_values_)
      wheel = value;
  }

  void VoiceAllocator::setPitchWheel(mono_float value, int channel) {
    pitch_wheel_values_[channel] = value;
    for (Voice* voice : active_voices_) {
      if (voice->state().channel == channel && voice->held())
        voice->setLocalPitchBend(value);
    }
  }

  void VoiceAllocator::setZonedPitchWheel(mono_float value, int from_channel, int to_channel) {
    for (int i = from_channel; i <= to_channel; ++i)
      zoned_pitch_wheel_values_[i] = value;
  }

  void VoiceAllocator::sustainOn(int channel) {
    sustain_[channel] = true;
  }

  void VoiceAllocator::sustainOff(int sample, int channel) {
    sustain_[channel] = false;
    for (Voice* voice : active_voices_) {
      if (voice->sustained() && !voice->sostenuto() && voice->state().channel == channel)
        voice->deactivate(sample);
    }
  }

  void VoiceAllocator::sostenutoOn(int channel) {
    sostenuto_[channel] = true;
    for (Voice* voice : active_voices_) {
      if (voice->state().channel == channel)
        voice->setSostenuto(true);
    }
  }

  void VoiceAllocator::sostenutoOff(int sample, int channel) {
    sostenuto_[channel] = false;
    for (Voice* voice : active_voices_) {
      if (voice->state().channel == channel) {
        voice->setSostenuto(false);
        if (voice->sustained() && !sustain_[channel])
          voice->deactivate(sample);
      }
    }
  }

  void VoiceAllocator::sustainOnRange(int from_channel, int to_channel) {
    for (int i = from_channel; i <= to_channel; ++i)
      sustain_[i] = true;
  }

  void VoiceAllocator::sustainOffRange(int sample, int from_channel, int to_channel) {
    for (int i = from_channel; i <= to_channel; ++i)
      sustain_[i] = false;
    for (Voice* voice : active_voices_) {
      int channel = voice->state().channel;
      if (voice->sustained() && !voice->sostenuto() && channel >= from_channel && channel <= to_channel)
        voice->deactivate(sample);
    }
  }

  void VoiceAllocator::sostenutoOnRange(int from_channel, int to_channel) {
    for (int i = from_channel; i <= to_channel; ++i)
      sostenuto_[i] = true;
    for (Voice* voice : active_voices_) {
      int channel = voice->state().channel;
      if (channel >= from_channel && channel <= to_channel)
        voice->setSostenuto(true);
    }
  }

  void VoiceAllocator::sostenutoOffRange(int sample, int from_channel, int to_channel) {
    for (int i = from_channel; i <= to_channel; ++i)
      sostenuto_[i] = false;
    for (Voice* voice : active_voices_) {
      int channel = voice->state().channel;
      if (channel >= from_channel && channel <= to_channel) {
        voice->setSostenuto(false);
        if (voice->sustained() && !sustain_[channel])
          voice->deactivate(sample);
      }
    }
  }

  void VoiceAllocator::allSoundsOff() {
    pressed_notes_.clear();
    for (Voice* voice : active_voices_) {
      voice->kill(0);
      voice->markDead();
      free_voices_.push_back(voice);
    }
    active_voices_.clear();
  }

  void VoiceAllocator::allNotesOff(int sample) {
    pressed_notes_.clear();
    for (Voice* voice : active_voices_)
      voice->deactivate(sample);
  }

  void VoiceAllocator::allNotesOff(int sample, int channel) {
    pressed_notes_.clear();
    for (Voice* voice : active_voices_) {
      if (voice->state().channel == channel)
        voice->deactivate(sample);
    }
  }

  void VoiceAllocator::allNotesOffRange(int sample, int from_channel, int to_channel) {
    pressed_notes_.clear();
    for (Voice* voice : active_voices_) {
      int channel = voice->state().channel;
      if (channel >= from_channel && channel <= to_channel)
        voice->deactivate(sample);
    }
  }

  Voice* VoiceAllocator::grabVoice() {
    Voice* voice = nullptr;
    // With kKill a new note may take one voice beyond the polyphony; setPolyphony() (called
    // every block) then fast-releases the excess voice, as upstream did.
    int kill_limit = std::min(kMaxVoices, polyphony_ + 1);
    bool may_exceed = voice_override_ == kKill && !legato_ && active_voices_.size() < kill_limit;
    if (active_voices_.size() < polyphony_ || may_exceed) {
      voice = grabFreeParallelVoice();
      if (voice == nullptr)
        voice = grabFreeVoice();
    }
    if (voice == nullptr)
      voice = grabVoiceOfType(Voice::kReleased);
    if (voice == nullptr)
      voice = grabVoiceOfType(Voice::kSustained);
    if (voice == nullptr)
      voice = grabVoiceOfType(Voice::kHeld);
    if (voice == nullptr)
      voice = grabVoiceOfType(Voice::kTriggering);
    return voice;
  }

  Voice* VoiceAllocator::grabFreeVoice() {
    if (free_voices_.size() == 0)
      return nullptr;
    Voice* voice = free_voices_.front();
    free_voices_.pop_front();
    return voice;
  }

  Voice* VoiceAllocator::grabFreeParallelVoice() {
    for (auto& pair : all_pairs_) {
      Voice* dead_voice = nullptr;
      bool has_active_voice = false;
      for (Voice* voice : pair->voices) {
        if (voice->keyState() == Voice::kDead)
          dead_voice = voice;
        else
          has_active_voice = true;
      }
      if (has_active_voice && dead_voice && free_voices_.contains(dead_voice)) {
        free_voices_.remove(dead_voice);
        return dead_voice;
      }
    }
    return nullptr;
  }

  Voice* VoiceAllocator::grabVoiceOfType(Voice::KeyState key_state) {
    for (auto iter = active_voices_.begin(); iter != active_voices_.end(); ++iter) {
      Voice* voice = *iter;
      if (voice->keyState() == key_state) {
        active_voices_.erase(iter);
        return voice;
      }
    }
    return nullptr;
  }

  Voice* VoiceAllocator::getVoiceToKill(int max_voices) {
    int excess_voices = active_voices_.size() - max_voices;
    Voice* released = nullptr;
    Voice* sustained = nullptr;
    Voice* held = nullptr;
    for (Voice* voice : active_voices_) {
      if (voice->state().event == kVoiceKill)
        excess_voices--;
      else if (released == nullptr && voice->keyState() == Voice::kReleased)
        released = voice;
      else if (sustained == nullptr && voice->keyState() == Voice::kSustained)
        sustained = voice;
      else if (held == nullptr)
        held = voice;
    }
    if (excess_voices <= 0)
      return nullptr;
    if (released)
      return released;
    if (sustained)
      return sustained;
    return held;
  }

  int VoiceAllocator::grabNextUnplayedPressedNote() {
    auto iter = pressed_notes_.begin();
    if (voice_priority_ == kNewest) {
      iter = pressed_notes_.end();
      while (iter != pressed_notes_.begin()) {
        --iter;
        if (!isNotePlaying(getNote(*iter), getChannel(*iter)))
          break;
      }
    }
    else {
      for (; iter != pressed_notes_.end(); ++iter) {
        if (!isNotePlaying(getNote(*iter), getChannel(*iter)))
          break;
      }
    }

    int old_note_value = *iter;
    if (voice_priority_ == kRoundRobin) {
      pressed_notes_.erase(iter);
      pressed_notes_.push_back(old_note_value);
    }
    return old_note_value;
  }

  void VoiceAllocator::sortVoicePriority() {
    switch (voice_priority_) {
      case kHighest:
        active_voices_.sort<voiceCompareLowestFirst>();
        pressed_notes_.sort<pressedCompareHighestFirst>();
        break;
      case kLowest:
        active_voices_.sort<voiceCompareHighestFirst>();
        pressed_notes_.sort<pressedCompareLowestFirst>();
        break;
      case kOldest: active_voices_.sort<voiceCompareNewestFirst>(); break;
      default: break;
    }
  }

  void VoiceAllocator::noteOn(int note, mono_float velocity, int sample, int channel) {
    Voice* voice = grabVoice();
    if (voice == nullptr)
      return;

    const TuningTable* tuning = tuning_.load(std::memory_order_acquire);
    mono_float tuned_note = tuning ? tuning->convertMidiNote(note) : note;
    poly_float last_note = tuned_note;
    if (last_played_note_[0] >= 0.0f)
      last_note = last_played_note_;
    last_played_note_ = tuned_note;

    int note_value = combineNoteChannel(note, channel);
    pressed_notes_.remove(note_value);
    pressed_notes_.push_back(note_value);
    total_notes_++;

    voice->activate(note, tuned_note, velocity, last_note, pressed_notes_.size(), total_notes_, sample, channel,
                    nextRandom());
    voice->setLocalPitchBend(pitch_wheel_values_[channel]);
    voice->setAftertouch(pressure_values_[channel]);
    voice->setSlide(slide_values_[channel]);
    active_voices_.push_back(voice);
    sortVoicePriority();
  }

  void VoiceAllocator::noteOff(int note, mono_float lift, int sample, int channel) {
    pressed_notes_.removeAll(combineNoteChannel(note, channel));
    for (Voice* voice : active_voices_) {
      if (voice->state().midi_note != note || voice->state().channel != channel)
        continue;

      if (sustain_[channel]) {
        voice->sustain();
        voice->setLiftVelocity(lift);
      }
      else if (polyphony_ <= pressed_notes_.size() && voice->state().event != kVoiceKill) {
        Voice* new_voice = voice;
        if (voice_override_ == kKill) {
          voice->kill();
          new_voice = grabVoice();
        }
        else
          active_voices_.remove(voice);

        if (voice_priority_ == kNewest)
          active_voices_.push_front(new_voice);
        else
          active_voices_.push_back(new_voice);

        int old_note_value = grabNextUnplayedPressedNote();
        int old_note = getNote(old_note_value);
        int old_channel = getChannel(old_note_value);
        const TuningTable* tuning = tuning_.load(std::memory_order_acquire);
        mono_float tuned_note = tuning ? tuning->convertMidiNote(old_note) : old_note;
        total_notes_++;
        new_voice->activate(old_note, tuned_note, voice->state().velocity, last_played_note_, pressed_notes_.size() + 1,
                            total_notes_, sample, old_channel, nextRandom());
        new_voice->setLocalPitchBend(pitch_wheel_values_[old_channel]);
        new_voice->setAftertouch(pressure_values_[old_channel]);
        new_voice->setSlide(slide_values_[old_channel]);
      }
      else {
        voice->deactivate(sample);
        voice->setLiftVelocity(lift);
      }
    }
    sortVoicePriority();
  }

  void VoiceAllocator::setAftertouch(int note, mono_float aftertouch, int sample, int channel) {
    for (Voice* voice : active_voices_) {
      if (voice->state().midi_note == note && voice->state().channel == channel)
        voice->setAftertouch(aftertouch, sample);
    }
  }

  void VoiceAllocator::setChannelAftertouch(int channel, mono_float aftertouch, int sample) {
    pressure_values_[channel] = aftertouch;
    for (Voice* voice : active_voices_) {
      if (voice->state().channel == channel && voice->held())
        voice->setAftertouch(aftertouch, sample);
    }
  }

  void VoiceAllocator::setChannelRangeAftertouch(int from_channel, int to_channel, mono_float aftertouch, int sample) {
    for (Voice* voice : active_voices_) {
      int channel = voice->state().channel;
      if (channel >= from_channel && channel <= to_channel)
        voice->setAftertouch(aftertouch, sample);
    }
  }

  void VoiceAllocator::setChannelSlide(int channel, mono_float slide, int sample) {
    slide_values_[channel] = slide;
    for (Voice* voice : active_voices_) {
      if (voice->state().channel == channel && voice->held())
        voice->setSlide(slide, sample);
    }
  }

  void VoiceAllocator::setChannelRangeSlide(int from_channel, int to_channel, mono_float slide, int sample) {
    for (Voice* voice : active_voices_) {
      int channel = voice->state().channel;
      if (channel >= from_channel && channel <= to_channel)
        voice->setSlide(slide, sample);
    }
  }
} // namespace modulith::graph
