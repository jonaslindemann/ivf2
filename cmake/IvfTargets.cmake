# IvfTargets.cmake - internal helpers used to define the ivf2 library targets.

include(GNUInstallDirs)

# Header install prefix. Headers are installed below include/ivf2/.
set(IVF2_INSTALL_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}/ivf2")

# ivf2_add_library(<name> [FOLDER <folder>] [PCH <header>] SOURCES <files...>)
#
# Creates a static library <name> with the aliases ivf2::<name> and
# ivf2::<short name> (see below; ivf2::core for ivf, ivf2::math for ivfmath), the common
# include directories, C++23, position independent code and the shared
# compiler settings. The target is registered for export. The library file is
# named ivf2_<short name>: the target name without its "ivf" prefix, "core" for
# ivf itself (ivf -> ivf2_core.lib, ivfmath -> libivf2_math.a, debug:
# ivf2_cored.lib), so it cannot clash with other packages' libraries (the
# original ivf++ also has ivf and ivfmath) in a shared lib directory such as
# vcpkg's.
function(ivf2_add_library name)
    cmake_parse_arguments(ARG "" "FOLDER;PCH" "SOURCES" ${ARGN})

    string(REGEX REPLACE "^ivf" "" _short "${name}")
    if(_short STREQUAL "")
        set(_short "core")
    endif()

    add_library(${name} STATIC ${ARG_SOURCES})
    add_library(ivf2::${name} ALIAS ${name})
    add_library(ivf2::${_short} ALIAS ${name})
    # Recreated for the installed package in ivf2Config.cmake
    set_property(GLOBAL APPEND PROPERTY IVF2_SHORT_TARGET_NAMES "${_short}=${name}")

    target_include_directories(${name} PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${IVF2_GENERATED_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:${IVF2_INSTALL_INCLUDEDIR}>)

    target_compile_features(${name} PUBLIC cxx_std_23)

    # utils.h checks _DEBUG; MSVC defines it for debug runtimes, other compilers do not.
    target_compile_definitions(${name} PUBLIC
        $<$<AND:$<CONFIG:Debug>,$<NOT:$<CXX_COMPILER_ID:MSVC>>>:_DEBUG>)

    ivf2_apply_compiler_settings(${name})

    if(ARG_PCH AND IVF2_USE_PCH)
        target_precompile_headers(${name} PRIVATE ${ARG_PCH})
    endif()

    if(NOT ARG_FOLDER)
        set(ARG_FOLDER "ivf")
    endif()

    set_target_properties(${name} PROPERTIES
        FOLDER "${ARG_FOLDER}"
        POSITION_INDEPENDENT_CODE ON
        OUTPUT_NAME "ivf2_${_short}"
        DEBUG_POSTFIX "${CMAKE_DEBUG_POSTFIX}"
        EXPORT_NAME ${name})

    set_property(GLOBAL APPEND PROPERTY IVF2_EXPORTED_TARGETS ${name})
endfunction()

# ivf2_apply_compiler_settings(<target>)
#
# Shared, non-propagating compiler settings for ivf2 libraries, examples and tests.
function(ivf2_apply_compiler_settings target)
    if(MSVC)
        # /w14996: report use of [[deprecated]] APIs (level 3, invisible at MSVC's default /W1)
        target_compile_options(${target} PRIVATE /utf-8 /Zc:__cplusplus /w14996)
        if(CMAKE_GENERATOR MATCHES "Visual Studio")
            target_compile_options(${target} PRIVATE /MP)
        endif()
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    endif()

    if(IVF2_WARNINGS)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    endif()
    if(IVF2_WARNINGS_AS_ERRORS)
        if(MSVC)
            target_compile_options(${target} PRIVATE /WX)
        else()
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()
