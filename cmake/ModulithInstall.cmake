# Install rules and packaging (replaces the old Makefile/debian packaging in S3).
#
#   cmake --install build/release --prefix <dir>     # staged install
#   cpack --config build/release/CPackConfig.cmake   # archives / .deb
#
# Layout:
#   Linux:   bin/modulith, bin/modulith-headless, lib/vst3/Modulith.vst3,
#            lib/lv2/Modulith.lv2, share/applications/modulith.desktop
#   macOS:   Applications/Modulith.app, Plug-Ins/VST3/Modulith.vst3,
#            Plug-Ins/Components/Modulith.component, bin/modulith-headless
#   Windows: bin/Modulith.exe, bin/modulith-headless.exe, VST3/Modulith.vst3
#   All:     share/doc/modulith/{README.md,LICENSE,NOTICE,fonts/...}

include(GNUInstallDirs)

if(APPLE)
  set(MODULITH_INSTALL_APP_DIR "Applications")
  set(MODULITH_INSTALL_VST3_DIR "Plug-Ins/VST3")
  set(MODULITH_INSTALL_AU_DIR "Plug-Ins/Components")
elseif(WIN32)
  set(MODULITH_INSTALL_APP_DIR "${CMAKE_INSTALL_BINDIR}")
  set(MODULITH_INSTALL_VST3_DIR "VST3")
else()
  set(MODULITH_INSTALL_APP_DIR "${CMAKE_INSTALL_BINDIR}")
  set(MODULITH_INSTALL_VST3_DIR "${CMAKE_INSTALL_LIBDIR}/vst3")
  set(MODULITH_INSTALL_LV2_DIR "${CMAKE_INSTALL_LIBDIR}/lv2")
endif()
set(MODULITH_INSTALL_DOC_DIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/modulith")

# Plugin bundles: JUCE records each bundle's path (with the config genex) on the target.
function(_modulith_install_plugin_bundle format destination)
  set(target "modulith_plugin_${format}")
  if(NOT TARGET ${target} OR NOT destination)
    return()
  endif()
  get_target_property(artefact ${target} JUCE_PLUGIN_ARTEFACT_FILE)
  install(DIRECTORY "${artefact}" DESTINATION "${destination}" COMPONENT plugins USE_SOURCE_PERMISSIONS)
endfunction()

if(MODULITH_BUILD_PLUGIN)
  _modulith_install_plugin_bundle(VST3 "${MODULITH_INSTALL_VST3_DIR}")
  if(APPLE)
    _modulith_install_plugin_bundle(AU "${MODULITH_INSTALL_AU_DIR}")
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    _modulith_install_plugin_bundle(LV2 "${MODULITH_INSTALL_LV2_DIR}")
  endif()
endif()

# Standalone application (the custom app in src/standalone, not the JUCE plugin wrapper).
if(MODULITH_BUILD_STANDALONE_APP)
  if(APPLE)
    install(TARGETS modulith_app BUNDLE DESTINATION "${MODULITH_INSTALL_APP_DIR}" COMPONENT app)
  elseif(WIN32)
    install(TARGETS modulith_app RUNTIME DESTINATION "${MODULITH_INSTALL_APP_DIR}" COMPONENT app)
  else()
    install(PROGRAMS "$<TARGET_FILE:modulith_app>" DESTINATION "${MODULITH_INSTALL_APP_DIR}"
            RENAME modulith COMPONENT app)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/modulith.desktop"
            DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications" COMPONENT app)
  endif()
endif()

if(MODULITH_BUILD_HEADLESS)
  install(TARGETS modulith_headless RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT tools)
endif()

install(FILES
    "${PROJECT_SOURCE_DIR}/README.md"
    "${PROJECT_SOURCE_DIR}/LICENSE"
    "${PROJECT_SOURCE_DIR}/NOTICE"
  DESTINATION "${MODULITH_INSTALL_DOC_DIR}" COMPONENT docs)
install(FILES
    "${PROJECT_SOURCE_DIR}/fonts/README.md"
    "${PROJECT_SOURCE_DIR}/fonts/LICENSE"
    "${PROJECT_SOURCE_DIR}/fonts/OFL-Lato.txt"
    "${PROJECT_SOURCE_DIR}/fonts/OFL-Montserrat.txt"
  DESTINATION "${MODULITH_INSTALL_DOC_DIR}/fonts" COMPONENT docs)

# ---- Packaging ----------------------------------------------------------------------

set(CPACK_PACKAGE_NAME "modulith")
set(CPACK_PACKAGE_VENDOR "Modulith contributors")
set(CPACK_PACKAGE_CONTACT "Modulith contributors <oti4me@users.noreply.github.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Spectral-warping wavetable synthesizer")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/oti4me/modulith")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
set(CPACK_RESOURCE_FILE_README "${PROJECT_SOURCE_DIR}/README.md")
set(CPACK_PACKAGE_FILE_NAME "modulith-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_SOURCE_IGNORE_FILES "/\\\\.git/" "/build/" "/\\\\.cache/" "/\\\\.idea/" "\\\\.DS_Store")

if(WIN32)
  set(CPACK_GENERATOR "ZIP")
elseif(APPLE)
  set(CPACK_GENERATOR "TGZ")
else()
  set(CPACK_GENERATOR "TGZ;DEB")
  set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
endif()

include(CPack)
