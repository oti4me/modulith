---
title: Themes
nav_order: 10
description: "The built-in themes, theme files and their format, two-tone surfaces, importing skins, and showing or placing the keyboard."
---

# Themes
{: .no_toc }

<details open markdown="block">
  <summary>On this page</summary>
  {: .text-delta }
- TOC
{:toc}
</details>

## Choosing a theme

Open the menu (the three lines in the top bar) and choose **Theme**. The built-in themes come
first, each marked dark or light, then any theme files you have, then three items for working
with files.

The theme you choose applies at once to every open window of that plugin, and is remembered
for next time, for both Modulith and Modulith FX (in `interface.json` in your user application-data folder; on macOS,
`~/Library/Modulith/interface.json`). It is a preference of yours, not part of a preset or
project. Until you choose one, Modulith opens in **Graphite**.

## Built-in themes

| Theme | Kind | What it looks like |
|:--|:--|:--|
| **Modulith Dark** | Dark | Dark greys with vivid accents: orange sources, green LFOs, blue random sources. The colours the editor is drawn in. |
| **Graphite** | Dark | Neutral near-black greys with teal and amber accents. The default. |
| **Midnight** | Dark | Deep blues with bright blue, coral and mint accents. |
| **Paper** | Light | Warm off-white paper with earthy accents. |
| **Daylight** | Light | Cool light greys with clear blue, orange and green accents. |
| **Steel Deck** | Light, two-tone | Steel-grey panels with dark displays set into them and dark caps. |
| **Modern Metal** | Light, two-tone | Like Steel Deck, cooler, with metal-rimmed knobs and condensed labels in the style of engraved hardware. |

![Steel Deck]({{ '/assets/images/theme-steel-deck.png' | relative_url }})

![Modern Metal]({{ '/assets/images/theme-modern-metal.png' | relative_url }})

![Daylight]({{ '/assets/images/theme-daylight.png' | relative_url }})

### Two-tone themes

**Steel Deck** and **Modern Metal** draw three surfaces in different colours:

- the **deck**: the panels themselves (light metal);
- the **displays** (wells) set into the panels: dark, with bright accents;
- the **caps**: the top bar, the header bands of the generators, lanes and modulation section,
  the footer, and the chassis around the sections: dark.

On the light deck, coloured lines and headings are darkened as far as they need to be to stay
readable.

## Theme files

A theme file is a small JSON text file with the extension `.modulith-theme`, kept in the
**Themes** folder beside your presets (on macOS, `~/Music/Modulith/Themes`). Modulith reads the
folder each time you open the Theme menu, so a new file shows up straight away. Files in
subfolders are not read.

The three file items in the Theme menu:

| Item | What it does |
|:--|:--|
| **Import Skin File...** | Makes a theme from a skin file: a `.modulithskin` file, or a skin file of the upstream synth Modulith was derived from. Its colours are used (its sizes do not apply). The theme is saved into your Themes folder under the skin's file name and switched on. |
| **Save This Theme As A File** | Writes the current theme to your Themes folder as `<name>.modulith-theme` and shows the file. A good starting point for a theme of your own. |
| **Open Themes Folder** | Opens the folder (making it if needed). |

{: .note }
A theme file whose `name` is the same as a built-in theme (or an earlier file) is ignored.
After **Save This Theme As A File** on a built-in theme, change the `name` in the file before
you edit it.

### How colours are applied

Modulith's drawing code is written in the colours of **Modulith Dark**. A theme gives a set of
**neutral** colours (for backgrounds, lines and text) and **accent** colours (one per kind of
module). Every neutral colour in the drawing code is replaced by the one at the same place
between your theme's neutrals; every accent becomes your theme's accent for that kind of
module, in the same shade. Pure reds, used for warnings such as clipping, stay red in every
theme.

### The format

```json
{
  "modulith_theme": 1,
  "name": "My Theme",
  "dark": true,
  "colours": {
    "shadow":   "#000000",
    "border":   "#080808",
    "window":   "#111111",
    "column":   "#171717",
    "body":     "#1e1e1e",
    "display":  "#262626",
    "grid":     "#3a3a3a",
    "disabled": "#585858",
    "dim":      "#777777",
    "text":     "#c9c9c9",
    "bright":   "#f0f0f0"
  },
  "accents": {
    "generator":  "#4fb8c9",
    "filter":     "#e0a23a",
    "envelope":   "#e0607a",
    "lfo":        "#7fc56b",
    "random":     "#8f8cf0",
    "macro":      "#4fb8c9",
    "effect":     "#4fb8c9",
    "modulation": "#e0a23a"
  }
}
```

| Key | Required | What it is |
|:--|:--|:--|
| `modulith_theme` | Yes | Must be `1`. |
| `name` | Yes | The theme's name, as shown in the menu. Must not be empty. |
| `dark` | No | `true` for a dark theme, `false` for a light one. If left out, it is worked out from the `body` colour. |
| `colours` | Yes | The neutrals (below). |
| `accents` | No | The accent colours (below). |
| `surfaces` | No | Colours for a two-tone theme's displays and caps (below). |
| `knob_rim` | No | `true` draws knobs with a bright metal rim around a dark cap. |
| `inset_displays` | No | `true` draws displays sunk into the panel, with a shadow under their top edge. |
| `condensed_labels` | No | `true` sets labels in a condensed face (Barlow Semi Condensed), as engraved on hardware. |

Colours are written as six hex digits, `"#rrggbb"` (the `#` is optional). A file with a
missing required colour or an unreadable value is skipped.

#### Neutrals (`colours`)

From the darkest part they play in Modulith Dark to the lightest:

| Key | Required | |
|:--|:--|:--|
| `shadow` | No | Shadows. If left out: black for a dark theme, or derived from the text and border colours for a light one. |
| `border` | Yes | The firm lines around sections. |
| `window` | Yes | The window behind everything. |
| `column` | Yes | |
| `body` | Yes | The panels. |
| `display` | Yes | Displays and wells. |
| `grid` | No | Grid lines in displays. If left out, it is placed between `display` and `dim`. |
| `disabled` | No | Switched-off controls. If left out, it is placed between `display` and `dim`. |
| `dim` | Yes | Quiet text and marks. |
| `text` | Yes | Text. |
| `bright` | Yes | Highlighted text. |

For a light theme, list them the same way: `border` and `window` are then the darker
greys and `text` and `bright` the darkest colours, as in **Paper** and **Daylight**.

#### Accents (`accents`)

| Key | Used for |
|:--|:--|
| `generator` | Sources, generator levels and amp envelopes. |
| `filter` | Filter inserts and the Filter Block. |
| `envelope` | Envelopes. |
| `lfo` | LFOs. |
| `random` | Random modulators. |
| `macro` | Macros. |
| `effect` | Effects in general. |
| `modulation` | Modulation rings and amounts, and highlights. |
| `fx.chorus`, `fx.compressor`, `fx.delay`, `fx.distortion`, `fx.eq`, `fx.flanger`, `fx.phaser`, `fx.reverb`, `fx.filter` | Optional colours for individual effects. |

An effect without a colour of its own takes Modulith Dark's hue for that effect, in the
strength of your `effect` accent. Any other kind you leave out takes your `generator` accent.

#### Two-tone surfaces (`surfaces`)

```json
"surfaces": {
  "well": {
    "dark": true,
    "colours": { "border": "#05080a", "window": "#0b1115", "column": "#0d1418",
                 "body": "#0f171c", "display": "#101a20", "dim": "#6f8794",
                 "text": "#cfe0ea", "bright": "#eef6fb" },
    "accents": { "generator": "#9fe05a", "modulation": "#f0a23a" }
  },
  "caps": {
    "dark": true,
    "colours": { "border": "#07090b", "window": "#101316", "column": "#15191d",
                 "body": "#1c2228", "display": "#252c33", "dim": "#8d99a3",
                 "text": "#dfe6ec", "bright": "#f4f7f9" }
  }
}
```

- `well`: the displays set into the panels.
- `caps`: the top bar, header bands, footer and chassis.

Each surface has its own `dark`, `colours` (with the same required neutrals as the theme) and,
optionally, `accents`. A surface without accents uses the theme's. Either surface can be left
out; the theme's own colours are then used there.

## The keyboard

The keyboard strip can be shown, hidden or moved. Open **Keyboard** in the top bar's menu, or
right-click the keyboard:

- **Show Keyboard**: tick to show it, untick to hide it.
- **Above the Modulators** (the default): between the page and the modulation section.
- **Below the Modulators**: along the foot of the window, under the modulation section.

Like the theme, these choices apply to every project. Modulith FX has no keyboard.
