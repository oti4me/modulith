# modulith_engine: the engine v2 patch model, builder, editor and host; tuning files;
# wavetable creation.
# Uses JUCE (core, audio, data structures) but no GUI modules, and may include only DSP and
# engine headers. An INTERFACE library: JUCE modules are compiled once per final target, so
# these sources compile inside each target that links it (JUCE's "shared code" pattern).

add_library(modulith_engine INTERFACE)
target_sources(modulith_engine INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/tuning.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/patch.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/patch_builder.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/patch_editor.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/engine_host.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/note_sequencer.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/chord_edit.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/shape_library.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/fx_presets.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/fm6_voice.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/factory_presets.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/factory_sounds.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/preset_library.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/voice_worker_pool.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/vital_import.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/surge_import.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch/multisample.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wavetable_component_factory.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wavetable_keyframe.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/file_source.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/shepard_tone_source.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/frequency_filter_modifier.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wave_fold_modifier.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/phase_modifier.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wavetable_creator.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wave_line_source.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wave_source.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wavetable_group.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wave_window_modifier.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wavetable_component.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/pitch_detector.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/wave_warp_modifier.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable/slew_limit_modifier.cpp")
target_include_directories(modulith_engine INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable"
  "${CMAKE_CURRENT_SOURCE_DIR}/patch"
)
target_link_libraries(modulith_engine INTERFACE
  modulith_dsp
  modulith_resources
  juce::juce_audio_basics
  juce::juce_audio_formats
  juce::juce_core
  juce::juce_data_structures
  juce::juce_dsp
  juce::juce_events)
