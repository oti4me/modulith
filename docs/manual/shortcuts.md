---
title: Shortcuts and gestures
nav_order: 12
description: "Every keyboard shortcut and mouse gesture in Modulith: Escape, undo, double-click, right-click and drag."
---

# Shortcuts and gestures
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

On Windows and Linux, use **Ctrl** where this page says **Cmd**, and **Alt** where it says
**Option**. On a Mac, a right-click can also be made with **Control**-click.

Your DAW may take some keys for itself before the plugin window sees them. If a shortcut does
nothing, click an empty part of the Modulith window first.

## Keyboard

### Everywhere

| Keys | What they do |
|:--|:--|
| **Cmd+Z** | Undo. |
| **Cmd+Shift+Z** | Redo. |
| **Escape** | Closes what is open on top, one at a time: a modulation menu, a chord drawer on the Sequencer page, the large sequencer view. |

### In the preset browser

| Keys | What they do |
|:--|:--|
| **Return** | Loads the selected preset. |
| **Escape** | In the search field: clears the search, or closes the browser if it is already empty. Elsewhere: closes the browser. |

### In the shape browser

| Keys | What they do |
|:--|:--|
| **Arrow keys** | Move between tiles (the module plays each one). |
| **Return** | Keeps the one chosen. |
| **Escape** | Closes the browser and goes back to what you had. |

### In the wavetable editor

| Keys | What they do |
|:--|:--|
| **Escape** | Closes the editor. |

### In the 6-Op FM drawer

| Keys | What they do |
|:--|:--|
| **Left**, **Right** | Step through the operators (with an operator tab open). |
| **Return** | Confirms a typed number. |
| **Escape** | Cancels a typed number. |

### In the Sequencer's piano roll (Chords mode, Advanced on)

With notes picked:

| Keys | What they do |
|:--|:--|
| **Up**, **Down** | Transpose by a scale step. |
| **Option+Up**, **Option+Down** | Transpose by a semitone. |
| **Shift+Up**, **Shift+Down** | Transpose by an octave. |
| **Left**, **Right** | Move by a step. |
| **Option+Left**, **Option+Right** | Move by a quarter step. |
| **Shift+Left**, **Shift+Right** | Shorten or lengthen. |
| **I**, **Shift+I** | Invert up, invert down. |
| **Delete**, **Backspace** | Remove the picked notes. |
| **Cmd+A** | Pick every note. |
| **Cmd+C**, **Cmd+X**, **Cmd+V** | Copy, cut, paste. |
| **Cmd+D** | Duplicate the chords. |
| **Cmd+E** | Split the chord. |
| **Cmd+J** | Join with the next chord. |
| **Cmd+L** | Make the chords legato. |
| **Escape** | Clear the picked notes. |

### In dialogs

In the rename and new-folder dialogs, **Return** confirms and **Escape** cancels.

## Mouse

### Controls

| Gesture | What it does |
|:--|:--|
| **Drag** a knob or slider | Changes its value. The value is shown beside it while you drag. |
| **Double-click** a knob | Returns it to its default value. |
| **Option-drag** a modulated knob | Changes the amount of the most recent modulation into it. |
| **Right-click** a control | Its modulations, automation slot, MIDI learn and Reset to Default. |
| **Click** the arrows of a `< NAME >` selector | Steps to the previous or next choice. |
| **Click** the name of a selector | Opens the list of choices. |
| **Drag** a number display (such as Transpose) | Changes it. A click alone does not. |

### Modulation

| Gesture | What it does |
|:--|:--|
| **Drag** a modulator's or macro's handle onto a control | Makes a routing at 50%. |
| **Drag** up or down on an amount knob in a modulation menu | Changes the amount. Hold **Shift** for fine steps. |
| **Double-click** a row in a modulation menu | Type the amount. |
| **Right-click** a modulator's handle or a macro | Everything it drives, with amounts. |
| **Drag** across a Matrix row's AMOUNT bar | Sets the amount (snaps to zero near the centre). |
| **Double-click** a Matrix AMOUNT or CURVE | Returns it to zero. |
| **Drag** up or down on a Matrix CURVE | Bends the routing's curve. |
| **Double-click** in the remap curve | Adds a point, or removes the point you click. |
| **Right-click** a point on the remap curve | Removes it. |

### Folding, renaming and resizing

| Gesture | What it does |
|:--|:--|
| **Double-click** a generator's caption | Collapses or expands the generator. |
| **Double-click** a source panel's side strip | Collapses the generator. |
| **Double-click** an insert's side strip | Folds it to a strip, or opens it. |
| **Double-click** a modulator's side strip | Folds it to a strip, or opens it. |
| **Double-click** the modulation header | Minimises or restores the modulation section. |
| **Double-click** a sequencer lane's strip in the modulation section | Goes to the Sequencer page. |
| **Double-click** the folded SETTINGS strip on the Sequencer page | Opens the settings again. |
| **Double-click** a folder in the preset browser | Folds or unfolds it. |
| **Double-click** a macro's name | Renames it. |
| **Double-click** the MASTER fader | Sets it to 0 dB. |
| **Double-click** the voice bar's Vel Trk | Sets it to 0%. |
| **Drag** the grips between sections | Resizes the columns and the modulation section. |

### Displays

| Gesture | What it does |
|:--|:--|
| **Drag** an envelope's points | Sets attack, decay and sustain, and release. |
| **Drag**, **double-click**, **right-click** on an LFO shape | Moves a point, adds a point, removes a point. |
| **Drag** a filter's response | Across for cutoff, up and down for resonance (on the Formant model, moves the vowel). |
| **Click** a wavetable's name; its `<` `>` | Opens the shape browser; steps through its folder. |
| **Double-click** a wavetable display, or click its pencil | Opens the wavetable editor. |
| **Click** 2D / 3D / SP on a wavetable display | Changes the view. |
| **Scroll** over a 6-Op FM number, ALG or FB | Steps it up or down. |
| **Double-click** a number in the 6-Op FM drawer | Type a value. |

### Moving things

| Gesture | What it does |
|:--|:--|
| **Drag** a source, insert or effect by its side strip onto another of the same kind | Moves it to that place. |
| **Drag** an effect's row in Modulith FX | Moves it within its lane, to another lane or to the master. |
| **Drag** the MIDI button or "Drag to your DAW" on the Sequencer page onto a DAW track | Drops the pattern there as MIDI. |
| **Drag** a chord in Chords mode | Moves it (or swaps it with the chord where it lands). |
| **Drag** a chord's edge | Changes its length. |
