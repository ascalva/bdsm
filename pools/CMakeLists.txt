# pm_pools: header-only wait policies and pool parts outside the core (ADR-0003 5.2's protocol note
# of 2026-12-19, question 2(c), and its P6 note of 2026-12-20, item (a); the P3 plan, P3.2; the P6
# plan, P6.1). It holds what 5.1 keeps out of core/ (threads, atomic wait and notify, system calls):
# ParkWait, the spin-then-park policy, and the escapes' marks (escape.hpp); the platform parts the
# pools are built from: the machine's topology, the workers' thread classes and the fork guard; and the
# pools (P6.1, P6.2): block_pool.hpp, with timed_spin.hpp and participation.hpp. The plug-ins play on them
# (plugin/common/worker_pool.hpp, P6.5), pmcore and pmrender render on them (bindings/python/key_pool.hpp,
# P6.6), and the tests run them alone. Not on the Cortex-M7 (the top-level file adds it only outside
# PM_EMBEDDED). On macOS a second target, pm::pools_workgroups, below.
add_library(pm_pools INTERFACE)
add_library(pm::pools ALIAS pm_pools)
target_include_directories(pm_pools INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
# Threads: the pools create threads (thread_class.hpp) and register a fork handler (fork_guard.hpp);
# on Linux -pthread also defines what glibc's threads need.
find_package(Threads REQUIRED)
target_link_libraries(pm_pools INTERFACE pm::core Threads::Threads)

# Compile every header once with the core's rules (no exceptions, no RTTI) and the warning set, with
# each policy instantiated in a nonblocking function, so that its escapes are checked where the
# compiler has -Wfunction-effects (as the core's pm_core_header_check does for core/), and the block
# pools' audio-thread calls made from one. -Wfunction-effects is an error here in every build, as in the
# tests (tests/cpp/CMakeLists.txt), so a blocking call on those paths fails the dev build too.
add_library(pm_pools_header_check OBJECT header_check.cpp)
target_link_libraries(pm_pools_header_check PRIVATE pm_pools pm_warnings pm_core_rules)
if(PM_HAS_WFUNCTION_EFFECTS)
  target_compile_options(pm_pools_header_check PRIVATE -Werror=function-effects)
endif()

# The real-time pool's macOS workgroups: a target of its own, pm::pools_workgroups, since it links a
# framework (workgroups/CMakeLists.txt says why). Elsewhere the pools have no workgroups.
if(APPLE)
  add_subdirectory(workgroups)
endif()
