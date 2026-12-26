cmake_minimum_required(VERSION 3.25)

project(InfinityLauncher
    VERSION 0.2.0
    DESCRIPTION "One launcher for every game in the Infinity network"
    LANGUAGES C CXX)
# "rc.1" in a release candidate (0.2.0-rc.1), "" in a finished version. A candidate keeps to itself: src/core/platform/Candidate.h
set(INFINITY_CANDIDATE "rc.1")
set(INFINITY_FULL_VERSION "${PROJECT_VERSION}")
if(INFINITY_CANDIDATE)
    string(APPEND INFINITY_FULL_VERSION "-${INFINITY_CANDIDATE}")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF) # no C++20 modules: CMake would otherwise look for libc++'s std module

# The UI kit embeds its fonts with #embed, which only Clang offers in C++ (llvm-mingw on Windows, clang on Linux).
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Infinity Launcher builds with Clang (llvm-mingw on Windows). Found: ${CMAKE_CXX_COMPILER_ID}")
endif()

option(INFINITY_BUILD_TESTS "Build the unit tests" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Warnings)
include(Dependencies)

add_subdirectory(third_party/imgui)
add_subdirectory(third_party/npln)
add_subdirectory(src)

if(INFINITY_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
