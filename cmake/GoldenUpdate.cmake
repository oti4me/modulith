# Regenerates golden-audio baselines (script mode; run through the golden-update target).
#
#   -DHEADLESS=<modulith-headless>  -DCASES_DIR=<tests/golden/cases>  -DBASELINE_DIR=<dir>
#   -DGOLDEN_CASES=<regex>   optional: only cases whose name matches; stale baselines are
#                            pruned only when regenerating everything

foreach(var HEADLESS CASES_DIR BASELINE_DIR)
  if(NOT DEFINED ${var})
    message(FATAL_ERROR "GoldenUpdate.cmake: ${var} is required")
  endif()
endforeach()

file(GLOB case_files "${CASES_DIR}/*.json")
list(SORT case_files)
file(MAKE_DIRECTORY "${BASELINE_DIR}")

set(written 0)
set(failed "")
set(names "")
foreach(case_file IN LISTS case_files)
  get_filename_component(name "${case_file}" NAME_WE)
  list(APPEND names "${name}")
  if(GOLDEN_CASES AND NOT name MATCHES "${GOLDEN_CASES}")
    continue()
  endif()
  execute_process(
    COMMAND "${HEADLESS}" --spec "${case_file}" --write-baseline "${BASELINE_DIR}/${name}.flac"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(result EQUAL 0)
    math(EXPR written "${written} + 1")
  else()
    list(APPEND failed "${name}")
    message(WARNING "${name}: ${output}")
  endif()
endforeach()

if(NOT GOLDEN_CASES)
  file(GLOB existing "${BASELINE_DIR}/*.flac")
  foreach(baseline IN LISTS existing)
    get_filename_component(name "${baseline}" NAME_WE)
    if(NOT name IN_LIST names)
      file(REMOVE "${baseline}" "${BASELINE_DIR}/${name}.json")
      message(STATUS "Removed stale baseline ${name}")
    endif()
  endforeach()
endif()

message(STATUS "Wrote ${written} golden baselines to ${BASELINE_DIR}")
if(failed)
  message(FATAL_ERROR "Failed cases: ${failed}")
endif()
