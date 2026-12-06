cmake_minimum_required(VERSION 3.16)
project(connected_textures VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(CT_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(CT_BUILD_SHARED "Build the shared library with the C API (used by the Python bindings)" ON)

find_package(Threads REQUIRED)
include(GNUInstallDirs)

# Static libraries are linked into the shared library, so they need position-independent code;
# only the C API is exported from it
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(CT_SANITIZE AND NOT MSVC)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Third-party single-header libraries, compiled once without project warnings
add_library(stb STATIC third_party/stb/stb_impl.c)
target_include_directories(stb SYSTEM PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb>)
target_compile_options(stb PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>)

# miniz: deflate compression for the PNG writer
add_library(miniz STATIC third_party/miniz/miniz.c)
target_include_directories(miniz SYSTEM PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz>)
target_compile_definitions(miniz PUBLIC MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ARCHIVE_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
target_compile_options(miniz PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>)

# The C++ library: everything except main(), shared by the executable, the C API and the tests
set(CT_HEADERS
    src/Blend.h
    src/Check.h
    src/Cli.h
    src/Decorate.h
    src/Export.h
    src/Hex.h
    src/Level.h
    src/Package.h
    src/Image.h
    src/Palette.h
    src/Parallel.h
    src/Scripts.h
    src/Settings.h
    src/TileGradient.h
    src/TileSet.h
    src/Version.h
)
add_library(ct_core STATIC
    src/Blend.cpp
    src/Check.cpp
    src/Cli.cpp
    src/Export.cpp
    src/ExportDetail.h
    src/Hex.cpp
    src/Level.cpp
    src/Package.cpp
    src/Scripts.cpp
    src/Decorate.cpp
    src/Image.cpp
    src/Palette.cpp
    src/Settings.cpp
    src/TileGradient.cpp
    src/TileSet.cpp
    src/Version.cpp
    ${CT_HEADERS}
)
set_target_properties(ct_core PROPERTIES EXPORT_NAME core)
# The bundled libraries install under names of their own, so they cannot clash with other copies
set_target_properties(stb PROPERTIES OUTPUT_NAME ct_stb EXPORT_NAME stb)
set_target_properties(miniz PROPERTIES OUTPUT_NAME ct_miniz EXPORT_NAME miniz)
target_include_directories(ct_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/connected_textures>)
target_compile_definitions(ct_core PRIVATE CT_VERSION="${PROJECT_VERSION}")
target_link_libraries(ct_core PUBLIC Threads::Threads PRIVATE stb miniz)
add_library(connected_textures::core ALIAS ct_core)

# The web version (WebAssembly), built with Emscripten:
#   emcmake cmake -B build-web && cmake --build build-web
# then serve build-web/web (for example python3 -m http.server -d build-web/web) and open it
if(EMSCRIPTEN)
    add_executable(ct_web web/web.cpp)
    target_link_libraries(ct_web PRIVATE ct_core)
    target_compile_options(ct_web PRIVATE -Wall -Wextra -Wpedantic)
    set_target_properties(ct_web PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/web)
    target_link_options(ct_web PRIVATE
        -sMODULARIZE=1 -sEXPORT_NAME=createConnectedTextures -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1048576
        -sEXPORTED_FUNCTIONS=_malloc,_free -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToNewUTF8,HEAPU8,HEAPU32
        -sENVIRONMENT=web,worker -fexceptions)
    target_compile_options(ct_core PRIVATE -fexceptions)
    target_compile_options(ct_web PRIVATE -fexceptions)
    # The page, with addresses that change with the files' contents (see web/page.cmake)
    set(CT_WEB_OUT ${CMAKE_CURRENT_BINARY_DIR}/web)
    set(CT_WEB_FILES index.html app.js samples.js worker.js sw.js manifest.webmanifest icon.svg icon-192.png
        icon-512.png)
    list(TRANSFORM CT_WEB_FILES PREPEND ${CT_WEB_OUT}/ OUTPUT_VARIABLE CT_WEB_OUTPUTS)
    list(TRANSFORM CT_WEB_FILES PREPEND web/ OUTPUT_VARIABLE CT_WEB_SOURCES)
    add_custom_command(OUTPUT ${CT_WEB_OUTPUTS}
        COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/web -DOUT=${CT_WEB_OUT}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/web/page.cmake
        DEPENDS ${CT_WEB_SOURCES} web/page.cmake ct_web
        COMMENT "Writing the web page")
    add_custom_target(ct_web_page ALL DEPENDS ${CT_WEB_OUTPUTS})
    return()
endif()

add_executable(ct src/main.cpp)
target_link_libraries(ct PRIVATE ct_core)

set(CT_WARNING_TARGETS ct_core ct)

# The C API, as a shared library for other languages and engines
if(CT_BUILD_SHARED)
    add_library(connected_textures SHARED src/CApi.cpp src/connected_textures.h)
    target_include_directories(connected_textures PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    target_compile_definitions(connected_textures PUBLIC CT_SHARED PRIVATE CT_BUILDING_LIBRARY)
    target_link_libraries(connected_textures PRIVATE ct_core)
    if(NOT SKBUILD) # wheels cannot hold the symbolic links of versioned libraries
        set_target_properties(connected_textures PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})
    endif()
    add_library(connected_textures::connected_textures ALIAS connected_textures)
    list(APPEND CT_WARNING_TARGETS connected_textures)
endif()

foreach(target ${CT_WARNING_TARGETS})
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

# The Godot editor plugin, as a zip to unpack into a project: cmake --build build --target godot_addon
add_custom_target(godot_addon
    COMMAND ${CMAKE_COMMAND} -E tar cf ${CMAKE_CURRENT_BINARY_DIR}/connected-textures-godot-addon.zip --format=zip addons
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/packaging/godot
    COMMENT "Packing connected-textures-godot-addon.zip"
    VERBATIM)

# The sample Godot project and GameMaker package: cmake --build build --target examples
add_custom_target(examples
    COMMAND ${CMAKE_COMMAND} -DCT=$<TARGET_FILE:ct> -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/examples -P ${CMAKE_CURRENT_SOURCE_DIR}/examples/make_examples.cmake
    DEPENDS ct
    COMMENT "Writing the sample projects"
    VERBATIM)

# The Aseprite extension: cmake --build build --target aseprite_extension
add_custom_target(aseprite_extension
    COMMAND ${CMAKE_COMMAND} -E tar cf ${CMAKE_CURRENT_BINARY_DIR}/connected-textures.aseprite-extension --format=zip
            package.json connected-textures.lua
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/packaging/aseprite
    COMMENT "Packing connected-textures.aseprite-extension"
    VERBATIM)

# A Python wheel (pyproject.toml, built by scikit-build-core): the module next to the library it
# loads, and the program as a command
if(SKBUILD)
    if(NOT CT_BUILD_SHARED)
        message(FATAL_ERROR "The Python wheel needs CT_BUILD_SHARED")
    endif()
    install(TARGETS connected_textures LIBRARY DESTINATION . RUNTIME DESTINATION .)
    install(FILES python/connected_textures.py DESTINATION .)
    install(TARGETS ct RUNTIME DESTINATION ${SKBUILD_SCRIPTS_DIR})
    return()
endif()

# Installation: the program, the libraries and headers, a CMake package, and the Python module
include(CMakePackageConfigHelpers)
set(CT_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/connected_textures)
install(TARGETS ct RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
set(CT_INSTALL_TARGETS ct_core stb miniz)
if(CT_BUILD_SHARED)
    list(APPEND CT_INSTALL_TARGETS connected_textures)
    install(FILES src/connected_textures.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()
install(TARGETS ${CT_INSTALL_TARGETS} EXPORT connected_texturesTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${CT_HEADERS} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/connected_textures)
install(EXPORT connected_texturesTargets NAMESPACE connected_textures:: DESTINATION ${CT_CMAKE_DIR})
configure_package_config_file(cmake/connected_texturesConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/connected_texturesConfig.cmake INSTALL_DESTINATION ${CT_CMAKE_DIR})
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/connected_texturesConfigVersion.cmake
    COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/connected_texturesConfig.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/connected_texturesConfigVersion.cmake
        DESTINATION ${CT_CMAKE_DIR})
install(FILES python/connected_textures.py DESTINATION ${CMAKE_INSTALL_DATADIR}/connected_textures/python)

# Tests: run with ctest after building
include(CTest)
if(BUILD_TESTING)
    add_executable(ct_tests test/tests.cpp)
    target_link_libraries(ct_tests PRIVATE ct_core)
    target_compile_definitions(ct_tests PRIVATE CT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(ct_tests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(ct_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME unit_tests COMMAND ct_tests)
    # The web version's functions, built natively (the WebAssembly build needs Emscripten)
    add_executable(ct_web_test test/web_test.cpp web/web.cpp)
    target_link_libraries(ct_web_test PRIVATE ct_core)
    add_test(NAME web_functions COMMAND ct_web_test)

    # The C API from C, and the Python bindings on top of it
    if(CT_BUILD_SHARED)
        add_executable(ct_capi_test test/capi_test.c)
        target_link_libraries(ct_capi_test PRIVATE connected_textures)
        add_test(NAME c_api COMMAND ct_capi_test)
        find_package(Python3 COMPONENTS Interpreter)
        # An instrumented library cannot be loaded into an uninstrumented Python
        if(Python3_Interpreter_FOUND AND NOT CT_SANITIZE)
            add_test(NAME python_bindings
                     COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/python/test_connected_textures.py)
            set_tests_properties(python_bindings PROPERTIES
                                 ENVIRONMENT "CT_LIBRARY=$<TARGET_FILE:connected_textures>;PYTHONDONTWRITEBYTECODE=1")
        endif()
    endif()

    # End-to-end runs of the executable
    set(CT_TEST_OUT ${CMAKE_CURRENT_BINARY_DIR}/test_output)
    file(MAKE_DIRECTORY ${CT_TEST_OUT})
    set(CT_TEST_IMAGES -t ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png -b ${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png)
    # Unity rule tiles and LDtk rules, matched as the engines do on random maps
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME engine_rules
                 COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/test/engine_rules.py $<TARGET_FILE:ct>
                         ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png ${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png
                         ${CT_TEST_OUT}/rules)
        # Levels for Tiled, Godot, LDtk and GameMaker, and the packages, drawn as the preview draws them
        add_test(NAME levels
                 COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/test/levels.py $<TARGET_FILE:ct>
                         ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png ${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png
                         ${CT_TEST_OUT}/levels)
    endif()
    file(WRITE ${CT_TEST_OUT}/level.txt "0000\n0110\n0000\n")
    add_test(NAME cli_rejects_tiled_map_without_tile_set
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/lvl.png --level ${CT_TEST_OUT}/level.txt
                        --level-out ${CT_TEST_OUT}/lvl.tmx)
    add_test(NAME cli_rejects_level_with_missing_terrain
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/lvl.png --level ${CMAKE_CURRENT_SOURCE_DIR}/test/level3.txt
                        --level-out ${CT_TEST_OUT}/lvl.txt)
    add_test(NAME cli_rejects_gamemaker_package_for_isometric
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/lvl.png --isometric
                        --gamemaker-package ${CT_TEST_OUT}/lvl.yymps)
    set_tests_properties(cli_rejects_tiled_map_without_tile_set cli_rejects_level_with_missing_terrain
                         cli_rejects_gamemaker_package_for_isometric PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli_rejects_unity_for_three_corner_terrains
             COMMAND ct --terrain ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png
                        --terrain ${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png
                        --terrain ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png -o ${CT_TEST_OUT}/unity3.png --unity)
    add_test(NAME cli_rejects_ldtk_for_isometric
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/ldtk_iso.png --isometric --ldtk ${CT_TEST_OUT}/iso.ldtk)
    set_tests_properties(cli_rejects_unity_for_three_corner_terrains cli_rejects_ldtk_for_isometric
                         PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli_generates_sheet
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/sheet.png --seed 1 --split --preview ${CT_TEST_OUT}/preview.png)
    add_test(NAME cli_legacy_settings_and_layout
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/legacy.png --seed 1 --layout legacy
                     -s ${CMAKE_CURRENT_SOURCE_DIR}/test/legacy_settings.txt)
    add_test(NAME cli_count COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/count.png --count 2 --curve wave)
    add_test(NAME cli_variants COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/variants.png --variants 3 --split
                                       --preview ${CT_TEST_OUT}/variants_preview.png)
    add_test(NAME cli_rejects_variants_for_legacy
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --variants 2 --layout legacy)
    add_test(NAME cli_depth16 COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/depth16.png --seed 1 --depth 16)
    add_test(NAME cli_maps_and_mask
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/maps.png --seed 1 --mask --split
                     --map normal=${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png,${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png
                     --map rough:data=${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png,${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png)
    add_test(NAME cli_pixel_art COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/pixel.png --blend 0.1 --dither ordered)
    add_test(NAME cli_height_maps
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/height.png --height 0.5
                     --top-height ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png
                     --bottom-height ${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png)
    add_test(NAME cli_blob COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/blob.png --layout blob --variants 2
                                   --preview ${CT_TEST_OUT}/blob_preview.png)
    add_test(NAME cli_gamemaker COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/gamemaker.png --layout gamemaker)
    add_test(NAME cli_gamemaker16 COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/gamemaker16.png --layout gamemaker16)
    add_test(NAME cli_rejects_variants_for_gamemaker
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --layout gamemaker --variants 2)
    add_test(NAME cli_rpgmaker COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/rpgmaker.png --layout rpgmaker)
    add_test(NAME cli_rpgmaker_xp COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/rpgmaker_xp.png --layout rpgmaker-xp)
    add_test(NAME cli_exports_dual COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/export_dual.png --variants 2
                                           --tiled ${CT_TEST_OUT}/export_dual.tsx --godot ${CT_TEST_OUT}/export_dual.tres)
    add_test(NAME cli_exports_gamemaker
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/export_gm.png --layout gamemaker
                     --tiled ${CT_TEST_OUT}/export_gm.tsx --godot ${CT_TEST_OUT}/export_gm.tres
                     --gamemaker ${CT_TEST_OUT}/export_gm.txt --gml ${CT_TEST_OUT}/export_gm.gml
                     --gml1 ${CT_TEST_OUT}/export_gm1.gml)
    add_test(NAME cli_scripts
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/scripts.png --crossings 2 --variants 2
                     --gdscript ${CT_TEST_OUT}/scripts.gd --gml ${CT_TEST_OUT}/scripts.gml --gml1 ${CT_TEST_OUT}/scripts1.gml)
    set(CT_TEST_TERRAINS --terrain ${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png --terrain none
                         --terrain ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png)
    add_test(NAME cli_paths
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/paths.png --layout paths --variants 2
                     --preview ${CT_TEST_OUT}/paths_preview.png --tiled ${CT_TEST_OUT}/paths.tsx
                     --godot ${CT_TEST_OUT}/paths.tres --gml ${CT_TEST_OUT}/paths.gml)
    add_test(NAME cli_layered_paths
             COMMAND ct ${CT_TEST_TERRAINS} -o ${CT_TEST_OUT}/layered_paths.png --layout paths --json ${CT_TEST_OUT}/layered_paths.json)
    add_test(NAME cli_decorations
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/decorated.png --cliff 0.1 --edge-width 0.04
                     --edge-color "#ffffff80" --shade-width 0.05 --cliff-texture ${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png)
    add_test(NAME cli_palette
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/palette.png --colors 16 --split --preview ${CT_TEST_OUT}/palette_preview.png)
    add_test(NAME cli_rejects_palette_and_colors
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --colors 16 --palette ${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png)
    add_test(NAME cli_shaders
             COMMAND ct ${CT_TEST_TERRAINS} -o ${CT_TEST_OUT}/shaders.png --godot ${CT_TEST_OUT}/shaders.tres
                     --godot-shader ${CT_TEST_OUT}/shaders.gdshader --gm-shader ${CT_TEST_OUT}/shd_terrain
                     --glsl ${CT_TEST_OUT}/shaders.frag)
    add_test(NAME cli_isometric
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/iso.png --isometric --layout blob --preview ${CT_TEST_OUT}/iso_preview.png
                     --godot ${CT_TEST_OUT}/iso.tres --tiled ${CT_TEST_OUT}/iso.tsx)
    add_test(NAME cli_rejects_isometric_gamemaker COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --isometric --layout gamemaker)
    file(WRITE ${CT_TEST_OUT}/batch.txt
         "# A manifest for the batch test\n"
         "-t \"${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png\" -b \"${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png\" -o batch_a.png --seed 1\n"
         "\n"
         "-t \"${CMAKE_CURRENT_SOURCE_DIR}/test/white128.png\" -b \"${CMAKE_CURRENT_SOURCE_DIR}/test/black128.png\" -o 'batch b.png' --layout blob  # comment\n")
    add_test(NAME cli_batch COMMAND ct --batch ${CT_TEST_OUT}/batch.txt --atlas ${CT_TEST_OUT}/atlas.png)
    add_test(NAME cli_rejects_atlas_without_batch COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --atlas ${CT_TEST_OUT}/x_atlas.png)
    add_test(NAME cli_rejects_gdscript_for_blob
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --layout blob --gdscript ${CT_TEST_OUT}/x.gd)
    add_test(NAME cli_terrains
             COMMAND ct ${CT_TEST_TERRAINS} -o ${CT_TEST_OUT}/terrains.png --mask --preview ${CT_TEST_OUT}/terrains_preview.png
                     --tiled ${CT_TEST_OUT}/terrains.tsx --godot ${CT_TEST_OUT}/terrains.tres --json ${CT_TEST_OUT}/terrains.json)
    # The sheets the program writes pass the sheet check
    add_test(NAME cli_check_terrains COMMAND ct --check ${CT_TEST_OUT}/terrains.json)
    add_test(NAME cli_check_layered_paths COMMAND ct --check ${CT_TEST_OUT}/layered_paths.json)
    set_tests_properties(cli_check_terrains PROPERTIES DEPENDS cli_terrains)
    set_tests_properties(cli_check_layered_paths PROPERTIES DEPENDS cli_layered_paths)
    add_test(NAME cli_hex
             COMMAND ct ${CT_TEST_TERRAINS} -o ${CT_TEST_OUT}/hex.png --layout hex --variants 2
                     --preview ${CT_TEST_OUT}/hex_preview.png --godot ${CT_TEST_OUT}/hex.tres --json ${CT_TEST_OUT}/hex.json)
    add_test(NAME cli_layered_gamemaker
             COMMAND ct ${CT_TEST_TERRAINS} -o ${CT_TEST_OUT}/layered.png --layout gamemaker --frames 2 --tide 0.02
                     --gamemaker ${CT_TEST_OUT}/layered.txt --godot ${CT_TEST_OUT}/layered.tres)
    add_test(NAME cli_crossings_and_frames
             COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/crossings.png --crossings 3 --frames 2 --flow "1,0 0,0"
                     --preview ${CT_TEST_OUT}/crossings_preview.png --tiled ${CT_TEST_OUT}/crossings.tsx)
    add_test(NAME cli_rejects_terrains_for_legacy COMMAND ct ${CT_TEST_TERRAINS} -o ${CT_TEST_OUT}/x.png --layout legacy)
    add_test(NAME cli_rejects_crossings_for_blob COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --layout blob --crossings 2)
    add_test(NAME cli_help COMMAND ct --help)
    add_test(NAME cli_version COMMAND ct --version)
    set_tests_properties(cli_version PROPERTIES PASS_REGULAR_EXPRESSION "^ct ${PROJECT_VERSION}")
    add_test(NAME cli_rejects_missing_image COMMAND ct -t missing.png -b missing.png -o ${CT_TEST_OUT}/x.png)
    add_test(NAME cli_rejects_unknown_option COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --bogus 1)
    add_test(NAME cli_rejects_bad_setting COMMAND ct ${CT_TEST_IMAGES} -o ${CT_TEST_OUT}/x.png --seam 1.5)
    set_tests_properties(cli_rejects_missing_image cli_rejects_unknown_option cli_rejects_bad_setting
                     cli_rejects_variants_for_legacy cli_rejects_variants_for_gamemaker
                     cli_rejects_gdscript_for_blob cli_rejects_palette_and_colors cli_rejects_isometric_gamemaker cli_rejects_atlas_without_batch
                     cli_rejects_terrains_for_legacy cli_rejects_crossings_for_blob
                         PROPERTIES WILL_FAIL TRUE)
endif()
