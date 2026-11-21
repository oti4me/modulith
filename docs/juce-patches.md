# JUCE patches

**Since S2 (2026-11-21), `third_party/JUCE` is unmodified JUCE 9.0.6**, pinned as a git
submodule. There are no local JUCE patches.

The upstream codebase shipped a patched JUCE 6.0.5 (39 files plus an LV2 wrapper). The
full diff is kept for reference in [juce-patches.diff](juce-patches.diff)
(`a/` = JUCE 6.0.5 tag, `b/` = upstream's vendored copy). This page records where each
patch went. Rationale and the trial-build results are in
[juce-upgrade.md](juce-upgrade.md).

## Where each upstream patch went

| # | Upstream patch (JUCE files) | What it did | Now |
|---|-----------------------------|-------------|-----|
| P1 | `juce_Component.{h,cpp}`, `juce_MouseInputSource.cpp`, `juce_ComponentPeer.cpp`, `juce_ResizableWindow.cpp` | Custom pixel scaling: `virtual Component::getPixelScaling()` scaled coordinate conversion, hit-testing and drag-and-drop so the UI could be laid out in physical pixels | **Re-implemented:** `FullInterface` lays out in physical pixels and carries `AffineTransform::scale(1 / displayScale)`. Parents size it with `setLogicalBounds()`. GL viewports use `OpenGLContext::getRenderingScale()`, which includes the transform. (`full_interface.{h,cpp}`, `open_gl_component.cpp`, editors) |
| P2 | `juce_OpenGLExtensions.h`, `juce_MissingGLDefinitions.h` | Added transform-feedback GL functions and constants | **Not needed:** JUCE 6.1+ exposes the whole GL API in `juce::gl`. All 297 `context.extensions.glX` calls became direct `glX` calls. `using namespace juce::gl` lives in `shaders.h`. |
| P3 | `juce_OpenGL_linux_X11.h`, `juce_OpenGL_win32.h`, `juce_OpenGLHelpers.cpp`, `juce_opengl.h` | GL 3.2 core context on Linux/Windows; `OPENGL_ES` alias | **Not needed:** `setOpenGLVersionRequired` works on all platforms, Linux uses EGL. `JUCE_OPENGL_ES=1` is set by CMake on ARM Linux. **Verified on arm64 Linux (Mesa, GLES 3.0)** after adding a default `precision highp float` to ES fragment shaders and fixing one invalid qualifier. |
| P4 | `juce_WavAudioFormat.cpp` | Wrote the `clm ` wavetable chunk | **Re-implemented:** `src/engine/wav_clm_chunk.h` splices the chunk into the written file. Covered by `tests/common/wav_clm_chunk_test.cpp`. |
| P5a | `juce_CaretComponent.{h,cpp}` | No blinking caret | **Re-implemented:** `DefaultLookAndFeel::SteadyCaret` via `createCaretComponent()` |
| P5b | `juce_ShapeButton.{h,cpp}`, `juce_LookAndFeel_V1.{h,cpp}`, `juce_LookAndFeel_V4.cpp` (CallOutBox), `juce_BubbleComponent.{h,cpp}` | Removed drop shadows | **Not needed:** we derive from `LookAndFeel_V4` (not V1), already override `drawCallOutBoxBackground`, create ShapeButtons with `hasShadow = false`, and never instantiate `BubbleComponent` |
| P6 | `juce_Slider.cpp` | Drag relative to the last drag event (`valueWhenLastDragged`) so mid-drag sensitivity changes don't jump | **Re-implemented:** `SynthSlider::incrementalDrag()` for rotary and non-snapping linear styles |
| P7 | `juce_TextEditor.cpp` | Text-change notifications on scroll, caret move and focus gain (OpenGL text editors redraw on them) | **Re-implemented:** `OpenGlTextEditor` redraws asynchronously on caret moves (via `SteadyCaret`), text-holder moves (scrolling) and focus gain |
| P8 | `juce_ComponentBoundsConstrainer.cpp` | No re-centring/re-anchoring after fixing the aspect ratio | **Re-implemented** in `BorderBoundsConstrainer::checkBounds` (applies the ratio itself) |
| P9 | `juce_Button.cpp` | Button hit test by bounds instead of `isMouseOver()` | **Dropped:** this compensated for P1's mouse-tracking mismatch, which the transform removes. *Verify clicks by hand.* |
| P10 | `juce_AudioDeviceSelectorComponent.{h,cpp}` | Extra `resized()` after device/MIDI changes | **Re-implemented:** `OpenGlDeviceSelector` redraws on `AudioDeviceManager` change broadcasts |
| P10b | `juce_MidiKeyboardComponent.h`, `juce_AudioProcessorEditor.cpp` | Public `updateNoteUnderMouse`; extra `resized()` | **Dropped:** no uses in our code |
| P11 | `juce_VST3_Wrapper.cpp`, `juce_win32_Windowing.cpp`, `juce_mac_SystemStats.mm` | VST3 null check, Windows file drop, macOS version | **Dropped:** fixed or handled in JUCE 9 |
| P11b | `juce_mac_MessageManager.mm` | `[NSEvent stopPeriodicEvents]` before `stopDispatchLoop` restarts them | **Re-implemented in the test harness** (`tests/interface/periodic_events.mm`). Without it, re-entering the dispatch loop (interface tests) throws `NSInternalInconsistencyException`. Apps stop the loop only once, at quit. |
| P12 | VST2 wrapper, curl thread-exit, splash screen, Convolution include, SSE `div` | — | **Dropped:** no VST2, downloads go in S3, no splash in JUCE 8+, unused |
| P13 | `juce_audio_plugin_client/LV2` | Out-of-tree LV2 wrapper | **Replaced** by JUCE's native LV2 format (`LV2` in `FORMATS` on Linux, `LV2URI` set) |

## Other JUCE 9 adaptations (not from patches)

- **Texture sizes:** JUCE 6 padded OpenGL textures to a power of two; JUCE 7+ allocates
  the exact size. The quad maths in `OpenGlImageComponent`, the preset/popup browsers,
  the bank exporter, the effects rack and the modulation matrix assumed padding, which
  stretched and clipped every image-based widget. They now use
  `OpenGlImage::textureDimension()` (= image size). Found after S2 shipped; see the S2
  entry in the roadmap.

- `Font::getGlyphPositions` / `getStringWidth` removed → `GlyphArrangement`
  (`fonts.cpp`, `popup_browser.cpp`).
- `MidiInput::getDevices` and name-based MIDI device APIs → `getAvailableDevices()` and
  identifier-based `setMidiInputDeviceEnabled` / `addMidiInputDeviceCallback`
  (`standalone/synth_editor.cpp`).
- `AudioPlayHead::getCurrentPosition` → `getPosition()` with optional fields
  (`synth_plugin.cpp`).
- The default `AudioProcessor` constructor now adds a stereo input bus →
  `SynthPlugin` declares its buses explicitly (stereo out only) and implements
  `isBusesLayoutSupported`. `JucePlugin_PreferredChannelConfigurations` was removed.
- Modal loops are off by default since 6.1 → `JUCE_MODAL_LOOPS_PERMITTED=1` for GUI
  targets until the file choosers move to `launchAsync`.
- Default font metrics changed in JUCE 8 → `DefaultLookAndFeel::getDefaultMetricsKind()`
  returns `legacy`.
