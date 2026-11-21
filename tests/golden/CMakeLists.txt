# Golden-audio and patch round-trip tests on engine v2. See docs/03-testing-strategy.md and
# docs/07-engine-v2.md (E4). Baselines are per platform: bit-exact when built like the
# baseline, otherwise within tolerance; skipped (exit 77) when the platform has none yet.

if(NOT TARGET modulith_headless)
  message(STATUS "Golden-audio tests skipped: MODULITH_BUILD_HEADLESS is OFF")
  return()
endif()

# Baselines are per platform: floating-point results differ between instruction sets and
# compilers (fast-math is on), so each platform is compared against its own renders.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _golden_arch)
if(_golden_arch MATCHES "^(amd64|x86_64|x64)$")
  set(_golden_arch "x86_64")
elseif(_golden_arch MATCHES "^(aarch64|arm64)$")
  set(_golden_arch "arm64")
endif()
string(TOLOWER "${CMAKE_SYSTEM_NAME}-${_golden_arch}" MODULITH_GOLDEN_PLATFORM)

set(MODULITH_GOLDEN_MODE "auto" CACHE STRING
    "golden3.* compare mode: auto (exact for the baseline's own build, else tolerance), exact, tolerance")
set_property(CACHE MODULITH_GOLDEN_MODE PROPERTY STRINGS auto exact tolerance)
set(GOLDEN_CASES "" CACHE STRING "Regex limiting which cases golden-update-v3 regenerates (empty: all)")

# Engine v2 (docs/07-engine-v2.md): format 3 patches rendered through the v2 engine host.
#   golden3.<case>     compare with baseline_v3/<platform>/<case>.flac
#   roundtrip3.<case>  format 3 save -> load -> save is lossless and renders identically
#   rtcheck3.<case>    (rtsan preset) the v2 host audio path is real-time safe
# Regenerate with: cmake --build --preset <preset> --target golden-update-v3
set(MODULITH_GOLDEN_V3_BASELINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/baseline_v3/${MODULITH_GOLDEN_PLATFORM}"
    CACHE PATH "Engine v2 golden-audio baselines")
file(GLOB MODULITH_GOLDEN_V3_CASES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cases_v3/*.json")
foreach(case_file IN LISTS MODULITH_GOLDEN_V3_CASES)
  get_filename_component(case_name "${case_file}" NAME_WE)
  add_test(NAME golden3.${case_name}
           COMMAND modulith_headless --spec "${case_file}"
                   --compare "${MODULITH_GOLDEN_V3_BASELINE_DIR}/${case_name}.flac"
                   --compare-mode ${MODULITH_GOLDEN_MODE})
  set_tests_properties(golden3.${case_name} PROPERTIES LABELS "golden" SKIP_RETURN_CODE 77 TIMEOUT 300)
  add_test(NAME roundtrip3.${case_name} COMMAND modulith_headless --spec "${case_file}" --roundtrip)
  set_tests_properties(roundtrip3.${case_name} PROPERTIES LABELS "roundtrip" TIMEOUT 300)
  if(CMAKE_CXX_FLAGS MATCHES "fsanitize=realtime")
    add_test(NAME rtcheck3.${case_name} COMMAND modulith_headless --spec "${case_file}" --rt-check)
    set_tests_properties(rtcheck3.${case_name} PROPERTIES LABELS "realtime" TIMEOUT 300)
  endif()
endforeach()

add_custom_target(golden-update-v3
  COMMAND "${CMAKE_COMMAND}"
          "-DHEADLESS=$<TARGET_FILE:modulith_headless>"
          "-DCASES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/cases_v3"
          "-DBASELINE_DIR=${MODULITH_GOLDEN_V3_BASELINE_DIR}"
          "-DGOLDEN_CASES=${GOLDEN_CASES}"
          -P "${PROJECT_SOURCE_DIR}/cmake/GoldenUpdate.cmake"
  DEPENDS modulith_headless
  COMMENT "Regenerating engine v2 golden-audio baselines for ${MODULITH_GOLDEN_PLATFORM}"
  USES_TERMINAL
  VERBATIM)

