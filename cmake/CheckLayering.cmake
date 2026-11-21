# Enforces the library layering (S6/F1): a file may include headers only from its own layer
# and the layers below it.
#
#   dsp (src/dsp) <- engine (src/engine) <- ui (src/ui), ui2 (src/ui2) <- apps (src/apps)
#
#   cmake -P cmake/CheckLayering.cmake        (also the `layering` CTest test and CI lint)
#
# Includes are matched by file name, the way the code includes them ("synth_base.h"). The
# compiler enforces the rest: modulith_dsp has no JUCE on its include path, and the headless
# app links modulith_engine without JUCE GUI modules.

cmake_minimum_required(VERSION 3.22)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

set(layers dsp engine ui ui2 apps)
set(header_layer_names "")
foreach(layer IN LISTS layers)
  file(GLOB_RECURSE headers RELATIVE "${root}" "${root}/src/${layer}/*.h")
  foreach(header IN LISTS headers)
    get_filename_component(name "${header}" NAME)
    if(DEFINED layer_of_${name} AND NOT layer_of_${name} STREQUAL layer)
      message(FATAL_ERROR "Header name ${name} exists in two layers; include by file name is ambiguous")
    endif()
    set(layer_of_${name} ${layer})
  endforeach()
endforeach()

set(rank_dsp 0)
set(rank_engine 1)
set(rank_ui 2)
set(rank_ui2 2)
set(rank_apps 3)

set(violations "")
set(checked 0)
foreach(layer IN LISTS layers)
  file(GLOB_RECURSE sources RELATIVE "${root}" "${root}/src/${layer}/*.h" "${root}/src/${layer}/*.cpp"
       "${root}/src/${layer}/*.mm")
  foreach(source IN LISTS sources)
    math(EXPR checked "${checked} + 1")
    file(STRINGS "${root}/${source}" includes REGEX "^[ \t]*#[ \t]*include[ \t]+\"[^\"]+\"")
    foreach(line IN LISTS includes)
      string(REGEX REPLACE "^[ \t]*#[ \t]*include[ \t]+\"([^\"]+)\".*" "\\1" included "${line}")
      get_filename_component(name "${included}" NAME)
      if(NOT DEFINED layer_of_${name})
        continue()  # third_party, generated (BinaryData.h) or system
      endif()
      set(target_layer ${layer_of_${name}})
      if(rank_${target_layer} GREATER rank_${layer})
        list(APPEND violations "${source} (${layer}) includes ${name} (${target_layer})")
      endif()
    endforeach()
  endforeach()
endforeach()

if(violations)
  list(LENGTH violations count)
  list(JOIN violations "\n  " text)
  message(FATAL_ERROR "Layering violations (${count}):\n  ${text}\n"
                      "Allowed: dsp <- engine <- ui <- apps. Move the code down a layer or "
                      "invert the dependency (see SynthGuiCallbacks).")
endif()
message(STATUS "Layering OK (${checked} files)")
