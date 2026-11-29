cmake_minimum_required(VERSION 3.22)

# Universal binary (Apple Silicon + Intel) for Logic Pro. Must be set before project().
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(SBAudio LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE is fetched once for all plugins. Use a local checkout with -DJUCE_DIR=/path/to/JUCE.
if(DEFINED JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

include(FetchContent)

# ARA SDK (Celemony, Apache 2.0): lets plugins such as Delta read the regions on their track
# directly in Logic (like Melodyne). Only used by plugins with IS_ARA_EFFECT TRUE.
if(DEFINED ARA_SDK_DIR)
    juce_set_ara_sdk_path(${ARA_SDK_DIR})
else()
    FetchContent_Declare(ARA_SDK
        GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
        GIT_TAG releases/2.2.0
        GIT_SHALLOW TRUE
        GIT_SUBMODULES_RECURSE TRUE
        SOURCE_SUBDIR _no_cmake_build)   # headers/sources only, JUCE compiles what it needs
    FetchContent_MakeAvailable(ARA_SDK)
    juce_set_ara_sdk_path(${ara_sdk_SOURCE_DIR})
endif()

include(cmake/SBAudio.cmake)

# Shared SB Audio code (look & feel, colours, meters …)
juce_add_module(shared/sbaudio_common)

# Tests: plugins with a tests/ folder get a <Name>Tests console app (run by scripts/build.sh).
option(SBAUDIO_TESTS "Build the plugin tests" ON)
if(SBAUDIO_TESTS)
    enable_testing()
endif()

# ---- Plugins -------------------------------------------------------------
# Build a single plugin only: cmake -B build -DSBAUDIO_ONLY=VoxPilot
set(SBAUDIO_ONLY "" CACHE STRING "Configure only this plugin (empty = all)")

file(GLOB SBAUDIO_PLUGIN_DIRS LIST_DIRECTORIES true ${CMAKE_CURRENT_SOURCE_DIR}/plugins/*)
foreach(dir ${SBAUDIO_PLUGIN_DIRS})
    get_filename_component(name ${dir} NAME)
    if(IS_DIRECTORY ${dir} AND EXISTS ${dir}/CMakeLists.txt AND NOT name MATCHES "^_")
        if(SBAUDIO_ONLY STREQUAL "" OR SBAUDIO_ONLY STREQUAL name)
            add_subdirectory(${dir})
        endif()
    endif()
endforeach()
