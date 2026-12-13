# ivf2_launcher: the examples as a walkable museum (roadmap/ROADMAP_LAUNCHER.md)
#
# Added after all examples (examples/CMakeLists.txt), so the catalog sees every example that
# is part of this build.

add_ivf2_example(ivf2_launcher
    SOURCES
        main.cpp
        catalog.cpp catalog.h
        code_view.cpp code_view.h
        corridor_builder.cpp corridor_builder.h
        launcher_window.cpp launcher_window.h
        process_runner.cpp process_runner.h
    EXTRA_LIBS nlohmann_json::nlohmann_json
    NO_MIDI) # the launcher starts the examples, which have MIDI themselves

include(ivf2_example_catalog)
ivf2_write_example_catalog(ivf2_launcher
    INDEX "${PROJECT_SOURCE_DIR}/docs/docs/examples/index.md"
    EXAMPLES_DIR "${PROJECT_SOURCE_DIR}/examples"
    THUMBNAILS_DIR "${PROJECT_SOURCE_DIR}/tests/visual/reference"
    DOCS_URL "https://interactive-visualisation-framework-2.readthedocs.io/en/latest/")
