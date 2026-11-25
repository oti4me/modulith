# Libraries, lowest layer first. Each may include headers only from itself and the layers
# below it (dsp <- engine <- ui <- apps); the layering CTest test checks this.
add_subdirectory(dsp)     # modulith_dsp: static library, no JUCE
add_subdirectory(engine)  # modulith_engine: INTERFACE (JUCE shared-code pattern)
add_subdirectory(ui2)     # modulith_ui2: INTERFACE, the engine v2 editor

set(MODULITH_APPS "${MODULITH_SRC}/apps")

# ---------------------------------------------------------------------------------------
# Headless renderer (command line): renders presets to audio files. Basis for the
# golden-audio test suite (docs/03-testing-strategy.md).
# ---------------------------------------------------------------------------------------
if(MODULITH_BUILD_HEADLESS)
  juce_add_console_app(modulith_headless
    PRODUCT_NAME "Modulith"
    COMPANY_NAME "Modulith"
    BUNDLE_ID "io.github.oti4me.modulith.headless"
    VERSION "${PROJECT_VERSION}")
  set_target_properties(modulith_headless PROPERTIES OUTPUT_NAME "modulith-headless")

  target_sources(modulith_headless PRIVATE
    "${MODULITH_APPS}/headless/main.cpp"
    "${MODULITH_APPS}/headless/render_spec.cpp"
    "${MODULITH_APPS}/headless/audition.cpp")
  # Golden-audio renders are bit-exact only between identical builds; the fingerprint lets
  # the compare step pick exact or tolerance mode (see src/apps/headless/render_spec.h).
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _config_upper)
  string(MD5 _flags_hash "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${_config_upper}} ${CMAKE_OSX_ARCHITECTURES}")
  string(SUBSTRING "${_flags_hash}" 0 8 _flags_hash)
  set(_lto OFF)
  if(MODULITH_LTO)
    set(_lto "$<IF:$<CONFIG:Release>,ON,OFF>")
  endif()
  target_compile_definitions(modulith_headless PRIVATE
    "MODULITH_BUILD_FINGERPRINT=\"${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR} ${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION} $<CONFIG> lto=${_lto} fast-math=${MODULITH_FAST_MATH} flags=${_flags_hash}\"")

  modulith_configure_target(modulith_headless HEADLESS
    EXTRA_INCLUDE_DIRS "${MODULITH_APPS}/headless")
  target_link_libraries(modulith_headless PRIVATE modulith_engine)
endif()

# ---------------------------------------------------------------------------------------
# Plugin: VST3 / AU / Standalone (JUCE wrapper)
# ---------------------------------------------------------------------------------------
if(MODULITH_BUILD_PLUGIN)
  set(MODULITH_PLUGIN_FORMATS VST3 Standalone)
  if(APPLE)
    list(APPEND MODULITH_PLUGIN_FORMATS AU)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND MODULITH_PLUGIN_FORMATS LV2)
  endif()

  juce_add_plugin(modulith_plugin
    PRODUCT_NAME "Modulith"
    COMPANY_NAME "Modulith"
    COMPANY_WEBSITE "https://github.com/oti4me/modulith"
    COMPANY_COPYRIGHT "Copyright 2013-2019 Matt Tytel, 2026 Modulith contributors. GPLv3."
    BUNDLE_ID "io.github.oti4me.modulith"
    VERSION "${PROJECT_VERSION}"
    PLUGIN_MANUFACTURER_CODE Mdlt
    PLUGIN_CODE Mlth
    AU_EXPORT_PREFIX modulith
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    LV2URI "https://github.com/oti4me/modulith"
    VST3_CATEGORIES Instrument Synth
    FORMATS ${MODULITH_PLUGIN_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    HARDENED_RUNTIME_ENABLED TRUE
    COPY_PLUGIN_AFTER_BUILD ${MODULITH_COPY_PLUGIN_AFTER_BUILD})

  # Engine v2 (docs/07-engine-v2.md): the processor drives the engine host; the editor is
  # the generated Phase Plant style UI (src/ui2).
  target_sources(modulith_plugin PRIVATE
    "${MODULITH_APPS}/plugin/modulith_editor.cpp"
    "${MODULITH_APPS}/plugin/modulith_processor.cpp")
  if(APPLE)
    target_sources(modulith_plugin PRIVATE "${MODULITH_APPS}/plugin/mac_window.mm")
    set_source_files_properties("${MODULITH_APPS}/plugin/mac_window.mm" PROPERTIES COMPILE_FLAGS "-fobjc-arc")
  endif()
  modulith_configure_target(modulith_plugin GUI
    EXTRA_INCLUDE_DIRS "${MODULITH_APPS}/plugin")
  target_link_libraries(modulith_plugin PRIVATE modulith_ui2 juce::juce_audio_plugin_client)

  # Modulith FX: the same processor and editor built as an effect (MODULITH_FX=1): the lanes,
  # the master and the modulators that need no notes, on the plugin's input.
  juce_add_plugin(modulith_fx
    PRODUCT_NAME "Modulith FX"
    COMPANY_NAME "Modulith"
    COMPANY_WEBSITE "https://github.com/oti4me/modulith"
    COMPANY_COPYRIGHT "Copyright 2013-2019 Matt Tytel, 2026 Modulith contributors. GPLv3."
    BUNDLE_ID "io.github.oti4me.modulith.fx"
    VERSION "${PROJECT_VERSION}"
    PLUGIN_MANUFACTURER_CODE Mdlt
    PLUGIN_CODE MlFx
    AU_EXPORT_PREFIX modulithfx
    AU_MAIN_TYPE kAudioUnitType_Effect
    LV2URI "https://github.com/oti4me/modulith/fx"
    VST3_CATEGORIES Fx
    FORMATS ${MODULITH_PLUGIN_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    HARDENED_RUNTIME_ENABLED TRUE
    COPY_PLUGIN_AFTER_BUILD ${MODULITH_COPY_PLUGIN_AFTER_BUILD})
  target_sources(modulith_fx PRIVATE
    "${MODULITH_APPS}/plugin/modulith_editor.cpp"
    "${MODULITH_APPS}/plugin/modulith_processor.cpp")
  if(APPLE)
    target_sources(modulith_fx PRIVATE "${MODULITH_APPS}/plugin/mac_window.mm")
  endif()
  target_compile_definitions(modulith_fx PRIVATE MODULITH_FX=1)
  modulith_configure_target(modulith_fx GUI
    EXTRA_INCLUDE_DIRS "${MODULITH_APPS}/plugin")
  target_link_libraries(modulith_fx PRIVATE modulith_ui2 juce::juce_audio_plugin_client)
endif()

