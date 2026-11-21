# Shared compile settings for every Modulith target.
# Mirrors the per-exporter settings of the old .jucer projects.

option(MODULITH_USE_INTEL_IPP "Use Intel IPP for FFTs on Windows (requires IPP)" OFF)
option(MODULITH_FAST_MATH "Compile with fast-math (upstream default)" ON)
option(MODULITH_LTO "Enable link-time optimization in release builds" ON)
set(MODULITH_BUILD_DATE "" CACHE STRING "Optional build date 'YYYY MM DD HH MM' shown in the about screen")

# modulith_configure_target(<target> [GUI] [HEADLESS] [EXTRA_INCLUDE_DIRS dirs...])
function(modulith_configure_target target)
  cmake_parse_arguments(ARG "GUI;HEADLESS" "" "EXTRA_INCLUDE_DIRS" ${ARGN})

  juce_generate_juce_header(${target})

  target_include_directories(${target} PRIVATE ${MODULITH_INCLUDE_DIRS} ${ARG_EXTRA_INCLUDE_DIRS})

  target_compile_definitions(${target} PRIVATE
    NO_AUTH=1
    JUCE_WEB_BROWSER=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(${target} PRIVATE
      JUCE_USE_CURL=1
      JUCE_USE_XRANDR=0
      JUCE_DSP_USE_SHARED_FFTW=1
      JUCE_JACK_CLIENT_NAME="Modulith"
      JUCE_ALSA_MIDI_INPUT_NAME="Modulith"
      JUCE_ALSA_MIDI_OUTPUT_NAME="Modulith")
  else()
    target_compile_definitions(${target} PRIVATE JUCE_USE_CURL=0)
  endif()

  if(WIN32)
    target_compile_definitions(${target} PRIVATE
      WINVER=0x0601 _WIN32_WINNT=0x0601 _ENABLE_EXTENDED_ALIGNED_STORAGE)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ARM|arm")
      # MSVC does not define __SSE2__, which poly_values.h uses to pick the SIMD path.
      target_compile_definitions(${target} PRIVATE __SSE2__=1)
    endif()
    if(MODULITH_USE_INTEL_IPP)
      target_compile_definitions(${target} PRIVATE INTEL_IPP=1)
    endif()
  endif()

  if(ARG_GUI)
    # Modal loops are off by default since JUCE 6.1; the file choosers still use the
    # synchronous browseFor* calls. Remove once they move to launchAsync.
    target_compile_definitions(${target} PRIVATE JUCE_OPENGL3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
  endif()
  if(ARG_HEADLESS)
    target_compile_definitions(${target} PRIVATE HEADLESS=1)
  endif()
  if(MODULITH_BUILD_DATE)
    target_compile_definitions(${target} PRIVATE BUILD_DATE=${MODULITH_BUILD_DATE})
  endif()

  if(MSVC)
    if(MODULITH_FAST_MATH)
      target_compile_options(${target} PRIVATE /fp:fast)
    endif()
    target_compile_options(${target} PRIVATE /bigobj)
  else()
    if(MODULITH_FAST_MATH)
      target_compile_options(${target} PRIVATE -ffast-math)
    endif()
    target_compile_options(${target} PRIVATE
      $<$<CONFIG:Release,RelWithDebInfo>:-O3 -funroll-loops>)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm")
      target_compile_options(${target} PRIVATE -march=armv8-a)
      target_compile_definitions(${target} PRIVATE JUCE_OPENGL_ES=1)
    endif()
  endif()

  target_link_libraries(${target} PRIVATE juce::juce_recommended_config_flags)
  if(MODULITH_LTO)
    target_link_libraries(${target} PRIVATE
      $<$<CONFIG:Release>:juce::juce_recommended_lto_flags>)
  endif()
endfunction()
