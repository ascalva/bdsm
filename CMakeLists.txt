cmake_minimum_required(VERSION 3.25)

# macOS 11 is the oldest macOS the binaries run on (ADR-0003 5.6, approved 2026-12-07): the pools'
# parking (libc++'s atomic wait) and the plugin's audio workgroups (os_workgroup_*,
# AudioWorkIntervalCreate) need it, and it is the first macOS on Apple silicon, the only Mac this
# project builds for. With no target, the compiler builds for its SDK's macOS (27 here): the
# binaries then load on no older macOS, and a call to an API newer than the minimum goes unnoticed,
# where at 11.0 it warns (-Wunguarded-availability-new; an error under -Werror). Set before
# project(), as a cache entry (CMake's documented means), so that every target of every build tree
# is built alike: the core, the tests, the benchmarks, bdsmcore and the plugins. A value given with -D
# is kept; an empty one is replaced, since CMake left the entry empty in every tree configured
# before this default. The MACOSX_DEPLOYMENT_TARGET environment variable is not read.
# pyproject.toml repeats the value for bdsmcore's wheel tag. Other platforms ignore it.
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING
      "Oldest macOS the binaries run on (ADR-0003 5.6: 11.0; empty means 11.0)" FORCE)
endif()

project(bdsm_engine VERSION 0.1.0 DESCRIPTION "Physical-modeling instrument engine" LANGUAGES CXX)

option(BDSM_BUILD_TESTS "Build the Catch2 test suite" ON)
option(BDSM_BUILD_BENCH "Build the Google Benchmark suite" ON)
option(BDSM_BUILD_PYTHON "Build the Python modules bdsmcore and bdsmbody" OFF)
option(BDSM_FLOAT "Use float in the audio path: the non-default float configuration (the default is double)" OFF)
option(BDSM_EMBEDDED "Cross-compile the core for Cortex-M7 (core and firmware smoke only)" OFF)
option(BDSM_WERROR "Treat warnings as errors" OFF)
option(BDSM_BUILD_PLUGINS "Build the JUCE plugins (BDSM Piano) and, with BDSM_BUILD_TESTS, their tests; fetches JUCE" OFF)
# What the BDSM Piano plug-in plays (ADR-0002's step A9). grand: the whole piano, engine/grand_piano.hpp. stub: a quiet
# sine per key, engine/stub_piano.hpp, which stands in for it until the piano is fast enough to be played (ADR-0017).
# On that day this default becomes grand, and nothing else changes.
set(BDSM_PIANO_ENGINE "stub" CACHE STRING "What the BDSM Piano plug-in plays: stub (a sine per key) or grand (the piano)")
set_property(CACHE BDSM_PIANO_ENGINE PROPERTY STRINGS stub grand)
if(NOT BDSM_PIANO_ENGINE MATCHES "^(stub|grand)$")
  message(FATAL_ERROR "BDSM_PIANO_ENGINE is '${BDSM_PIANO_ENGINE}': stub or grand")
endif()
set(BDSM_SANITIZE "" CACHE STRING "Sanitizers to enable: 'address;undefined', 'realtime' or 'thread'")
# The SIMD layer's instruction-set level (core/include/bdsm/simd/simd.hpp; ADR-0003 2.5 and 6.2):
# one per build, chosen here, never at run time. native: the target's floor (NEON on arm64, SSE2
# on x86-64, the scalar backend elsewhere); scalar: the scalar reference backend everywhere;
# avx2: x86-64 with AVX2 and FMA (-mavx2 -mfma on every target of the build). CI checks the AVX2
# backend against the scalar reference in every x86 job (tests/cpp: test_simd_avx2) without
# building at this level: with FMA, GCC and the macOS SDK fuse x86's multiply-adds, which changes
# x86 results once, ADR-0003 Q9's Level-1 step through the accuracy gate; M11 tunes AVX2.
set(BDSM_SIMD_LEVEL "native" CACHE STRING "SIMD instruction-set level: native, scalar or avx2")
set_property(CACHE BDSM_SIMD_LEVEL PROPERTY STRINGS native scalar avx2)
if(NOT BDSM_SIMD_LEVEL MATCHES "^(native|scalar|avx2)$")
  message(FATAL_ERROR "BDSM_SIMD_LEVEL is '${BDSM_SIMD_LEVEL}': native, scalar or avx2")
endif()

# The audio path is double unless BDSM_FLOAT is ON (decided 2026-12-07; PROGRESS open question
# 23). BDSM_DOUBLE, which selected double while float was the default, is gone: a tree
# configured before the switch still holds it in its cache, and an old command line may pass
# it. It is dropped either way, so the tree builds the default unless BDSM_FLOAT says otherwise.
if(DEFINED CACHE{BDSM_DOUBLE})
  message(STATUS "BDSM_DOUBLE is ignored and dropped from the cache: the audio path is double by "
                 "default, and -DBDSM_FLOAT=ON selects float")
  unset(BDSM_DOUBLE CACHE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(BdsmCompilerOptions)
include(BdsmSimdLevel)

# JUCE compiles C sources and requires the top-level project to enable C. Only the plugins
# need it: the core, its tests and the Cortex-M7 build stay C++ only.
if(BDSM_BUILD_PLUGINS AND NOT BDSM_EMBEDDED)
  enable_language(C)
endif()

add_subdirectory(core)

if(BDSM_EMBEDDED)
  add_subdirectory(tests/embedded)
  return()
endif()

# Header-only pool parts outside the core (ParkWait: atomic wait, which 5.1 keeps out of core/).
add_subdirectory(pools)

if(BDSM_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests/cpp)
endif()

if(BDSM_BUILD_BENCH)
  add_subdirectory(bench)
endif()

if(BDSM_BUILD_PYTHON)
  # bdsmcore is a shared module, so the static core linked into it must be position-
  # independent. Nothing else needs PIC, and the Cortex-M7 firmware must not have it.
  set_property(TARGET bdsm_core PROPERTY POSITION_INDEPENDENT_CODE ON)
  add_subdirectory(bindings/python)
endif()

# The plugins (plugin/) are the only targets that use JUCE; the core never includes it.
# VST3 and AU binaries are shared modules, so the static core linked into them must be
# position-independent too (Linux; macOS and Windows code is anyway).
if(BDSM_BUILD_PLUGINS)
  set_property(TARGET bdsm_core PROPERTY POSITION_INDEPENDENT_CODE ON)
  add_subdirectory(plugin)
  if(BDSM_BUILD_TESTS)
    add_subdirectory(tests/plugin)
  endif()
endif()
