# pm_pools_live: the real-time pool under a live host, the program behind the pools' numbers of record on macOS
# (ADR-0003 7.5; the P6 plan, P6.7). Report-only, run by hand and by scripts/measure_pools.sh, for minutes and
# hours. Apart from pm_bench, which times one thread and has a baseline: here every number is about threads, and
# none is compared by CI. It needs the workgroups, so macOS alone builds it (bench/CMakeLists.txt).
add_executable(pm_pools_live pm_pools_live.cpp)
target_link_libraries(pm_pools_live PRIVATE pm::pools_workgroups pm_warnings)
if(PM_HAS_WFUNCTION_EFFECTS)
  target_compile_options(pm_pools_live PRIVATE -Werror=function-effects)
endif()
# A moment of every measurement, so that the program keeps building and running.
if(PM_BUILD_TESTS)
  add_test(NAME pm_pools_live_smoke COMMAND pm_pools_live --smoke)
  set_tests_properties(pm_pools_live_smoke PROPERTIES LABELS "bench" RUN_SERIAL TRUE TIMEOUT 300)
endif()
