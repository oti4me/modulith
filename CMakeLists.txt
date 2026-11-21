cmake_minimum_required(VERSION 3.22)

# Must be set before project(). Current Apple toolchains (SDK 27) require >= 12.0.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

# Version stays at the upstream value for now: presets store `synth_version` and the
# migration code compares against it. Changing it is tracked in docs/decisions.md.
project(Modulith VERSION 1.0.6 LANGUAGES C CXX)

if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(MODULITH_BUILD_PLUGIN "Build the VST3/AU/Standalone plugin" ON)
option(MODULITH_BUILD_STANDALONE_APP "Build the legacy standalone application on the old engine (src/apps/standalone); the plugin's Standalone format is the engine v2 app" OFF)
option(MODULITH_BUILD_HEADLESS "Build the headless command-line renderer" ON)
option(MODULITH_BUILD_TESTS "Build the unit tests (developer mode only)" ON)
option(MODULITH_DEVELOPER_MODE "Enable developer targets: tests, format/spell checks, coverage" OFF)
option(MODULITH_USE_CCACHE "Use ccache/sccache as compiler launcher when available" ON)
option(MODULITH_COPY_PLUGIN_AFTER_BUILD
       "Copy VST3/AU/LV2 into the user plugin folders after every build (for DAW testing)" OFF)

if(MODULITH_USE_CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  find_program(MODULITH_CCACHE NAMES ccache sccache)
  if(MODULITH_CCACHE)
    foreach(lang C CXX OBJC OBJCXX)
      set(CMAKE_${lang}_COMPILER_LAUNCHER "${MODULITH_CCACHE}")
    endforeach()
    message(STATUS "Using compiler launcher: ${MODULITH_CCACHE}")
  endif()
endif()

include(CompilerWarnings)
if(MODULITH_DEVELOPER_MODE)
  include(DevMode)
endif()
include(ModulithTargets)

# JUCE 9.0.6, unmodified, as a git submodule (see docs/juce-upgrade.md).
# Run `git submodule update --init --depth 1` after cloning.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE submodule missing: run `git submodule update --init --depth 1`")
endif()
add_subdirectory(third_party/JUCE EXCLUDE_FROM_ALL)

include(ModulithSources)

set(MODULITH_TESTS_ENABLED OFF)
if(MODULITH_DEVELOPER_MODE AND MODULITH_BUILD_TESTS)
  set(MODULITH_TESTS_ENABLED ON)
  enable_testing()
endif()

add_subdirectory(src)

if(MODULITH_TESTS_ENABLED)
  include(Dependencies)  # Catch2, Google Benchmark (FetchContent, pinned; D-011)
  add_subdirectory(tests)
  add_subdirectory(benchmarks/micro)
endif()

if(PROJECT_IS_TOP_LEVEL)
  include(ModulithInstall)
endif()
