# Paths and embedded resources shared by all targets. Source lists live with each library
# (src/dsp, src/engine, src/ui2) and app (src/CMakeLists.txt).

set(MODULITH_ROOT "${PROJECT_SOURCE_DIR}")
set(MODULITH_SRC "${MODULITH_ROOT}/src")

# Embedded resources (fonts, icons, tunings, default skin) -> BinaryData namespace.
juce_add_binary_data(modulith_resources
  HEADER_NAME BinaryData.h
  NAMESPACE BinaryData
  SOURCES
    "${MODULITH_ROOT}/tunings/5 Limit.scl"
    "${MODULITH_ROOT}/tunings/7 Limit.scl"
    "${MODULITH_ROOT}/tunings/Pythagorean.scl"
    "${MODULITH_ROOT}/default.modulithskin"
    "${MODULITH_ROOT}/fonts/BarlowSemiCondensed-Medium.ttf"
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
