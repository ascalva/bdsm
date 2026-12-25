# bdsm_pools_workgroups: the real-time pool's macOS workgroups (ADR-0003 5.6 and 5.8; 5.2's P6 note of
# 2026-12-20, item (a); the P6 plan, P6.3), header-only, macOS only (pools/CMakeLists.txt adds it on Apple
# systems alone): work_interval.hpp, the pool's private interval; workgroup_ring.hpp, the host's workgroups;
# membership.hpp, each worker's place among them. A target of its own because it links AudioToolbox, for
# AudioWorkIntervalCreate: bdsm_pools is an INTERFACE target, so a framework given there would reach everything
# that uses the pools, and bdsmcore would load CoreAudio's frameworks into Python, where a fork is a hazard.
# bdsmcore never links it (tests/python/test_bdsmcore_links.py checks the module's libraries). The tests and
# bdsm_workgroup_bench use it now; the plugin later (P6.5).
add_library(bdsm_pools_workgroups INTERFACE)
add_library(bdsm::pools_workgroups ALIAS bdsm_pools_workgroups)
target_include_directories(bdsm_pools_workgroups INTERFACE
                           $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(bdsm_pools_workgroups INTERFACE bdsm::pools "-framework AudioToolbox")

# As bdsm_pools_header_check: each header compiled once with the core's rules and the warning set, with the
# audio thread's calls and the workers' per-block calls made from a nonblocking function.
add_library(bdsm_pools_workgroups_header_check OBJECT header_check.cpp)
target_link_libraries(bdsm_pools_workgroups_header_check PRIVATE bdsm_pools_workgroups bdsm_warnings bdsm_core_rules)
if(BDSM_HAS_WFUNCTION_EFFECTS)
  target_compile_options(bdsm_pools_workgroups_header_check PRIVATE -Werror=function-effects)
endif()
