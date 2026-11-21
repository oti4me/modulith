# codespell check/fix, configured by .codespellrc:
#
#   cmake -P cmake/Spell.cmake               # check
#   cmake -D FIX=YES -P cmake/Spell.cmake    # write fixes (interactive choices are skipped)
#
# Install codespell with `pip install codespell` (or `brew install codespell`).

cmake_minimum_required(VERSION 3.22)

if(NOT DEFINED SPELL_COMMAND)
  set(SPELL_COMMAND codespell)
endif()

find_program(spell_program "${SPELL_COMMAND}")
if(NOT spell_program)
  message(FATAL_ERROR "codespell not found; install it with `pip install codespell`")
endif()

set(args "")
if(FIX)
  list(APPEND args --write-changes)
endif()

execute_process(COMMAND "${spell_program}" ${args} RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Spelling errors found (run `cmake --build <dir> --target spell-fix` "
                      "or add intentional words to .codespellrc)")
endif()
message(STATUS "Spelling OK")
