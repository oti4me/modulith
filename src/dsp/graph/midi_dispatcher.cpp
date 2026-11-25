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

#include "midi_dispatcher.h"

namespace modulith::graph {
  namespace {
    constexpr int kControlBits = 7;
    constexpr mono_float kControlMax = (1 << kControlBits) - 1.0f;
    constexpr mono_float kHighResolutionMax = (1 << (2 * kControlBits)) - 1.0f;
    constexpr int kLastMember = kNumMidiChannels - 1;

    enum : uint8_t {
      kNoteOff = 0x80,
      kNoteOn = 0x90,
      kPolyPressure = 0xa0,
      kController = 0xb0,
      kChannelPressure = 0xd0,
      kPitchWheel = 0xe0,
    };

    enum : uint8_t {
      kModWheel = 0x01,
      kBreath = 0x02,
      kExpression = 0x0b,
      kSustainPedal = 0x40,
      kSostenutoPedal = 0x42,
      kSlide = 0x4a,
      kLsbPressure = 0x66,
      kLsbSlide = 0x6a,
      kAllSoundsOff = 0x78,
      kAllControllersOff = 0x79,
      kAllNotesOff = 0x7b,
    };
  } // namespace

  mono_float MidiDispatcher::highResolution(int msb, int lsb) const {
    if (lsb < 0)
      return msb / kControlMax;
    return ((msb << kControlBits) + lsb) / kHighResolutionMax;
  }

  void MidiDispatcher::process(const uint8_t* data, int size, int sample) MODULITH_NONBLOCKING {
    if (size < 1)
      return;
    uint8_t type = data[0] & 0xf0;
    int channel = data[0] & 0x0f;
    int first = size > 1 ? data[1] : 0;
    int second = size > 2 ? data[2] : 0;

    switch (type) {
      case kNoteOn:
        if (second)
          voices_.noteOn(first, second / kControlMax, sample, channel);
        else
          voices_.noteOff(first, 0.0f, sample, channel);
        return;
      case kNoteOff: voices_.noteOff(first, second / kControlMax, sample, channel); return;
      case kPolyPressure: voices_.setAftertouch(first, second / kControlMax, sample, channel); return;
      case kChannelPressure: {
        msb_pressure_[channel] = first;
        mono_float value = highResolution(msb_pressure_[channel], lsb_pressure_[channel]);
        if (isMaster(channel))
          voices_.setChannelRangeAftertouch(1, kLastMember, value, 0);
        else
          voices_.setChannelAftertouch(channel, value, sample);
        return;
      }
      case kPitchWheel: {
        mono_float value = 2.0f * (((second << kControlBits) | first) / kHighResolutionMax) - 1.0f;
        if (isMaster(channel)) {
          voices_.setZonedPitchWheel(value, 0, kLastMember);
          pitch_wheel_ = value;
        }
        else if (mpeEnabled())
          voices_.setPitchWheel(value, channel);
        else {
          voices_.setZonedPitchWheel(value, channel, channel);
          pitch_wheel_ = value;
        }
        return;
      }
      case kController: {
        switch (first) {
          case kModWheel:
            mod_wheel_ = second / kControlMax;
            if (isMaster(channel)) {
              for (int c = 0; c <= kLastMember; ++c)
                voices_.setModWheel(mod_wheel_, c);
            }
            else if (mpeEnabled())
              voices_.setModWheel(mod_wheel_, channel);
            else
              voices_.setModWheelAllChannels(mod_wheel_);
            return;
          case kBreath:
          case kExpression: {
            // Per channel under MPE (a member's own breath or expression); else every channel.
            mono_float value = second / kControlMax;
            auto set = [&](int c) {
              if (first == kBreath)
                voices_.setBreath(value, c);
              else
                voices_.setExpression(value, c);
            };
            if (isMaster(channel))
              for (int c = 0; c <= kLastMember; ++c)
                set(c);
            else if (mpeEnabled())
              set(channel);
            else
              for (int c = 0; c < kNumMidiChannels; ++c)
                set(c);
            return;
          }
          case kSlide:
          case kLsbSlide: {
            if (first == kSlide)
              msb_slide_[channel] = second;
            else
              lsb_slide_[channel] = second;
            mono_float value = highResolution(msb_slide_[channel], lsb_slide_[channel]);
            if (isMaster(channel))
              voices_.setChannelRangeSlide(1, kLastMember, value, 0);
            else
              voices_.setChannelSlide(channel, value, sample);
            return;
          }
          case kLsbPressure: {
            lsb_pressure_[channel] = second;
            mono_float value = highResolution(msb_pressure_[channel], lsb_pressure_[channel]);
            if (isMaster(channel))
              voices_.setChannelRangeAftertouch(1, kLastMember, value, 0);
            else
              voices_.setChannelAftertouch(channel, value, sample);
            return;
          }
          case kSustainPedal: {
            bool on = second >= 64;
            if (isMaster(channel)) {
              if (on)
                voices_.sustainOnRange(0, kLastMember);
              else
                voices_.sustainOffRange(sample, 0, kLastMember);
            }
            else if (on)
              voices_.sustainOn(channel);
            else
              voices_.sustainOff(sample, channel);
            return;
          }
          case kSostenutoPedal: {
            bool on = second >= 64;
            if (isMaster(channel)) {
              if (on)
                voices_.sostenutoOnRange(0, kLastMember);
              else
                voices_.sostenutoOffRange(sample, 0, kLastMember);
            }
            else if (on)
              voices_.sostenutoOn(channel);
            else
              voices_.sostenutoOff(sample, channel);
            return;
          }
          case kAllNotesOff:
          case kAllControllersOff:
            if (isMaster(channel))
              voices_.allNotesOffRange(sample, 0, kLastMember);
            else
              voices_.allNotesOff(sample, channel);
            return;
          case kAllSoundsOff: voices_.allSoundsOff(); return;
          default: return;
        }
      }
      default: return;
    }
  }
} // namespace modulith::graph
