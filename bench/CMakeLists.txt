include(BdsmDependencies)
bdsm_fetch_benchmark()

add_executable(bdsm_bench bench_main.cpp bench_rt.cpp bench_core.cpp bench_control.cpp bench_engine.cpp
                        bench_board.cpp bench_board_blocks.cpp bench_live_board.cpp bench_output.cpp
                        bench_case.cpp bench_fdn.cpp bench_host_updates.cpp bench_dampers.cpp
                        bench_substep.cpp bench_job.cpp bench_proxy.cpp bench_piano.cpp bench_blocks.cpp
                        bench_microphones.cpp bench_loop.cpp bench_block_board.cpp bench_full_piano.cpp)
# bdsm::pools brings the core: the block pool runs bench_job.cpp's jobs at four participants.
target_link_libraries(bdsm_bench PRIVATE bdsm::pools bdsm_warnings benchmark::benchmark)
# T21's scene library (tests/cpp/t21) builds the typical and wired clusters the benchmarks run.
target_include_directories(bdsm_bench PRIVATE ${PROJECT_SOURCE_DIR}/tests/cpp)

# bdsm_threads: the job path on several cores, report only, run by hand (bdsm_threads/main.cpp says what it
# measures and how). Apart from bdsm_bench, whose entries' counters check_counters.py holds to one thread's CPU
# time. On macOS its workers join workgroups (bdsm::pools_workgroups). bdsm_threads_smoke makes one tiny run of each
# of its parts, so that it keeps building and running; RUN_SERIAL, since its workers spin; skipped, not failed, where
# the machine was so late that the program ended itself (status 4: tests/cpp/run_guard.hpp).
add_executable(bdsm_threads bdsm_threads/main.cpp)
target_link_libraries(bdsm_threads PRIVATE bdsm::pools bdsm_warnings)
if(APPLE)
  target_link_libraries(bdsm_threads PRIVATE bdsm::pools_workgroups)
endif()
target_include_directories(bdsm_threads PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/tests/cpp)
if(BDSM_HAS_WFUNCTION_EFFECTS)
  target_compile_options(bdsm_threads PRIVATE -Werror=function-effects)
endif()
if(BDSM_BUILD_TESTS)
  add_test(NAME bdsm_threads_smoke COMMAND bdsm_threads --smoke)
  set_tests_properties(bdsm_threads_smoke PROPERTIES LABELS "bench" RUN_SERIAL TRUE SKIP_RETURN_CODE 4 TIMEOUT 300)
endif()

# bench_counters: the derived counters (core_share_48k and _96k, modes_per_sample_48k, items
# per second) agree with the CPU time each benchmark measured (one run of at least 50 ms per
# benchmark), and BM_ContactFallback still takes the fallback on at least half its steps.
# bench_compare: compare.py on small JSON files (iteration rows, aggregates, both in one
# file, mixed time units, errored and skipped rows, no common benchmark, no baseline), with
# and without BDSM_BENCH_STRICT.
if(BDSM_BUILD_TESTS)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME bench_counters
             COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_counters.py"
                     $<TARGET_FILE:bdsm_bench>)
    add_test(NAME bench_compare
             COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_compare.py")
    set_tests_properties(bench_counters bench_compare PROPERTIES LABELS "bench")
  else()
    message(STATUS "No Python 3 interpreter: bench_counters and bench_compare are not registered")
  endif()
endif()

# The pools' numbers of record, over minutes and hours, on a live host's thread: macOS only (its workgroups).
if(APPLE)
  add_subdirectory(bdsm_pools)
endif()
