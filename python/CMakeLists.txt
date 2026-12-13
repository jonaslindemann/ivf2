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
