---
title: Presets
nav_order: 9
description: "The preset browser: folders, favourites, search and tags, saving, importing, and the factory library."
---

# Presets
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## Presets and files

A preset is a complete Modulith patch: every generator, effect, modulator, routing, macro,
sequencer setting, MIDI mapping and automation slot. Presets are `.modulith` files. Your
library is the `Presets` folder in `~/Music/Modulith` (on macOS), and you can organise it in
folders however you like.

The master volume is not part of a preset; it belongs to your project.

## The top bar

| Part | What it does |
|:--|:--|
| **Preset name** | Click it to open the preset browser (or close it). |
| **`<` and `>`** | Load the previous or next preset in the browser's current list: the folder, tags and search you last chose, in its sort order. Before the browser has been opened, they step through the whole library. |
| **Save** (down-arrow icon) | Saves over the preset's file. A preset with no file yet asks where to save. |
| **Menu > Save Preset As...** | Saves to a new file you name. |
| **Menu > Open External Preset...** | Loads a `.modulith` file from anywhere. |
| **Menu > Rename Preset** | Edits the name in place in the top bar. |
| **Menu > Initialize Preset** | Starts again from the starting patch (Init). |

## The preset browser

![The preset browser]({{ '/assets/images/preset-browser.png' | relative_url }})

The browser covers the window below the top bar (the macros stay in view). While it is open
the page tabs are replaced by **PRESET BROWSER** and an **X**; click the X, click the preset
name again, or press **Escape** to close it.

**On the left**, from the top:

- the current preset's **details**: name, **Author**, **Style** (its tags, separated by
  commas) and **Comments**, with **Save** and **Save As...**;
- the **search** field, with how many presets match at its right;
- the **style tags**;
- the **folders**;
- a row of buttons: **Init Patch**, **New Folder**, **Show Folder**, **Import...** and
  **Rescan**.

**On the right**, the presets that match, in columns: a star, **Name**, **Style**, **Author**
and **Date** (when the file was last changed).

### Loading presets

- Click a preset to load it. **Return** loads the selected one.
- Hover over a preset to see its comments.
- Click a column heading to sort by it; click again to reverse the order. Sorting by the star
  column puts favourites first.

Loading a preset clears the undo history.

### Folders

The folder list starts with **All** and **Favorites**, then every folder in your library.
Click a folder to show only its presets (and those in its subfolders).

A folder that holds other folders has an arrow. Click the arrow, or **double-click** anywhere
on the folder's row, to fold or unfold it. If the folder you had chosen is folded away, its
parent is chosen instead.

**New Folder** makes a folder inside the one selected (or at the top of the library). **Show
Folder** opens the selected folder on your computer.

### Favourites

Click the **star** at the start of a preset's row to mark it as a favourite; click again to
unmark it. Clicking the star does not load the preset. **Favorites** in the folder list shows
every starred preset.

Favourites are kept in a file called `.favourites` in the root of your preset library.

### Search and tags

The **search** field matches every word you type against each preset's name, author,
comments, tags and folder. All the words must match, in any order. Press **Escape** in the
search field to clear it (and once more to close the browser).

The **style tags** under the search are a grid of words: **Bass**, **Lead**, **Keys**,
**Pad**, **Percussion**, **Sequence**, **Experiment**, **SFX** and **Template**, followed by
other tags your library uses. Click a tag to show only presets that have it. Click more than
one to show presets that have all of them. Click a lit tag again to turn it off. Tags match
whatever their capitals.

### Editing a preset's details

The name, **Author**, **Style** and **Comments** fields at the top left belong to the current
preset. Changes are kept when you press **Return** or click elsewhere, and are written to the
file when you save. Type tags into **Style** separated by commas.

The same details can be edited on the [Advanced page]({{ '/manual/advanced.html' | relative_url }}#preset).

### Saving

- **Save** saves into the folder selected in the browser, under the preset's name. If the
  preset already came from a file of that name in your library, it saves over it. If a
  different preset of that name is already in the folder, it asks before replacing it.
- **Save As...** asks for a file name, starting in the selected folder.

After saving, the list is updated.

### Init Patch, Rescan and Import

- **Init Patch** starts again from the empty starting patch.
- **Rescan** reads the library again (for example after you copied presets into it). The
  browser also reads it in the background each time it opens.
- **Import...** converts presets made for other synths into Modulith presets. It offers two
  converters: one for presets of the upstream synth Modulith was derived from (see
  [Credits]({{ '/manual/credits.html' | relative_url }})), and one for **Surge XT Patches
  (.fxp)**. Choose a folder; every preset in it (and its subfolders) is converted into the
  library's `Imported` folder (Surge XT patches go into `Imported/Surge XT`). Your original
  files are not changed. If you have imported before, you can **Update** (keeping imported
  presets you have saved since) or **Replace All**. When it finishes, the status line says how
  many were converted, how many were already up to date and how many failed.

## The factory library

Modulith comes with 90 presets of its own in eleven folders, written into `Presets/Factory`
the first time the plugin loads. All are by "Modulith"; each has comments saying what its
macros do.

| Folder | Presets |
|:--|:--|
| **Basses** | Acid Rain, Deep Ocean Sub, Fat Ladder, Jazz Upright, Pluck Punch, Reese Tunnel, Slap Machine, Wobble Lab |
| **Brass & Winds** | Brass Section, Brass Stabs, Clarinet Smoke, French Horns, Muted Trumpet, Night Flute, Tenor Sax, Trombone Slide |
| **Electric Pianos** | Barking Dog, Crystal Keys, Dream Tines, Dusty Keys, Midnight Suitcase, Phase Funk, Reed Lounge, Tine Electric Piano |
| **Leads** | Chip Hero, Glass Lead, Hollow Pulse, Mono Bite, Solar Saw, Sync Scream, Talking Lead, Whistle in the Wind |
| **Mallets & Bells** | Celesta Dust, Glass Bells, Midnight Vibes, Music Box Lullaby, Rosewood Marimba, Steel Pan Island, Tubular Hall, Xylo Pop |
| **Nature & Atmosphere** | Campfire, Deep Space Drone, Forest Birds, Gentle Rain, Mountain Stream, Night Wind, Ocean Shore, Wind Chimes |
| **Organs** | Click and Purr, Garage Combo, Gospel Sunday, Harmonium Dust, Jazz Club, Paris Musette, Smoky Drawbars, Stone Chapel |
| **Pads** | Analog Dawn, Breathing Space, Crystal Field, Glass Horizon, Shimmer Veil, Spectral Drift, Velvet Sweep, Warm Blanket |
| **Pianos** | Bolts and Felt, Concert Spark, Electric Grand, Felt Upright, Late Night Upright, Living Room Upright, Night Ballad, Saloon Doors, Struck Strings, Toy Box Piano |
| **Plucked** | Harp of Light, Kalimba Sun, Nylon Evening, Pizzicato Hall, Porch Twang, Sitar Haze, Steel Morning, Zither Garden |
| **Strings & Choir** | Cathedral Strings, Cello Section, Choir of Glass, Ooh Voices, Silk Ensemble, Solo Violin, String Machine 77, Vowel Choir |

**Living Room Upright** and **Late Night Upright** need the piano samples, which you add
separately. See [The sampled pianos]({{ '/manual/getting-started.html' | relative_url }}#the-sampled-pianos).

The sounds of the *Nature & Atmosphere* presets are generated by Modulith itself; there are no
recordings in them.

### Changing the factory presets

The factory presets are ordinary files, so you can change, rename, move or delete them.
Modulith keeps a list of the factory presets it has written (`Presets/Factory/.factory_installed.json`):

- a factory preset you changed, renamed or deleted is left as you left it;
- presets added in a later version of Modulith still arrive;
- an existing file is never overwritten.

To get the whole factory set back as it was, move or delete the `Factory` folder (including
the hidden `.factory_installed.json` inside it) and restart your DAW. The presets are written
again the next time Modulith loads.

Modulith FX has its own factory set. See [Modulith FX]({{ '/manual/modulith-fx.html' | relative_url }}#presets).
