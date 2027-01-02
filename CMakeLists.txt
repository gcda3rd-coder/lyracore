# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
cmake_minimum_required(VERSION 3.22)
project(LyricoreVocalSuite VERSION 0.12.0 LANGUAGES C CXX)

# C++17 everywhere: the Akai MPC Plugin SDK compiles with -std=c++17, and the shared code
# must build unchanged for both editions.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LYRICORE_BUILD_TESTS   "Build unit tests" ON)
option(LYRICORE_BUILD_TOOLS   "Build developer tools (parameter export)" ON)
option(LYRICORE_BUILD_DESKTOP "Build the JUCE desktop edition (VST3 / AU / Standalone)" OFF)
set(LYRICORE_JUCE_DIR "" CACHE PATH "Local JUCE 9 checkout (empty = download JUCE 9.0.7)")
if(LYRICORE_BUILD_DESKTOP)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)   # the shared DSP goes into plugin shared libraries
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

if(MSVC)
    set(LYRICORE_WARNINGS /W4 /permissive-)
else()
    set(LYRICORE_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion -Wdouble-promotion)
endif()

# ---- Shared parameters (single source of truth for both editions)
add_library(lyricore_params STATIC Shared_Parameters/src/ParamMath.cpp)
target_include_directories(lyricore_params PUBLIC Shared_Parameters/include)
target_compile_options(lyricore_params PRIVATE ${LYRICORE_WARNINGS})

# ---- WORLD vocoder (M. Morise, modified BSD; Shared_DSP/third_party/world): Tune Sound "Best"
add_library(lyricore_world STATIC
    Shared_DSP/third_party/world/cheaptrick.cpp Shared_DSP/third_party/world/common.cpp Shared_DSP/third_party/world/d4c.cpp
    Shared_DSP/third_party/world/fft.cpp Shared_DSP/third_party/world/matlabfunctions.cpp
    Shared_DSP/third_party/world/synthesisrealtime.cpp)
target_include_directories(lyricore_world PUBLIC Shared_DSP/third_party/world)
set_target_properties(lyricore_world PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
if(MSVC)
    target_compile_options(lyricore_world PRIVATE /W0)
else()
    target_compile_options(lyricore_world PRIVATE -w)
endif()

# ---- Shared DSP
add_library(lyricore_dsp STATIC
    Shared_DSP/src/Oversampler.cpp
    Shared_DSP/src/Fft.cpp
    Shared_DSP/src/modules/IntelligentModules.cpp
    Shared_DSP/src/modules/PitchModule.cpp
    Shared_DSP/src/modules/WorldTune.cpp
    Morph_Engine/src/MorphEngine.cpp
    Shared_DSP/src/modules/EqModules.cpp
    Shared_DSP/src/modules/DynamicsModules.cpp
    Shared_DSP/src/modules/FxModules.cpp
    Shared_DSP/src/engine/Engine.cpp
    Shared_DSP/src/presets/Presets.cpp
    Shared_DSP/src/presets/FactoryPresets.cpp)
target_include_directories(lyricore_dsp PUBLIC Shared_DSP/include Morph_Engine/include)
find_package(Threads REQUIRED)
target_link_libraries(lyricore_dsp PUBLIC lyricore_params lyricore_world Threads::Threads)
target_compile_options(lyricore_dsp PRIVATE ${LYRICORE_WARNINGS})

if(LYRICORE_BUILD_TOOLS)
    add_executable(param_export Tools/param_export.cpp)
    target_link_libraries(param_export PRIVATE lyricore_params)
    target_compile_options(param_export PRIVATE ${LYRICORE_WARNINGS})
    add_executable(lyricore_render Tools/render.cpp)
    target_link_libraries(lyricore_render PRIVATE lyricore_dsp)
    target_compile_options(lyricore_render PRIVATE ${LYRICORE_WARNINGS})
endif()

if(LYRICORE_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)
    add_executable(lyricore_tests
        Tests/TestMain.cpp
        Tests/test_params.cpp
        Tests/test_dsp_utils.cpp
        Tests/test_oversampler.cpp
        Tests/test_modules.cpp
        Tests/test_engine.cpp
        Tests/test_intelligent.cpp
        Tests/test_pitch_morph.cpp
        Tests/test_presets.cpp)
    target_link_libraries(lyricore_tests PRIVATE lyricore_params lyricore_dsp Threads::Threads)
    target_include_directories(lyricore_tests PRIVATE Tests)
    add_test(NAME lyricore_tests COMMAND lyricore_tests)
endif()

if(LYRICORE_BUILD_DESKTOP)
    add_subdirectory(Desktop)
endif()
