# ivfmidi - MIDI control: devices, mappings to properties and parameters, MIDI learn, panel (roadmap/ROADMAP_MIDI.md)

file(GLOB _sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
file(GLOB _headers CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/include/ivfmidi/*.h)

ivf2_add_library(ivfmidi FOLDER ivf SOURCES ${_sources} ${_headers})

target_link_libraries(ivfmidi PUBLIC ivf ivfui) # ivfui: the panel, the on-screen controller, ControlSurface
target_link_libraries(ivfmidi PRIVATE nlohmann_json::nlohmann_json) # bindings files
