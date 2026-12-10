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
    src/module.cpp src/core.cpp src/window.cpp)
target_link_libraries(_ivf2 PRIVATE ivf2::ivfui ivf2::ivf)
target_include_directories(_ivf2 PRIVATE src)
ivf2_apply_compiler_settings(_ivf2)
set_target_properties(_ivf2 PROPERTIES FOLDER "python")

install(TARGETS _ivf2 LIBRARY DESTINATION ivf2 COMPONENT python)
install(DIRECTORY "${IVF2_RUNTIME_DATA_DIR}/fonts" DESTINATION ivf2/data COMPONENT python)
