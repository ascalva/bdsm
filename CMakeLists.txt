cmake_minimum_required(VERSION 3.25)

project(pm_engine VERSION 0.1.0 DESCRIPTION "Physical-modeling instrument engine" LANGUAGES CXX)

option(PM_BUILD_TESTS "Build the Catch2 test suite" ON)
option(PM_BUILD_BENCH "Build the Google Benchmark suite" ON)
option(PM_BUILD_PYTHON "Build the pmcore Python module" OFF)
option(PM_FLOAT "Use float in the audio path: the non-default float configuration (the default is double)" OFF)
option(PM_EMBEDDED "Cross-compile the core for Cortex-M7 (core and firmware smoke only)" OFF)
option(PM_WERROR "Treat warnings as errors" OFF)
option(PM_BUILD_PLUGINS "Build the JUCE plugins (PM Piano) and, with PM_BUILD_TESTS, their tests; fetches JUCE" OFF)
set(PM_SANITIZE "" CACHE STRING "Sanitizers to enable: 'address;undefined', 'realtime' or 'thread'")

# The audio path is double unless PM_FLOAT is ON (decided 2026-12-07; PROGRESS open question
# 23). PM_DOUBLE, which selected double while float was the default, is gone: a tree
# configured before the switch still holds it in its cache, and an old command line may pass
# it. It is dropped either way, so the tree builds the default unless PM_FLOAT says otherwise.
if(DEFINED CACHE{PM_DOUBLE})
  message(STATUS "PM_DOUBLE is ignored and dropped from the cache: the audio path is double by "
                 "default, and -DPM_FLOAT=ON selects float")
  unset(PM_DOUBLE CACHE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PmCompilerOptions)

# JUCE compiles C sources and requires the top-level project to enable C. Only the plugins
# need it: the core, its tests and the Cortex-M7 build stay C++ only.
if(PM_BUILD_PLUGINS AND NOT PM_EMBEDDED)
  enable_language(C)
endif()

add_subdirectory(core)

if(PM_EMBEDDED)
  add_subdirectory(tests/embedded)
  return()
endif()

if(PM_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests/cpp)
endif()

if(PM_BUILD_BENCH)
  add_subdirectory(bench)
endif()

if(PM_BUILD_PYTHON)
  # pmcore is a shared module, so the static core linked into it must be position-
  # independent. Nothing else needs PIC, and the Cortex-M7 firmware must not have it.
  set_property(TARGET pm_core PROPERTY POSITION_INDEPENDENT_CODE ON)
  add_subdirectory(bindings/python)
endif()

# The plugins (plugin/) are the only targets that use JUCE; the core never includes it.
# VST3 and AU binaries are shared modules, so the static core linked into them must be
# position-independent too (Linux; macOS and Windows code is anyway).
if(PM_BUILD_PLUGINS)
  set_property(TARGET pm_core PROPERTY POSITION_INDEPENDENT_CODE ON)
  add_subdirectory(plugin)
  if(PM_BUILD_TESTS)
    add_subdirectory(tests/plugin)
  endif()
endif()
