# IvfInstall.cmake - install rules and CMake package for ivf2.
#
# After `cmake --install <build> --prefix <dir>` downstream projects use:
#
#   find_package(ivf2 CONFIG REQUIRED)
#   add_executable(app main.cpp)
#   target_link_libraries(app PRIVATE ivf2::ivf2)   # and/or ivf2::ivfmusic, ivf2::ivfvis, ivf2::ivfphysics, ivf2::ivfproc, ivf2::ivfmidi
#   ivf2_copy_runtime_files(app)                     # shaders/ + fonts/ next to app

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(IVF2_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/ivf2")
set(IVF2_INSTALL_DATADIR "${CMAKE_INSTALL_DATADIR}/ivf2")

get_property(_ivf2_targets GLOBAL PROPERTY IVF2_EXPORTED_TARGETS)

install(TARGETS ${_ivf2_targets}
    EXPORT ivf2Targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${IVF2_INSTALL_INCLUDEDIR})

# Public headers below include/ivf2/.
foreach(_dir ivf ivfui ivfmath ivfmusic ivfvis ivfphysics ivfproc ivfmidi ivfgenerator)
    if(_dir STREQUAL "ivfmusic" AND NOT IVF2_BUILD_MUSIC)
        continue()
    endif()
    if(_dir STREQUAL "ivfvis" AND NOT IVF2_BUILD_VIS)
        continue()
    endif()
    if(_dir STREQUAL "ivfphysics" AND NOT IVF2_BUILD_PHYSICS)
        continue()
    endif()
    if(_dir STREQUAL "ivfproc" AND NOT IVF2_BUILD_PROC)
        continue()
    endif()
    if(_dir STREQUAL "ivfmidi" AND NOT IVF2_BUILD_MIDI)
        continue()
    endif()
    if(_dir STREQUAL "ivfgenerator" AND NOT IVF2_WITH_GENERATOR)
        continue()
    endif()
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/${_dir}"
        DESTINATION ${IVF2_INSTALL_INCLUDEDIR}
        FILES_MATCHING
            PATTERN "*.h"
            PATTERN "*.hpp"
            PATTERN "*.inl")
endforeach()

# Generated build configuration (feature switches, version).
install(FILES "${IVF2_GENERATED_INCLUDE_DIR}/ivf/config.h" DESTINATION ${IVF2_INSTALL_INCLUDEDIR}/ivf)

# Runtime data needed by applications.
install(DIRECTORY "${IVF2_RUNTIME_DATA_DIR}/shaders" "${IVF2_RUNTIME_DATA_DIR}/fonts"
    DESTINATION ${IVF2_INSTALL_DATADIR})

install(EXPORT ivf2Targets
    NAMESPACE ivf2::
    DESTINATION ${IVF2_INSTALL_CMAKEDIR})

# Short target names (ivf2::core for ivf2::ivf, ...) as "short=name" pairs for ivf2Config.cmake
get_property(IVF2_SHORT_TARGET_NAMES GLOBAL PROPERTY IVF2_SHORT_TARGET_NAMES)

configure_package_config_file(
    "${PROJECT_SOURCE_DIR}/cmake/ivf2Config.cmake.in"
    "${PROJECT_BINARY_DIR}/ivf2Config.cmake"
    INSTALL_DESTINATION ${IVF2_INSTALL_CMAKEDIR}
    PATH_VARS IVF2_INSTALL_DATADIR)

write_basic_package_version_file(
    "${PROJECT_BINARY_DIR}/ivf2ConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

install(FILES
    "${PROJECT_BINARY_DIR}/ivf2Config.cmake"
    "${PROJECT_BINARY_DIR}/ivf2ConfigVersion.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/ivf2Helpers.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/ivf2Emscripten.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/ivf2_web_shell.html"
    "${PROJECT_SOURCE_DIR}/cmake/ivf2_web_pre.js"
    "${PROJECT_SOURCE_DIR}/cmake/ivfmusic.cmake"
    DESTINATION ${IVF2_INSTALL_CMAKEDIR})

# Licences: ivf2 is MIT, a font OFL, the turbo colormap Apache
# (THIRD_PARTY_NOTICES.md)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/ivf2")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/LICENSES" DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/ivf2")
