include(PmDependencies)
pm_fetch_benchmark()

add_executable(pm_bench bench_main.cpp bench_rt.cpp bench_core.cpp bench_control.cpp bench_engine.cpp
                        bench_board.cpp bench_output.cpp bench_case.cpp bench_fdn.cpp
                        bench_host_updates.cpp bench_dampers.cpp bench_substep.cpp bench_job.cpp)
# pm::pools brings the core: the block pool runs bench_job.cpp's jobs at four participants.
target_link_libraries(pm_bench PRIVATE pm::pools pm_warnings benchmark::benchmark)
# T21's scene library (tests/cpp/t21) builds the typical and wired clusters the benchmarks run.
target_include_directories(pm_bench PRIVATE ${PROJECT_SOURCE_DIR}/tests/cpp)

# bench_counters: the derived counters (core_share_48k and _96k, modes_per_sample_48k, items
# per second) agree with the CPU time each benchmark measured (one run of at least 50 ms per
# benchmark), and BM_ContactFallback still takes the fallback on at least half its steps.
# bench_compare: compare.py on small JSON files (iteration rows, aggregates, both in one
# file, mixed time units, errored and skipped rows, no common benchmark, no baseline), with
# and without PM_BENCH_STRICT.
if(PM_BUILD_TESTS)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME bench_counters
             COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_counters.py"
                     $<TARGET_FILE:pm_bench>)
    add_test(NAME bench_compare
             COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_compare.py")
    set_tests_properties(bench_counters bench_compare PROPERTIES LABELS "bench")
  else()
    message(STATUS "No Python 3 interpreter: bench_counters and bench_compare are not registered")
  endif()
endif()

# The pools' numbers of record, over minutes and hours, on a live host's thread: macOS only (its workgroups).
if(APPLE)
  add_subdirectory(pm_pools)
endif()
