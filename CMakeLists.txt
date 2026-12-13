cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# Pre-project setup (only when ivf2 is the top-level project)
# ---------------------------------------------------------------------------

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_ivf2_top_level ON)
else()
    set(_ivf2_top_level OFF)
endif()

option(IVF2_BUILD_EXAMPLES "Build the ivf2 example programs" ${_ivf2_top_level})
option(IVF2_BUILD_LAUNCHER "Build the example launcher ivf2_launcher (needs IVF2_BUILD_EXAMPLES; not on the web)" ${IVF2_BUILD_EXAMPLES})
option(IVF2_BUILD_TESTS "Build the ivf2 unit tests (CTest)" ${_ivf2_top_level})
option(IVF2_VISUAL_TESTS "Visual regression tests: render examples and compare with reference images (CTest label visual)" OFF)
option(IVF2_BUILD_MUSIC "Build the ivfmusic library (music-driven scenes)" ON)
option(IVF2_BUILD_VIS "Build the ivfvis library (scientific visualisation)" ON)
option(IVF2_BUILD_PHYSICS "Build the ivfphysics library (rigid body physics with ReactPhysics3D)" ON)
option(IVF2_BUILD_PROC "Build the ivfproc library (procedural generation: noise, mesh operations, sampling, fields)" ON)
option(IVF2_BUILD_MIDI "Build the ivfmidi library (MIDI control: knobs, faders and pads mapped to properties and parameters, MIDI learn)" ON)
option(IVF2_BUILD_PYTHON "Build the Python module (python/); set by pyproject.toml, use \"pip install .\"" OFF)
option(IVF2_WITH_GENERATOR "Build ivfgenerator: meshes of the generator library (LGPL-2.1-or-later, https://github.com/jonaslindemann/generator) as scene nodes" OFF)
option(IVF2_FETCH_GENERATOR "With IVF2_WITH_GENERATOR: download and build the generator library if find_package(generator) finds none" OFF)
option(IVF2_WITH_VTK_XML "Read VTK XML files (.vtu, .vti) in ivfvis (requires miniz and pugixml)" ON)
# IVF_WITH_RENOISE is the old name of IVF2_WITH_RENOISE (before 2.0.0-beta.1).
if(DEFINED IVF_WITH_RENOISE AND NOT DEFINED IVF2_WITH_RENOISE)
    message(DEPRECATION "IVF_WITH_RENOISE is deprecated, use IVF2_WITH_RENOISE")
    set(IVF2_WITH_RENOISE ${IVF_WITH_RENOISE} CACHE BOOL "Read Renoise songs (.xrns) in ivfmusic (requires miniz and pugixml)")
endif()
unset(IVF_WITH_RENOISE CACHE)
option(IVF2_WITH_RENOISE "Read Renoise songs (.xrns) in ivfmusic (requires miniz and pugixml)" ON)
option(IVF2_WITH_ASSIMP "Model loading with assimp (ivf::ModelLoader)" ON)
option(IVF2_WITH_FREETYPE "Text rendering with FreeType (ivf::FontManager, ivf::TextNode)" ON)
option(IVF2_WITH_AUDIO "Audio playback and analysis with miniaudio (ivf::AudioManager)" ON)
option(IVF2_WITH_MIDI "MIDI input with RtMidi (ivf::MidiController)" ON)
option(IVF2_WITH_IMPLOT "2D plots in ImGui windows with ImPlot (ivfui)" ON)
# ivfmusic drives scenes from song playback, which needs the audio backend.
if(IVF2_BUILD_MUSIC AND NOT IVF2_WITH_AUDIO)
    message(WARNING "IVF2_BUILD_MUSIC requires IVF2_WITH_AUDIO - ivfmusic will not be built.")
    set(IVF2_BUILD_MUSIC OFF CACHE BOOL "Build the ivfmusic library (music-driven scenes)" FORCE)
endif()
# Its live controls are built on ivfmidi (roadmap/ROADMAP_MIDI.md phase 3).
if(IVF2_BUILD_MUSIC AND NOT IVF2_BUILD_MIDI)
    message(WARNING "IVF2_BUILD_MUSIC requires IVF2_BUILD_MIDI - ivfmusic will not be built.")
    set(IVF2_BUILD_MUSIC OFF CACHE BOOL "Build the ivfmusic library (music-driven scenes)" FORCE)
endif()

option(IVF2_INSTALL "Generate install rules and a CMake package (find_package(ivf2))" ${_ivf2_top_level})
option(IVF2_INSTALL_EXAMPLES "Also install the examples and ivf2_launcher (to bin/ivf2-examples with their data)" OFF)
option(IVF2_USE_PCH "Use precompiled headers" ON)
option(IVF2_WARNINGS "Compiler warnings for ivf2's own targets (/W4, -Wall -Wextra -Wpedantic)" ${_ivf2_top_level})
option(IVF2_WARNINGS_AS_ERRORS "Treat compiler warnings in ivf2's own targets as errors" OFF)
option(IVF2_WINDOWS_GUI_RELEASE "Windows: link the examples as GUI programs in Release and MinSizeRel (no console window)" ON)
option(IVF2_OUTPUT_IN_SOURCE_TREE "Place binaries in <source>/bin/<config> and <source>/lib/<config> (legacy layout)" OFF)

if(_ivf2_top_level)
    include(${CMAKE_CURRENT_LIST_DIR}/cmake/IvfVcpkgBootstrap.cmake)

    # Python wheels: static dependencies (only Windows defaults to DLLs) with the shared C
    # runtime, in their own tree (a manifest install removes what it does not need itself)
    if(IVF2_BUILD_PYTHON)
        if(CMAKE_HOST_WIN32 AND NOT DEFINED VCPKG_TARGET_TRIPLET)
            set(VCPKG_TARGET_TRIPLET "x64-windows-static-md" CACHE STRING "vcpkg triplet")
        endif()
        if(NOT DEFINED VCPKG_INSTALLED_DIR)
            set(VCPKG_INSTALLED_DIR "${CMAKE_CURRENT_LIST_DIR}/build/python/vcpkg_installed" CACHE PATH "vcpkg installed directory")
        endif()
    endif()

    # Share installed vcpkg packages across all build directories. Not when vcpkg builds
    # ivf2 as a port: it passes its own installed tree (_VCPKG_INSTALLED_DIR), and a
    # VCPKG_INSTALLED_DIR set here would take precedence over it.
    if(NOT DEFINED _VCPKG_INSTALLED_DIR)
        set(VCPKG_INSTALLED_DIR "${CMAKE_CURRENT_LIST_DIR}/vcpkg_installed" CACHE PATH "vcpkg installed directory")
    endif()

    # Optional vcpkg manifest features follow the CMake options, so disabled
    # dependencies are not even downloaded.
    if(IVF2_WITH_ASSIMP)
        list(APPEND VCPKG_MANIFEST_FEATURES "assimp")
    endif()
    if(IVF2_WITH_FREETYPE)
        list(APPEND VCPKG_MANIFEST_FEATURES "freetype")
    endif()
    if(IVF2_WITH_AUDIO)
        list(APPEND VCPKG_MANIFEST_FEATURES "audio")
    endif()
    if(IVF2_WITH_MIDI)
        list(APPEND VCPKG_MANIFEST_FEATURES "midi")
    endif()
    if(IVF2_WITH_IMPLOT)
        list(APPEND VCPKG_MANIFEST_FEATURES "implot")
    endif()
    if(IVF2_BUILD_PHYSICS)
        list(APPEND VCPKG_MANIFEST_FEATURES "physics")
    endif()
    if(IVF2_BUILD_MUSIC AND IVF2_WITH_RENOISE)
        list(APPEND VCPKG_MANIFEST_FEATURES "renoise")
    endif()
    if(IVF2_BUILD_VIS AND IVF2_WITH_VTK_XML)
        list(APPEND VCPKG_MANIFEST_FEATURES "vtk-xml")
    endif()

    include(${CMAKE_CURRENT_LIST_DIR}/cmake/IvfAppleSdk.cmake)
endif()

# ---------------------------------------------------------------------------
# Project
# ---------------------------------------------------------------------------

project(ivf2
    VERSION 2.0.0
    DESCRIPTION "Interactive Visualisation Framework 2 - a C++23 scene graph library for OpenGL"
    HOMEPAGE_URL "https://github.com/jonaslindemann/ivf2"
    LANGUAGES C CXX)

# Semantic versioning (see CONTRIBUTING.md): the version above plus an optional
# pre-release label ("alpha.2", "beta.1", "rc.1"; empty for a final release).
# Releases are tagged v<version>, e.g. v2.0.0-alpha.2.
set(IVF2_VERSION_PRERELEASE "beta.3")
if(IVF2_VERSION_PRERELEASE)
    set(IVF2_VERSION_FULL "${PROJECT_VERSION}-${IVF2_VERSION_PRERELEASE}")
else()
    set(IVF2_VERSION_FULL "${PROJECT_VERSION}")
endif()

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

if(_ivf2_top_level)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)

    get_property(_ivf2_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(NOT _ivf2_multi_config AND NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
        set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
    endif()

    if(NOT DEFINED CMAKE_DEBUG_POSTFIX)
        set(CMAKE_DEBUG_POSTFIX d)
    endif()
endif()

# Output layout: <root>/bin for executables and runtime data, <root>/lib for libraries.
# Multi-config generators (Visual Studio, Xcode, Ninja Multi-Config) build several
# configurations into one tree and get a <Config> subdirectory (bin/Debug, bin/Release).
if(IVF2_OUTPUT_IN_SOURCE_TREE)
    set(IVF2_OUTPUT_ROOT "${PROJECT_SOURCE_DIR}")
else()
    set(IVF2_OUTPUT_ROOT "${PROJECT_BINARY_DIR}")
endif()
get_property(_ivf2_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_ivf2_multi_config)
    set(_ivf2_config_dir "/$<CONFIG>")
else()
    set(_ivf2_config_dir "")
endif()
set(IVF2_RUNTIME_OUTPUT_DIR "${IVF2_OUTPUT_ROOT}/bin${_ivf2_config_dir}")
if(_ivf2_top_level)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${IVF2_RUNTIME_OUTPUT_DIR}")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${IVF2_OUTPUT_ROOT}/lib${_ivf2_config_dir}")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${IVF2_OUTPUT_ROOT}/lib${_ivf2_config_dir}")
endif()

# Runtime data (shaders, fonts) shipped with the library; example assets are in examples/assets.
set(IVF2_RUNTIME_DATA_DIR "${PROJECT_SOURCE_DIR}/data" CACHE INTERNAL "ivf2 runtime data (shaders/, fonts/)")

include(IvfTargets)
include(ivf2Helpers)
include(ivfmusic)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------

if(EMSCRIPTEN)
    # Web build (preset wasm): WebGL 2 and Emscripten's GLFW instead of OpenGL and GLFW
    include(ivf2Emscripten)
    foreach(_option ASSIMP AUDIO MIDI)
        if(IVF2_WITH_${_option})
            message(FATAL_ERROR "IVF2_WITH_${_option} is not supported in web builds - use the wasm preset")
        endif()
    endforeach()
else()
    find_package(OpenGL REQUIRED)
    find_package(Threads REQUIRED)
    find_package(glfw3 CONFIG REQUIRED)
endif()
find_package(glad CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

# Header-only single-file libraries without CMake targets.
# cgltf: header-only glTF 2.0 parser, private to gltf_model.cpp
find_path(CGLTF_INCLUDE_DIR cgltf.h REQUIRED)

find_package(Stb QUIET)
if(NOT Stb_INCLUDE_DIR)
    find_path(Stb_INCLUDE_DIR stb_image.h PATH_SUFFIXES stb REQUIRED)
endif()

# Optional dependencies (all ON by default). Each is private to the ivf library.
if(IVF2_WITH_ASSIMP)
    find_package(assimp CONFIG REQUIRED)
endif()
if(IVF2_WITH_FREETYPE)
    find_package(Freetype REQUIRED)
endif()
if(IVF2_WITH_AUDIO)
    find_path(IVF2_MINIAUDIO_INCLUDE_DIR miniaudio.h PATH_SUFFIXES miniaudio REQUIRED)
endif()
if(IVF2_WITH_MIDI)
    find_package(RtMidi CONFIG REQUIRED)
endif()
if(IVF2_WITH_IMPLOT)
    find_package(implot CONFIG REQUIRED)
endif()

# Generated build configuration header: <build>/include/ivf/config.h
foreach(_feature ASSIMP FREETYPE AUDIO MIDI IMPLOT)
    if(IVF2_WITH_${_feature})
        set(IVF2_HAS_${_feature} 1)
    else()
        set(IVF2_HAS_${_feature} 0)
    endif()
endforeach()
set(IVF2_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/include")
configure_file(cmake/config.h.in "${IVF2_GENERATED_INCLUDE_DIR}/ivf/config.h" @ONLY)

# The generator library is not part of ivf2: an installed package, or with IVF2_FETCH_GENERATOR
# a release of https://github.com/jonaslindemann/generator built and installed along with ivf2.
if(IVF2_WITH_GENERATOR)
    find_package(generator 1.0 CONFIG QUIET)
    if(NOT generator_FOUND)
        if(IVF2_FETCH_GENERATOR)
            include(FetchContent)
            FetchContent_Declare(generator
                URL https://github.com/jonaslindemann/generator/archive/refs/tags/v1.0.0.tar.gz
                URL_HASH SHA256=b73816041eb96a658d7968cd74c7b506a36366b1724982a76211cd4df3e1311e)
            FetchContent_MakeAvailable(generator)
        else()
            message(FATAL_ERROR "IVF2_WITH_GENERATOR needs the generator library "
                "(https://github.com/jonaslindemann/generator): install it and add its prefix to "
                "CMAKE_PREFIX_PATH, or set IVF2_FETCH_GENERATOR=ON to download it.")
        endif()
    endif()
endif()

if((IVF2_BUILD_MUSIC AND IVF2_WITH_RENOISE) OR (IVF2_BUILD_VIS AND IVF2_WITH_VTK_XML))
    find_package(miniz CONFIG REQUIRED)
    find_package(pugixml CONFIG REQUIRED)
endif()
if(IVF2_BUILD_PHYSICS)
    find_package(ReactPhysics3D CONFIG REQUIRED) # private to ivfphysics
endif()

# ---------------------------------------------------------------------------
# Libraries
# ---------------------------------------------------------------------------

add_subdirectory(src)

# Unified convenience target: everything except ivfmusic, ivfvis and ivfphysics.
add_library(ivf2 INTERFACE)
add_library(ivf2::ivf2 ALIAS ivf2)
target_link_libraries(ivf2 INTERFACE ivfui ivf ivfmath)
set_property(GLOBAL APPEND PROPERTY IVF2_EXPORTED_TARGETS ivf2)

# ---------------------------------------------------------------------------
# Examples, tests, install
# ---------------------------------------------------------------------------

if(IVF2_BUILD_PYTHON)
    add_subdirectory(python)
endif()

if(IVF2_BUILD_EXAMPLES)
    add_subdirectory(examples)
    if(EMSCRIPTEN)
        add_subdirectory(tests/web) # browser checks (shader_check)
    endif()
endif()

if(IVF2_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(IVF2_INSTALL)
    include(IvfInstall)
endif()

if(_ivf2_top_level)
    message(STATUS "")
    message(STATUS "ivf2 ${IVF2_VERSION_FULL}")
    message(STATUS "  Examples ............ ${IVF2_BUILD_EXAMPLES}")
    message(STATUS "  Launcher ............ ${IVF2_BUILD_LAUNCHER}")
    message(STATUS "  Tests ............... ${IVF2_BUILD_TESTS} (visual: ${IVF2_VISUAL_TESTS})")
    message(STATUS "  ivfmusic ............ ${IVF2_BUILD_MUSIC} (Renoise: ${IVF2_WITH_RENOISE})")
    message(STATUS "  ivfvis .............. ${IVF2_BUILD_VIS} (VTK XML: ${IVF2_WITH_VTK_XML})")
    message(STATUS "  ivfphysics .......... ${IVF2_BUILD_PHYSICS}")
    message(STATUS "  ivfproc ............. ${IVF2_BUILD_PROC}")
    message(STATUS "  ivfmidi ............. ${IVF2_BUILD_MIDI}")
    message(STATUS "  ivfgenerator ........ ${IVF2_WITH_GENERATOR} (generator library, LGPL)")
    message(STATUS "  assimp (models) ..... ${IVF2_WITH_ASSIMP}")
    message(STATUS "  FreeType (text) ..... ${IVF2_WITH_FREETYPE}")
    message(STATUS "  miniaudio (audio) ... ${IVF2_WITH_AUDIO}")
    message(STATUS "  RtMidi (MIDI) ....... ${IVF2_WITH_MIDI}")
    message(STATUS "  ImPlot (plots) ...... ${IVF2_WITH_IMPLOT}")
    message(STATUS "  Install rules ....... ${IVF2_INSTALL}")
    message(STATUS "  Output root ......... ${IVF2_OUTPUT_ROOT}")
    message(STATUS "")
endif()
