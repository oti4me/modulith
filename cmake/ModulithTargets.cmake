# Shared compile settings for every Modulith target.
# Mirrors the per-exporter settings of the old .jucer projects.

option(MODULITH_USE_INTEL_IPP "Use Intel IPP for FFTs on Windows (requires IPP)" OFF)
option(MODULITH_FAST_MATH "Compile with fast-math (upstream default)" ON)
option(MODULITH_LTO "Enable link-time optimization in release builds" ON)
option(MODULITH_PROFILE "Time every processor (modulith-headless --profile); see docs/profiling.md" OFF)
option(MODULITH_TRACY "Tracy profiler zones and frame marks (fetches Tracy); see docs/profiling.md" OFF)
option(MODULITH_PRECOMPILED_HEADERS "Precompile the layer JUCE header (juce_ui.h / juce_engine.h) for project sources" ON)

# Precompile the layer JUCE header for Modulith's own sources. JUCE's module translation
# units must not see it (they would fail with "Incorrect use of JUCE cpp file"), so they are
# skipped.
function(modulith_use_juce_pch target header)
  target_precompile_headers(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${header}>")

  # JUCE module compile units sit at the top level of each module directory and are added
  # to the target later (through the module link), so mark them by path.
  file(GLOB juce_module_units
    "${PROJECT_SOURCE_DIR}/third_party/JUCE/modules/*/*.cpp"
    "${PROJECT_SOURCE_DIR}/third_party/JUCE/modules/*/*.c"
    "${PROJECT_SOURCE_DIR}/third_party/JUCE/modules/*/*.mm")
  set_source_files_properties(${juce_module_units} TARGET_DIRECTORY ${target}
                              PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
endfunction()

# Compile settings shared by JUCE and non-JUCE targets: fast-math, optimization, SIMD
# defines, coverage and LTO. Kept identical for both so DSP code generates the same
# instructions whether or not it is compiled inside a JUCE target.
function(_modulith_common_compile_settings target)
  if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ARM|arm")
    # MSVC does not define __SSE2__, which poly_values.h uses to pick the SIMD path.
    target_compile_definitions(${target} PRIVATE __SSE2__=1)
  endif()
  if(WIN32 AND MODULITH_USE_INTEL_IPP)
    target_compile_definitions(${target} PRIVATE INTEL_IPP=1)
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
    endif()
  endif()

  modulith_enable_base_warnings(${target})
  if(MODULITH_COVERAGE_FLAGS)
    target_compile_options(${target} PRIVATE ${MODULITH_COVERAGE_FLAGS})
    target_link_options(${target} PRIVATE --coverage)
  endif()

  target_link_libraries(${target} PRIVATE juce::juce_recommended_config_flags)
  if(MODULITH_LTO)
    target_link_libraries(${target} PRIVATE
      $<$<CONFIG:Release>:juce::juce_recommended_lto_flags>)
  endif()
endfunction()

# modulith_add_dsp_library(<target> SOURCES ... INCLUDE_DIRS ...)
# A plain static library: no JUCE modules, no JuceHeader.h. Linked by every final target.
function(modulith_add_dsp_library target)
  cmake_parse_arguments(ARG "" "" "SOURCES;INCLUDE_DIRS" ${ARGN})
  add_library(${target} STATIC ${ARG_SOURCES})
  target_include_directories(${target} PUBLIC ${ARG_INCLUDE_DIRS})
  target_compile_features(${target} PUBLIC cxx_std_20)
  set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF)
  # The same configuration defines JUCE gives its targets (MODULITH_ASSERT and the leak
  # detector key off DEBUG).
  # PUBLIC because they change class layout (leak detector members, SIMD types): every
  # consumer must see the same values.
  target_compile_definitions(${target} PUBLIC
    $<IF:$<CONFIG:Debug>,DEBUG=1 _DEBUG=1,NDEBUG=1 _NDEBUG=1>)
  if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ARM|arm")
    target_compile_definitions(${target} PUBLIC __SSE2__=1)
  endif()
  if(APPLE)
    target_link_libraries(${target} PUBLIC "-framework Accelerate")
  endif()
  if(MODULITH_PROFILE)
    target_compile_definitions(${target} PUBLIC MODULITH_PROFILE=1)
  endif()
  if(MODULITH_TRACY)
    include(FetchContent)
    FetchContent_Declare(tracy
      GIT_REPOSITORY https://github.com/wolfpld/tracy.git
      GIT_TAG 05cceee0df3b8d7c6fa87e9638af311dbabc63cb # v0.13.1
      GIT_SHALLOW FALSE
      SYSTEM)
    FetchContent_MakeAvailable(tracy)
    target_compile_definitions(${target} PUBLIC MODULITH_TRACY=1)
    target_link_libraries(${target} PUBLIC Tracy::TracyClient)
  endif()
  _modulith_common_compile_settings(${target})
endfunction()

# modulith_configure_target(<target> [GUI] [HEADLESS] [EXTRA_INCLUDE_DIRS dirs...])
# Settings for a final JUCE target (app, plugin, tests). Code comes from linking
# modulith_engine (headless) or modulith_ui (everything with an editor).
function(modulith_configure_target target)
  cmake_parse_arguments(ARG "GUI;HEADLESS" "" "EXTRA_INCLUDE_DIRS" ${ARGN})

  # ProjectInfo (src/engine/juce_engine.h): per-target product name, shared version. This
  # replaces the JuceHeader.h that juce_generate_juce_header() generated (S6/F4).
  math(EXPR _version_number
       "(${PROJECT_VERSION_MAJOR} << 16) | (${PROJECT_VERSION_MINOR} << 8) | ${PROJECT_VERSION_PATCH}"
       OUTPUT_FORMAT HEXADECIMAL)
  target_compile_definitions(${target} PRIVATE
    "MODULITH_PROJECT_NAME=\"$<TARGET_PROPERTY:${target},JUCE_PRODUCT_NAME>\""
    "MODULITH_VERSION_STRING=\"${PROJECT_VERSION}\""
    "MODULITH_VERSION_NUMBER=${_version_number}")

  target_include_directories(${target} PRIVATE ${ARG_EXTRA_INCLUDE_DIRS})

  # No networking: Modulith never makes web requests (S3 removed downloads and online
  # services), so JUCE's curl and web-browser backends stay off on every platform.
  target_compile_definitions(${target} PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(${target} PRIVATE
      JUCE_USE_XRANDR=0
      JUCE_DSP_USE_SHARED_FFTW=1
      JUCE_JACK_CLIENT_NAME="Modulith"
      JUCE_ALSA_MIDI_INPUT_NAME="Modulith"
      JUCE_ALSA_MIDI_OUTPUT_NAME="Modulith")
  endif()

  if(WIN32)
    # Windows 10, the oldest JUCE 9 supports (its DirectWrite text needs the Windows 10 API).
    target_compile_definitions(${target} PRIVATE
      WINVER=0x0A00 _WIN32_WINNT=0x0A00 _ENABLE_EXTENDED_ALIGNED_STORAGE)
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm")
    target_compile_definitions(${target} PRIVATE JUCE_OPENGL_ES=1)
  endif()

  if(ARG_GUI)
    # Modal loops are off by default since JUCE 6.1; the file choosers still use the
    # synchronous browseFor* calls. Remove once they move to launchAsync.
    target_compile_definitions(${target} PRIVATE JUCE_OPENGL3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
  endif()
  if(ARG_HEADLESS)
    target_compile_definitions(${target} PRIVATE HEADLESS=1)
  endif()

  _modulith_common_compile_settings(${target})
  if(MODULITH_PRECOMPILED_HEADERS)
    if(ARG_GUI)
      modulith_use_juce_pch(${target} "${MODULITH_SRC}/ui2/juce_ui.h")
    else()
      modulith_use_juce_pch(${target} "${MODULITH_SRC}/engine/juce_engine.h")
    endif()
  endif()
endfunction()
