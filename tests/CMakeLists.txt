# Legacy JUCE UnitTest suites (synthesis, interface, stress), run through CTest.
juce_add_console_app(modulith_tests
  PRODUCT_NAME "ModulithTests"
  COMPANY_NAME "Modulith"
  BUNDLE_ID "io.github.oti4me.modulith.tests"
  VERSION "${PROJECT_VERSION}")

target_sources(modulith_tests PRIVATE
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
    "${CMAKE_CURRENT_SOURCE_DIR}/synthesis")
target_compile_definitions(modulith_tests PRIVATE NO_TEXT_ENTRY=1)

target_link_libraries(modulith_tests PRIVATE modulith_ui)

add_test(NAME modulith_unit_tests COMMAND modulith_tests)
set_tests_properties(modulith_unit_tests PROPERTIES LABELS "unit")

add_subdirectory(golden)

# Library layering (dsp <- engine <- ui <- apps), see cmake/CheckLayering.cmake.
add_test(NAME layering COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_SOURCE_DIR}/cmake/CheckLayering.cmake")
set_tests_properties(layering PROPERTIES LABELS "lint")

# JUCE-free DSP tests (Catch2): link only modulith_dsp.
include(Catch)
add_executable(modulith_dsp_tests
  "${CMAKE_CURRENT_SOURCE_DIR}/dsp/dsp_tests.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/dsp/graph_test_nodes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/dsp/graph_tests.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/dsp/graph_node_tests.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/dsp/graph_voice_tests.cpp")
target_link_libraries(modulith_dsp_tests PRIVATE modulith_dsp Catch2::Catch2WithMain)
catch_discover_tests(modulith_dsp_tests TEST_PREFIX "dsp." PROPERTIES LABELS "dsp")

# Engine v2 audio path under RealtimeSanitizer (rtsan preset): GraphEngine::process is
# nonblocking, so any allocation, lock or blocking call in it aborts. A plain executable,
# because Catch2's <random> use does not compile with the rtsan toolchain.
add_executable(modulith_graph_rtcheck
  "${CMAKE_CURRENT_SOURCE_DIR}/dsp/graph_rtcheck.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/dsp/graph_test_nodes.cpp")
target_link_libraries(modulith_graph_rtcheck PRIVATE modulith_dsp)
add_test(NAME graph_rtcheck COMMAND modulith_graph_rtcheck)
if(CMAKE_CXX_FLAGS MATCHES "fsanitize=realtime")
  set_tests_properties(graph_rtcheck PROPERTIES LABELS "realtime" TIMEOUT 300)
else()
  set_tests_properties(graph_rtcheck PROPERTIES LABELS "dsp")
endif()

# Engine tests (Catch2): link modulith_engine, so they are a JUCE console app.
juce_add_console_app(modulith_engine_tests
  PRODUCT_NAME "ModulithEngineTests"
  COMPANY_NAME "Modulith"
  BUNDLE_ID "io.github.oti4me.modulith.enginetests"
  VERSION "${PROJECT_VERSION}")
target_sources(modulith_engine_tests PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/legacy_migration.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/preset_migrations_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/legacy_files_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/effect_rack_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/automation_slots_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/patch_model_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/generators_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/modulators_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/lanes_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/undo_test.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/patch_v3_test.cpp")
modulith_configure_target(modulith_engine_tests HEADLESS EXTRA_INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/engine")
target_link_libraries(modulith_engine_tests PRIVATE modulith_engine Catch2::Catch2WithMain)
catch_discover_tests(modulith_engine_tests TEST_PREFIX "engine." PROPERTIES LABELS "engine")

# Engine v2 CPU benchmark (not a test): the stress_classic patch as a v2 graph.
add_executable(modulith_graph_bench "${CMAKE_CURRENT_SOURCE_DIR}/dsp/graph_bench.cpp")
target_link_libraries(modulith_graph_bench PRIVATE modulith_dsp)

# Engine v2 editor: off-screen snapshot tool and smoke test (builds and paints every panel).
juce_add_console_app(modulith_ui_snapshot
  PRODUCT_NAME "modulith-ui-snapshot"
  COMPANY_NAME "Modulith"
  BUNDLE_ID "io.github.oti4me.modulith.uisnapshot"
  VERSION "${PROJECT_VERSION}")
target_sources(modulith_ui_snapshot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ui2/ui_snapshot.cpp")
modulith_configure_target(modulith_ui_snapshot GUI)
target_link_libraries(modulith_ui_snapshot PRIVATE modulith_ui2)
add_test(NAME ui2_snapshot COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_snapshot.png")
set_tests_properties(ui2_snapshot PROPERTIES LABELS "unit")
