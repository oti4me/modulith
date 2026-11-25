# modulith_ui2: the engine v2 editor (docs/07-engine-v2.md, E6). Plain JUCE components built
# from the patch and the node types' parameter schemas. INTERFACE library, like modulith_ui.

add_library(modulith_ui2 INTERFACE)
target_sources(modulith_ui2 INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/theme.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/ui_common.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/param_control.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/module_face.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/fm6_drawer.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/module_panel.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/side_panels.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/preset_browser.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/shape_browser.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/wavetable_editor.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/matrix_page.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/advanced_page.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/sequencer_page.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/main_editor.cpp")
target_include_directories(modulith_ui2 INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(modulith_ui2 INTERFACE
  modulith_engine
  juce::juce_audio_devices
  juce::juce_audio_processors
  juce::juce_audio_utils
  juce::juce_graphics
  juce::juce_gui_basics
  juce::juce_gui_extra
  juce::juce_opengl)
