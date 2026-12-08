# ivf2's libraries are static (no exported symbols for DLLs)
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

# REF is the release tag; its SHA512 is updated after each release (see CONTRIBUTING.md).
# --head builds the tip of main instead.
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO jonaslindemann/ivf2
    REF "v${VERSION}"
    SHA512 c6716271e44fb315bf9bbbf7ac1d0c2ad32c3931f33b44dc9a1bee132d017c7dd1d394b9a1c62df4b77afc93d7c7a3e28978b67503c676e34330a2a38d460055
    HEAD_REF main
)

vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS
    FEATURES
        assimp      IVF2_WITH_ASSIMP
        audio       IVF2_WITH_AUDIO
        freetype    IVF2_WITH_FREETYPE
        implot      IVF2_WITH_IMPLOT
        midi        IVF2_WITH_MIDI
        midi-control IVF2_BUILD_MIDI
        music       IVF2_BUILD_MUSIC
        physics     IVF2_BUILD_PHYSICS
        proc        IVF2_BUILD_PROC
        renoise     IVF2_WITH_RENOISE
        vis         IVF2_BUILD_VIS
        vtk-xml     IVF2_WITH_VTK_XML
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        ${FEATURE_OPTIONS}
        -DIVF2_BUILD_EXAMPLES=OFF
        -DIVF2_BUILD_TESTS=OFF
        -DIVF2_INSTALL=ON
        -DIVF2_WARNINGS=OFF
        -DIVF2_WITH_GENERATOR=OFF
)

vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/ivf2)

# Headers and data once; notices and licence texts go with the copyright file
file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
    "${CURRENT_PACKAGES_DIR}/share/doc")

vcpkg_install_copyright(FILE_LIST
    "${SOURCE_PATH}/LICENSE"
    "${SOURCE_PATH}/THIRD_PARTY_NOTICES.md"
    "${SOURCE_PATH}/LICENSES/OFL-1.1.txt"
    "${SOURCE_PATH}/LICENSES/Apache-2.0.txt")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
