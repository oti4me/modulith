#!/usr/bin/env python3
# Generates the engine v2 golden cases (tests/golden/cases_v3/*.json): format 3 patches plus
# note events. Re-run after changing a case, then regenerate baselines with the
# golden-update-v3 target.

import copy
import json
import pathlib

OUT = pathlib.Path(__file__).parent / "cases_v3"


def module(id_, type_, name, **params):
    m = {"id": id_, "type": type_, "name": name}
    if params:
        m["params"] = params
    return m


def init_patch():
    macros = [module(f"macro{i}", "mod.macro", f"Macro {i}") for i in range(1, 17)]
    return {
        "format": 3,
        "name": "Init",
        "next_id": 100,
        "voice": {"polyphony": 8, "legato": False, "priority": 4, "override": 0, "oversampling": 1,
                  "pitch": module("voice", "voice.pitch", "Voice")},
        "chains": [{
            "id": "chain3", "name": "Generator 1",
            "sources": [module("osc4", "gen.wavetable", "Oscillator 1")],
            "inserts": [],
            "output": module("chain3", "mix.gain", "Generator 1", gain=0.0),
            "lanes": ["lane2"],
        }],
        "lanes": [{"id": "lane2", "name": "Lane A", "effects": [], "fader": module("lane2", "fx.gain", "Lane A"),
                   "output": "master"}],
        "master": {"effects": [], "fader": module("master", "fx.gain", "Master")},
        "modulators": [module("env1", "mod.envelope", "Envelope 1")],
        "macros": macros,
        "routings": [{"id": "r5", "source": "env1", "target": "chain3.gain", "amount": 0.5}],
        "automation_slots": {},
    }


def notes(*midi, start=0.0, end=1.4, velocity=0.8, channel=None):
    events = []
    for i, note in enumerate(midi):
        on = {"time": start, "type": "note_on", "note": note, "velocity": velocity}
        off = {"time": end, "type": "note_off", "note": note}
        if channel is not None:
            on["channel"] = off["channel"] = channel + i
        events += [on, off]
    return events


def case(name, description, patch, events, length=2.0, **extra):
    spec = {"description": description, "seed": 0, "patch": patch,
            "render": {"sample_rate": 44100, "block_size": 128, "bpm": 120, "length": length, "events": events}}
    spec.update(extra)
    (OUT / f"{name}.json").write_text(json.dumps(spec, indent=2) + "\n")


CHORD = notes(48, 52, 55)

# ---- basics ----
case("v3_init_chord", "Init patch: wavetable through the chain fader, envelope as amp.", init_patch(), CHORD)

p = init_patch()
p["voice"]["oversampling"] = 4
p["chains"][0]["sources"][0]["params"] = {"unison_voices": 8, "unison_detune": 3.0}
case("v3_unison_oversample", "Unison 8 at 4x oversampling.", p, notes(45, 57))

# ---- FM ----
p = init_patch()
src = p["chains"][0]["sources"]
src[0]["fm_a"] = "osc6"
src[0]["params"] = {"distortion_type": 7, "distortion_amount": 0.5}
src.append(module("osc6", "gen.wavetable", "Oscillator 2", transpose=7.0, distortion_type=7, distortion_amount=0.4))
src[1]["fm_a"] = "osc4"
case("v3_fm_loop", "Two oscillators FMing each other (one feedback input).", p, notes(48))

# ---- filters (poly inserts) ----
for model in ["analog", "dirty", "ladder", "digital", "diode", "formant", "comb", "phaser"]:
    p = init_patch()
    p["chains"][0]["inserts"] = [module("flt7", f"filter.{model}", "Filter", cutoff=70.0, resonance=0.6)]
    p["modulators"].append(module("lfo8", "mod.lfo", "LFO 1", frequency=1.0))
    p["routings"].append({"id": "r9", "source": "lfo8", "target": "flt7.cutoff", "amount": 0.3})
    case(f"v3_filter_{model}", f"Poly {model} filter insert with an LFO on cutoff.", p, CHORD)

# ---- per-voice inserts ----
p = init_patch()
p["chains"][0]["inserts"] = [module("ins7", "insert.distortion", "Distortion", drive=6.0, mix=1.0),
                             module("ins8", "insert.eq", "EQ", band_gain=3.0)]
case("v3_poly_inserts", "Per-voice distortion and EQ inserts.", p, CHORD)

# ---- lane effects ----
for fx, params in [("chorus", {"dry_wet": 0.8}), ("compressor", {"mix": 1.0}), ("delay", {"dry_wet": 0.5}),
                   ("distortion", {"drive": 15.0, "mix": 1.0}), ("eq", {"low_gain": 6.0}),
                   ("flanger", {"dry_wet": 0.8}), ("phaser", {"dry_wet": 0.8}), ("reverb", {"dry_wet": 0.6}),
                   ("filter.ladder", {"cutoff": 60.0, "mix": 1.0})]:
    p = init_patch()
    p["lanes"][0]["effects"] = [module("fx7", f"fx.{fx}", fx, **params)]
    case(f"v3_fx_{fx.replace('.', '_')}", f"Lane effect: {fx}.", p, CHORD, length=2.5)

# ---- lanes and routing between them ----
p = init_patch()
p["lanes"].append({"id": "lane10", "name": "Lane B", "effects": [module("fx11", "fx.reverb", "Reverb", dry_wet=1.0)],
                   "fader": module("lane10", "fx.gain", "Lane B", gain=0.5), "output": "master"})
p["lanes"][0]["effects"] = [module("fx12", "fx.delay", "Delay", dry_wet=0.4)]
p["lanes"][0]["output"] = "lane10"
p["chains"].append({"id": "chain13", "name": "Generator 2",
                    "sources": [module("osc14", "gen.wavetable", "Oscillator 2", transpose=-12.0)],
                    "inserts": [], "output": module("chain13", "mix.gain", "Generator 2", pan=-0.7),
                    "lanes": ["lane10", "master"]})
p["master"]["effects"] = [module("fx15", "fx.compressor", "Compressor", mix=1.0)]
case("v3_lanes", "Two chains, lane A feeding lane B, master compressor, panned chain.", p, CHORD, length=2.5)

# ---- modulation ----
p = init_patch()
p["modulators"] += [module("lfo20", "mod.lfo.global", "Global LFO", frequency=2.0),
                    module("rnd21", "mod.random", "Random 1", frequency=3.0),
                    module("env22", "mod.envelope", "Envelope 2", attack=0.5, decay=0.6, sustain=0.2)]
p["chains"][0]["inserts"] = [module("flt23", "filter.analog", "Filter", cutoff=60.0)]
p["macros"][0]["params"] = {"value": 0.6}
p["routings"] += [
    {"id": "r24", "source": "lfo20", "target": "osc4.wave_frame", "amount": 0.4},
    {"id": "r25", "source": "rnd21", "target": "osc4.pan", "amount": 0.5, "bipolar": True},
    {"id": "r26", "source": "env22", "target": "flt23.cutoff", "amount": 0.5, "power": 2.0},
    {"id": "r27", "source": "voice.velocity", "target": "flt23.resonance", "amount": 0.6},
    {"id": "r28", "source": "macro1", "target": "r26.amount", "amount": 0.3},
    {"id": "r29", "source": "voice.note", "target": "osc4.distortion_amount", "amount": 0.5, "stereo": True},
]
p["chains"][0]["sources"][0]["params"] = {"distortion_type": 4}
case("v3_modulation", "Global LFO, random, curved envelope, velocity, note, macro modulating a routing's depth.",
     p, notes(45, 52, 60, velocity=0.5) + notes(64, start=0.5, end=1.2, velocity=1.0))

# ---- expression ----
p = init_patch()
p["routings"] += [{"id": "r30", "source": "voice.aftertouch", "target": "osc4.wave_frame", "amount": 0.8},
                  {"id": "r31", "source": "voice.slide", "target": "chain3.pan", "amount": 0.8, "bipolar": True},
                  {"id": "r32", "source": "voice.mod_wheel", "target": "osc4.distortion_amount", "amount": 0.5}]
p["chains"][0]["sources"][0]["params"] = {"distortion_type": 5}
events = notes(48, 55, channel=1)
events += [{"time": 0.3, "type": "pitch_bend", "value": 0.5, "channel": 1},
           {"time": 0.4, "type": "channel_pressure", "value": 0.7, "channel": 2},
           {"time": 0.5, "type": "slide", "value": 0.9, "channel": 1},
           {"time": 0.6, "type": "mod_wheel", "value": 0.8, "channel": 0}]
case("v3_mpe", "MPE: per-note pitch bend, pressure and slide; mod wheel.", p, events, mpe_enabled=1)

p = init_patch()
p["voice"]["polyphony"] = 1
p["voice"]["legato"] = True
p["voice"]["pitch"]["params"] = {"portamento_time": -3.0}
case("v3_glide_legato", "Mono legato with portamento.", p,
     [{"time": 0.0, "type": "note_on", "note": 48, "velocity": 0.8},
      {"time": 0.4, "type": "note_on", "note": 55, "velocity": 0.8},
      {"time": 0.8, "type": "note_off", "note": 55},
      {"time": 1.2, "type": "note_off", "note": 48}])

# ---- live parameter change ----
p = init_patch()
p["chains"][0]["inserts"] = [module("flt7", "filter.ladder", "Filter", cutoff=40.0)]
case("v3_param_events", "A parameter change mid-note (filter cutoff).", p,
     notes(48, 55) + [{"time": 0.7, "type": "param", "name": "flt7.cutoff", "value": 110.0}])

print(f"wrote {len(list(OUT.glob('*.json')))} cases to {OUT}")
