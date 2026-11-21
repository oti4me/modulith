# ---------------------------------------------------------------------------------------
# modulith_dsp: the synthesis engine as a plain static library (no JUCE). Every final
# target links it through modulith_configure_target().
# ---------------------------------------------------------------------------------------
modulith_add_dsp_library(modulith_dsp
  SOURCES ${MODULITH_DSP_SOURCES}
  INCLUDE_DIRS ${MODULITH_DSP_INCLUDE_DIRS})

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
    ${MODULITH_ENGINE_SOURCES}
    "${MODULITH_SRC}/headless/main.cpp"
    "${MODULITH_SRC}/headless/render_spec.cpp")
  # Golden-audio renders are bit-exact only between identical builds; the fingerprint lets
  # the compare step pick exact or tolerance mode (see src/headless/render_spec.h).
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
    EXTRA_INCLUDE_DIRS "${MODULITH_SRC}/headless" "${MODULITH_SRC}/standalone")
  target_link_libraries(modulith_headless PRIVATE
    modulith_resources
    juce::juce_audio_basics
    juce::juce_audio_formats
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events)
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

  target_sources(modulith_plugin PRIVATE
    ${MODULITH_ENGINE_SOURCES}
    ${MODULITH_INTERFACE_SOURCES}
    ${MODULITH_PLUGIN_SOURCES})
  modulith_configure_target(modulith_plugin GUI
    EXTRA_INCLUDE_DIRS "${MODULITH_SRC}/plugin")
  target_link_libraries(modulith_plugin PRIVATE
    modulith_resources
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_plugin_client
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_opengl)
endif()

# ---------------------------------------------------------------------------------------
# Standalone application (custom app with computer keyboard, CLI options)
# ---------------------------------------------------------------------------------------
if(MODULITH_BUILD_STANDALONE_APP)
  juce_add_gui_app(modulith_app
    PRODUCT_NAME "Modulith"
    COMPANY_NAME "Modulith"
    BUNDLE_ID "io.github.oti4me.modulith.standalone"
    VERSION "${PROJECT_VERSION}"
    DOCUMENT_EXTENSIONS modulith modulithbank modulithtable
    HARDENED_RUNTIME_ENABLED TRUE)

  target_sources(modulith_app PRIVATE
    ${MODULITH_ENGINE_SOURCES}
    ${MODULITH_INTERFACE_SOURCES}
    ${MODULITH_STANDALONE_SOURCES})
  modulith_configure_target(modulith_app GUI
    EXTRA_INCLUDE_DIRS "${MODULITH_SRC}/standalone")
  target_link_libraries(modulith_app PRIVATE
    modulith_resources
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_opengl)
endif()
