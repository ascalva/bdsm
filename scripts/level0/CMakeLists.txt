# Leg B's scene digest (scene_digest.cpp) built against one tree's core, for run.sh (ADR-0003 2.1's
# Level 0; the P3 plan, P3.1):
#
#   cmake -S scripts/level0 -B BUILD -DLEVEL0_TREE=TREE -DLEVEL0_LIBRARY=DIR [-DCMAKE_BUILD_TYPE=...]
#   cmake --build BUILD --target scene_digest
#
# TREE's top-level CMakeLists.txt is added with no tests, benchmarks, bindings or plugins, so the
# core and the rules bdsm::core carries to the code that includes it (the floating-point contraction,
# the SIMD level) are TREE's, as for TREE's own tests. DIR holds T21's scene library (t21/): the
# working tree's, for both trees, since it calls the public API of the tree before P3 only. The
# working tree's own build also compiles the digest (tests/cpp/CMakeLists.txt: its self-test).
cmake_minimum_required(VERSION 3.25)
project(bdsm_level0 LANGUAGES CXX)

if(NOT LEVEL0_TREE OR NOT EXISTS "${LEVEL0_TREE}/core/CMakeLists.txt")
  message(FATAL_ERROR "LEVEL0_TREE must name a tree with core/CMakeLists.txt (got '${LEVEL0_TREE}')")
endif()
if(NOT LEVEL0_LIBRARY OR NOT EXISTS "${LEVEL0_LIBRARY}/t21/scenes.hpp")
  message(FATAL_ERROR "LEVEL0_LIBRARY must name a directory holding t21/scenes.hpp (got '${LEVEL0_LIBRARY}')")
endif()

# As the tree's own CMakeLists.txt sets them for its targets.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Normal variables: the tree's option() calls keep them (policy CMP0077).
set(BDSM_BUILD_TESTS OFF)
set(BDSM_BUILD_BENCH OFF)
set(BDSM_BUILD_PYTHON OFF)
set(BDSM_BUILD_PLUGINS OFF)
add_subdirectory("${LEVEL0_TREE}" tree EXCLUDE_FROM_ALL)

add_executable(scene_digest scene_digest.cpp)
target_include_directories(scene_digest PRIVATE "${LEVEL0_LIBRARY}")
target_link_libraries(scene_digest PRIVATE bdsm::core bdsm_warnings)
