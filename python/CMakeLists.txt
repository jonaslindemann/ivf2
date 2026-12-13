# Python bindings (IVF2_BUILD_PYTHON): the extension module _ivf2, built by "pip install ."
# through scikit-build-core (pyproject.toml). Everything is linked into this one module: ivf2's
# singletons and ImGui's context must exist once per process.

find_package(Python 3.10 REQUIRED COMPONENTS Interpreter Development.Module
             OPTIONAL_COMPONENTS Development.SABIModule)
execute_process(COMMAND "${Python_EXECUTABLE}" -m nanobind --cmake_dir
                OUTPUT_STRIP_TRAILING_WHITESPACE OUTPUT_VARIABLE nanobind_ROOT
                COMMAND_ERROR_IS_FATAL ANY)
find_package(nanobind CONFIG REQUIRED)

# Split mode: one binary for Python 3.10 and later, the rest is in the package nanobind-backend
nanobind_add_module(_ivf2 BACKEND_MODULE nanobind_backend NB_DOMAIN ivf2
    src/module.cpp src/support.cpp src/materials.cpp src/nodes.cpp src/primitives.cpp
    src/models.cpp src/lights.cpp src/effects.cpp src/window.cpp src/events.cpp
    src/behaviors.cpp src/ui.cpp src/animation.cpp src/particles.cpp
    src/vis_data.cpp src/vis_views.cpp src/physics.cpp src/proc.cpp src/proc_world.cpp)
target_link_libraries(_ivf2 PRIVATE ivf2::ivfui ivf2::ivfvis ivf2::ivfphysics ivf2::ivfproc ivf2::ivf)
target_include_directories(_ivf2 PRIVATE src)
ivf2_apply_compiler_settings(_ivf2)
set_target_properties(_ivf2 PROPERTIES FOLDER "python")

# Type hints for editors and type checkers, written by importing the module
nanobind_add_stub(_ivf2_stub MODULE _ivf2 OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/_ivf2.pyi"
                  PYTHON_PATH $<TARGET_FILE_DIR:_ivf2> DEPENDS _ivf2)
nanobind_add_stub(_ivf2_ui_stub MODULE _ivf2.ui OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ui.pyi"
                  PYTHON_PATH $<TARGET_FILE_DIR:_ivf2> DEPENDS _ivf2)
nanobind_add_stub(_ivf2_vis_stub MODULE _ivf2.vis OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vis.pyi"
                  PYTHON_PATH $<TARGET_FILE_DIR:_ivf2> DEPENDS _ivf2)
nanobind_add_stub(_ivf2_physics_stub MODULE _ivf2.physics OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/physics.pyi"
                  PYTHON_PATH $<TARGET_FILE_DIR:_ivf2> DEPENDS _ivf2)
nanobind_add_stub(_ivf2_proc_stub MODULE _ivf2.proc OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/proc.pyi"
                  PYTHON_PATH $<TARGET_FILE_DIR:_ivf2> DEPENDS _ivf2)
# Their base classes are in the extension module, which is inside the package
foreach(_stub vis physics proc)
    add_custom_command(TARGET _ivf2_${_stub}_stub POST_BUILD
                       COMMAND ${CMAKE_COMMAND} "-DSTUB=${CMAKE_CURRENT_BINARY_DIR}/${_stub}.pyi"
                               -P "${CMAKE_CURRENT_SOURCE_DIR}/relative_import.cmake" VERBATIM)
endforeach()
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/_ivf2.pyi" "${CMAKE_CURRENT_BINARY_DIR}/ui.pyi"
              "${CMAKE_CURRENT_BINARY_DIR}/vis.pyi" "${CMAKE_CURRENT_BINARY_DIR}/physics.pyi"
              "${CMAKE_CURRENT_BINARY_DIR}/proc.pyi"
        DESTINATION ivf2 COMPONENT python)

install(TARGETS _ivf2 LIBRARY DESTINATION ivf2 COMPONENT python)
install(DIRECTORY "${IVF2_RUNTIME_DATA_DIR}/fonts" DESTINATION ivf2/data COMPONENT python)

# Licences of what the wheel contains (THIRD_PARTY_NOTICES.md, "Python wheels"): every vcpkg port
# of this build that installs libraries or headers is linked into the module (or its headers are
# compiled into it), so the copyright file of each goes to ivf2/licenses/<port>.txt. Ports without
# code are not part of it: vcpkg's build helpers (vcpkg-*, xcb-util-m4) and ports that stand for a
# system library (libiconv on Linux: glibc's; opengl). nanobind is compiled into the module, too.
if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
    file(GLOB _ivfpy_port_lists "${VCPKG_INSTALLED_DIR}/vcpkg/info/*_${VCPKG_TARGET_TRIPLET}.list")
    set(_ivfpy_ports "")
    foreach(_list IN LISTS _ivfpy_port_lists)
        get_filename_component(_name "${_list}" NAME)
        string(REGEX REPLACE "_[^_]+_${VCPKG_TARGET_TRIPLET}\\.list$" "" _port "${_name}")
        if(_port MATCHES "^vcpkg-")
            continue()
        endif()
        file(STRINGS "${_list}" _files REGEX "/(lib|include)/.")
        if(NOT _files)
            message(STATUS "Python wheel licences: ${_port} installs no code, nothing to include")
            continue()
        endif()
        set(_copyright "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/${_port}/copyright")
        set(_size 0)
        if(EXISTS "${_copyright}")
            file(SIZE "${_copyright}" _size)
        endif()
        if(_size EQUAL 0)
            message(FATAL_ERROR "The vcpkg port ${_port} has no licence (${_copyright} is missing or "
                                "empty): the wheel would contain it without its licence")
        endif()
        install(FILES "${_copyright}" DESTINATION ivf2/licenses RENAME "${_port}.txt" COMPONENT python)
        list(APPEND _ivfpy_ports "${_port}")
    endforeach()
    message(STATUS "Python wheel licences: ${_ivfpy_ports}")
else()
    message(WARNING "Not built with vcpkg: the package contains no licences of its dependencies")
endif()
execute_process(COMMAND "${Python_EXECUTABLE}" -c
    "import importlib.metadata as m; print(next(m.distribution('nanobind').locate_file(f) for f in m.distribution('nanobind').files if f.name.startswith('LICENSE')))"
    OUTPUT_STRIP_TRAILING_WHITESPACE OUTPUT_VARIABLE _ivfpy_nanobind_licence COMMAND_ERROR_IS_FATAL ANY)
file(TO_CMAKE_PATH "${_ivfpy_nanobind_licence}" _ivfpy_nanobind_licence)
install(FILES "${_ivfpy_nanobind_licence}" DESTINATION ivf2/licenses RENAME nanobind.txt COMPONENT python)
