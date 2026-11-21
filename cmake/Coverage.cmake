# Coverage instrumentation and report target (developer mode only).
#
# Configure with -DMODULITH_COVERAGE=ON (the ci-coverage preset does this), run the tests,
# then `cmake --build <dir> --target coverage` writes build/<dir>/coverage/index.html.

option(MODULITH_COVERAGE "Instrument Modulith targets for code coverage (GCC/Clang)" OFF)

if(NOT MODULITH_COVERAGE)
  return()
endif()

if(MSVC)
  message(WARNING "MODULITH_COVERAGE is not supported with MSVC; ignoring")
  return()
endif()

# modulith_configure_target() adds these flags to every project target.
set(MODULITH_COVERAGE_FLAGS --coverage -O0 -g CACHE INTERNAL "")

find_program(MODULITH_GCOVR gcovr)
if(MODULITH_GCOVR)
  add_custom_target(coverage
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PROJECT_BINARY_DIR}/coverage"
    COMMAND "${MODULITH_GCOVR}" --root "${PROJECT_SOURCE_DIR}"
            --filter "${PROJECT_SOURCE_DIR}/src/" --filter "${PROJECT_SOURCE_DIR}/tests/"
            --html-details "${PROJECT_BINARY_DIR}/coverage/index.html"
            --xml "${PROJECT_BINARY_DIR}/coverage/coverage.xml"
            --print-summary "${PROJECT_BINARY_DIR}"
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
    COMMENT "Writing coverage report to coverage/index.html"
    VERBATIM)
else()
  add_custom_target(coverage
    COMMAND "${CMAKE_COMMAND}" -E echo "gcovr not found; install it with `pip install gcovr`"
    COMMAND "${CMAKE_COMMAND}" -E false
    VERBATIM)
endif()
