# ivfgenerator - the bundled generator library (LGPL-2.1-or-later) as ivf2 scene nodes.
# Optional: IVF2_BUILD_GENERATOR. ivf2's own primitives do not need it.

file(GLOB _sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
file(GLOB _headers CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/include/ivfgenerator/*.h)

ivf2_add_library(ivfgenerator FOLDER ivf SOURCES ${_sources} ${_headers})

target_link_libraries(ivfgenerator PUBLIC ivf generator)
