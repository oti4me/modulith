# Developer mode: everything that is only useful while working on Modulith.
#
# Enabled by the debug/release/CI presets. Packaging builds (`package` preset) leave it off,
# so they only build the product and never fetch or build test dependencies.
#
#   format-check / format-fix   clang-format over src/ and tests/ (cmake/Lint.cmake)
#   spell-check  / spell-fix    codespell (cmake/Spell.cmake)
#   coverage                    gcovr/llvm-cov report when MODULITH_COVERAGE=ON

set(MODULITH_LINT_DIRS "src;tests;cmake")

find_program(MODULITH_CLANG_FORMAT NAMES clang-format clang-format-22 clang-format-21 clang-format-20
             clang-format-19 clang-format-18 HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin)
set(MODULITH_CLANG_FORMAT_COMMAND "${MODULITH_CLANG_FORMAT}")
if(NOT MODULITH_CLANG_FORMAT)
  set(MODULITH_CLANG_FORMAT_COMMAND clang-format)
endif()

add_custom_target(format-check
  COMMAND "${CMAKE_COMMAND}" "-DFORMAT_COMMAND=${MODULITH_CLANG_FORMAT_COMMAND}"
          "-DPATTERNS=${MODULITH_LINT_DIRS}" -P "${PROJECT_SOURCE_DIR}/cmake/Lint.cmake"
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
  COMMENT "Checking formatting"
  VERBATIM)

add_custom_target(format-fix
  COMMAND "${CMAKE_COMMAND}" "-DFORMAT_COMMAND=${MODULITH_CLANG_FORMAT_COMMAND}" -DFIX=YES
          "-DPATTERNS=${MODULITH_LINT_DIRS}" -P "${PROJECT_SOURCE_DIR}/cmake/Lint.cmake"
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
  COMMENT "Fixing formatting"
  VERBATIM)

add_custom_target(spell-check
  COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_SOURCE_DIR}/cmake/Spell.cmake"
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
  COMMENT "Checking spelling"
  VERBATIM)

add_custom_target(spell-fix
  COMMAND "${CMAKE_COMMAND}" -DFIX=YES -P "${PROJECT_SOURCE_DIR}/cmake/Spell.cmake"
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
  COMMENT "Fixing spelling"
  VERBATIM)

include(Coverage)
