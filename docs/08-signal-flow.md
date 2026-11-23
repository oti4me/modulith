# Signal flow

How sound and modulation travel through Modulith, from a key press to the output. This is
what [`patch_builder.cpp`](../src/engine/patch/patch_builder.cpp) builds from a patch; when
the wiring there changes, change this page with it.

## Audio

Everything inside a generator runs once per voice (per note). Voices are summed where a
generator sends to a lane; lanes and the master run once for the whole instrument.

```mermaid
flowchart TD
    note([Note in]) --> voice[Voice<br/>pitch, glide, bend,<br/>velocity and the other note sources]

    subgraph GEN["Generator (per voice) - any number"]
        direction TB
        src["Sources, up to 8<br/>wavetable, analog, sampler, grain,<br/>noise, sine, string, ..."]
        sum((sum))
        ins["Inserts, in order<br/>filter, distortion, EQ, filter block"]
        amp["Amp envelope drawer<br/>off by default"]
        lvl["Generator level"]
        src --> sum --> ins --> amp --> lvl
    end

    voice --> src
    other["Another generator's sources<br/>(shared input)"] -.-> sum
    drv["Other generators' raw output"] -. "FM / RM, phase, pitch, level" .-> src

    lvl == "voices summed" ==> laneIn

    subgraph LANE["Lane (whole instrument) - up to 5"]
        direction TB
        laneIn((in))
        fx["Effects, in order<br/>chorus, delay, reverb, filter, Airwindows, ..."]
        lfad["Lane level"]
        laneIn --> fx --> lfad
    end

    lfad --> mIn
    lfad -. "or into another lane" .-> laneIn
    lvl -. "or straight to master" .-> mIn

    subgraph MASTER["Master"]
        direction TB
        mIn((in))
        mfx["Effects, in order"]
        mfad["Master level"]
        mIn --> mfx --> mfad
    end

    mfad --> out([Output])
```

Step by step:

0. **Sequencer (when on).** With the note sequencer on (the Sequencer page), keys do not
   start voices themselves: a held key runs the pattern (or, as an arpeggiator, the held
   keys are played a step at a time, or, in Chords mode, a progression of chords is played
   as blocks, strums or arpeggios), and those notes start the voices. It follows the
   host's tempo, and its position while the transport plays; stopped, it starts from its
   first step at the first key. With Trigger set to Transport (the default) it also plays
   whenever the host plays, from its root, with no key needed. Latched, it plays on after the keys are let go, until Stop,
   or the transport stopping. With it off, keys go straight to step 1.
1. **Note in.** A key starts a voice. The voice carries the note's pitch (with glide, bend
   and tuning) and its per-note values: velocity, note number, lift, aftertouch, slide,
   a random value, and the mod and pitch wheels.
2. **Sources.** A generator holds one or more sources (at most 8). Each plays the voice's
   pitch. A source that is switched off is left out.
3. **Sum.** The generator's sources are added together. A generator can also take another
   generator's sources as input here (before that generator's inserts), so one source can
   go down two insert paths without being played twice.
4. **Inserts.** The summed signal goes through the generator's inserts in order, still per
   voice: each note has its own filter, its own distortion. Inserts that are switched off
   are skipped.
5. **Amp envelope drawer.** The generator's own envelope, after the inserts. It is off by
   default, and then it is not in the path at all.
6. **Generator level.** The last per-voice stage. In a new patch, and for every generator
   added to one, this level is set to zero and Envelope 1 is routed to it: that routing is
   what makes a note start and stop (see [The amp routing](#the-amp-routing)).
7. **To the lanes.** The generator sends to one or more lanes (or straight to the master).
   This is where its voices are added into one stereo signal.
8. **Lane.** The lane's effects in order, then the lane's level. A lane's output goes to
   the master, or into another lane.
9. **Master.** The master's effects in order, then the master level, then the output.

A **Limiter** on a lane or the master delays the signal by its look-ahead (up to 5 ms). The
longest such delay on the way out is reported to the host, which lines the instrument up
with the other tracks. Lanes running side by side are not lined up with each other: a lane
with a limiter is that much later than one without.

### One generator driving another

A source can be driven by other generators (at most 4 each), shown as rows under the source:

- **Phase** and **pitch**: the driving generators' raw output is mixed and fed to the
  source's phase or pitch input.
- **Level**: the source is multiplied by the driver after it has played (ring modulation).
- The wavetable oscillator's **FM / RM** warp modes read up to two other generators and a
  sampler in the same way.

The driving signal is taken raw, before the driver's own level, so a generator can drive
another while being silent itself.

## Modulation

Modulation does not travel down the audio path. Any source can be routed to any control,
and to the amount of another routing.

```mermaid
flowchart LR
    subgraph SRC["Sources"]
        direction TB
        mods["Modulators<br/>envelopes, LFOs, random,<br/>sequencer lanes"]
        macros["Macros, 16"]
        vs["Voice sources<br/>velocity, note, lift, aftertouch,<br/>slide, random, mod wheel, pitch wheel"]
    end

    r{{"Routing<br/>amount -100% .. +100%<br/>bipolar, bypass"}}

    subgraph DST["Destinations"]
        direction TB
        p["Any control<br/>on a source, insert, effect,<br/>level, modulator or the voice"]
        ra["Another routing's amount"]
    end

    mods --> r
    macros --> r
    vs --> r
    r --> p
    r --> ra
```

- **A routing** adds `value x amount x the control's range` to its destination. With
  **bipolar** on, the source swings both ways around the control's setting; with **bypass**
  on, the routing is kept but does nothing.
- **Per voice or shared.** Envelopes, and LFOs and random sources set to run per voice,
  give each note its own value, so they can move per-voice controls (a generator's filter)
  one note at a time. Macros and the global LFOs and random sources give one value to all.
- **A routing on a routing** scales another routing's amount: a macro can set how far an
  LFO moves a filter.
- **A modulator switched off** modulates nothing; its routings stay in the patch.
- **A sequencer lane** (the Sequencer page) is a modulator too: a row of up to 16 values stepped
  through in time with the host, each lane with its own rate and number of steps. It gives
  one value to all voices.

## The amp routing

Envelope 1 is not built into the voice. It is an ordinary modulator, and what makes it the
"amp envelope" is a routing from it to each generator's level:

- The generator's level is 0, and the routing is 50%, which gives full level at the
  envelope's peak.
- The routing can be seen, bypassed, removed or pointed at another envelope like any
  other. Remove it and the generator is silent until its level is raised by hand, or its
  amp envelope drawer is switched on.
- A generator added with **+ Generator** is wired the same way to the patch's first
  envelope. With no envelope in the patch its level is left up, so it is heard.

A voice lasts as long as its envelopes do: it is freed when the envelopes that hold it open
have finished their release.

## Where things are in the patch

| Stage | In the patch model ([`patch.h`](../src/engine/patch/patch.h)) | Runs |
|---|---|---|
| Sources, inserts, amp envelope, generator level | `Chain`: `sources`, `inserts`, `envelope` (`mix.amp`), `output` (`mix.gain`) | per voice |
| Sends to lanes | `Chain::lanes` | voices summed here |
| Shared input from another generator | `Chain::inputs` | per voice |
| One generator driving another | `Module::drives`, `fm_a`, `fm_b`, `fm_sample` | per voice |
| Lane effects and level | `Lane`: `effects`, `fader` (`fx.gain`), `output` | once |
| Master effects and level | `Master`: `effects`, `fader` | once |
| Modulation | `Patch::modulators`, `macros`, `routings` | per voice or once, by source |
