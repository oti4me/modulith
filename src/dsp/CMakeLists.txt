# modulith_dsp: the synthesis engine as a plain static library. No JUCE: JuceHeader.h is not
# on its include path, so a JUCE include here fails to compile. Layer rules: docs/02 §F1.

set(MODULITH_DSP_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/fourier_transform.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/modulators/line_generator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/parameters/synth_parameters.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/digital_svf.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/linkwitz_riley_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/synth_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/formant_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/diode_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/comb_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/vocal_tract.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/formant_manager.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/dirty_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/iir_halfband_decimator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/sallen_key_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/phaser_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters/ladder_filter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/synth_oscillator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/sample_source.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/analog_oscillator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/noise_generator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/simple_generators.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/fm6_generator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/lookups/wave_frame.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/lookups/wavetable.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/utils.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/base64.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/feedback.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/processor.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/operators.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/processor_router.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework/value.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/modulators/synth_lfo.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/modulators/random_lfo.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/modulators/envelope.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/utilities/portamento_slope.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/effects/phaser.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/effects/distortion.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/effects/compressor.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/effects/delay.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/effects/reverb.cpp"
  # Engine v2 runtime (docs/07-engine-v2.md)
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/param.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/node.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/routing.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/voice_allocator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/program.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/graph_engine.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/kernel_node.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/midi_dispatcher.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/node_params.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/node_registry.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/generator_nodes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/filter_nodes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/modulator_nodes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/effect_nodes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/airwindows_node.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/extra_effect_nodes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/filter_block_node.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/table_effect_nodes.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/mixer_nodes.cpp")

set(MODULITH_DSP_INCLUDE_DIRS
  "${CMAKE_CURRENT_SOURCE_DIR}/effects"
  "${CMAKE_CURRENT_SOURCE_DIR}/filters"
  "${CMAKE_CURRENT_SOURCE_DIR}/framework"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph"
  "${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes"
  "${CMAKE_CURRENT_SOURCE_DIR}/lookups"
  "${CMAKE_CURRENT_SOURCE_DIR}/modulators"
  "${CMAKE_CURRENT_SOURCE_DIR}/parameters"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers"
  "${CMAKE_CURRENT_SOURCE_DIR}/utilities"
  "${MODULITH_ROOT}/third_party")

modulith_add_dsp_library(modulith_dsp
  SOURCES ${MODULITH_DSP_SOURCES}
  INCLUDE_DIRS ${MODULITH_DSP_INCLUDE_DIRS})

# The Twist generator's sound models: a vendored MIT library (third_party/eurorack) behind a
# small wrapper, built apart so its own build switch (TEST: "not on the hardware") and its
# warnings stay out of the rest of the engine.
file(GLOB_RECURSE MODULITH_TWIST_VENDORED CONFIGURE_DEPENDS "${MODULITH_ROOT}/third_party/eurorack/*.cc")
# The six-operator FM engine (an Apache-2.0 port, producers/fm6) and our own voice banks, which
# both Twist's six-operator models and the FM6 generator play.
add_library(modulith_fm6 STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/fm6/dx7.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/fm6/fm6_banks.cpp")
target_include_directories(modulith_fm6 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/producers")
target_compile_features(modulith_fm6 PUBLIC cxx_std_20)
set_target_properties(modulith_fm6 PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(modulith_twist STATIC
  ${MODULITH_TWIST_VENDORED}
  "${CMAKE_CURRENT_SOURCE_DIR}/producers/twist/twist_voice.cpp")
target_include_directories(modulith_twist
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/producers/twist"
  PRIVATE "${MODULITH_ROOT}/third_party/eurorack")
target_compile_definitions(modulith_twist PRIVATE TEST)
# The library marks functions with GCC attributes (always_inline...), which MSVC lacks: a
# header that makes them vanish is included first (a function-like macro can't go on cl's
# command line).
if(MSVC)
  target_compile_options(modulith_twist PRIVATE "/FI${CMAKE_CURRENT_SOURCE_DIR}/producers/twist/msvc_attributes.h")
endif()
target_compile_options(modulith_twist PRIVATE -w)
set_target_properties(modulith_twist PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(modulith_twist PUBLIC modulith_fm6)
target_link_libraries(modulith_dsp PUBLIC modulith_twist)

# The Airwindows effects (third_party/airwindows, MIT), as Surge XT adapted them: built apart
# so their warnings stay out of the rest of the engine.
file(GLOB MODULITH_AIRWINDOWS_VENDORED CONFIGURE_DEPENDS "${MODULITH_ROOT}/third_party/airwindows/src/*.cpp")
add_library(modulith_airwindows STATIC ${MODULITH_AIRWINDOWS_VENDORED})
target_include_directories(modulith_airwindows PUBLIC "${MODULITH_ROOT}/third_party/airwindows/include")
target_compile_definitions(modulith_airwindows PRIVATE SURGE_INCLUDE_AIRWINDOWS=1 AudioEffectX=AirWinBaseClass VstPlugCategory=long)
target_compile_options(modulith_airwindows PRIVATE -w)
set_target_properties(modulith_airwindows PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(modulith_dsp PUBLIC modulith_airwindows)

# The Filter Block is built on the Surge Synth Team's header-only filter and waveshaper
# libraries (third_party/sst, GPL-3.0), which use SSE intrinsics: on ARM those come from
# third_party/simde. Only that one file sees them, with its warnings off.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/graph/nodes/filter_block_node.cpp" PROPERTIES
  COMPILE_OPTIONS "-w"
  INCLUDE_DIRECTORIES "${MODULITH_ROOT}/third_party/sst/sst-filters/include;${MODULITH_ROOT}/third_party/sst/sst-basic-blocks/include;${MODULITH_ROOT}/third_party/sst/sst-waveshapers/include;${MODULITH_ROOT}/third_party/simde")
