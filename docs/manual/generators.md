---
title: Generators
nav_order: 4
description: "Every sound source in Modulith, the generator caption, the amp envelope, inserts, the six-operator FM editor, the wavetable editor, samples and granular."
---

# Generators
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## How a generator works

A **generator** is one strand of sound. It is built like this:

1. One or more **sources** (up to eight) make sound. Their outputs are added together.
2. The **inserts** process that sum, one after another, for each note separately.
3. The **amp envelope**, if you switch it on, shapes the level of each note.
4. The **level** fader sets how loud the generator is.
5. The result is **sent** to one or more lanes, or straight to the master.

A patch can have as many generators as your computer can run. Each one sits on its own plate
in the middle column of the Synth page.

![The generator column]({{ '/assets/images/generators.png' | relative_url }})

## Adding generators and sources

- Click **+ Generator** under the generator column and choose a source type. The new
  generator holds one source of that type and sends to the first lane (or to the master if
  there are no lanes). If the patch has an envelope modulator, the new generator's level is
  wired to the first one, so each note opens and closes it, just as in the starting patch.
- Right-click empty space in the generator column for the same list, plus **Expand All
  Generators**, **Collapse All Generators** and **Remove All Generators**.
- To add another source to an existing generator, click **+** in its caption and choose
  **Add Source**.

## The generator caption

The caption is the band along the top of each generator.

| Part | What it does |
|:--|:--|
| **Name** | The generator's name, for example GENERATOR 1. |
| **Route** | Where it sends, for example "TO LANE A". If other generators feed it (see Input From below) they are listed after a **+**. A collapsed generator also lists its sources and how many inserts it has. |
| **LEVEL** | The generator's output level. |
| **Envelope icon** | Shows or hides the [amp envelope](#the-amp-envelope) drawer. It is grey while the amp envelope is off and amber while it is on. |
| **+** | **Add Source** or **Add Insert**. |
| **...** | The options menu (below). |

**Double-click** the caption to fold the generator down to its caption, or to open it again.

Right-click the caption for **Expand** or **Collapse**, **Show Amp Envelope** or **Hide Amp
Envelope**, **Show Inserts** or **Hide Inserts** (when it has inserts; hidden inserts are
counted in the caption), **Add Source** and **Add Insert**.

### The options menu

| Item | What it does |
|:--|:--|
| **Send To** | Tick the lanes (or **Master**) this generator sends to. It can send to several at once. |
| **Input From** | Tick other generators whose sources should also feed this generator. Their summed sources come in before this generator's inserts, so one sound can run through two different insert chains without being played twice. |
| **Expand** or **Collapse**, **Collapse All Generators**, **Expand All Generators** | Folding. |
| **Show Inserts** or **Hide Inserts**, **Hide Inserts of All Generators**, **Show Inserts of All Generators** | Folding the insert rows. |
| **Remove All Inserts** | Takes out every insert of this generator. |
| **Remove Generator**, **Remove All Generators** | Takes out this generator, or all of them. |

## The source panel

Source panels share the same frame:

- a **side strip** on the left with an on/off dot, the source's name and a remove button.
  Double-click the side strip to collapse the whole generator;
- a **PITCH** block (on every source except Audio Input): **Transpose** in semitones and
  **Tune** in cents, with a row of dots between them that light for the notes the transpose
  snaps to (click them to choose);
- **Level** and **Pan** knobs, and usually a selector for the source's main choice (its
  shape, model or mode);
- a **display** in the middle;
- the source's own controls on the right.

Right-click the side strip or the panel's background for the module menu:

| Item | What it does |
|:--|:--|
| **Rename...** | Gives the source a name of your own. |
| **All Parameters...** | Opens a panel with every parameter of the module, including ones the face does not show. |
| **Collapse Generator** | Folds the generator. |
| **FM/RM Source A**, **FM/RM Source B**, **FM/RM Source Sample** | Wavetable oscillators only: which other source the FM and RM warp modes read. |
| **Add Modulation From** | Lets another source drive this one (see below). |
| **Copy Settings**, **Paste Settings** | Copies the module's settings to the clipboard and pastes them onto another module of the same kind. |
| **Duplicate** | Adds a copy beside it. |
| **Move Up**, **Move Down** | Reorders it among its neighbours. You can also drag a source by its side strip onto another source to take its place. |
| **Remove** | Takes it out. |

When the module uses a noticeable share of the CPU, the menu starts with its CPU figure.

### One source driving another

**Add Modulation From** in a source's menu adds a row under the panel: **MODULATED BY** another
source, what of this source it **DRIVES**, and the **AMOUNT**. Click the name (or its arrows)
to choose the source, click a target to choose it, and drag the amount. A source can be
driven by up to four others.

| Target | What it does | Available on |
|:--|:--|:--|
| **Phase** | Classic FM: the other source pushes this one's phase. | Wavetable, FM, Sine, Alias |
| **Pitch** | Exponential FM: the other source bends this one's pitch. | Wavetable, FM, Sine, Alias, Analog, Sampler, Granular, Multisample, 6-Op FM |
| **Level** | Ring modulation: the other source multiplies this one's level. | Every source |

## Source types

| Type | What it is for |
|:--|:--|
| [**Wavetable**](#wavetable) | A wavetable oscillator with unison, spectral morphing and phase warping. The most flexible all-rounder, with a full [editor](#the-wavetable-editor). |
| [**Analog**](#analog) | Classic oscillator shapes with pulse width, hard sync and a sub-oscillator. |
| [**Sampler**](#sampler) | Plays an audio file, with loop points and four play modes. |
| [**Noise**](#noise) | Coloured, stepped or smooth noise. |
| [**Sine**](#sine) | A family of sine-based shapes with feedback and two cut filters. |
| [**FM**](#fm) | A carrier with three modulators, in three wirings. Quick FM tones. |
| [**6-Op FM**](#six-op-fm) | A six-operator FM engine with 32 algorithms, operator envelopes and a full editor drawer. |
| [**String**](#string) | A physical model of a plucked, struck or bowed string. |
| [**Modal**](#modal) | A physical model of struck and bowed bodies: bars, plates, bells, mallet instruments. |
| [**Alias**](#alias) | Deliberately rough, lo-fi waves: wrapping, bit masking and crushing. |
| [**Granular**](#granular) | Many short grains taken from up to four samples. |
| [**Twist**](#twist) | 24 compact synthesis models behind three macro knobs. |
| [**Audio Input**](#audio-input) | Brings audio from the plugin's sidechain input into a generator. |
| [**Multisample**](#multisample) | Plays SFZ multisampled instruments, such as the sampled piano. |
| [**Spectral**](#spectral) | Resynthesises a sample from its harmonics, so you can stretch, freeze and reshape it. |
| [**Harmonic**](#harmonic) | Additive synthesis: up to 64 partials you can draw, tilt and stretch. |

### Wavetable

A wavetable is a series of single-cycle waves (frames). The oscillator plays one frame at a
time and can move smoothly through them.

- **Frame**: the slider beside the display picks the position in the table. Modulate it to
  sweep through the waves.
- **UNISON**: the number of voices and **Detune**, with a slider under them for how the
  voices spread across the detune. The selector under Level and Pan sets the unison **stack**:
  Unison, Center Drop 12, Center Drop 24, Octave, 2x Octave, Power Chord, 2x Power Chord,
  Major Chord, Minor Chord, Harmonics or Odd Harmonics.
- **PHASE**: the start phase and **Random** phase.
- **Spectral morph** (left big knob and its selector): reshapes the wave's harmonics. Types:
  None, Vocode, Formant Scale, Harmonic Stretch, Inharmonic Stretch, Smear, Random
  Amplitudes, Low Pass, High Pass, Phase Disperse, Shepard Tone, Spectral Time Skew.
- **Warp** (right big knob and its selector): bends the wave's phase. Types: None, Sync,
  Formant, Quantize, Bend, Squeeze, Pulse, and FM and RM from another oscillator or a sample.
  For the FM and RM types, choose the other source with **FM/RM Source A**, **B** or
  **Sample** in the panel's menu. The thin slider along the foot of the display sets the phase
  the phase-based warps work from.

**The display.** The name of the wavetable runs along its top:

- click the `<` or `>` at either end to step through the wavetables in its folder;
- click the name to open the [shape browser](#browsing-wavetables-and-shapes);
- click **2D**, **3D** or **SP** at the bottom left to change the view (a single wave, the
  frames in depth, or the spectrum);
- click the pencil at the bottom right, or double-click the display, to open the
  [wavetable editor](#the-wavetable-editor);
- right-click the display for the wave menu.

**The wave menu** (right-click the display):

| Item | What it does |
|:--|:--|
| **Browse Wavetables...** | Opens the shape browser on the wavetables. |
| **Edit Wavetable...** | Opens the wavetable editor. |
| **Init (Saw)**, **Sine**, **Triangle**, **Saw Up**, **Saw Down**, **Square** | Basic tables. |
| **Load Audio as Wavetable** | Makes a table from an audio file: **Splice into Frames...**, **Vocode...**, **Vocode (TTWT)...** or **Pitch Splice...**. |
| **Wavetables** | Every table in your `Wavetables` folder. |
| **Save to Wavetables...** | Saves the current table into your `Wavetables` folder as a `.modtable` file. |
| **Open Wavetable File...** | Loads a table from anywhere. |
| **Import Wavetables from Folder...** | Copies every wavetable under a folder you choose (subfolders included) into your `Wavetables` folder. |
| **Resynthesize Preset to Wavetable** | Plays the current patch on a low C for three seconds, privately, and turns the result into a wavetable for this oscillator. |
| **Show Wavetables Folder** | Opens the folder. |
| **Copy Wavetable**, **Paste Wavetable** | Copies the table to the clipboard and pastes it into another oscillator. |

More options for each wavetable oscillator (note tracking, high-resolution playback, the
spreads across unison voices) are on the [Advanced page]({{ '/manual/advanced.html' | relative_url }}#oscillators).

### Analog

Classic oscillator shapes: **Saw**, **Pulse**, **Dual Saw**, **Triangle** and **Sine**, drawn as
they sound.

- **Width**: the pulse width of **Pulse**, or how far apart the two saws of **Dual Saw** are.
- **Sync**: hard sync, up to 48 semitones above the note.
- **Sub**: the sub-oscillator's level, with its octave (**-1 Oct**, **-2 Oct**, **-3 Oct**) and
  shape (**Square**, **Sine**, **Triangle**).
- **UNISON** and **PHASE**, as on the wavetable oscillator.

### Sampler

Plays an audio file (WAV, AIFF or FLAC).

- **Mode**: **One Shot**, **Loop**, **Ping-Pong** or **Reverse**.
- **Start**, **Loop Start**, **Loop End** and **X-Fade** (the crossfade at the loop point).
- **Root**: the note at which the sample plays at its own pitch.
- **Keytrack**: follow the keyboard (off plays every note at the same pitch).
- **Random Start**, **Snap To Zero** (loop points land on zero crossings).
- **UNISON**: up to eight voices with **Detune**.

To load a sample, click the sample display. Its menu offers **Load Sample
File...**, the **Samples** in your `Samples` folder, **White Noise** (the default) and **Show
Samples Folder**. The arrows at either end of the display's name step through your `Samples`
folder.

### Noise

- **Type**: **Coloured**, **Stepped** or **Smooth**.
- **Colour**: tilts the spectrum, in dB per octave, from dark to bright.
- **Stereo**: how different the left and right channels are.
- **Same Seed**: every note starts the same noise.

### Sine

Sine-based shapes: **Sine**, **Half Sine**, **Abs Sine**, **Quarter**, **Pulse Sine**,
**Double**, and further shapes numbered **Shape 2** to **Shape 29**. With **Feedback**,
**Low Cut**, **High Cut**, and up to 16 unison voices with **Detune**.

### FM

A simple FM voice: a carrier and three modulators.

- **Wiring**: **Parallel**, **Chain** or **Split**: how the modulators are connected.
- **M1** and **M2**: each modulator's amount, with its frequency **ratio** above it (0.5x to
  16x).
- **M3**: the third modulator's amount, at a fixed **frequency** shown above it.
- **Feedback**.

### 6-Op FM
{: #six-op-fm }

A six-operator FM engine. The voice (operators, envelopes, algorithm, LFO) is edited on the
panel and in its [drawer](#the-6-op-fm-drawer); the knobs on the right are performance
controls around it:

| Knob | What it does |
|:--|:--|
| **Brightness** | Raises or lowers the modulators' levels: brighter or darker. |
| **Time** | Speeds up or slows down the envelopes. |
| **Wheel Pitch**, **Wheel Amp**, **Wheel EG** | What the mod wheel does: vibrato, tremolo, and an envelope bias. |
| **Press Pitch**, **Press Amp**, **Press EG** | The same for pressure (aftertouch). |

**The voice display** in the middle shows:

- the voice's **name** (click it for the voice menu);
- **ALG**, the algorithm (1 to 32): the arrows step, a click in the middle opens a picker of
  all 32 wirings;
- **FB**, the feedback (0 to 7);
- the **wiring** of the six operators: click an operator to open it in the drawer;
- a **row per operator**: its number, an on/off state, its output level (drag the bar), its
  frequency and the shape of its envelope. Click the number or envelope to open that operator
  in the drawer.

You can also scroll the mouse wheel over ALG and FB.

**The voice menu** (click the name, or right-click the display away from the operator rows):

| Item | What it does |
|:--|:--|
| **Load SysEx...** | Reads a bank or single voice in the six-operator SysEx format (`.syx`). A bank's 32 voices are then offered in a menu. |
| **SysEx Banks** | Every `.syx` file in your `SysEx` folder. |
| **Modulith Voices** | Modulith's own 96 voices in three banks: *Basses & Synths*, *Keys, Plucks & Mallets* and *Organs, Orchestra & Pads*. |
| **Voices in ...** | The voices of the bank you loaded last. |
| **Save Voice As SysEx...** | Writes the voice as a single-voice `.syx` file. |
| **Copy Voice**, **Paste Voice** | Through the clipboard. |
| **Init Voice** | A plain starting voice. |
| **All Operators On** | Switches every operator back on. |

Right-click an operator's row for the **operator menu**: **Turn Off** or **Turn On**, **Solo
(only this one on)**, **All Operators On**, **Copy Operator**, **Paste Operator**, **Swap With**
another operator, and **Reset Operator**.

#### The 6-Op FM drawer

![The 6-Op FM drawer]({{ '/assets/images/fm6-drawer.png' | relative_url }})

Clicking an operator opens the **drawer** under the panel. Its tabs are **OP 1** to **OP 6**,
**LFO**, **PITCH ENV** and **VOICE**. Click the open tab again (or the drawer's close button)
to close it. With an operator tab open, the **left and right arrow keys** step through the
operators.

Numbers in the drawer are changed by dragging up or down, by the mouse wheel, or by
double-clicking and typing.

| Tab | What you can set |
|:--|:--|
| **OP 1 to OP 6** | The operator's envelope (drag its points, or set **R1 to R4**, the rates, and **L1 to L4**, the levels); **On**; frequency **Mode** (**RATIO** or **FIXED**), **Coarse**, **Fine**, **Detune**; **Level**, **Velocity** sensitivity, **AMS** (how much the LFO moves its level) and **Rate key** (key scaling of the envelope rates); and keyboard level scaling: the **Break** point, the **Left** and **Right** depths and their curves (-LIN, -EXP, +EXP, +LIN). The scaling graph can be dragged too. |
| **LFO** | Its wave (six to choose from), **Speed**, **Delay**, **Pitch depth**, **Amp depth**, **Pitch sens** and **Key sync**. |
| **PITCH ENV** | The pitch envelope's rates and levels. |
| **VOICE** | The voice's name, **Algorithm** (with a picker), **Feedback**, **Transpose**, **Oscillator key sync**, and an on/off switch for each operator. |

Right-click an operator tab for its operator menu.

### String

A physical model of a string.

- **Exciter**: how it is played: **Pluck**, **Strike**, **Bow** or **Burst**.
- **Exciter** (knob): how hard.
- **Decay** and **Damping**: how long it rings and how quickly the highs die away.
- **Pick Pos**: where along the string it is played.
- **Detune** and **Balance**: two strings slightly apart, and the mix between them.
- **Stiffness**: makes the overtones less harmonic, like a stiff wire.
- **Body**: adds a resonant body.

### Modal

A physical model of a resonating body, built from its modes.

- **Body**: **String**, **Bar**, **Plate**, **Membrane**, **Tube**, **Bell**, **Marimba**,
  **Vibraphone**, **Xylophone** or **Kalimba**.
- **Exciter**: **Mallet**, **Noise** or **Bow**.
- **Modes**: how many resonances (1 to 24).
- **Sustain**: keeps exciting the body with a little noise, so it goes on sounding instead
  of dying away. The **Bow** exciter always does this.
- **Hardness**, **Position**, **Decay**, **Damping**, **Inharm** (inharmonicity) and
  **Noise**.

### Alias

Rough, lo-fi waves: **Saw**, **Pulse**, **Triangle**, **Sine** or **Noise**, spoiled four ways
with **Wrap**, **Mask**, **Threshold** and **Bitcrush**. Up to 16 unison voices with **Detune**.

### Granular

Plays many short grains taken from a sample.

- **Grains**: how many can sound at once (1 to 96).
- **Position**, **Scan**, **Size**, **Density**, **Shape**, **Filter** and **Reso**: where grains
  come from, how the position moves, how long and how many they are, their envelope, and a
  filter on them.
- **RANDOM**: how far each grain strays in **Position**, **Size**, **Level**, **Pitch**,
  **Pan**, **Dir** (direction) and **Filter**.
- **Sync** (grains in time with the tempo), **Size Sync**, **Reverse** and **Freeze**.
- **Loop**, with **FROM** and **TO**: keep grains inside a section of the sample.
- **Samples**: which of its four samples grains use: **First Sample**, **Round Robin** or
  **Random**.
- **UNISON**: up to eight voices with **Detune**.

The sample display has four tabs for the four sample slots. Pick a slot, then click the
display to load a sample into it (as for the Sampler). For a slot other than the first, the
menu offers **Empty This Slot**.

### Twist

24 compact synthesis models, each played with the same three knobs.

- **Model**: Waveforms, Waveshaper, 2-Op FM, Formants, Harmonics, Wavetable, Chords,
  Speech, Swarm, Tuned Noise, Particles, Plucked String, Struck Bar, Kick, Snare, Hi-Hat,
  Filtered Waves, Phase Distortion, 6-Op FM 1, 6-Op FM 2, 6-Op FM 3, Wave Terrain, String
  Machine and Chiptune.
- **Harmonics**, **Timbre** and **Morph**: what each does depends on the model.
- **Aux Mix**: blends in the model's second output.
- **Velocity**: how much the struck models (string, bar and drums) respond to velocity. At 0
  they keep a fixed accent.

The three 6-Op FM models play Modulith's own six-operator voices.

### Audio Input

Brings live audio into a generator, so you can run it through inserts, the amp envelope and
lanes, and modulate it.

The audio comes from the plugin's **sidechain** input. It is off unless your host connects
audio to it.

- **Channel**: **Left + Right**, **Left**, **Right** or **Mono**.
- **Gain**, **Low Cut** and **High Cut**.

To process audio tracks without a synth around them, use
[Modulith FX]({{ '/manual/modulith-fx.html' | relative_url }}) instead.

### Multisample

Plays a multisampled instrument in the SFZ format: many recordings mapped across keys and
velocities.

- Click the display to **Import SFZ...** or pick one of the instruments in your
  `Multisamples` folder. The display shows the instrument's name, its regions over the keys
  (across) and velocities (up), and how many samples and velocity layers it has.
- **Start**: where playback starts.
- **Release**: the fade after a key is let go, from 5 ms to 5 seconds. At full, there is no
  fade of its own and the patch's envelopes end the note.
- **Vel Level**: how much velocity sets the loudness.
- **Vel Layer**: how much velocity chooses between layers.
- **Round Robin**: alternate between recordings of the same note, where the instrument has
  them.
- **Loop**: use the instrument's loops.

The factory sampled-piano presets use this generator. See
[The sampled pianos]({{ '/manual/getting-started.html' | relative_url }}#the-sampled-pianos).

### Spectral

Analyses a sample into its harmonics and plays it back from them, so time and pitch come
apart.

- **Position** and **Speed**: where in the sample, and how fast it moves (negative speeds
  play backwards).
- **Harmonics**: how many are used (1 to 64).
- **Formant**: shifts the spectral shape up or down, in semitones.
- **Smear** and **Noise**.
- **Freeze**, **Transients** and **Loop**.

Load a sample by clicking the display, as for the Sampler.

### Harmonic

Additive synthesis from a set of partials.

- **Partials**: **8**, **16**, **32** or **64**.
- The bars in the display are the partials' levels; draw on them.
- **Tilt**, **Odd / Even**, **Stretch** and **Morph**.

## The amp envelope

Each generator has its own **amp envelope**, after its inserts and before its level. It is off
and hidden until you want it.

- Click the envelope icon in the caption to show its drawer. The icon is grey while the
  envelope is off and amber while it is on.
- Switch it on with the on/off dot on the drawer's side strip. While it is off, it is not in
  the signal path at all.
- Set **Delay**, **Attack**, **Hold**, **Decay**, **Sustain** and **Release** with the knobs, or
  drag the points of the drawn envelope: the peak sets the attack, the corner the decay and
  sustain, the end the release.

While its release is running it keeps the note's voice alive.

{: .note }
The starting patch shapes its level with the *Envelope 1* modulator instead (routed to the
generator's level). Either way works; the amp envelope keeps everything inside the generator.

## Inserts

Inserts process a generator's sound for each note separately (unlike lane effects, which
process the mixed sound once). They sit in one row under the sources, side by side, and the
row scrolls sideways when it gets long.

- Add one with **+ > Add Insert** in the caption.
- Right-click empty space in the insert row for **Add Insert**, **Expand All Inserts**,
  **Collapse All Inserts** and **Remove All Inserts** (for this generator only).
- Double-click an insert's side strip to fold it to a narrow strip. A folded strip has its
  on/off dot and remove button; right-click it for **Expand**, **Disable** or **Enable**, and
  **Remove**.
- To reorder, drag an insert by its side strip (open or folded) onto another insert. It takes
  that insert's place. You can also use **Move Up** and **Move Down** in an insert's menu.
- An insert that is switched off passes the sound through unchanged.

| Insert | What it does |
|:--|:--|
| **Filter** | One filter with eight models. See below. |
| **Distortion** | Soft Clip, Hard Clip, Linear Fold, Sine Fold, Bit Crush or Down Sample, with a filter before or after. The same controls as the [Distortion effect]({{ '/manual/lanes-and-effects.html' | relative_url }}#effects). |
| **EQ** | A three-band EQ: low, band and high, each with gain and frequency. |
| **Filter Block** | Two filters and a waveshaper in one, with a choice of layouts. See below. |
| **Table Shaper** | A distortion whose curves come from a table. See [Table Shaper and Table Filter]({{ '/manual/lanes-and-effects.html' | relative_url }}#table-shaper-and-table-filter). |
| **Table Filter** | A filter whose response comes from a table. Same link as above. |

### The Filter insert

One filter, any kind. Choose the **MODEL** and its **STYLE** at the left: the arrows step, a
click on the name opens the list.

| Model | |
|:--|:--|
| **Analog**, **Dirty**, **Ladder**, **Digital**, **Diode**, **Phaser** | Knobs: **Cutoff**, **Reso**, **Blend**, **Drive**, **Mix**, **Key Trk** (how far the cutoff follows the note). |
| **Formant** | A vowel filter. Knobs: **X** and **Y** (the vowel position), **Transpose**, **Peak**, **Spread**, **Mix**. |
| **Comb** | Knobs: **Cutoff**, **Reso**, **Blend**, **Band** (how far apart its two cuts or band edges sit), **Mix**, **Key Trk**. |

The response display in the middle can be dragged: across for the cutoff, up and down for
the resonance. On the Formant model, dragging moves the vowel.

The same filter is available as a lane effect.

### The Filter Block insert

Two filters, a waveshaper and a choice of how they are wired.

- **FILTER 1** and **FILTER 2**: each has a type, a variant number, **Cutoff**, **Reso** and
  **Key Trk**.
- **SHAPER**: a waveshaper type and its **Drive**.
- **LAYOUT**: **Serial 1**, **Serial 2**, **Serial 3**, **Dual 1**, **Dual 2**, **Stereo**,
  **Ring** or **Wide**, with **Feedback** and **Balance**.

The filter and shaper types come from the open-source filter collection credited on the
[Credits page]({{ '/manual/credits.html' | relative_url }}).

## The wavetable editor

![The wavetable editor]({{ '/assets/images/wavetable-editor.png' | relative_url }})

Open it with the pencil on a wavetable display, by double-clicking the display, or with
**Edit Wavetable...** in the wave menu. Table Shaper and Table Filter tables open in the same
editor (**Edit Table...** in their menu). The editor takes over the window; close it with the
**X** at the top right or with **Escape**.

A wavetable is built from **sources**, each followed by **modifiers**. The lower half of the
editor has a row per component, with its keyframes on a shared timeline of 256 frames, and a
frame cursor you can move.

- **+ Add Source**: **Wave Source** (draw a single cycle, or draw its harmonics), **Line
  Source** (a wave made of points you drag), **Audio File Source** (a window into a loaded audio
  file, which you drag to move), or **Shepard Tone Source**.
- **+ Add Modifier** (under a source): **Phase Shift**, **Wave Window**, **Frequency Filter**,
  **Slew Limiter**, **Wave Folder** or **Wave Warp**.
- Keyframes on a row hold that component's settings at a point in the table; the editor
  interpolates between them.
- Right-click a row for **Move Up**, **Move Down**, **Remove**, **Move Source Up**, **Move Source
  Down** and **Remove Source and Its Modifiers**.

The upper half shows the rendered wave at the cursor (editable when a wave or line source's
keyframe is selected), a strip of thumbnails of every eighth frame (click one to move the
cursor there), and the frame's harmonics as amplitude and phase bars. The gear at the left of
the bars sets **Power Scale** or **Amplitude Scale** and a zoom from 1x to 16x.

The header's `<` and `>` load the previous or next preset, and the editor follows to the
oscillator in the same place. Its menu has **Init Wavetable** and **Close**.

## Browsing wavetables and shapes

![The shape browser]({{ '/assets/images/shape-browser.png' | relative_url }})

The **shape browser** opens when you click the name on a wavetable display, an LFO's shape,
or a Table Shaper or Table Filter's table, or choose **Browse...** from their menus. It lists:

- Modulith's own factory sets, in folders (marked as read-only);
- your own files (in the matching library folder);
- **Favorites**, the ones you have marked with the heart;
- any other folders you add with **Add location** (or **+ Location** in the compact layout).

Click a tile and the module plays it at once. Double-click (or press **Return**) to keep it,
or click **Keep**. Press **Escape** to go back to what you had. The arrow keys move between
tiles.

The search field finds names, notes and authors; type `#tag` for a tag or `by:name` for an
author. The bar along the top has back and forward, a layout switch (compact or full),
**Save** (save the current shape to your folder), **Edit...** (open the editor) and close.
Right-click a tile for **Add to Favorites** or **Remove from Favorites** and **Copy to User**,
and on your own files also **Rename...**, **Delete** and **Show in Finder**. Right-click an added
location for **Remove This Location** and **Show in Finder**.
