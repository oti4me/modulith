# JUCE patches

`third_party/JUCE` is **not** a clean JUCE release. It is JUCE 6.0.5 modules with
upstream (pre-fork) patches, plus the 6.0.5 CMake tooling added in S1, plus a few
Modulith patches. Everything here has to be carried forward or replaced during the
JUCE upgrade (stage S2, [02 §B](02-modernization-plan.md#phase-b--juce-upgrade-and-c20)).

## 1. Layout

| Path | Origin |
|------|--------|
| `modules/` | JUCE 6.0.5 modules **with upstream patches** (section 2) |
| `modules/juce_audio_plugin_client/LV2/` | LV2 wrapper added upstream (not part of JUCE 6) |
| `modules/CMakeLists.txt` | Modulith: lists only the vendored modules |
| `CMakeLists.txt`, `LICENSE.md`, `extras/Build/` | Copied unchanged from the JUCE `6.0.5` tag in S1, except the Modulith patches in section 3 |

Modules present in 6.0.5 but not vendored: `juce_analytics`, `juce_blocks_basics`,
`juce_box2d`, `juce_cryptography`, `juce_osc`, `juce_product_unlocking`, `juce_video`.

## 2. Upstream patches to JUCE 6.0.5 modules

[`juce-patches.diff`](juce-patches.diff) is the full unified diff
(`a/` = JUCE 6.0.5 tag, `b/` = vendored), excluding the LV2 wrapper. It covers 39
files, all small (1–33 changed lines each):

| Module | Files (changed lines) |
|--------|-----------------------|
| juce_audio_formats | `codecs/juce_WavAudioFormat.cpp` (25) |
| juce_audio_plugin_client | `VST/juce_VST_Wrapper.cpp` (4), `VST3/juce_VST3_Wrapper.cpp` (6) |
| juce_audio_processors | `processors/juce_AudioProcessorEditor.cpp` (2) |
| juce_audio_utils | `gui/juce_AudioDeviceSelectorComponent.{h,cpp}` (5), `gui/juce_MidiKeyboardComponent.h` (1) |
| juce_core | `native/juce_curl_Network.cpp` (3), `native/juce_mac_SystemStats.mm` (2) |
| juce_dsp | `juce_dsp.cpp` (1), `native/juce_sse_SIMDNativeOps.h` (6) |
| juce_events | `native/juce_mac_MessageManager.mm` (1) |
| juce_gui_basics | `buttons/juce_Button.cpp` (5), `buttons/juce_ShapeButton.{h,cpp}` (8), `components/juce_Component.{h,cpp}` (26), `juce_gui_basics.{h,cpp}` (2), `keyboard/juce_CaretComponent.{h,cpp}` (9), `layout/juce_ComponentBoundsConstrainer.cpp` (17), `lookandfeel/juce_LookAndFeel_V1.{h,cpp}` (8), `lookandfeel/juce_LookAndFeel_V4.cpp` (2), `misc/juce_BubbleComponent.{h,cpp}` (4), `mouse/juce_MouseInputSource.cpp` (2), `native/juce_win32_Windowing.cpp` (2), `widgets/juce_Slider.cpp` (5), `widgets/juce_TextEditor.cpp` (11), `windows/juce_ComponentPeer.cpp` (4), `windows/juce_ResizableWindow.cpp` (4) |
| juce_opengl | `juce_opengl.h` (2), `native/juce_MissingGLDefinitions.h` (8), `native/juce_OpenGLExtensions.h` (8), `native/juce_OpenGL_linux_X11.h` (33), `native/juce_OpenGL_win32.h` (2), `opengl/juce_OpenGLHelpers.cpp` (4) |

**Before S2:** go through the diff and record the purpose of each hunk in this table.
For each one, decide whether it was fixed upstream, must be re-applied, or can be
replaced in our own code.

## 3. Modulith patches

| File | Stage | Why |
|------|-------|-----|
| `extras/Build/juceaide/CMakeLists.txt` | S1 | Pass `CMAKE_OSX_DEPLOYMENT_TARGET` to the nested juceaide build. Without it, juceaide targets the host macOS version, where `CGWindowListCreateImage` is unavailable (obsoleted in macOS 15). |
| `extras/Build/CMake/JUCEUtils.cmake` | S1 | The AU `Rez` step gets its SDK path from `xcrun --show-sdk-path` instead of hard-coded `/Applications/Xcode.app/...` paths, so AU builds work with only the Command Line Tools. |
| `modules/juce_core/native/juce_mac_SystemStats.mm` | S1 | `getOperatingSystemType()` asserted `major == 11`. On macOS 12+ that fires in every debug build and stops the debugger. Relaxed to `major >= 11`. |

## 4. Known limitations with JUCE 6.0.5 on current macOS

- The deployment target must stay **below 15.0** (`CMAKE_OSX_DEPLOYMENT_TARGET`,
  default 10.13), otherwise `juce_mac_Windowing.mm` fails to compile.
- `SystemStats::getOperatingSystemType()` reports macOS 11 on any newer version.
- Runtime log noise on macOS 26+ (`NSAffineTransform` dictionary keys, `linkd` service
  connection messages) comes from old JUCE AppKit code. It is harmless and will go
  away with the JUCE upgrade.
- The upstream LV2 wrapper is not wired into the CMake build (JUCE 6 CMake has no LV2
  format). JUCE 7+ supports LV2 natively.
