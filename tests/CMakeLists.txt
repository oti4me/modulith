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
add_test(NAME ui2_value_entry COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/unused.png" --parse)
set_tests_properties(ui2_value_entry PROPERTIES LABELS "unit")
add_test(NAME ui2_file_drop COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/unused.png" --drop)
set_tests_properties(ui2_file_drop PROPERTIES LABELS "unit")
# The two-tone hardware themes: their theme file round trip, and the page drawn from the copy.
add_test(NAME ui2_theme_steel_deck COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_steel_deck.png" --theme "Steel Deck")
add_test(NAME ui2_theme_modern_metal COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_modern_metal.png" --theme "Modern Metal")
set_tests_properties(ui2_snapshot PROPERTIES LABELS "unit")
add_test(NAME ui2_wavetable_editor COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_wavetable.png" --wavetable)
set_tests_properties(ui2_wavetable_editor PROPERTIES LABELS "unit")
add_test(NAME ui2_shape_browser COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_shapes.png" --shapes)
set_tests_properties(ui2_shape_browser PROPERTIES LABELS "unit")
add_test(NAME ui2_wavetable_browser COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_tables.png" --tables)
set_tests_properties(ui2_wavetable_browser PROPERTIES LABELS "unit")
add_test(NAME ui2_fm6_drawer COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_fm6.png" --fm6 --tall)
set_tests_properties(ui2_fm6_drawer PROPERTIES LABELS "unit" ENVIRONMENT "MODULITH_SNAPSHOT_FM6_TAB=1")
add_test(NAME ui2_fm6_drawer_drive COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_fm6_drive.png" --fm6 --tall)
set_tests_properties(ui2_fm6_drawer_drive PROPERTIES LABELS "unit" ENVIRONMENT "MODULITH_SNAPSHOT_FM6_TAB=1;MODULITH_SNAPSHOT_FM6_DRIVE=1")
add_test(NAME ui2_table_effects COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_tablefx.png" --tablefx)
set_tests_properties(ui2_table_effects PROPERTIES LABELS "unit")
add_test(NAME ui2_fx_window COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_fx.png" --fx)
set_tests_properties(ui2_fx_window PROPERTIES LABELS "unit")
add_test(NAME ui2_airwindows_displays COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_airwindows.png" --play --tall)
set_tests_properties(ui2_airwindows_displays PROPERTIES LABELS "unit" ENVIRONMENT "MODULITH_SNAPSHOT_AIR=Mojo,Block Party,Galactic,ZLowpass,Triple Spread")
add_test(NAME ui2_curve_browser COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_curves.png" --tables)
set_tests_properties(ui2_curve_browser PROPERTIES LABELS "unit" ENVIRONMENT "MODULITH_SNAPSHOT_KIND=curves")
add_test(NAME ui2_filter_browser COMMAND modulith_ui_snapshot "${CMAKE_CURRENT_BINARY_DIR}/ui2_filters.png" --tables)
set_tests_properties(ui2_filter_browser PROPERTIES LABELS "unit" ENVIRONMENT "MODULITH_SNAPSHOT_KIND=filters")
