# Legacy JUCE UnitTest suites (synthesis, interface, stress), run through CTest.
juce_add_console_app(modulith_tests
  PRODUCT_NAME "ModulithTests"
  COMPANY_NAME "Modulith"
  BUNDLE_ID "io.github.oti4me.modulith.tests"
  VERSION "${PROJECT_VERSION}")

target_sources(modulith_tests PRIVATE
  ${MODULITH_ENGINE_SOURCES}
  ${MODULITH_INTERFACE_SOURCES}
  "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/interface_tests.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/stress_tests.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/synthesis_tests.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/common/wav_clm_chunk_test.cpp")

if(APPLE)
  target_sources(modulith_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/interface/periodic_events.mm")
else()
  target_sources(modulith_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/interface/periodic_events.cpp")
endif()

modulith_configure_target(modulith_tests GUI
  EXTRA_INCLUDE_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/synthesis"
    "${MODULITH_SRC}/standalone")
target_compile_definitions(modulith_tests PRIVATE NO_TEXT_ENTRY=1)

target_link_libraries(modulith_tests PRIVATE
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

add_test(NAME modulith_unit_tests COMMAND modulith_tests)
set_tests_properties(modulith_unit_tests PROPERTIES LABELS "unit")

add_subdirectory(golden)

# JUCE-free DSP tests (Catch2): link only modulith_dsp.
include(Dependencies)
include(Catch)
add_executable(modulith_dsp_tests "${CMAKE_CURRENT_SOURCE_DIR}/dsp/dsp_tests.cpp")
target_link_libraries(modulith_dsp_tests PRIVATE modulith_dsp Catch2::Catch2WithMain)
catch_discover_tests(modulith_dsp_tests TEST_PREFIX "dsp." PROPERTIES LABELS "dsp")
