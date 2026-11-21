# JUCE upgrade assessment: 6.0.5 → 9.0.6

Assessment for stage S2 ([roadmap](00-roadmap.md#s2--juce-upgrade-c20)). Done
2026-11-21 by **trial-building the current codebase against clean JUCE 9.0.6**, the
latest release. Nothing here is merged; the trial ran on a scratch copy.

## Status: done (2026-11-21)

S2 is implemented: `third_party/JUCE` is an unmodified JUCE 9.0.6 submodule and the
project builds at C++20. Where each upstream patch went is in
[juce-patches.md](juce-patches.md). Results:

- All targets build on macOS (Command Line Tools only).
- **Audio is bit-identical** to the JUCE 6 build on the reference renders (headless,
  init patch, four note/length combinations).
- The unit + GUI stress tests pass (see roadmap S2 for the run). Two test-harness bugs
  that JUCE 9 exposed were fixed:
  - `ScopedJuceInitialiser_GUI` lifetime (components outlived JUCE's GUI shutdown);
  - AppKit periodic events when re-entering the dispatch loop.
- The scaling redesign (P1) used option (b): the transform sits on `FullInterface`
  itself, rather than (a), a transform on its children. That way the 44 in-tree
  coordinate conversions keep their physical-pixel meaning.
- **Not verified yet (needs a person or CI):** interactive mouse/drag behaviour at 1×,
  2× and fractional scale, knob feel, text editing; Windows/Linux builds; DAW hosting;
  pluginval.

The assessment below is kept as written before the upgrade.

## TL;DR

- **The DSP engine and preset code compile unchanged against JUCE 9.0.6.** The
  headless target built with zero errors. Audio output should not change, and the
  golden-audio suite will confirm it.
- **The UI needs work.** It has about 10 distinct API breaks, all mechanical except one.
- **The real work is upstream's 39 JUCE patches.** The code depends on them and none
  are in JUCE 9. One of them, a custom pixel-scaling system built into
  `juce::Component`, needs a redesign. The rest are small re-implementations in our own
  code, or can be dropped.
- **Licence:** JUCE 9 is **AGPLv3** (or commercial). See
  [D-001](decisions.md#d-001-juce-version).
- **Recommendation:** go straight to 9.0.6 in one hop (no 7.x/8.x intermediate). The
  trial shows the break surface is small enough. Estimated **2–3 weeks** of focused
  work, most of it the scaling redesign and UI QA.

## 1. What JUCE 9.0.6 requires

| | JUCE 6.0.5 (now) | JUCE 9.0.6 |
|---|---|---|
| C++ standard | 14 | **17** minimum. Officially offered: C++17, C++20, "Use Latest" (Projucer `getCppStandardStrings`). C++20 is required only for Windows MIDI Services. Trial: engine + JUCE core/audio/dsp compile cleanly at C++17, **C++20 and C++23** (Apple clang 21) |
| CMake | 3.15 | **3.22** (we already require 3.22) |
| macOS deployment target | 10.13 (forced < 15 by the SDK issue) | **12.0** (Xcode/SDK 27 refuses anything lower) |
| Licence | GPLv3 / commercial | **AGPLv3** / commercial |
| Plugin formats | VST3, AU, Standalone (+ upstream's LV2 patch) | VST3, AU, AUv3, **LV2 (native)**, Standalone, AAX, Unity |
| Linux OpenGL | GLX | **EGL** (needs `libegl`, `libxi-dev`) |
| New modules | — | `juce_audio_processors_headless` (pulled in automatically), `juce_animation`, `juce_javascript`, `juce_midi_ci` |

The macOS 15+ SDK problem (`CGWindowListCreateImage`) is fixed in JUCE 9, so the
deployment-target workaround and all three Modulith tooling patches go away.

## 2. Trial build results

Scratch copy of the codebase + clean JUCE 9.0.6 + C++17 + macOS 11.0 target.

| Target | Result |
|--------|--------|
| `modulith_headless` (DSP, engine, load/save) | ✅ **0 errors**, 71 warnings (mostly `-Wnan-infinity-disabled` from fast-math, plus nlohmann `_json` literal deprecation) |
| `modulith_plugin`, `modulith_app`, `modulith_tests` (adds the UI) | ❌ 123 errors at first, which reduced to **~10 distinct breaks** (below) |

### API breaks in our code

| # | Break | Where | Fix | Size |
|---|-------|-------|-----|------|
| 1 | OpenGL functions/constants moved into `juce::gl` (JUCE 6.1) | `open_gl_component.h`, `overlay.h`, every GL-using UI file | `using namespace juce::gl;` in our GL base header | S |
| 2 | `context.extensions.glTransformFeedbackVaryings / glBeginTransformFeedback / glEndTransformFeedback / glBindBufferBase / glMapBufferRange / glUnmapBuffer` don't exist (upstream had **patched them into** JUCE) | `shaders.cpp`, `filter_response.cpp`, `equalizer_response.cpp`, `phaser_section.cpp`, `flanger_section.cpp`, `distortion_section.cpp` | Call the `juce::gl::` functions directly. Migrate all **297** `extensions.glX` calls in 15 files at the same time (mechanical) | S–M |
| 3 | `Component::getPixelScaling()` doesn't exist (upstream **patched it into** `juce::Component`) | `full_interface.h:156` | Scaling redesign, see §3 P1 | **L** |
| 4 | `Font::getGlyphPositions` removed | `fonts.cpp` (font cache warm-up) | `GlyphArrangement` or drop the warm-up | S |
| 5 | `Font::getStringWidth` removed | `popup_browser.cpp` | `GlyphArrangement::getStringWidthInt` / `TextLayout` | S |
| 6 | `MidiInput::getDevices()` removed | `standalone/synth_editor.cpp` | `MidiInput::getAvailableDevices()` (`MidiDeviceInfo`) | S |
| 7 | `FileChooser::browseForFileToOpen` needs modal loops (off by default since 6.1) | `file_source_overlay.cpp` and other choosers | Short term: `JUCE_MODAL_LOOPS_PERMITTED=1`. Proper fix: `launchAsync` | S (M for async) |

### Deprecations (warnings, fix during or after the upgrade)

| API | Count | Replacement |
|-----|------:|-------------|
| `Font(name, size, style)` constructors | 36 sites (70 `Font(` uses in 37 files) | `Font(FontOptions)` |
| `AlertWindow`/`showNativeDialogBox` | 18 | `NativeMessageBox` / `MessageBoxOptions` |
| `AudioFormat::createWriterFor(…)` | 8 | `AudioFormatWriterOptions` overload |
| `Displays::findDisplayForPoint`, `getMainDisplay`, `userArea` | 12 | `getDisplayForPoint`, `getPrimaryDisplay`, `userBounds` |
| `URL::downloadToFile` | 6 | Download code is deleted in S3 anyway |
| `OpenGLContext::setOpenGLVersionRequired(openGL3_2)` | 6 | New major/minor overload |
| `AudioPlayHead::getCurrentPosition` | 1 (`synth_plugin.cpp:150`) | `getPosition()`, which has optional fields |
| `AudioDeviceManager::setMidiInputEnabled`, `addMidiInputCallback` | 3 | `…DeviceEnabled`, `…DeviceCallback` (identifier-based) |

### Behaviour changes to watch (no compile error)

- **Text layout (JUCE 8):** new TextLayout/Unicode code paths and `TypefaceMetricsKind`
  change vertical metrics. Text can shift by a pixel or two everywhere. Mitigation: return
  `TypefaceMetricsKind::legacy` from our LookAndFeel's `getDefaultMetricsKind()`, then
  check screenshots.
- **`OpenGLContext::getRenderingScale()` (7.0.10)** now includes component
  transforms. This interacts with the scaling redesign.
- **Linux uses EGL** (9.0.0). Upstream's GLX FBConfig patch becomes obsolete; check a
  3.2 core context on Linux.
- **`Drawable` is no longer a `Component`** (9.0.0). `Paths::fromSvgData` still compiles;
  check that the icons still render.
- **`DropShadower`** and AlertWindow/message box behaviour changed (9.0.5). This matters
  only if upstream's shadow removals (§3 P5) are re-applied.

## 3. Upstream JUCE patches: what happens to each

Full diff: [juce-patches.diff](juce-patches.diff). Checked against JUCE 9.0.6: **none of
the behaviour patches are in upstream JUCE.**

**P1. Pixel-scaling system** (`juce_Component.{h,cpp}`, `juce_MouseInputSource.cpp`,
`juce_ComponentPeer.cpp`, `juce_ResizableWindow.cpp`), **needs redesign, high risk**
- *What it does:* adds `virtual float Component::getPixelScaling()` and
  `getTotalPixelScaling()`. Coordinate conversion, `getComponentAt`, mouse positions
  and drag-and-drop positions are then all multiplied by it. `FullInterface` returns
  `display_scale_`, so the whole UI tree is laid out in *physical pixels*
  (`getWidth() * display_scale_`) while the window works in logical points. Also makes
  `setTopLeftPosition` virtual.
- *Replacement options:*
  - (a) `FullInterface::setTransform(AffineTransform::scale(1 / display_scale_))`. JUCE
    natively maps mouse, hit-testing and drag-and-drop through component transforms.
    Children keep their physical-pixel layout. This is the closest equivalent and is
    preferred.
  - (b) Lay out in logical points and apply the scale only in the GL renderer
    (`open_gl.display_scale`). Cleaner long term, but touches every section's
    `resized()`.
- *Work:* prototype (a), then check mouse, drag-and-drop (effect order, wavetable
  organizer, modulation drag), popups and text entry at scale 1×, 2× and fractional
  (Windows 125/150%). 3–5 days.

**P2. GL transform-feedback functions and constants** (`juce_OpenGLExtensions.h`,
`juce_MissingGLDefinitions.h`): **solved by the upgrade.** All GL functions and enums
are in `juce::gl` since 6.1 (break #2).

**P3. GL 3.2 core context on Linux/Windows** (`juce_OpenGL_linux_X11.h`,
`juce_OpenGL_win32.h`, `juce_OpenGLHelpers.cpp`) and the `OPENGL_ES` alias
(`juce_opengl.h`): **obsolete.** `setOpenGLVersionRequired` works on all platforms in
modern JUCE, and Linux now uses EGL. For ARM Linux, define `JUCE_OPENGL_ES=1` in CMake.
Verify on Linux.

**P4. WAV `clm ` chunk** (`juce_WavAudioFormat.cpp`): **re-implement in our code.**
It writes the Serum-compatible `clm ` metadata chunk when exporting wavetables
(`wavetable_edit_section.cpp:611`, `standalone/main.cpp:339`). Replacement: write the
WAV with JUCE, then add the chunk ourselves (append the chunk and fix the RIFF size) in
a small helper. Unit-test it by reading the chunk back. About 0.5 day.

**P5. Visual tweaks: no shadows, no caret blink** (`juce_ShapeButton.{h,cpp}`,
`juce_LookAndFeel_V1.{h,cpp}`, `juce_LookAndFeel_V4.cpp`,
`juce_BubbleComponent.{h,cpp}`, `juce_CaretComponent.{h,cpp}`): **re-implement through
LookAndFeel overrides.** Use `getScrollbarEffect()` → `nullptr`, popup/bubble shadow
overrides, a custom `createCaretComponent()` without the timer, and remove the
component effect on our ShapeButtons. About 1 day.

**P6. Slider drag** (`juce_Slider.cpp`: `valueWhenLastDragged` instead of
`valueOnMouseDown`, plus resetting `mouseDragStartPos`): **re-implement in
`SynthSlider`.** This keeps fine-adjust (modifier) drags from jumping, so it directly
affects how the knobs feel. Slider internals are private, so override drag handling in
our slider subclass. Verify by hand. About 1 day.

**P7. TextEditor notifications** (`juce_TextEditor.cpp`: notify on internal scroll,
post text-change message even with no listeners): **re-implement.** The OpenGL text
editors need to redraw when the text scrolls or changes. Hook the viewport/caret in our
text editor wrapper. 0.5–1 day.

**P8. Bounds constrainer** (`juce_ComponentBoundsConstrainer.cpp`: removes the
centering and anchoring logic when resizing): **move into `BorderBoundsConstrainer`**
by overriding `checkBounds`. 0.5 day.

**P9. Button hit test** (`juce_Button.cpp`: always use bounds, not `isMouseOver()`):
**re-implement** by overriding `hitTest`/`hitTestWithMouseEvent` in our button
classes, or confirm it isn't needed. 0.5 day.

**P10. Small UI hooks** (`juce_AudioDeviceSelectorComponent.{h,cpp}`: virtual
`resized()` and an extra `resized()` call; `juce_MidiKeyboardComponent.h`: public
`updateNoteUnderMouse`, with 0 uses in our code; `juce_AudioProcessorEditor.cpp`: extra
`resized()`): **re-implement only if a regression shows** (subclass the device selector
in the standalone app). Drop the keyboard patch.

**P11. Platform fixes:** **drop, then verify behaviour.**
- `juce_VST3_Wrapper.cpp` editor-controller null check: JUCE 9 handles this.
- `juce_win32_Windowing.cpp`: file drop calls `handleDragDrop`. JUCE 9 already does
  that in its `Drop` handler; verify on Windows.
- `juce_mac_MessageManager.mm` (`[NSEvent stopPeriodicEvents]`): purpose unclear.
  Check drag behaviour on macOS, re-add in our code if needed.
- `juce_mac_SystemStats.mm`: fixed upstream.

**P12. Dead code:** **drop.**
- VST2 wrapper patch: no VST2.
- curl thread-exit check: downloads are removed in S3.
- Splash-screen removal: JUCE 8+ has no splash.
- Removed Convolution include: build-size tweak only.
- SSE `div` in `juce_dsp` SIMD ops: our code doesn't use JUCE SIMD types.

**P13. Upstream LV2 wrapper** (`juce_audio_plugin_client/LV2`): **replace** with JUCE's
native LV2 format (`FORMATS … LV2`, set `LV2URI`).

## 4. Upgrade plan (S2)

1. **Baseline before touching anything**, with the current JUCE 6 build:
   - render golden WAVs for a preset set (headless);
   - take UI screenshots at 1× and 2× (standalone: main view, each tab, popups);
   - run `ctest --preset release`.
2. **Pin JUCE 9.0.6** as a git submodule (`third_party/JUCE`). Delete the vendored copy,
   its patches, our tooling patches and the custom `modules/CMakeLists.txt`.
3. **Build system:** C++17 (C++20 optional, see D-001 follow-up), macOS deployment
   target 12.0, drop the `< 15.0` note. Add `LV2` to `FORMATS` on Linux, and
   `JUCE_MODAL_LOOPS_PERMITTED=1` temporarily.
4. **Mechanical breaks #1, #2, #4–#7** (one PR). Get everything compiling except
   scaling.
5. **P1 scaling redesign** (own PR), option (a) first.
6. **P4–P9 re-implementations** (one small PR each, with tests where possible: the WAV
   chunk round-trip, slider drag via the interface tests).
7. **Deprecations** (Font, message boxes, writer options, displays, play head, MIDI
   device APIs). Can trail the upgrade.
8. **QA:**
   - golden audio identical;
   - screenshots compared (expect small text shifts, judged by eye);
   - full interface tests;
   - plugin loads in 2+ DAWs (AU and VST3); pluginval;
   - HiDPI and fractional scaling;
   - Linux EGL check.
9. Update `NOTICE` (JUCE version and licence), `docs/juce-patches.md` (becomes a list
   of re-implementations in our code), and the roadmap.

| Work item | Estimate |
|-----------|----------|
| Build system, submodule, mechanical breaks | 1.5–2 days |
| P1 scaling redesign + HiDPI QA | 3–5 days |
| P4–P9 re-implementations | 4–5 days |
| Deprecation cleanup | 1–2 days |
| QA across hosts/platforms | 2–3 days |
| **Total** | **~2–3 weeks** |

## 5. Risks

| Risk | Mitigation |
|------|------------|
| Scaling redesign breaks mouse/drag mapping somewhere obscure | Option (a) keeps the existing physical-pixel layout. Test every drag interaction at 1×, 2× and fractional scale. |
| Knob feel changes (slider drag) | Re-implement P6 before release and compare by hand against the JUCE 6 build. |
| Text metrics shift the layout | `TypefaceMetricsKind::legacy`, screenshot comparison. |
| AGPLv3 obligations | Accept per D-001 or stay on JUCE 7 (GPLv3, but older and with the same patch work). |
| Unknown purpose of some upstream patches | Each dropped patch has a "verify" step in QA. Behaviour is compared against the JUCE 6 build, which stays buildable on the `main` history. |
