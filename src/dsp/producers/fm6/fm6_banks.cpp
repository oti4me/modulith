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

// Every voice here was written for Modulith from how the instruments work (which partials,
// how they move), in the six-operator format: none is taken from a factory set or a library.
//
// Reading a voice: V(name, phrase, algorithm 1-32, feedback 0-7, operators 1 to 6, ...).
// An operator is op(output level 0-99, frequency ratio, envelope); fixed() is in hertz. The
// envelopes: env(rates R1-R4, levels L1-L4) or the shapes below. Then .d(detune -7..7),
// .v(velocity sensitivity 0-7), .k(rate scaling 0-7), .a(amp mod sensitivity 0-3) and
// .top(depth, curve) (quieter up the keyboard from the break point, C3).

#include "fm6_banks.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace modulith::fm6 {
  namespace {
    struct Env {
        int r[4];
        int l[4];
    };
    constexpr Env env(int r1, int r2, int r3, int r4, int l1, int l2, int l3, int l4) {
      return { { r1, r2, r3, r4 }, { l1, l2, l3, l4 } };
    }
    // On at once, held at full, let go at `release`.
    constexpr Env gate(int release = 80) { return env(99, 99, 99, release, 99, 99, 99, 0); }
    // Struck: falls to `middle` at `decay`, then on to silence (at `tail`, else `decay`).
    constexpr Env pluck(int decay, int release, int middle = 0, int tail = -1) {
      return env(99, decay, tail < 0 ? decay : tail, release, 99, middle, 0, 0);
    }
    // Up at `attack`, down to `sustain` at `decay`, held there.
    constexpr Env held(int attack, int decay, int sustain, int release) {
      return env(attack, decay, 99, release, 99, sustain, sustain, 0);
    }
    // A slow swell to a sustain just under full (strings, pads, winds).
    constexpr Env swell(int attack, int release, int sustain = 92) {
      return env(attack, 40, 99, release, 99, sustain, sustain, 0);
    }
    constexpr Env kSilent = env(99, 99, 99, 99, 0, 0, 0, 0);

    struct OpDef {
        Env e = kSilent;
        int out = 0;
        double ratio = 1.0;
        double hertz = 0.0; // fixed frequency when above 0
        int detune = 7, velocity = 0, rate_scaling = 2, amp_mod = 0;
        int break_point = 39, right_depth = 0, right_curve = 0;

        OpDef d(int offset) const {
          OpDef c = *this;
          c.detune = std::clamp(7 + offset, 0, 14);
          return c;
        }
        OpDef v(int sensitivity) const {
          OpDef c = *this;
          c.velocity = sensitivity;
          return c;
        }
        OpDef k(int scaling) const {
          OpDef c = *this;
          c.rate_scaling = scaling;
          return c;
        }
        OpDef a(int sensitivity) const {
          OpDef c = *this;
          c.amp_mod = sensitivity;
          return c;
        }
        OpDef top(int depth, int curve = 1) const {
          OpDef c = *this;
          c.right_depth = depth;
          c.right_curve = curve;
          return c;
        }
    };
    OpDef op(int out, double ratio, Env e) {
      OpDef o;
      o.out = out;
      o.ratio = ratio;
      o.e = e;
      return o;
    }
    OpDef fixed(int out, double hertz, Env e) {
      OpDef o = op(out, 1.0, e);
      o.hertz = hertz;
      return o;
    }
    const OpDef kOff = OpDef();

    struct Lfo {
        int speed = 35, delay = 0, pitch = 0, amp = 0, wave = 4, sensitivity = 3;
    };
    // Vibrato that comes in after `delay`.
    Lfo vibrato(int delay, int depth, int speed = 35) { return { speed, delay, depth, 0, 4, 3 }; }
    // Tremolo (on the operators given .a()).
    Lfo tremolo(int depth, int speed = 40) { return { speed, 0, 0, depth, 4, 3 }; }

    struct Pitch {
        int r[4] = { 99, 99, 99, 99 };
        int l[4] = { 50, 50, 50, 50 };
    };
    // The note starts `from` (50 is in tune) and gets there at `rate`.
    Pitch from(int start, int rate) {
      Pitch p;
      p.r[0] = rate;
      p.l[3] = start;
      return p;
    }

    struct VoiceDef {
        const char* name;
        const char* phrase;
        int algorithm, feedback;
        std::array<OpDef, 6> ops; // operator 1 first
        Lfo lfo;
        Pitch pitch;
        int transpose = 0; // semitones
    };
    VoiceDef V(const char* name, const char* phrase, int algorithm, int feedback, std::array<OpDef, 6> ops,
               Lfo lfo = Lfo(), Pitch pitch = Pitch(), int transpose = 0) {
      return { name, phrase, algorithm, feedback, ops, lfo, pitch, transpose };
    }

    std::array<uint8_t, kPatchSize> unpacked(const VoiceDef& def) {
      std::array<uint8_t, kPatchSize> voice = initVoice();
      for (int n = 1; n <= 6; ++n) {
        const OpDef& o = def.ops[static_cast<size_t>(n - 1)];
        uint8_t* p = voice.data() + (6 - n) * 21;
        for (int i = 0; i < 4; ++i) {
          p[i] = static_cast<uint8_t>(o.e.r[i]);
          p[4 + i] = static_cast<uint8_t>(o.e.l[i]);
        }
        p[8] = static_cast<uint8_t>(o.break_point);
        p[9] = 0;
        p[10] = static_cast<uint8_t>(o.right_depth);
        p[11] = 0;
        p[12] = static_cast<uint8_t>(o.right_curve);
        p[13] = static_cast<uint8_t>(o.rate_scaling);
        p[14] = static_cast<uint8_t>(o.amp_mod);
        p[15] = static_cast<uint8_t>(o.velocity);
        p[16] = static_cast<uint8_t>(o.out);
        int coarse = 1, fine = 0;
        if (o.hertz > 0.0) {
          // Fixed: 10 ^ (coarse & 3) hertz, times 10 ^ (fine / 100).
          double decades = std::log10(std::max(1.0, o.hertz));
          coarse = std::clamp(static_cast<int>(std::floor(decades)), 0, 3);
          fine = std::clamp(static_cast<int>(std::lround((decades - coarse) * 100.0)), 0, 99);
        }
        else if (o.ratio < 1.0) {
          coarse = 0; // a half, times 1 + fine / 100
          fine = std::clamp(static_cast<int>(std::lround((o.ratio / 0.5 - 1.0) * 100.0)), 0, 99);
        }
        else {
          coarse = std::clamp(static_cast<int>(std::floor(o.ratio)), 1, 31);
          fine = std::clamp(static_cast<int>(std::lround((o.ratio / coarse - 1.0) * 100.0)), 0, 99);
        }
        p[17] = o.hertz > 0.0 ? 1 : 0;
        p[18] = static_cast<uint8_t>(coarse);
        p[19] = static_cast<uint8_t>(fine);
        p[20] = static_cast<uint8_t>(o.detune);
      }
      for (int i = 0; i < 4; ++i) {
        voice[static_cast<size_t>(126 + i)] = static_cast<uint8_t>(def.pitch.r[i]);
        voice[static_cast<size_t>(130 + i)] = static_cast<uint8_t>(def.pitch.l[i]);
      }
      voice[134] = static_cast<uint8_t>(def.algorithm - 1);
      voice[135] = static_cast<uint8_t>(def.feedback);
      voice[136] = 1;
      voice[137] = static_cast<uint8_t>(def.lfo.speed);
      voice[138] = static_cast<uint8_t>(def.lfo.delay);
      voice[139] = static_cast<uint8_t>(def.lfo.pitch);
      voice[140] = static_cast<uint8_t>(def.lfo.amp);
      voice[141] = 0;
      voice[142] = static_cast<uint8_t>(def.lfo.wave);
      voice[143] = static_cast<uint8_t>(def.lfo.sensitivity);
      voice[144] = static_cast<uint8_t>(24 + def.transpose);
      size_t length = std::min<size_t>(10, std::strlen(def.name));
      for (size_t i = 0; i < 10; ++i)
        voice[145 + i] = static_cast<uint8_t>(i < length ? def.name[i] : ' ');
      voice[155] = 0x3f;
      sanitise(voice.data());
      return voice;
    }

    // ---------------------------------------------------------------- bank 1: basses and synths
    std::vector<VoiceDef> basses() {
      return {
        // Basses: algorithm 16's single carrier at half the note, its modulators the tone.
        V("ROUND BASS", "bass", 16, 0,
          { op(99, 0.5, held(99, 35, 70, 72)), op(72, 0.5, pluck(60, 72, 40)).v(4), op(55, 1, pluck(70, 72)).v(3), kOff,
            kOff, kOff }),
        V("PLUCK BASS", "bass", 16, 0,
          { op(99, 0.5, pluck(40, 70, 80)), op(82, 0.5, pluck(65, 70)).v(5), op(60, 1, pluck(80, 70)).v(5), kOff, kOff,
            kOff }),
        V("SLAP BASS", "bass", 16, 2,
          { op(99, 0.5, pluck(38, 72, 85)), op(80, 0.5, pluck(60, 72, 30)).v(6), op(62, 4, pluck(90, 75)).v(7), kOff,
            op(58, 1, pluck(50, 72, 20)), op(40, 1, pluck(70, 72)) }),
        V("FRETLESS", "bass", 16, 0,
          { op(99, 0.5, held(80, 30, 80, 65)), op(70, 0.5, env(70, 40, 30, 65, 99, 70, 55, 0)).v(3),
            op(50, 1, env(60, 40, 30, 60, 90, 60, 40, 0)), kOff, kOff, kOff },
          vibrato(60, 4)),
        V("UPRIGHT", "bass", 16, 0,
          { op(99, 0.5, pluck(42, 72, 75)), op(68, 0.5, pluck(75, 72, 20)).v(4), op(55, 3, pluck(95, 80)).v(5), kOff,
            kOff, kOff }),
        V("SUB BASS", "bass", 16, 0,
          { op(99, 0.5, gate(75)), op(50, 0.5, held(99, 60, 30, 70)).v(3), kOff, kOff, kOff, kOff }),
        V("SYNTH BASS", "bass", 16, 6,
          { op(99, 0.5, held(99, 40, 75, 75)), op(86, 0.5, env(99, 55, 35, 70, 99, 55, 35, 0)).v(5), kOff, kOff,
            op(70, 1, held(99, 50, 40, 70)), op(62, 0.5, gate(70)) }),
        V("ACID BASS", "bass", 16, 4,
          { op(99, 0.5, held(99, 50, 70, 80)), op(84, 1.5, env(99, 60, 40, 80, 99, 60, 30, 0)).v(6),
            op(66, 1, pluck(75, 80)).v(6), kOff, kOff, kOff }),
        V("DIRTY BASS", "bass", 1, 7,
          { op(95, 0.5, held(99, 30, 80, 72)), op(70, 0.5, held(99, 45, 50, 72)).v(3), op(85, 0.5, held(99, 30, 75, 72)),
            op(72, 0.5, held(99, 50, 45, 72)), op(55, 1, held(99, 60, 30, 72)), op(50, 1, gate(72)) }),
        V("PICK BASS", "bass", 16, 0,
          { op(99, 0.5, pluck(35, 72, 85)), op(76, 0.5, pluck(55, 72, 35)).v(4), op(58, 2, pluck(85, 75)).v(6), kOff,
            op(45, 1, pluck(45, 72)), kOff }),
        V("OCT BASS", "bass", 5, 0,
          { op(95, 0.5, held(99, 35, 70, 72)), op(70, 0.5, pluck(55, 72, 30)).v(4), op(80, 1, held(99, 40, 60, 72)),
            op(62, 1, pluck(60, 72, 25)).v(4), kOff, kOff }),
        V("DEEP BASS", "bass", 16, 0,
          { op(99, 0.5, held(90, 40, 80, 68)), op(60, 0.5, held(85, 50, 45, 68)).v(2), kOff, kOff, kOff, kOff }),
        V("MUTED BASS", "bass", 16, 0,
          { op(99, 0.5, pluck(42, 80, 72)), op(72, 0.5, pluck(70, 80)).v(5), op(50, 1, pluck(95, 85)).v(5), kOff, kOff,
            kOff }),
        V("DROP BASS", "bass", 16, 0,
          { op(99, 0.5, held(99, 45, 65, 72)), op(78, 0.5, pluck(60, 72, 40)).v(4), kOff, kOff, kOff, kOff }, Lfo(),
          from(56, 75)),
        V("REEDY BASS", "bass", 16, 0,
          { op(99, 0.5, held(99, 40, 70, 72)), op(76, 1, held(99, 55, 45, 72)).v(4), kOff, kOff, kOff, kOff }),
        // Leads.
        V("SAW LEAD", "lead", 5, 6,
          { op(90, 1, gate(70)), op(84, 1, gate(70)).v(2), op(88, 1, gate(70)).d(2), op(84, 1, gate(70)).d(2).v(2),
            op(85, 1, gate(70)).d(-2), op(78, 1, gate(70)).d(-2) },
          vibrato(50, 5)),
        V("SQR LEAD", "lead", 5, 0,
          { op(90, 1, gate(70)), op(76, 2, gate(70)), op(85, 1, gate(70)).d(2), op(76, 2, gate(70)).d(2), kOff, kOff },
          vibrato(50, 5)),
        V("SOFT LEAD", "lead", 5, 0,
          { op(95, 1, env(80, 60, 99, 65, 99, 92, 92, 0)), op(58, 1, env(75, 50, 99, 65, 99, 80, 80, 0)).v(2),
            op(60, 2, env(80, 60, 99, 65, 99, 92, 92, 0)), kOff, kOff, kOff },
          vibrato(55, 6)),
        V("SYNC LEAD", "lead", 5, 0,
          { op(92, 1, gate(65)), op(82, 3, held(99, 40, 55, 65)).v(3), op(80, 1, gate(65)).d(1),
            op(75, 2, held(99, 50, 60, 65)), kOff, kOff },
          vibrato(50, 5)),
        V("CHIRP LEAD", "lead", 5, 3,
          { op(92, 1, gate(65)), op(80, 1, held(99, 55, 70, 65)), op(70, 2, gate(65)), op(60, 4, pluck(80, 65)), kOff,
            kOff },
          vibrato(50, 5), from(44, 85)),
        V("HOT LEAD", "lead", 22, 5,
          { op(88, 1, gate(70)), op(82, 1, gate(70)), op(80, 1, gate(70)).d(2), op(76, 2, gate(70)),
            op(70, 3, gate(70)), op(72, 1, gate(70)) },
          vibrato(45, 5)),
        V("WHISTLE", "lead", 5, 0,
          { op(95, 2, env(70, 99, 99, 60, 99, 99, 99, 0)), op(30, 1, held(70, 60, 70, 60)), kOff, kOff, kOff, kOff },
          vibrato(40, 8, 36)),
        // Polyphonic synths and pads.
        V("POLY SYNTH", "keys", 5, 0,
          { op(92, 1, held(99, 45, 80, 58)), op(75, 1, held(99, 50, 55, 58)).v(3), op(88, 1, held(99, 45, 80, 58)).d(2),
            op(72, 1, held(99, 50, 55, 58)).d(2).v(3), op(85, 1, held(99, 45, 80, 58)).d(-2),
            op(70, 1, held(99, 50, 55, 58)).d(-2) }),
        V("SWEEP PAD", "pad", 5, 0,
          { op(88, 1, swell(55, 45, 90)), op(80, 1, env(25, 20, 99, 40, 85, 99, 99, 0)), op(88, 1, swell(55, 45, 90)).d(2),
            op(78, 1, env(25, 20, 99, 40, 85, 99, 99, 0)).d(2), op(84, 0.5, swell(55, 45, 90)),
            op(70, 1, env(28, 20, 99, 40, 85, 99, 99, 0)) },
          vibrato(70, 3)),
        V("WIDE PAD", "pad", 5, 0,
          { op(85, 1, swell(60, 45)).d(-3), op(62, 2, swell(60, 45, 85)).a(2), op(85, 1, swell(60, 45)),
            op(62, 2, swell(60, 45, 85)).a(2), op(85, 1, swell(60, 45)).d(3), op(62, 2, swell(60, 45, 85)).a(2) },
          { 30, 0, 0, 25, 0, 3 }),
        V("DIGI STAB", "pluck", 5, 4,
          { op(95, 1, pluck(50, 60, 40)), op(80, 3, pluck(60, 60, 20)).v(5), op(90, 1, pluck(50, 60, 40)).d(1),
            op(78, 3, pluck(60, 60, 20)).v(5), op(85, 1, pluck(50, 60, 40)).d(-1), op(60, 5, pluck(70, 60)) }),
        V("RESO SWEEP", "lead", 1, 4,
          { op(70, 1, gate(60)), op(65, 2, env(50, 40, 99, 50, 70, 95, 75, 0)), op(92, 1, gate(60)),
            op(80, 1, env(40, 30, 99, 50, 60, 99, 70, 0)), op(60, 2, env(40, 30, 99, 50, 60, 90, 60, 0)),
            op(55, 1, gate(60)) }),
        V("METAL LEAD", "lead", 5, 0,
          { op(90, 1, gate(65)), op(80, 1.41, gate(65)).v(3), op(80, 1, gate(65)).d(1), op(65, 3.5, pluck(70, 60, 40)),
            kOff, kOff }),
        V("FM GROWL", "lead", 16, 5,
          { op(95, 0.5, gate(70)), op(80, 0.5, gate(70)).a(3), op(70, 1, gate(70)).a(3), kOff, op(60, 1, gate(70)),
            op(55, 1, gate(70)) },
          { 50, 0, 0, 60, 0, 3 }),
        V("SCI-FI", "pad", 5, 0,
          { op(90, 1, env(60, 99, 99, 40, 99, 99, 99, 0)), op(75, 2.5, env(50, 99, 99, 40, 99, 99, 99, 0)),
            op(70, 0.5, env(60, 99, 99, 40, 99, 99, 99, 0)), op(60, 7, env(50, 99, 99, 40, 99, 99, 99, 0)), kOff, kOff },
          { 70, 0, 30, 0, 5, 4 }),
        V("NOISE RISE", "pad", 1, 7,
          { kOff, kOff, op(85, 1, held(40, 30, 70, 40)), op(85, 5, held(40, 30, 80, 40)),
            op(80, 7, held(40, 30, 80, 40)), op(80, 9, gate(40)) }),
        V("BLIP", "pluck", 5, 0,
          { op(95, 2, env(99, 62, 50, 80, 99, 35, 0, 0)), op(70, 3, pluck(90, 85)).v(4), op(80, 4, env(99, 66, 52, 80, 99, 25, 0, 0)), op(55, 7, pluck(95, 85)),
            kOff, kOff }),
      };
    }

    // ---------------------------------------------------------------- bank 2: keys, plucks, mallets
    std::vector<VoiceDef> keys() {
      return {
        // Electric pianos: algorithm 5's three stacks (body, tine, a second body for width).
        V("TINE PIANO", "keys", 5, 0,
          { op(99, 1, env(96, 25, 25, 67, 99, 75, 0, 0)).v(2).k(3).top(10, 1),
            op(74, 1, env(95, 50, 35, 78, 99, 50, 0, 0)).v(6).k(3),
            op(84, 1, env(98, 40, 30, 70, 99, 60, 0, 0)).v(3).k(3).top(15, 1),
            op(60, 14, env(99, 80, 45, 80, 99, 0, 0, 0)).v(7).k(4),
            op(76, 1, env(94, 30, 25, 65, 99, 70, 0, 0)).d(3).v(1).k(3),
            op(55, 1, env(90, 40, 30, 70, 99, 40, 0, 0)).d(-3).v(4).k(3) }),
        V("SOFT EP", "keys", 5, 0,
          { op(99, 1, env(96, 28, 25, 65, 99, 72, 0, 0)).v(2).k(3), op(62, 1, env(95, 50, 35, 75, 99, 45, 0, 0)).v(4).k(3),
            op(85, 1, env(96, 30, 25, 65, 99, 70, 0, 0)).d(2).v(2).k(3), op(50, 1, pluck(60, 75)).v(4), kOff, kOff }),
        V("BARK EP", "keys", 5, 0,
          { op(99, 1, env(96, 25, 25, 67, 99, 75, 0, 0)).v(2).k(3), op(80, 1, env(95, 50, 35, 78, 99, 50, 0, 0)).v(7).k(3),
            op(84, 1, env(98, 40, 30, 70, 99, 60, 0, 0)).v(3).k(3), op(66, 14, env(99, 80, 45, 80, 99, 0, 0, 0)).v(7).k(4),
            op(76, 1, env(94, 30, 25, 65, 99, 70, 0, 0)).d(3).k(3), op(60, 1, env(90, 40, 30, 70, 99, 40, 0, 0)).d(-3).v(6) }),
        V("REED EP", "keys", 5, 0,
          { op(99, 1, env(98, 35, 28, 70, 99, 70, 0, 0)).v(2).k(3), op(70, 1, env(99, 60, 40, 75, 99, 40, 0, 0)).v(6).k(3),
            op(80, 1, env(98, 40, 30, 70, 99, 60, 0, 0)).k(3), op(64, 2, pluck(65, 75, 30)).v(6).k(3), kOff, kOff }),
        V("GLASS EP", "keys", 5, 0,
          { op(99, 1, env(96, 30, 25, 62, 99, 72, 0, 0)).k(3), op(70, 1, pluck(50, 70, 40)).v(5).k(3),
            op(72, 3, env(99, 45, 30, 62, 99, 50, 0, 0)).k(3), op(60, 3.5, pluck(55, 65, 30)).v(4), kOff, kOff }),
        // Pianos: three detuned bodies and a short hammer (a high ratio, gone at once).
        V("FM PIANO", "keys", 5, 0,
          { op(94, 1, env(99, 30, 26, 68, 99, 78, 0, 0)).v(3).k(4).top(25), op(72, 1, pluck(48, 70, 45)).v(5).k(4),
            op(85, 1, env(99, 34, 28, 68, 99, 72, 0, 0)).d(3).v(3).k(4), op(58, 3, pluck(60, 72, 30)).v(5).k(4),
            op(81, 1, env(99, 32, 26, 68, 99, 70, 0, 0)).d(-3).v(3).k(4), op(50, 7, pluck(85, 80)).v(6) }),
        V("BRIGHT PNO", "keys", 5, 0,
          { op(94, 1, env(99, 30, 26, 68, 99, 78, 0, 0)).v(3).k(4).top(25), op(80, 1, pluck(48, 70, 45)).v(5).k(4),
            op(85, 1, env(99, 34, 28, 68, 99, 72, 0, 0)).d(3).v(3).k(4), op(66, 3, pluck(60, 72, 30)).v(5).k(4),
            op(81, 1, env(99, 32, 26, 68, 99, 70, 0, 0)).d(-3).v(3).k(4), op(58, 7, pluck(85, 80)).v(6) }),
        V("HONKY PNO", "keys", 5, 0,
          { op(94, 1, env(99, 30, 26, 68, 99, 78, 0, 0)).v(3).k(4).top(25), op(74, 1, pluck(48, 70, 45)).v(5).k(4),
            op(85, 1, env(99, 34, 28, 68, 99, 72, 0, 0)).d(6).v(3).k(4), op(60, 3, pluck(60, 72, 30)).v(5).k(4),
            op(81, 1, env(99, 32, 26, 68, 99, 70, 0, 0)).d(-6).v(3).k(4), op(52, 7, pluck(85, 80)).v(6) }),
        // Harpsichord and funky keys: bright, quick to go when the key comes up.
        V("HARPSI", "keys", 5, 0,
          { op(95, 1, env(99, 45, 35, 80, 99, 60, 0, 0)).k(3), op(82, 3, pluck(55, 80, 40)).v(2),
            op(85, 2, env(99, 48, 38, 80, 99, 55, 0, 0)).k(3), op(78, 5, pluck(60, 80, 30)).v(2),
            op(70, 4, env(99, 55, 40, 80, 99, 40, 0, 0)).k(3), op(66, 7, pluck(70, 80)) }),
        V("FUNK KEYS", "pluck", 5, 3,
          { op(95, 1, env(99, 55, 40, 85, 99, 55, 0, 0)).v(3), op(86, 1, pluck(60, 85, 40)).v(6),
            op(72, 3, env(99, 60, 45, 85, 99, 45, 0, 0)).v(3), op(70, 1, pluck(70, 85)).v(6),
            op(60, 2, env(99, 60, 45, 85, 99, 40, 0, 0)), op(66, 1, pluck(65, 85, 20)) }),
        V("CELESTA", "keys", 5, 0,
          { op(99, 1, env(99, 40, 30, 55, 99, 60, 0, 0)).v(2), op(58, 4, pluck(55, 60, 20)).v(3),
            op(72, 2, env(99, 45, 30, 55, 99, 50, 0, 0)), op(48, 7, pluck(65, 60)), kOff, kOff },
          Lfo(), Pitch(), 12),
        V("MUSIC BOX", "keys", 5, 0,
          { op(99, 1, env(99, 38, 30, 45, 99, 70, 0, 0)), op(55, 3.5, pluck(60, 50, 20)).v(2),
            op(70, 4, env(99, 55, 35, 50, 99, 40, 0, 0)), kOff, kOff, kOff },
          Lfo(), Pitch(), 12),
        // Mallets: tuned bars (1:4 for marimba and vibraphone, 1:3 for xylophone) and a click.
        V("MARIMBA", "pluck", 5, 0,
          { op(99, 1, env(99, 55, 45, 70, 99, 30, 0, 0)).v(3).k(3), op(55, 1, pluck(85, 80)).v(5),
            op(78, 4, env(99, 75, 60, 75, 99, 20, 0, 0)).v(3).k(3), kOff, op(55, 10, pluck(95, 95)).v(5), kOff }),
        V("VIBES", "keys", 5, 0,
          { op(99, 1, env(99, 32, 25, 45, 99, 75, 0, 0)).a(1), op(45, 1, pluck(70, 60)).v(4),
            op(76, 4, env(99, 45, 35, 50, 99, 50, 0, 0)).a(1), kOff, kOff, kOff },
          tremolo(35)),
        V("XYLO", "pluck", 5, 0,
          { op(99, 1, env(99, 60, 48, 75, 99, 32, 0, 0)).v(3).k(3), op(50, 1, pluck(90, 85)).v(5),
            op(82, 3, env(99, 70, 56, 80, 99, 18, 0, 0)).k(3), kOff, op(50, 6, pluck(97, 95)).v(5), kOff },
          Lfo(), Pitch(), 12),
        V("GLOCK", "keys", 31, 0,
          { op(99, 1, env(99, 35, 28, 50, 99, 70, 0, 0)), op(80, 2.76, env(99, 42, 32, 50, 99, 60, 0, 0)),
            op(66, 5.4, env(99, 50, 38, 55, 99, 45, 0, 0)), op(52, 8.93, env(99, 58, 45, 58, 99, 30, 0, 0)),
            op(60, 1, pluck(80, 80)), op(60, 9, pluck(95, 90)).v(6) },
          Lfo(), Pitch(), 12),
        // Bells: partials at uneven ratios, ringing on after the key.
        V("GLASS BELL", "keys", 5, 0,
          { op(95, 1, env(99, 30, 20, 52, 99, 80, 0, 0)).v(2), op(70, 3.51, env(99, 35, 20, 55, 99, 70, 0, 0)).v(5),
            op(82, 2, env(99, 40, 25, 55, 99, 70, 0, 0)).v(2), op(58, 7.49, env(99, 45, 25, 58, 99, 60, 0, 0)).d(2).v(5),
            op(66, 4, env(99, 60, 30, 58, 99, 40, 0, 0)).d(3).v(2).k(3), kOff }),
        V("TUBULAR", "keys", 31, 0,
          { op(95, 1, env(99, 25, 20, 40, 99, 80, 0, 0)), op(85, 2, env(99, 28, 22, 42, 99, 75, 0, 0)),
            op(76, 3, env(99, 30, 24, 44, 99, 70, 0, 0)), op(66, 4.24, env(99, 34, 26, 46, 99, 62, 0, 0)),
            op(58, 5.4, env(99, 38, 28, 48, 99, 55, 0, 0)), op(55, 1.41, pluck(60, 50, 20)) }),
        V("STEEL DRUM", "pluck", 5, 0,
          { op(99, 1, env(99, 42, 32, 60, 99, 60, 0, 0)).v(3), op(62, 2, pluck(65, 65, 20)).v(5),
            op(80, 2, env(99, 48, 36, 60, 99, 50, 0, 0)), op(50, 3, pluck(70, 65)),
            op(70, 3, env(99, 52, 40, 60, 99, 40, 0, 0)), kOff }),
        V("KALIMBA", "pluck", 5, 0,
          { op(99, 1, env(99, 40, 30, 55, 99, 60, 0, 0)).v(3).k(3), op(48, 1, pluck(80, 70)).v(5),
            op(76, 6.27, env(99, 75, 60, 70, 99, 15, 0, 0)).v(4), kOff, kOff, kOff }),
        // Plucked strings.
        V("NYLON GTR", "pluck", 5, 0,
          { op(99, 1, env(99, 38, 30, 62, 99, 65, 0, 0)).v(3).k(3).top(15), op(68, 1, pluck(55, 70, 25)).v(5).k(3),
            op(72, 2, env(99, 45, 32, 62, 99, 50, 0, 0)), op(55, 3, pluck(70, 72)).v(5), kOff, kOff }),
        V("STEEL GTR", "pluck", 5, 0,
          { op(99, 1, env(99, 35, 28, 58, 99, 70, 0, 0)).v(3), op(76, 1, pluck(48, 65, 40)).v(5),
            op(82, 1, env(99, 35, 28, 58, 99, 70, 0, 0)).d(2), op(62, 5, pluck(55, 65, 20)).v(5),
            op(62, 3, env(99, 45, 30, 60, 99, 40, 0, 0)), op(55, 1, pluck(60, 65, 20)) }),
        V("HARP", "pluck", 5, 0,
          { op(99, 1, env(99, 32, 25, 48, 99, 72, 0, 0)).v(2), op(55, 1, pluck(55, 55, 20)).v(4),
            op(70, 2, env(99, 40, 30, 50, 99, 55, 0, 0)), kOff, kOff, kOff }),
        V("ZITHER", "pluck", 5, 0,
          { op(99, 1, env(99, 40, 30, 58, 99, 60, 0, 0)).v(3), op(74, 3, pluck(55, 62, 35)).v(5),
            op(72, 2, env(99, 45, 35, 60, 99, 50, 0, 0)), op(60, 5, pluck(65, 65)), kOff, kOff },
          Lfo(), from(52, 70)),
        V("SITAR", "pluck", 5, 5,
          { op(99, 1, env(99, 35, 28, 58, 99, 70, 0, 0)), op(80, 1, env(99, 40, 30, 60, 99, 75, 0, 0)).v(4),
            op(76, 2, env(99, 40, 30, 60, 99, 60, 0, 0)), op(66, 7, env(99, 45, 30, 60, 99, 60, 0, 0)),
            op(70, 1, env(99, 40, 30, 60, 99, 60, 0, 0)).d(1), op(62, 1, env(99, 40, 30, 60, 99, 60, 0, 0)) }),
        V("PIZZICATO", "pluck", 5, 0,
          { op(99, 1, env(99, 60, 45, 70, 99, 40, 0, 0)).v(3), op(62, 1, pluck(70, 72, 20)).v(5),
            op(90, 1, env(99, 60, 45, 70, 99, 40, 0, 0)).d(2), op(55, 2, pluck(75, 72)),
            op(86, 1, env(99, 60, 45, 70, 99, 40, 0, 0)).d(-2), op(55, 1, pluck(70, 72)) }),
        // Percussion.
        V("WOODBLOCK", "pluck", 5, 0,
          { op(99, 2, env(99, 66, 58, 85, 99, 18, 0, 0)).v(3), op(60, 3.5, pluck(92, 90)).v(5),
            op(80, 5.5, env(99, 76, 66, 90, 99, 8, 0, 0)), kOff, kOff, kOff }),
        V("METAL HIT", "pluck", 5, 0,
          { op(95, 1, env(99, 60, 50, 70, 99, 30, 0, 0)), op(60, 2.6, pluck(70, 70)),
            op(90, 1.48, env(99, 62, 50, 70, 99, 28, 0, 0)), op(55, 3.1, pluck(75, 70)), kOff, kOff }),
        V("TIMPANI", "bass", 16, 0,
          { op(99, 0.5, env(99, 35, 30, 56, 99, 60, 0, 0)).v(4), op(60, 0.5, pluck(60, 50, 20)).v(6),
            op(50, 1.5, pluck(70, 55)).v(5), kOff, kOff, kOff },
          Lfo(), from(53, 60)),
        V("LOG DRUM", "pluck", 5, 0,
          { op(99, 1, env(99, 65, 50, 70, 99, 25, 0, 0)).v(3), op(60, 2.5, pluck(80, 75)).v(5),
            op(72, 2.2, env(99, 70, 55, 72, 99, 20, 0, 0)), kOff, kOff, kOff }),
        V("TOM", "bass", 16, 0,
          { op(99, 0.5, env(99, 46, 40, 65, 99, 45, 0, 0)).v(4), op(50, 0.5, pluck(80, 70)).v(5),
            op(45, 1.6, pluck(90, 75)), kOff, kOff, kOff },
          Lfo(), from(60, 55)),
        V("NOISE HIT", "pluck", 1, 7,
          { op(92, 0.5, env(99, 60, 52, 75, 99, 32, 0, 0)), op(55, 1, pluck(85, 80)),
            op(92, 1, env(99, 60, 52, 75, 99, 28, 0, 0)).v(4), op(80, 7, pluck(80, 75)),
            op(85, 11, env(99, 70, 60, 75, 99, 40, 0, 0)), op(85, 13, env(99, 60, 60, 75, 99, 70, 0, 0)) }),
      };
    }

    // ---------------------------------------------------------------- bank 3: organs, orchestra, pads
    std::vector<VoiceDef> pads() {
      return {
        // Organs: algorithm 32's six carriers as drawbars.
        V("FULL ORGAN", "keys", 32, 2,
          { op(88, 0.5, gate(85)), op(91, 1, gate(85)).a(1), op(78, 1.5, gate(85)), op(84, 2, gate(85)).a(1),
            op(74, 3, gate(85)), op(71, 4, gate(85)) },
          { 50, 0, 4, 8, 4, 3 }),
        V("JAZZ ORGAN", "keys", 32, 0,
          { op(87, 0.5, gate(85)), op(92, 1, gate(85)), op(82, 1.5, gate(85)), kOff,
            op(85, 3, env(99, 60, 45, 85, 99, 0, 0, 0)).v(2), op(70, 2, gate(85)) }),
        V("SOFT ORGAN", "keys", 32, 0,
          { op(95, 1, gate(80)), op(80, 2, gate(80)), op(60, 4, gate(80)), kOff, kOff, kOff }),
        V("CHURCH ORG", "pad", 32, 1,
          { op(82, 0.5, env(78, 99, 99, 55, 99, 99, 99, 0)), op(84, 1, env(78, 99, 99, 55, 99, 99, 99, 0)),
            op(80, 2, env(80, 99, 99, 55, 99, 99, 99, 0)), op(66, 3, env(80, 99, 99, 55, 99, 99, 99, 0)),
            op(72, 4, env(82, 99, 99, 55, 99, 99, 99, 0)), op(58, 8, env(82, 99, 99, 55, 99, 99, 99, 0)) }),
        V("REED ORGAN", "keys", 5, 0,
          { op(92, 1, env(85, 99, 99, 72, 99, 99, 99, 0)), op(72, 2, env(85, 99, 99, 72, 99, 99, 99, 0)),
            op(85, 1, env(85, 99, 99, 72, 99, 99, 99, 0)).d(1), op(68, 2, env(85, 99, 99, 72, 99, 99, 99, 0)),
            op(70, 2, env(85, 99, 99, 72, 99, 99, 99, 0)), op(55, 2, env(85, 99, 99, 72, 99, 99, 99, 0)) }),
        V("ACCORDION", "keys", 5, 0,
          { op(92, 1, env(88, 99, 99, 75, 99, 99, 99, 0)).d(-4), op(75, 2, env(88, 99, 99, 75, 99, 99, 99, 0)),
            op(92, 1, env(88, 99, 99, 75, 99, 99, 99, 0)).d(4), op(75, 2, env(88, 99, 99, 75, 99, 99, 99, 0)),
            op(72, 2, env(88, 99, 99, 75, 99, 99, 99, 0)), op(60, 2, env(88, 99, 99, 75, 99, 99, 99, 0)) }),
        V("PERC ORGAN", "keys", 32, 0,
          { op(95, 1, gate(85)), op(80, 2, gate(85)), op(85, 4, env(99, 55, 40, 85, 99, 0, 0, 0)), op(82, 0.5, gate(85)),
            op(72, 3, env(99, 62, 45, 85, 99, 0, 0, 0)), kOff }),
        // Strings: three detuned stacks, a slow swell, vibrato coming in.
        V("STRINGS", "pad", 5, 0,
          { op(87, 1, swell(60, 48)), op(70, 1, swell(55, 48, 85)).v(1), op(83, 1, swell(60, 48)).d(2),
            op(68, 1, swell(55, 48, 85)).d(2), op(83, 1, swell(60, 48)).d(-2), op(66, 1, swell(55, 48, 85)).d(-2) },
          vibrato(60, 6, 34)),
        V("SLOW STRGS", "pad", 5, 0,
          { op(87, 1, swell(45, 40)), op(70, 1, swell(40, 40, 85)), op(83, 1, swell(45, 40)).d(2),
            op(68, 1, swell(40, 40, 85)).d(2), op(83, 1, swell(45, 40)).d(-2), op(66, 1, swell(40, 40, 85)).d(-2) },
          vibrato(70, 6, 34)),
        V("BRIGHT STR", "pad", 5, 0,
          { op(87, 1, swell(62, 48)), op(78, 1, swell(58, 48, 88)).v(2), op(83, 1, swell(62, 48)).d(2),
            op(76, 1, swell(58, 48, 88)).d(2), op(83, 1, swell(62, 48)).d(-2), op(70, 2, swell(58, 48, 85)).d(-2) },
          vibrato(55, 6, 35)),
        V("LOW STRING", "pad", 5, 0,
          { op(87, 1, swell(58, 46)), op(72, 1, swell(54, 46, 85)), op(83, 1, swell(58, 46)).d(2),
            op(70, 1, swell(54, 46, 85)).d(2), op(83, 1, swell(58, 46)).d(-2), op(68, 1, swell(54, 46, 85)).d(-2) },
          vibrato(60, 5, 33), Pitch(), -12),
        V("SOLO VIOLN", "lead", 5, 0,
          { op(95, 1, env(65, 50, 99, 55, 99, 95, 95, 0)), op(78, 1, env(60, 45, 99, 55, 99, 85, 85, 0)).v(3),
            op(70, 1, env(65, 50, 99, 55, 99, 95, 95, 0)).d(1), op(70, 2, env(60, 45, 99, 55, 99, 85, 85, 0)), kOff, kOff },
          vibrato(40, 9, 36)),
        // Brass: the modulator's attack a little slower than the carrier's (the tone opens up),
        // the note starting a touch flat.
        V("BRASS SECT", "lead", 22, 6,
          { op(95, 1, swell(72, 60)), op(82, 1, env(62, 45, 99, 60, 99, 88, 88, 0)).v(4), op(88, 1, swell(70, 60, 90)).d(2),
            op(88, 1, swell(70, 60, 90)).d(-2), op(70, 2, swell(70, 60, 88)), op(78, 1, env(60, 45, 99, 60, 99, 85, 85, 0)).v(4) },
          vibrato(65, 4), from(46, 82)),
        V("TRUMPET", "lead", 16, 0,
          { op(98, 1, env(78, 55, 99, 62, 99, 94, 94, 0)), op(86, 1, env(66, 50, 99, 62, 99, 86, 86, 0)).v(5),
            op(66, 2, env(66, 50, 99, 62, 99, 80, 80, 0)).v(4), kOff, kOff, kOff },
          vibrato(55, 6, 35), from(45, 85)),
        V("SOFT HORNS", "pad", 22, 2,
          { op(90, 1, swell(60, 52)), op(70, 1, env(52, 45, 99, 52, 99, 85, 85, 0)).v(3), op(80, 1, swell(60, 52)).d(1),
            op(75, 0.5, swell(60, 52)), op(77, 1, swell(60, 52)).d(-1), op(62, 1, env(52, 45, 99, 52, 99, 85, 85, 0)) },
          vibrato(70, 3)),
        V("TROMBONE", "lead", 16, 0,
          { op(98, 0.5, env(70, 50, 99, 60, 99, 94, 94, 0)), op(84, 0.5, env(58, 48, 99, 60, 99, 86, 86, 0)).v(5),
            op(64, 1, env(60, 48, 99, 60, 99, 80, 80, 0)), kOff, kOff, kOff },
          vibrato(60, 4), from(44, 70)),
        V("BRASS STAB", "pluck", 22, 6,
          { op(95, 1, pluck(45, 70, 70, 35)), op(84, 1, env(85, 50, 40, 70, 99, 60, 0, 0)).v(6),
            op(88, 1, pluck(45, 70, 70, 35)).d(2), op(88, 1, pluck(45, 70, 70, 35)).d(-2), op(70, 2, pluck(45, 70, 60, 35)),
            op(80, 1, env(85, 50, 40, 70, 99, 60, 0, 0)).v(6) },
          Lfo(), from(46, 88)),
        // Winds: a sine with a few partials, and breath (feedback noise) on the side.
        V("FLUTE", "lead", 5, 7,
          { op(98, 1, env(72, 60, 99, 62, 99, 94, 94, 0)), op(50, 1, env(72, 50, 99, 62, 99, 80, 80, 0)).v(3),
            op(55, 2, env(75, 60, 99, 62, 99, 85, 85, 0)), kOff, op(50, 1, env(80, 70, 99, 62, 99, 70, 70, 0)),
            op(72, 9, env(80, 70, 99, 62, 99, 90, 90, 0)) },
          vibrato(55, 7, 36)),
        V("CLARINET", "lead", 5, 0,
          { op(98, 1, env(75, 60, 99, 62, 99, 95, 95, 0)), op(76, 2, env(70, 55, 99, 62, 99, 85, 85, 0)).v(4),
            op(55, 3, env(75, 60, 99, 62, 99, 90, 90, 0)), kOff, kOff, kOff },
          vibrato(60, 4)),
        V("OBOE", "lead", 5, 0,
          { op(92, 1, env(78, 60, 99, 62, 99, 94, 94, 0)), op(84, 1, env(75, 55, 99, 62, 99, 85, 85, 0)).v(4),
            op(72, 3, env(78, 60, 99, 62, 99, 90, 90, 0)), op(60, 1, env(75, 55, 99, 62, 99, 80, 80, 0)), kOff, kOff },
          vibrato(50, 6, 37)),
        V("SAX", "lead", 16, 4,
          { op(98, 1, env(80, 55, 99, 62, 99, 94, 94, 0)), op(82, 1, env(72, 50, 99, 62, 99, 86, 86, 0)).v(6),
            op(66, 2, env(72, 50, 99, 62, 99, 80, 80, 0)).v(5), kOff, op(55, 1, env(72, 50, 99, 62, 99, 80, 80, 0)),
            op(50, 3, env(72, 50, 99, 62, 99, 80, 80, 0)) },
          vibrato(50, 6), from(47, 80)),
        V("HARMONICA", "lead", 5, 0,
          { op(95, 1, env(85, 60, 99, 65, 99, 95, 95, 0)), op(76, 1, env(80, 55, 99, 65, 99, 88, 88, 0)).v(5),
            op(80, 1, env(85, 60, 99, 65, 99, 95, 95, 0)).d(2), op(60, 3, env(80, 55, 99, 65, 99, 88, 88, 0)), kOff, kOff },
          vibrato(35, 8, 40)),
        V("PAN FLUTE", "lead", 5, 7,
          { op(98, 1, env(65, 60, 99, 55, 99, 92, 92, 0)), op(40, 1, env(65, 60, 99, 55, 99, 80, 80, 0)),
            op(66, 3, env(99, 80, 70, 60, 99, 0, 0, 0)), kOff, op(60, 1, env(70, 60, 99, 55, 99, 75, 75, 0)),
            op(78, 7, env(70, 60, 99, 55, 99, 90, 90, 0)) },
          vibrato(50, 6)),
        // Voices: carriers on the harmonics nearest the vowel's formants.
        V("CHOIR AAH", "pad", 5, 0,
          { op(90, 1, swell(55, 48)), op(52, 1, swell(50, 48, 85)), op(76, 3, swell(55, 48)).d(1),
            op(45, 1, swell(50, 48, 85)), op(66, 5, swell(55, 48)).d(-1), op(40, 1, swell(50, 48, 85)) },
          vibrato(60, 5, 34)),
        V("VOICE OOH", "pad", 5, 0,
          { op(95, 1, swell(58, 48, 94)), op(40, 1, swell(55, 48, 85)), op(66, 2, swell(58, 48)).d(1), kOff,
            op(80, 1, swell(58, 48)).d(-2), op(35, 1, swell(55, 48, 85)) },
          vibrato(55, 5)),
        // Pads.
        V("WARM PAD", "pad", 5, 0,
          { op(88, 1, swell(50, 42, 94)), op(62, 1, swell(45, 42, 85)), op(88, 1, swell(50, 42, 94)).d(3),
            op(62, 1, swell(45, 42, 85)).d(3), op(88, 0.5, swell(50, 42, 94)), op(62, 1, swell(45, 42, 85)) },
          vibrato(70, 3)),
        V("GLASS PAD", "pad", 5, 0,
          { op(92, 1, swell(55, 42)), op(60, 3.5, swell(50, 42, 85)), op(80, 2, swell(55, 42)).d(2),
            op(50, 5, swell(50, 42, 85)), op(82, 1, swell(55, 42)).d(-2), op(55, 1, swell(50, 42, 85)) }),
        V("SPACE PAD", "pad", 5, 3,
          { op(88, 1, swell(40, 35)), op(60, 1, swell(40, 35, 85)).a(2), op(84, 1.5, swell(40, 35)),
            op(60, 1, swell(40, 35, 85)).a(2), op(84, 0.5, swell(40, 35)), op(58, 1, swell(40, 35, 85)).a(2) },
          { 25, 0, 5, 30, 0, 3 }),
        V("BELL PAD", "pad", 5, 0,
          { op(85, 1, env(99, 35, 25, 45, 99, 60, 0, 0)), op(65, 3.5, pluck(50, 45, 30)).v(3),
            op(85, 1, swell(55, 42)).d(2), op(60, 1, swell(50, 42, 85)), op(82, 1, swell(55, 42)).d(-2),
            op(55, 2, swell(50, 42, 85)) }),
        V("BREATH PAD", "pad", 5, 7,
          { op(90, 1, swell(45, 40)), op(50, 1, swell(45, 40, 85)), op(70, 2, swell(45, 40)).d(2), kOff,
            op(66, 1, swell(45, 40)), op(74, 11, swell(40, 40, 90)) }),
        V("ORCHESTRA", "pad", 22, 3,
          { op(88, 1, swell(60, 50)), op(70, 1, swell(55, 50, 85)).v(2), op(81, 1, swell(70, 55, 90)).d(2),
            op(78, 0.5, swell(70, 55, 90)), op(78, 1, swell(70, 55, 90)).d(-2), op(74, 1, env(62, 48, 99, 55, 99, 85, 85, 0)).v(4) },
          vibrato(60, 4)),
        V("SHIMMER", "pad", 31, 0,
          { op(85, 1, swell(45, 40)), op(72, 2, swell(45, 40)).d(1).a(1), op(60, 3, swell(45, 40)).d(-1).a(1),
            op(52, 4, swell(45, 40)).d(2), op(75, 1, swell(45, 40)).d(-2), op(50, 5, swell(40, 40, 85)) },
          { 30, 0, 0, 20, 0, 3 }),
      };
    }

    struct Banks {
        std::array<std::array<std::array<uint8_t, kPatchSize>, kBankVoices>, kFactoryBanks> voices = {};
        std::array<std::array<const char*, kBankVoices>, kFactoryBanks> phrases = {};
        std::array<std::array<uint8_t, 4096>, kFactoryBanks> packed = {};
    };

    Banks& banks() {
      static Banks made = [] {
        Banks b;
        std::vector<VoiceDef> sets[kFactoryBanks] = { basses(), keys(), pads() };
        for (int bank = 0; bank < kFactoryBanks; ++bank) {
          for (int i = 0; i < kBankVoices; ++i) {
            size_t index = static_cast<size_t>(i);
            // (Every bank is written with exactly 32; a shorter one repeats its last voice.)
            const VoiceDef& def = sets[bank][std::min(index, sets[bank].size() - 1)];
            b.voices[static_cast<size_t>(bank)][index] = unpacked(def);
            b.phrases[static_cast<size_t>(bank)][index] = def.phrase;
            packVoice(b.voices[static_cast<size_t>(bank)][index].data(), b.packed[static_cast<size_t>(bank)].data() + i * 128);
          }
        }
        return b;
      }();
      return made;
    }

    // Made when the library loads, before any audio runs (Twist reads the packed banks).
    const bool g_made = (banks(), true);
  } // namespace

  const char* factoryBankName(int bank) {
    static const char* const kNames[kFactoryBanks] = { "Basses & Synths", "Keys, Plucks & Mallets",
                                                       "Organs, Orchestra & Pads" };
    return kNames[std::clamp(bank, 0, kFactoryBanks - 1)];
  }

  const std::array<uint8_t, kPatchSize>& factoryVoice(int bank, int index) {
    return banks().voices[static_cast<size_t>(std::clamp(bank, 0, kFactoryBanks - 1))]
                         [static_cast<size_t>(std::clamp(index, 0, kBankVoices - 1))];
  }

  const char* factoryVoicePhrase(int bank, int index) {
    return banks().phrases[static_cast<size_t>(std::clamp(bank, 0, kFactoryBanks - 1))]
                          [static_cast<size_t>(std::clamp(index, 0, kBankVoices - 1))];
  }

  const uint8_t* factoryBankPacked(int bank) {
    return banks().packed[static_cast<size_t>(std::clamp(bank, 0, kFactoryBanks - 1))].data();
  }

  std::optional<std::array<uint8_t, kPatchSize>> factoryVoiceNamed(const std::string& name) {
    for (int bank = 0; bank < kFactoryBanks; ++bank) {
      for (int i = 0; i < kBankVoices; ++i) {
        const auto& voice = factoryVoice(bank, i);
        std::string own(voice.begin() + 145, voice.begin() + 155);
        while (!own.empty() && own.back() == ' ')
          own.pop_back();
        if (own == name)
          return voice;
      }
    }
    return std::nullopt;
  }
} // namespace modulith::fm6

// The vendored library's six-operator banks (third_party/eurorack/plaits/resources.h): ours.
namespace plaits {
  extern const uint8_t* const fm_patches_table[];
  const uint8_t* const fm_patches_table[] = {
    modulith::fm6::factoryBankPacked(0),
    modulith::fm6::factoryBankPacked(1),
    modulith::fm6::factoryBankPacked(2),
  };
} // namespace plaits
