# T21's frozen reference (ADR-0003 7.3's ReferenceCluster; the P1 plan, P1.2): the code of one commit, built
# beside today's into the test program that compares the two (tests/cpp/t21/test_t21_frozen.cpp).
#
# core/ and tests/ hold copies, byte for byte, that scripts/freeze_reference.py made and MANIFEST.sha256
# lists. They are never edited; the script says when they are made anew. This file is not one of them.
#
# Two versions of one engine cannot live in one program under one name. So the copies are compiled with the
# word `pm` replaced: every `namespace pm` and `pm::` in them, and in T21's frozen scene library, reads
# pm_frozen. An include in quotes is not touched by that, so "pm/config.hpp" finds the copy, the only one
# on these targets' include paths. Were today's core on them too, by a library that they link, its headers
# would be found first, and the comparison would hold today's code against itself. So that is an error
# (PM_TODAYS_CORE_IN_REACH; frozen_run.cpp).
#
# The flags are today's, taken from pm_core: the reference freezes the code, not the compiler or how it is
# asked. A change of the flags alone is Leg B's to see (scripts/level0).

file(GLOB_RECURSE frozen_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/core/src/*.cpp)

# The core's sources under the core's rules, then the frozen scenes behind the interface that today's tests
# use (frozen_api.hpp; frozen_run.cpp is written for the copies, but is not one).
add_library(pm_frozen_core STATIC ${frozen_sources})
target_link_libraries(pm_frozen_core PRIVATE pm_core_rules)
add_library(pm_frozen STATIC ${PROJECT_SOURCE_DIR}/tests/cpp/t21/frozen_run.cpp)
target_link_libraries(pm_frozen PRIVATE pm_warnings PUBLIC pm_frozen_core)

foreach(target pm_frozen_core pm_frozen)
  target_compile_features(${target} PUBLIC cxx_std_20)
  target_compile_definitions(${target} PRIVATE pm=pm_frozen
                                               $<TARGET_PROPERTY:pm_core,INTERFACE_COMPILE_DEFINITIONS>)
  target_compile_options(${target} PRIVATE $<TARGET_PROPERTY:pm_core,INTERFACE_COMPILE_OPTIONS>)
  # SYSTEM: a warning that a later compiler finds in a copy could not be mended there.
  target_include_directories(${target} SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/include
                                                      ${CMAKE_CURRENT_SOURCE_DIR}/tests/cpp)
  target_link_libraries(${target} PUBLIC pm_sanitizers pm_fp_rules)
endforeach()
target_compile_definitions(
  pm_frozen PRIVATE $<$<IN_LIST:${PROJECT_SOURCE_DIR}/core/include,$<TARGET_PROPERTY:INCLUDE_DIRECTORIES>>:PM_TODAYS_CORE_IN_REACH>)
