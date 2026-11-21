# Warning sets, applied per target (never through CMAKE_CXX_FLAGS, which would also hit
# JUCE's module sources and the inherited code).
#
#   modulith_enable_base_warnings(<target>)              legacy targets (current apps/tests)
#   modulith_enable_strict_warnings(<target> [WERROR])   new libraries (modulith_dsp, ...)
#
# Both apply only to C++/Objective-C++ sources compiled for the target.

# Base set for the inherited code: compiler defaults only. Measured in S4, -Wall on the
# legacy targets produces ~7,900 warnings (missing-braces, unused-function,
# overloaded-virtual, plus third-party header noise), which would hide new problems.
# Tighten this as the code is cleaned up in S6.
set(MODULITH_BASE_WARNINGS_GCC_CLANG "")
set(MODULITH_BASE_WARNINGS_MSVC "")

set(MODULITH_STRICT_WARNINGS_GCC_CLANG
  -Wall -Wextra -Wpedantic
  -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion
  -Wold-style-cast -Wcast-align -Wcast-qual
  -Wnon-virtual-dtor -Woverloaded-virtual
  -Wnull-dereference -Wimplicit-fallthrough
  -Wformat=2 -Wundef -Wunused -Wextra-semi)

set(MODULITH_STRICT_WARNINGS_MSVC
  /W4 /permissive- /w14242 /w14254 /w14263 /w14265 /w14287 /w14296 /w14311
  /w14545 /w14546 /w14547 /w14549 /w14555 /w14619 /w14640 /w14826 /w14905 /w14906 /w14928)

function(_modulith_warning_options out_var gcc_clang_list msvc_list werror)
  if(MSVC)
    set(options ${${msvc_list}})
    if(werror)
      list(APPEND options /WX)
    endif()
  else()
    set(options ${${gcc_clang_list}})
    if(werror)
      list(APPEND options -Werror)
    endif()
  endif()
  set(${out_var} ${options} PARENT_SCOPE)
endfunction()

function(modulith_enable_base_warnings target)
  _modulith_warning_options(options MODULITH_BASE_WARNINGS_GCC_CLANG MODULITH_BASE_WARNINGS_MSVC FALSE)
  if(options)
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:${options}>")
  endif()
endfunction()

function(modulith_enable_strict_warnings target)
  cmake_parse_arguments(ARG "WERROR" "" "" ${ARGN})
  _modulith_warning_options(options MODULITH_STRICT_WARNINGS_GCC_CLANG MODULITH_STRICT_WARNINGS_MSVC "${ARG_WERROR}")
  target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:${options}>")
endfunction()
