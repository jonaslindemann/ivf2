# ivfproc - procedural generation: noise, mesh operations, sampling, fields (roadmap/ROADMAP_PROCEDURAL.md)

file(GLOB _sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
file(GLOB _headers CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/include/ivfproc/*.h)

ivf2_add_library(ivfproc FOLDER ivf SOURCES ${_sources} ${_headers})

target_link_libraries(ivfproc PUBLIC ivf)
if(NOT EMSCRIPTEN)
    target_link_libraries(ivfproc PRIVATE Threads::Threads) # ProceduralNode's worker
endif()
target_link_libraries(ivfproc PRIVATE nlohmann_json::nlohmann_json) # ShapeGrammar::parseJson()
