cmake_minimum_required(VERSION 3.16)
project(connected_textures LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(CT_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

find_package(Threads REQUIRED)

add_executable(ct
    src/main.cpp
    src/dr_opt.cpp
    src/CTFactory.cpp
    src/WalkingGradient.cpp
)
target_link_libraries(ct PRIVATE Threads::Threads)

if(MSVC)
    target_compile_options(ct PRIVATE /W4 /permissive-)
else()
    target_compile_options(ct PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CT_SANITIZE AND NOT MSVC)
    target_compile_options(ct PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ct PRIVATE -fsanitize=address,undefined)
endif()
