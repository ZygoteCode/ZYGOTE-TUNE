# ==============================================================================
#  ZYGOTE TUNE - Vocal Pitch Intelligence & Correction Engine
#  Root build script.
#
#  Targets
#    zygote_tune_dsp     JUCE-independent C++20 DSP library (ZVIA: analysis, correction, resynthesis)
#    ZygoteTune          JUCE plugin (VST3 + Standalone) built on top of zygote_tune_dsp
#    zygote_tune_render  offline command-line renderer used by the Python benchmark harness
#    zygote_tune_tests   Catch2 unit / integration / regression tests
# ==============================================================================
cmake_minimum_required(VERSION 3.25)

project(ZygoteTune
    VERSION 0.7.0
    DESCRIPTION "ZYGOTE TUNE - Vocal Pitch Intelligence & Correction Engine"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if (MSVC)
    # Static runtime: the VST3 does not depend on the VC++ redistributable being installed.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(ZYGOTE_BUILD_PLUGIN "Build the JUCE VST3/Standalone plugin" ON)
option(ZYGOTE_BUILD_TESTS  "Build the automated tests" ON)
option(ZYGOTE_BUILD_TOOLS  "Build the offline command-line tools" ON)
option(ZYGOTE_COPY_PLUGIN  "Copy the VST3 into the system VST3 folder after building (needs admin rights)" OFF)

set(ZYGOTE_JUCE_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/External/JUCE"   CACHE PATH "JUCE source directory")
set(ZYGOTE_CATCH2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/External/Catch2" CACHE PATH "Catch2 source directory")

include(cmake/ZygoteCompilerOptions.cmake)

# ------------------------------------------------------------------------------
#  DSP library (pure C++20, no JUCE)
# ------------------------------------------------------------------------------
add_subdirectory(Source/DSP)

# ------------------------------------------------------------------------------
#  Plugin
# ------------------------------------------------------------------------------
if (ZYGOTE_BUILD_PLUGIN)
    if (NOT EXISTS "${ZYGOTE_JUCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "JUCE not found in ${ZYGOTE_JUCE_DIR}. Run scripts/fetch_dependencies.ps1 first.")
    endif()
    add_subdirectory("${ZYGOTE_JUCE_DIR}" "${CMAKE_BINARY_DIR}/External/JUCE")
    add_subdirectory(Source)
endif()

# ------------------------------------------------------------------------------
#  Offline tools
# ------------------------------------------------------------------------------
if (ZYGOTE_BUILD_TOOLS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tools/CMakeLists.txt")
    add_subdirectory(Tools)
endif()

# ------------------------------------------------------------------------------
#  Tests
# ------------------------------------------------------------------------------
if (ZYGOTE_BUILD_TESTS)
    if (NOT EXISTS "${ZYGOTE_CATCH2_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "Catch2 not found in ${ZYGOTE_CATCH2_DIR}. Run scripts/fetch_dependencies.ps1 first.")
    endif()
    enable_testing()
    add_subdirectory("${ZYGOTE_CATCH2_DIR}" "${CMAKE_BINARY_DIR}/External/Catch2" EXCLUDE_FROM_ALL)
    list(APPEND CMAKE_MODULE_PATH "${ZYGOTE_CATCH2_DIR}/extras")
    add_subdirectory(Tests)
endif()
