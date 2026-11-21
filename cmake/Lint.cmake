# clang-format check/fix, run as a script so developers and CI do exactly the same thing:
#
#   cmake -P cmake/Lint.cmake                    # check, non-zero exit on differences
#   cmake -D FIX=YES -P cmake/Lint.cmake         # rewrite files in place
#
# Files listed in .clang-format-ignore are skipped by clang-format itself (needs 18+).

cmake_minimum_required(VERSION 3.22)

if(NOT DEFINED FORMAT_COMMAND)
  set(FORMAT_COMMAND clang-format)
endif()
if(NOT DEFINED PATTERNS)
  set(PATTERNS "src;tests")
endif()

execute_process(COMMAND "${FORMAT_COMMAND}" --version
                OUTPUT_VARIABLE version_output RESULT_VARIABLE version_result
                OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT version_result EQUAL 0)
  message(FATAL_ERROR "clang-format not found (FORMAT_COMMAND=${FORMAT_COMMAND})")
endif()
string(REGEX MATCH "version ([0-9]+)" _ "${version_output}")
if(CMAKE_MATCH_1 AND CMAKE_MATCH_1 LESS 18)
  message(FATAL_ERROR "clang-format 18 or newer is required, found: ${version_output}")
endif()

set(files "")
foreach(dir IN LISTS PATTERNS)
  file(GLOB_RECURSE found "${dir}/*.cpp" "${dir}/*.h" "${dir}/*.mm")
  list(APPEND files ${found})
endforeach()
list(SORT files)

if(FIX)
  set(flag -i)
else()
  set(flag --dry-run --Werror)
endif()

set(failed "")
foreach(file IN LISTS files)
  execute_process(COMMAND "${FORMAT_COMMAND}" --style=file ${flag} "${file}"
                  RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE errors)
  if(NOT result EQUAL 0)
    list(APPEND failed "${file}")
  endif()
endforeach()

list(LENGTH files total)
if(failed)
  list(LENGTH failed count)
  string(REPLACE ";" "\n  " failed_text "${failed}")
  message(FATAL_ERROR "${count} of ${total} files need formatting "
                      "(run `cmake --build <dir> --target format-fix`):\n  ${failed_text}")
endif()
message(STATUS "Formatting OK (${total} files checked)")
