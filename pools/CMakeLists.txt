# pm_pools: header-only wait policies and pool parts outside the core (ADR-0003 5.2's protocol note
# of 2026-12-19, question 2(c); the P3 plan, P3.2). It holds what 5.1 keeps out of core/ (atomic
# wait and notify): ParkWait, the spin-then-park policy, which the test pools use now and P6's
# bindings and the plugin's offline bounce later. Not on the Cortex-M7 (the top-level file adds it
# only outside PM_EMBEDDED).
add_library(pm_pools INTERFACE)
add_library(pm::pools ALIAS pm_pools)
target_include_directories(pm_pools INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(pm_pools INTERFACE pm::core)

# Compile every header once with the core's rules (no exceptions, no RTTI) and the warning set, with
# each policy instantiated in a nonblocking function, so that its escapes are checked where the
# compiler has -Wfunction-effects (as the core's pm_core_header_check does for core/).
add_library(pm_pools_header_check OBJECT header_check.cpp)
target_link_libraries(pm_pools_header_check PRIVATE pm_pools pm_warnings pm_core_rules)
