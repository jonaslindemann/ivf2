# Package consumer test.
#
# A minimal, separate project that uses an *installed* ivf2 exactly like a
# downstream user would. CI builds it after `cmake --install` to make sure the
# exported targets, ivf2Config.cmake and the helper functions keep working.
#
#   cmake -S tests/package -B build/package \
#         -DCMAKE_PREFIX_PATH=<ivf2 install prefix> \
#         -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake \
#         -DVCPKG_MANIFEST_MODE=OFF -DVCPKG_INSTALLED_DIR=<ivf2 source>/vcpkg_installed
#   cmake --build build/package --config Release

cmake_minimum_required(VERSION 3.24)
project(ivf2_package_test LANGUAGES CXX)

find_package(ivf2 2.0 CONFIG REQUIRED)

add_executable(package_test main.cpp)
target_link_libraries(package_test PRIVATE ivf2::ivf2)
ivf2_copy_runtime_files(package_test)

# A scene window; in a web build (Emscripten) also a page, web_app.html (see web.yml)
add_executable(web_app web_app.cpp)
target_link_libraries(web_app PRIVATE ivf2::ivf2)
ivf2_copy_runtime_files(web_app)
ivf2_web_executable(web_app)

if(TARGET ivf2::ivfvis)
    add_executable(package_test_vis main.cpp)
    target_link_libraries(package_test_vis PRIVATE ivf2::ivf2 ivf2::vis)
endif()

if(TARGET ivf2::ivfphysics)
    add_executable(package_test_physics physics.cpp)
    target_link_libraries(package_test_physics PRIVATE ivf2::physics)
endif()

if(TARGET ivf2::ivfproc)
    add_executable(package_test_proc proc.cpp)
    target_link_libraries(package_test_proc PRIVATE ivf2::proc)
endif()

if(TARGET ivf2::ivfmidi)
    add_executable(package_test_midi midi.cpp)
    target_link_libraries(package_test_midi PRIVATE ivf2::midi)
endif()

if(TARGET ivf2::ivfgenerator)
    add_executable(package_test_generator main.cpp)
    target_link_libraries(package_test_generator PRIVATE ivf2::ivf2 ivf2::generator)
    target_compile_definitions(package_test_generator PRIVATE IVF2_PACKAGE_TEST_GENERATOR)
endif()

if(TARGET ivf2::ivfmusic)
    add_executable(package_test_music main.cpp)
    target_link_libraries(package_test_music PRIVATE ivf2::music)
endif()
