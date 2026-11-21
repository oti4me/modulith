#!/usr/bin/env python3
# Generates the engine v2 benchmark corpus (benchmarks/patches/*.json): heavy format 3
# patches timed by scripts/bench.py (modulith-headless --bench). 48 kHz, 128-sample blocks.

import json
import pathlib

HERE = pathlib.Path(__file__).parent
# Reuse the patch helpers without regenerating the golden cases.
source = (HERE.parent / "tests" / "golden" / "make_v3_cases.py").read_text().split("CHORD = notes(")[0]
helpers = {"__file__": str(HERE.parent / "tests" / "golden" / "make_v3_cases.py")}
exec(compile(source, "make_v3_cases.py", "exec"), helpers)
module, init_patch, notes = helpers["module"], helpers["init_patch"], helpers["notes"]

OUT = HERE / "patches"
OUT.mkdir(exist_ok=True)


def bench(name, description, patch, events, length=2.0):
    data = {"description": description, "seed": 0, "patch": patch,
            "render": {"sample_rate": 48000, "block_size": 128, "bpm": 120, "length": length, "events": events}}
    (OUT / f"{name}.json").write_text(json.dumps(data, indent=2) + "\n")


def chord(count, start=36, step=2):
    return notes(*[start + i * step for i in range(count)], end=1.6)


p = init_patch()
bench("init_1voice", "Init patch, one voice.", p, notes(48, end=1.6))

p = init_patch()
p["voice"]["polyphony"] = 32
bench("poly_32_voices", "Init patch, 32 voices.", p, chord(32, start=24))

p = init_patch()
src = p["chains"][0]["sources"]
src[0]["params"] = {"unison_voices": 16}
src.append(module("osc6", "gen.wavetable", "Oscillator 2", unison_voices=16, transpose=7.0))
src.append(module("osc7", "gen.wavetable", "Oscillator 3", unison_voices=16, transpose=-12.0))
bench("unison_16_three_osc_8_voices", "Three oscillators x unison 16, 8 voices.", p, chord(8))

for oversample in (1, 2, 4, 8):
    p = init_patch()
    p["voice"]["oversampling"] = oversample
    p["chains"][0]["sources"][0]["params"] = {"unison_voices": 4}
    p["chains"][0]["inserts"] = [module("flt8", "filter.ladder", "Filter", cutoff=80.0)]
    bench(f"oversampling_{oversample}x", f"Unison 4 + ladder filter, 8 voices, {oversample}x.", p, chord(8))

p = init_patch()
p["lanes"][0]["effects"] = [module(f"fx{10 + i}", t, t) for i, t in enumerate(
    ["fx.chorus", "fx.compressor", "fx.delay", "fx.distortion", "fx.eq", "fx.filter.analog", "fx.flanger",
     "fx.phaser", "fx.reverb"])]
bench("fx_chain_all_4_voices", "All nine lane effects in series, 4 voices.", p, chord(4))

# The classic stress patch: 3 osc x unison 8, sampler, two filters, all effects, modulation,
# 16 voices, 2x oversampling.
p = init_patch()
p["voice"]["polyphony"] = 16
p["voice"]["oversampling"] = 2
src = p["chains"][0]["sources"]
src[0]["params"] = {"unison_voices": 8, "spectral_morph_type": 5}
src.append(module("osc20", "gen.wavetable", "Oscillator 2", unison_voices=8, transpose=7.0))
src.append(module("osc21", "gen.wavetable", "Oscillator 3", unison_voices=8, transpose=-12.0))
src.append(module("smp22", "gen.sampler", "Sampler"))
p["chains"][0]["inserts"] = [module("flt23", "filter.analog", "Filter 1"), module("flt24", "filter.ladder", "Filter 2")]
p["lanes"][0]["effects"] = [module(f"fx{30 + i}", t, t) for i, t in enumerate(
    ["fx.chorus", "fx.compressor", "fx.delay", "fx.distortion", "fx.eq", "fx.filter.analog", "fx.flanger",
     "fx.phaser", "fx.reverb"])]
p["modulators"] += [module("lfo40", "mod.lfo", "LFO 1"), module("rnd41", "mod.random", "Random 1"),
                    module("env42", "mod.envelope", "Envelope 2")]
p["routings"] += [{"id": "r43", "source": "lfo40", "target": "flt23.cutoff", "amount": 0.3},
                  {"id": "r44", "source": "rnd41", "target": "osc20.pan", "amount": 0.5},
                  {"id": "r45", "source": "env42", "target": "flt24.cutoff", "amount": 0.4}]
bench("stress_classic", "3 osc x unison 8, sampler, two filters, all effects, modulation, 16 voices, 2x.", p,
      chord(16))

print(f"wrote {len(list(OUT.glob('*.json')))} benchmark patches to {OUT}")
