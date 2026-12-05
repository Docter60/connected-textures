cmake_minimum_required(VERSION 3.16)
project(connected_textures LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(CT_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

find_package(Threads REQUIRED)

if(CT_SANITIZE AND NOT MSVC)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Third-party single-header libraries, compiled once without project warnings
add_library(stb STATIC third_party/stb/stb_impl.c)
target_include_directories(stb SYSTEM PUBLIC third_party/stb)
target_compile_options(stb PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>)

# Everything except main(), shared by the executable and the tests
add_library(ct_core STATIC
    src/Cli.cpp
    src/Image.cpp
    src/Settings.cpp
    src/TileGradient.cpp
    src/TileSet.cpp
)
target_include_directories(ct_core PUBLIC src)
target_link_libraries(ct_core PUBLIC stb Threads::Threads)

add_executable(ct src/main.cpp)
target_link_libraries(ct PRIVATE ct_core)

foreach(target ct_core ct)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()
