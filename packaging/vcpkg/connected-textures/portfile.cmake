# vcpkg port for connected-textures. Use it as an overlay port until it is in the registry:
#   vcpkg install connected-textures --overlay-ports=packaging/vcpkg
# To publish a release: set REF to its tag and SHA512 to the tarball's hash (vcpkg prints the
# right value when the hash is wrong).
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO Docter60/connected-textures
    REF "v${VERSION}"
    SHA512 0
    HEAD_REF master
)

vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS FEATURES shared-c-api CT_BUILD_SHARED)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DBUILD_TESTING=OFF
        ${FEATURE_OPTIONS}
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME connected_textures CONFIG_PATH lib/cmake/connected_textures)
vcpkg_copy_tools(TOOL_NAMES ct AUTO_CLEAN)

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
