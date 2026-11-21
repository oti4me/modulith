# Source and resource lists shared by all targets.
#
# Stage S1 compiles the same translation units Projucer did: the hand-written unity
# files in src/unity_build/. Moving to per-file sources is part of stage S6
# (docs/02-modernization-plan.md, Phase F).

set(MODULITH_ROOT "${PROJECT_SOURCE_DIR}")
set(MODULITH_SRC "${MODULITH_ROOT}/src")

set(MODULITH_ENGINE_SOURCES
  "${MODULITH_SRC}/unity_build/common.cpp"
  "${MODULITH_SRC}/unity_build/synthesis.cpp")

set(MODULITH_INTERFACE_SOURCES
  "${MODULITH_SRC}/unity_build/interface_editor_components.cpp"
  "${MODULITH_SRC}/unity_build/interface_editor_sections.cpp"
  "${MODULITH_SRC}/unity_build/interface_editor_sections2.cpp"
  "${MODULITH_SRC}/unity_build/interface_look_and_feel.cpp"
  "${MODULITH_SRC}/unity_build/interface_wavetable.cpp")

# Directories the sources include from by bare file name (mirrors the .jucer headerPath).
set(MODULITH_INCLUDE_DIRS
  "${MODULITH_SRC}/common"
  "${MODULITH_SRC}/common/wavetable"
  "${MODULITH_SRC}/interface/editor_components"
  "${MODULITH_SRC}/interface/editor_sections"
  "${MODULITH_SRC}/interface/look_and_feel"
  "${MODULITH_SRC}/interface/wavetable"
  "${MODULITH_SRC}/interface/wavetable/editors"
  "${MODULITH_SRC}/interface/wavetable/overlays"
  "${MODULITH_SRC}/synthesis/synth_engine"
  "${MODULITH_SRC}/synthesis/effects"
  "${MODULITH_SRC}/synthesis/filters"
  "${MODULITH_SRC}/synthesis/framework"
  "${MODULITH_SRC}/synthesis/lookups"
  "${MODULITH_SRC}/synthesis/modulators"
  "${MODULITH_SRC}/synthesis/modules"
  "${MODULITH_SRC}/synthesis/producers"
  "${MODULITH_SRC}/synthesis/utilities"
  "${MODULITH_ROOT}/third_party")

# Embedded resources (fonts, icons, tunings, default skin) -> BinaryData namespace.
juce_add_binary_data(modulith_resources
  HEADER_NAME BinaryData.h
  NAMESPACE BinaryData
  SOURCES
    "${MODULITH_ROOT}/tunings/5 Limit.scl"
    "${MODULITH_ROOT}/tunings/7 Limit.scl"
    "${MODULITH_ROOT}/tunings/Pythagorean.scl"
    "${MODULITH_ROOT}/default.modulithskin"
    "${MODULITH_ROOT}/fonts/DroidSansMono.ttf"
    "${MODULITH_ROOT}/fonts/Lato-Light.ttf"
    "${MODULITH_ROOT}/fonts/Lato-Regular.ttf"
    "${MODULITH_ROOT}/fonts/Montserrat-Light.otf"
    "${MODULITH_ROOT}/fonts/Montserrat-Regular.ttf"
    "${MODULITH_ROOT}/icons/chorus.svg"
    "${MODULITH_ROOT}/icons/cog.svg"
    "${MODULITH_ROOT}/icons/compressor.svg"
    "${MODULITH_ROOT}/icons/delay.svg"
    "${MODULITH_ROOT}/icons/distortion.svg"
    "${MODULITH_ROOT}/icons/drag_drop_arrows.svg"
    "${MODULITH_ROOT}/icons/effects_filter.svg"
    "${MODULITH_ROOT}/icons/equalizer.svg"
    "${MODULITH_ROOT}/icons/flanger.svg"
    "${MODULITH_ROOT}/icons/folder.svg"
    "${MODULITH_ROOT}/icons/link.svg"
    "${MODULITH_ROOT}/icons/phaser.svg"
    "${MODULITH_ROOT}/icons/reverb.svg"
    "${MODULITH_ROOT}/icons/shuffle.svg"
    "${MODULITH_ROOT}/icons/modulith_ring.svg"
    "${MODULITH_ROOT}/icons/modulith_v.svg"
    "${MODULITH_ROOT}/icons/modulith_word.svg"
    "${MODULITH_ROOT}/icons/modulith_word_ring.svg")
set_target_properties(modulith_resources PROPERTIES POSITION_INDEPENDENT_CODE ON)
