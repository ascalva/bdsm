include(BdsmDependencies)
bdsm_fetch_catch2()
include(Catch)
find_package(Threads REQUIRED)
# The tests read the environment (std::getenv), which MSVC deprecates (C4996: an error
# under /WX). Set after Catch2 is added, so this reaches only the test targets below.
if(MSVC)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

# One executable per area keeps rebuilds small; every test is registered with ctest.
#
# The sinks, hooks and callbacks a test hands to BDSM_NONBLOCKING code (ControlLayer::process,
# the cluster's commit hooks) are checked where that code instantiates them, in the test's own
# translation unit, and an allocation there fails CI's rtsan job (-Werror). So in the tests
# -Wfunction-effects is an error wherever the compiler has it, not only under BDSM_WERROR: the
# dev preset stops at such a violation too.
function(bdsm_test_executable name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE bdsm::core bdsm_warnings Catch2::Catch2WithMain)
  if(BDSM_HAS_WFUNCTION_EFFECTS)
    target_compile_options(${name} PRIVATE -Werror=function-effects)
  endif()
endfunction()

function(bdsm_add_test name)
  bdsm_test_executable(${name} ${ARGN})
  catch_discover_tests(${name} DISCOVERY_MODE PRE_TEST)
endfunction()

# The long tests take 15 to 60 minutes each: the nightly's (labelled fuzz-full), and those of P3's exit, which
# somebody asks for (exit-matrix). Each is registered with CONFIGURATIONS long, so ctest knows it only when it is
# called with `-C long`, as the presets of the two names do. No plain ctest can start one by mistake, whatever
# filters it has: the presets of the usual suites leave the two labels out as well, but `ctest --test-dir` reads
# no preset, and a -LE on the command line takes the place of a preset's. This test looks for one that got the
# label and not the configuration.
add_test(NAME long_tests_stay_out
         COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -N -L "fuzz-full|exit-matrix")
set_tests_properties(long_tests_stay_out PROPERTIES PASS_REGULAR_EXPRESSION "Total Tests: 0" TIMEOUT 120)

# The per-sample region probe (ADR-0003 5.8 and 7.2; P1 step P1.1a) with T5's operator new hook:
# its object holds a test binary's only replaceable allocation functions, so every test that links
# it shares the one hook, which counts per thread, on every participant.
add_library(bdsm_rt_probe OBJECT rt_probe.cpp)
target_include_directories(bdsm_rt_probe PRIVATE ${PROJECT_SOURCE_DIR}/core/include)  # bdsm/config.hpp
target_link_libraries(bdsm_rt_probe PUBLIC Threads::Threads PRIVATE bdsm_warnings bdsm_sanitizers)

bdsm_add_test(test_rt test_rt.cpp)

# The small dense solvers (core/include/bdsm/la/dense.hpp, header-only): the bridge's and the contacts'
# linear systems.
bdsm_add_test(test_dense test_dense.cpp)
# The principal directions of a symmetric matrix (la/symmetric_eigen.hpp, header-only): the full board's spring.
bdsm_add_test(test_symmetric_eigen test_symmetric_eigen.cpp)
# Numbers with twice the digits (la/dd.hpp, header-only): the tables of strings that run in blocks.
bdsm_add_test(test_dd test_dd.cpp)

# The microphones (core/include/bdsm/output): the transform of eight signals (real_fft.hpp), how a response is cut
# into layers of blocks (mic_plan.hpp), the way to a microphone that moves (gliding_delay.hpp, all three header-only),
# and the filters (mic_filters.hpp) against the direct sum.
bdsm_add_test(test_real_fft test_real_fft.cpp)
bdsm_add_test(test_mic_plan test_mic_plan.cpp)
bdsm_add_test(test_gliding_delay test_gliding_delay.cpp)
bdsm_add_test(test_mic_filters test_mic_filters.cpp)
# What makes the filters' tables for a new place (mic_builder.hpp), part by part: the loops (mic_kernels.hpp), the
# straight ways to the board (mic_ways.hpp), the bands above 1.7 kHz (mic_band.hpp), the grids below (mic_low.hpp)
# and the cut into parts (mic_tables.hpp); the whole of it is test_mic_builder, below.
bdsm_add_test(test_mic_kernels test_mic_kernels.cpp)
bdsm_add_test(test_mic_ways test_mic_ways.cpp)
bdsm_add_test(test_mic_band test_mic_band.cpp)
bdsm_add_test(test_mic_low test_mic_low.cpp)
bdsm_add_test(test_mic_tables test_mic_tables.cpp)
# Which of the bridges' patterns a string's end moves (mic_points.hpp), and in which row they stand (mic_pulls.hpp).
bdsm_add_test(test_mic_points test_mic_points.cpp)
# How loud a microphone hears the piano, read from its table (mic_level.hpp).
bdsm_add_test(test_mic_level test_mic_level.cpp)

# The executor interface and the job protocol (core/include/bdsm/rt/{executor,sync,job}.hpp; ADR-0003
# 5.2 with its protocol note of 2026-12-19; the P3 plan, P3.2), the API tier. Cases tagged [tsan] run
# threads (JobSlots under a publisher at full rate; the synthetic job, the R9 test, the rebinding
# refusal and the misuse fuzz through job_fixture.hpp's SpinHarness): in the tsan label, RUN_SERIAL
# (their workers spin, so they want the cores to themselves). Every case has a TIMEOUT, the others
# too (SpinWait at P = 1 spins as well): ctest sets none by default, and a hang would otherwise run
# into CI's job limit. A case whose jobs can spin also runs under the watchdog (watchdog.hpp), which
# reports a hang with the executor's state well before the TIMEOUT.
function(bdsm_add_threaded_test name)
  bdsm_test_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE Threads::Threads)
  catch_discover_tests(${name} DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 300)
  catch_discover_tests(${name} DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                       PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
endfunction()
bdsm_add_threaded_test(test_executor test_executor.cpp)
bdsm_add_threaded_test(test_protocol test_protocol.cpp)
# The microphones' filters with the pieces of a round on three threads and a builder on another.
bdsm_add_threaded_test(test_mic_filters_threads test_mic_filters_threads.cpp)
# The builder of their tables, whose phases three threads share in one of its cases.
bdsm_add_threaded_test(test_mic_builder test_mic_builder.cpp)
# The box for the newest value (rt/newest.hpp), and what takes a hand's places from it and gives the filters their
# tables (mic_placer.hpp): in one case each with several threads. Between the two, the queue for messages that all
# count (rt/spsc_queue.hpp), with a writer and a reader at once.
bdsm_add_threaded_test(test_newest test_newest.cpp)
bdsm_add_threaded_test(test_spsc_queue test_spsc_queue.cpp)
bdsm_add_threaded_test(test_mic_placer test_mic_placer.cpp)

# Tests of pools/ (bdsm::pools, header-only, outside the core). bdsm_test_executable's settings, with the
# core linked once, through bdsm::pools: given directly as well, libbdsm_core.a lands twice on the link
# line, which Apple's linker warns about.
function(bdsm_pools_test_executable name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE bdsm::pools bdsm_warnings Catch2::Catch2WithMain Threads::Threads)
  if(BDSM_HAS_WFUNCTION_EFFECTS)
    target_compile_options(${name} PRIVATE -Werror=function-effects)
  endif()
endfunction()

# ParkWait alone (pools/include/bdsm/pools/park_wait.hpp): its facts and hooks, and waiters that park on
# every round of a signaler. The threaded case is in the tsan label, RUN_SERIAL; a lost wake hangs it
# into the TIMEOUT. The other cases have one too.
bdsm_pools_test_executable(test_park_wait test_park_wait.cpp)
catch_discover_tests(test_park_wait DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 300)
catch_discover_tests(test_park_wait DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 600)

# The pools' platform parts (pools/include/bdsm/pools/{topology,thread_class,fork_guard}.hpp; the P6 plan,
# P6.1): the topology's rules and fallbacks, the interactive class read back on the worker, the stack
# touch, the scoped QoS, and the fork guard's epoch in forked children; and run_guard.hpp, which ends a program
# of ours whose real-time threads are far behind. The cases that create threads or fork are in the tsan label,
# RUN_SERIAL; every case has a TIMEOUT. None spins, so none needs a watchdog.
bdsm_pools_test_executable(test_pool_platform test_pool_platform.cpp)
catch_discover_tests(test_pool_platform DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 120)
catch_discover_tests(test_pool_platform DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 300)

# bdsmcore's lock (bindings/python/fork_lock.hpp, which needs no Python; P6.6) among threads and under forks, in
# the tsan label, RUN_SERIAL; a waiter that is never woken hangs a case into its TIMEOUT.
bdsm_pools_test_executable(test_fork_lock test_fork_lock.cpp)
target_include_directories(test_fork_lock PRIVATE ${PROJECT_SOURCE_DIR}/bindings/python)
catch_discover_tests(test_fork_lock DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 300)

# bdsm_pool_facts (pool_facts.cpp): the platform facts the P6 plan reads from CI's logs, printed by CI's
# pool jobs and scripts/ci_local.sh. A tool, not a test: pool_facts_smoke only runs it, so that it keeps
# building and running in every configuration (in the tsan label too: it makes a thread and forks).
add_executable(bdsm_pool_facts pool_facts.cpp)
target_link_libraries(bdsm_pool_facts PRIVATE bdsm::pools bdsm_warnings)
add_test(NAME pool_facts_smoke COMMAND bdsm_pool_facts)
set_tests_properties(pool_facts_smoke PROPERTIES LABELS "tsan" TIMEOUT 120)

# bdsm_pool_bench (pool_bench.cpp): the block pool's report-only numbers (the P6 plan, P6.1), in interleaved
# rounds, run by hand. A tool, not a test: pool_bench_smoke runs its one tiny round (--smoke), so that it
# keeps building and running in every configuration; in the tsan label and RUN_SERIAL (its workers spin),
# with a TIMEOUT; skipped where the machine was so late that the tool ended itself (status 4: run_guard.hpp). Its job
# functions are nonblocking: -Wfunction-effects is an error here, as in the tests.
add_executable(bdsm_pool_bench pool_bench.cpp)
target_link_libraries(bdsm_pool_bench PRIVATE bdsm::pools bdsm_warnings)
if(BDSM_HAS_WFUNCTION_EFFECTS)
  target_compile_options(bdsm_pool_bench PRIVATE -Werror=function-effects)
endif()
add_test(NAME pool_bench_smoke COMMAND bdsm_pool_bench --smoke)
set_tests_properties(pool_bench_smoke PROPERTIES LABELS "tsan" RUN_SERIAL TRUE SKIP_RETURN_CODE 4 TIMEOUT 300)

# The block pool (pools/include/bdsm/pools/block_pool.hpp: BlockPool<Wait, Holds> and OfflinePool; the P6
# plan, P6.1) on the synthetic job, with its seams (block_pool_fixture.hpp): the serial twin's bits
# through both pools, the published cap, the fence pairing under hold points, the rest rule, the parks
# and wakes per block, quiesce with a straggler, the lifecycle, forks, the block's statistics and facts,
# and no allocation after start (T5's hook: the probe's object, linked for its operator new). The cases
# that run threads are in the tsan label, RUN_SERIAL (spinning workers want the cores to themselves), each
# also under the watchdog, which reports a hang well before the TIMEOUT; the other cases have a TIMEOUT too.
bdsm_pools_test_executable(test_block_pool test_block_pool.cpp)
target_link_libraries(test_block_pool PRIVATE bdsm_rt_probe)
catch_discover_tests(test_block_pool DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 120)
catch_discover_tests(test_block_pool DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)

# The real-time pool (the P6 plan, P6.2): TimedSpin's records and lazy reads (timed_spin.hpp), the
# workers' real-time class (thread_class.hpp: the clamp, time constraints declared and copied through
# ports on macOS, SCHED_FIFO refused or matched on Linux) and RealtimePool<TimedSpin> (block_pool.hpp: the
# class pending, matched, failed and unmatched; the budget; the block's stamps and participant 0's waits;
# the stall detector and the adaptive cap on real blocks; the twin's bits; the probe from block one;
# RealtimeSanitizer around a block function; W8's paced wake; the lifecycle fuzz; a block that does not end);
# and the rules on synthetic statistics (test_participation.cpp), the late watch and the common pause among
# them. As the block pool's: the threaded cases in the tsan label, RUN_SERIAL, under the watchdog; every case
# with a TIMEOUT.
# "[fifo]" and "[class]" run again in CI's Linux step that raises the real-time limit (the P6 plan's question
# 8(b)); "[.worst-case]", a real-time thread on every core, runs in CI's step on a Mac and nowhere else.
bdsm_pools_test_executable(test_realtime_pool test_realtime_pool.cpp)
target_link_libraries(test_realtime_pool PRIVATE bdsm_rt_probe)
catch_discover_tests(test_realtime_pool DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 120)
catch_discover_tests(test_realtime_pool DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
bdsm_pools_test_executable(test_participation test_participation.cpp)
catch_discover_tests(test_participation DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 120)
catch_discover_tests(test_participation DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 300)

# An instrument with jobs behind the engine facade, on the two pools (the P6 plan, P6.4): the stub piano's
# keys shared among a pool's threads, against its serial render, at every count, block size and split; one
# wake per block at a fixed count, none where there is nothing to share; the pools that come and go; and the
# probe over the facade's blocks. As the pools' own tests: in the tsan label, RUN_SERIAL, under the watchdog
# but for the probe's case, every case with a TIMEOUT. (The facade on one thread: test_engine, below.)
bdsm_pools_test_executable(test_engine_jobs test_engine_jobs.cpp)
target_link_libraries(test_engine_jobs PRIVATE bdsm_rt_probe)
catch_discover_tests(test_engine_jobs DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)

# The piano behind the facade (core/include/bdsm/engine/grand_piano.hpp; ADR-0002's step A9) against the piano alone:
# its samples, its levels, when it builds and when it keeps, its sleep. The cases with threads run it on both
# pools, in the tsan label, RUN_SERIAL, under the watchdog; every case has a TIMEOUT.
# test_grand_piano_live: the same instrument on the live soundboard, with a second group of threads;
# test_grand_microphones: heard by its movable microphones; test_grand_change: its tuning, and another piano in the
# place of the one that plays (engine/change_over.hpp); test_full_grand: on the full soundboard
# (engine/full_grand.hpp), with one larger group of threads.
foreach(t test_grand_piano test_grand_piano_live test_grand_microphones test_grand_change test_full_grand)
  bdsm_pools_test_executable(${t} ${t}.cpp)
  target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${t} PRIVATE bdsm_rt_probe)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 600)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                       PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
endforeach()

# A plug-in instance's threads, without a plug-in (plugin/common/{worker_pool,thread_settings}.hpp, which use
# no JUCE; the P6 plan, P6.5): the settings and the plan they give, the caller's class read from outside
# (pools' caller_class.hpp), the binary's pages (page_touch.hpp), and a WorkerPool with a stub piano or a
# holdable instrument on it, prepared, played, watched, late for good, released and reported. So every C++ job
# runs them, ThreadSanitizer's and RealtimeSanitizer's too; the plug-in's own tests (tests/plugin) need JUCE.
# The cases with threads in the tsan label, RUN_SERIAL, under the watchdog where a pool runs; every case with a
# TIMEOUT. "[fifo]" runs again in CI's Linux step that raises the real-time limit.
bdsm_pools_test_executable(test_worker_pool test_worker_pool.cpp)
target_include_directories(test_worker_pool PRIVATE ${PROJECT_SOURCE_DIR}/plugin/common)
target_link_libraries(test_worker_pool PRIVATE bdsm_rt_probe)
if(TARGET bdsm_pools_workgroups)
  target_link_libraries(test_worker_pool PRIVATE bdsm::pools_workgroups)
endif()
catch_discover_tests(test_worker_pool DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 120)
catch_discover_tests(test_worker_pool DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)

# The gate that keeps a host's blocks out of a plug-in's instance while it is rebuilt (plugin/common/
# block_gate.hpp, which needs no JUCE either): step by step, and at full speed on four threads, in the tsan
# label, RUN_SERIAL. A closing side that waits for ever ends in the TIMEOUT.
bdsm_pools_test_executable(test_block_gate test_block_gate.cpp)
target_include_directories(test_block_gate PRIVATE ${PROJECT_SOURCE_DIR}/plugin/common)
catch_discover_tests(test_block_gate DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 120)
catch_discover_tests(test_block_gate DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 300)

# The real-time pool's macOS workgroups (pools/workgroups: work_interval.hpp, workgroup_ring.hpp,
# membership.hpp; the P6 plan, P6.3), macOS only: the platform's rules on real intervals, one start and one
# finish per block, the driver, the errors, the teardown orders and the clock on a pretend libdispatch
# (workgroup_fakes.hpp), the ring's handshake step by step and at full speed, device changes on real
# workgroups, the twin's bits and the probe with the workers in them, and a random life. As the other pool
# tests: the threaded cases in the tsan label, RUN_SERIAL, under the watchdog where a pool runs (but for the
# probe's case, whose counts are the whole process's); every case with a TIMEOUT.
if(TARGET bdsm_pools_workgroups)
  bdsm_pools_test_executable(test_workgroups test_workgroups.cpp)
  target_link_libraries(test_workgroups PRIVATE bdsm::pools_workgroups bdsm_rt_probe objc)  # objc: its [first] case
  catch_discover_tests(test_workgroups DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 120)
  catch_discover_tests(test_workgroups DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                       PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
  # bdsm_workgroup_bench (workgroup_bench.cpp): what the workers' workgroup calls cost, report-only, run by
  # hand; workgroup_bench_smoke runs one tiny round, so that it keeps building and running (skipped as the pool
  # bench's).
  add_executable(bdsm_workgroup_bench workgroup_bench.cpp)
  target_link_libraries(bdsm_workgroup_bench PRIVATE bdsm::pools_workgroups bdsm_warnings)
  if(BDSM_HAS_WFUNCTION_EFFECTS)
    target_compile_options(bdsm_workgroup_bench PRIVATE -Werror=function-effects)
  endif()
  add_test(NAME workgroup_bench_smoke COMMAND bdsm_workgroup_bench --smoke)
  set_tests_properties(workgroup_bench_smoke PROPERTIES LABELS "tsan" RUN_SERIAL TRUE SKIP_RETURN_CODE 4 TIMEOUT 120)
endif()

# The pools' lives at full length, for the nightly (the P6 plan, "CI with P6"): the cases above whose length
# an environment variable sets, with a thousand seeds and more, or for five minutes. Labelled fuzz-full, each
# alone, since its workers spin; "full_pool" in a name is what puts a test into the nightly's job for the
# threaded ones (.github/workflows/ci.yml). The nightly's jobs are on Linux, so the workgroups' life runs in
# CI's macos-pools job, every night too.
function(bdsm_add_life name binary spec environment)
  add_test(NAME ${name} CONFIGURATIONS long COMMAND ${binary} ${spec})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "${environment}" LABELS "fuzz-full" RUN_SERIAL TRUE
                                          TIMEOUT 3600)
endfunction()
bdsm_add_life(lives_full_pool_block test_block_pool "[lifecycle][fuzz]" "BDSM_P6_FUZZ_SEEDS=2000")
bdsm_add_life(lives_full_pool_misuse test_block_pool "block pool: the protocol's misuse fuzz*"
            "BDSM_PROTOCOL_FUZZ_SEEDS=1000")
bdsm_add_life(lives_full_pool_realtime test_realtime_pool "[lifecycle][fuzz]" "BDSM_P6_FUZZ_SEEDS=2000")
bdsm_add_life(lives_full_pool_instance test_worker_pool "worker pool: a random life" "BDSM_POOL_FUZZ_S=300")
if(TARGET bdsm_pools_workgroups)
  bdsm_add_life(lives_full_pool_workgroups test_workgroups "[lifecycle][fuzz]" "BDSM_P6_FUZZ_SEEDS=2000")
endif()

# The mutant W7 (the P6 plan, P6.2): a real-time pool instantiated with ParkWait, a policy that parks,
# must not compile (block_pool.hpp's RealtimePool static_asserts a real-time policy). w7_realtime_parkwait
# is that instantiation, outside `all`; mutant_W7_compile builds it and passes only on the static_assert's
# message (a build that fails for any other reason fails the test).
add_library(w7_realtime_parkwait OBJECT EXCLUDE_FROM_ALL w7_realtime_parkwait.cpp)
target_link_libraries(w7_realtime_parkwait PRIVATE bdsm::pools bdsm_warnings)
add_test(NAME mutant_W7_compile
         COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target w7_realtime_parkwait)
set_tests_properties(mutant_W7_compile PROPERTIES
                     PASS_REGULAR_EXPRESSION "a real-time pool runs a real-time wait policy" TIMEOUT 300)

# The test pool (test_pool.hpp: TestPool<Wait> with the probe's shim, the seeded controls, the
# straggler, coverage counts and the watchdog; the hooked spin policy) and ParkWait in jobs, on the
# synthetic job (the P3 plan, P3.2, "Tests (the synthetic job)"). Every case runs threads, so every
# case is in the tsan label, RUN_SERIAL (spinning workers want the cores to themselves), and a hang
# ends in the watchdog's report well before the TIMEOUT. The range of participants is BDSM_P3_MAX_P: 4 if nobody
# sets it, so that the suite is harmless by itself on anybody's Mac, never above the cores for the spinning
# policies; CI and scripts/ci_local.sh tsan set 8, CI's tsan job 4 (its runner's vCPUs).
bdsm_pools_test_executable(test_pool test_pool.cpp)
target_link_libraries(test_pool PRIVATE bdsm_rt_probe)
catch_discover_tests(test_pool DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 1800)
# In a RealtimeSanitizer build the pool's canary must be reported (a worker's allocation inside a job
# function), or the checks do not reach the workers' jobs (test_pool.cpp, "[.rtsan-canary]").
if("realtime" IN_LIST BDSM_SANITIZE)
  add_test(NAME rtsan_pool_canary COMMAND test_pool "[.rtsan-canary]")
  set_tests_properties(rtsan_pool_canary PROPERTIES ENVIRONMENT "RTSAN_OPTIONS=abort_on_error=0"
                       PASS_REGULAR_EXPRESSION "RealtimeSanitizer" TIMEOUT 120)
endif()

# The turns pool (turns.hpp), whose participants run one at a time in an order that a test chooses (ADR-0003
# 7.4, "Deterministic interleaving"; the P1 plan, P1.4): its own checks, and the job protocol under it on the
# synthetic job. No two of its threads run at once, so a case takes one core. It runs alone all the same: the
# two large cases hand the turn over one and two million times, each time to a thread that has to wake, and
# among tests that keep every core busy a woken thread waits for its time slice. On CI's runners the 5 seconds
# of a case became 8 minutes that way, and under RealtimeSanitizer more than its 15 (2026-12-24). In the tsan
# label too: ThreadSanitizer sees whether handing a turn over orders all that the threads share. fuzz-full
# draws more orders, in the nightly's job for the threaded tests ("full_pool" in the name).
bdsm_pools_test_executable(test_turns test_turns.cpp)
target_link_libraries(test_turns PRIVATE bdsm_rt_probe)  # test_pool.hpp's shim
catch_discover_tests(test_turns DISCOVERY_MODE PRE_TEST
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
add_test(NAME turns_full_pool CONFIGURATIONS long COMMAND test_turns "turns: many jobs in drawn orders\\, their serial bits")
set_tests_properties(turns_full_pool PROPERTIES ENVIRONMENT "BDSM_TURNS_SEEDS=400"
                     LABELS "fuzz-full" RUN_SERIAL TRUE TIMEOUT 7200)

# The protocol mutants (the P3 plan, P3.2; scripts/mutants). test_mutants.cpp's checks pass on the real
# headers: the real build runs them, threaded, in the tsan label. Each mutant is a patch, checked as it is
# applied (scripts/mutants/apply_patch.py: every hunk exactly where it says, no fuzz, or the build stops)
# to a copy of the core header it changes, which goes first on the include path of its test binary,
# mutant_NAME: the core carries no mutant switch. Its checks must fail; scripts/mutants/run.sh builds the
# binaries (outside `all`) and runs the table. M6a's runs here too, in the tsan label, as an expected
# failure (WILL_FAIL): the straggler injection makes it fail on every run (its watchdog lowered to 5 s,
# and the sanitizers told not to abort, so that a report ends in an exit status, which WILL_FAIL inverts).
# The block pool's mutants (W1-W6, the P6 plan, P6.1) are patches of the same kind to
# pools/include/bdsm/pools/block_pool.hpp, built from test_block_pool.cpp, and only by the table.
bdsm_pools_test_executable(test_mutants test_mutants.cpp)
target_link_libraries(test_mutants PRIVATE bdsm_rt_probe)  # test_pool.hpp's shim
catch_discover_tests(test_mutants DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
find_program(BDSM_PYTHON3 NAMES python3)
if(BDSM_PYTHON3)
  set(BDSM_MUTANTS_DIR ${PROJECT_SOURCE_DIR}/scripts/mutants)
  # bdsm_add_mutant(NAME SOURCE [ALL] [SUFFIX S]): mutant_NAMES, SOURCE built against NAME.patch's files. A
  # patch changes the core's headers (core/include, P3's M mutants) or the pools' (pools/include and
  # pools/workgroups/include, P6's W mutants): each patched copy's include root goes first on the binary's
  # include path. Or a header of the plug-ins' (plugin/common, P6.5's W17), the same way. Or a source of the
  # core (under core/src, P6.4's W13 and W14): the patched copy is compiled into the binary, and since it
  # defines all the original does, the linker takes nothing of that name from libbdsm_core.a. SUFFIX: another
  # binary of the same patch, from another source (a copy of its own).
  function(bdsm_add_mutant name source)
    cmake_parse_arguments(PARSE_ARGV 2 arg "ALL" "SUFFIX" "")
    set(target mutant_${name}${arg_SUFFIX})
    set(patch ${BDSM_MUTANTS_DIR}/${name}.patch)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/mutants/${name}${arg_SUFFIX})
    file(STRINGS ${patch} heads REGEX "^\\+\\+\\+ b/")
    set(generated "")
    set(originals "")
    set(roots "")
    foreach(head IN LISTS heads)
      string(REGEX REPLACE "^\\+\\+\\+ b/([^\t ]+).*$" "\\1" rel "${head}")
      if(rel MATCHES "^(core|pools|pools/workgroups)/include/")
        list(APPEND roots ${out}/${CMAKE_MATCH_1}/include)
      elseif(rel MATCHES "^plugin/common/[^/]+\\.hpp$")
        list(APPEND roots ${out}/plugin/common)
      elseif(NOT rel MATCHES "^core/src/.+\\.cpp$")
        message(FATAL_ERROR "${name}.patch changes ${rel}: a mutant patches the core's, the pools' or the "
                            "plug-ins' headers, or a source of the core")
      endif()
      list(APPEND generated ${out}/${rel})
      list(APPEND originals ${PROJECT_SOURCE_DIR}/${rel})
    endforeach()
    list(REMOVE_DUPLICATES roots)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patch})
    add_custom_command(OUTPUT ${generated}
                       COMMAND ${BDSM_PYTHON3} ${BDSM_MUTANTS_DIR}/apply_patch.py --tree ${PROJECT_SOURCE_DIR}
                               --out ${out} ${patch}
                       DEPENDS ${patch} ${originals} ${BDSM_MUTANTS_DIR}/apply_patch.py
                       COMMENT "Mutant ${name}: ${name}.patch on a copy of the files it changes" VERBATIM)
    bdsm_pools_test_executable(${target} ${source} ${generated})
    target_link_libraries(${target} PRIVATE bdsm_rt_probe)
    target_include_directories(${target} BEFORE PRIVATE ${roots})
    if(NOT arg_ALL)
      set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
  endfunction()
  bdsm_add_mutant(M6a test_mutants.cpp ALL)
  # Its TSAN_OPTIONS replace the tsan preset's, so they repeat that one's option (CMakePresets.json).
  add_test(NAME mutant_M6a_straggler COMMAND mutant_M6a "[M6]")
  set_tests_properties(mutant_M6a_straggler PROPERTIES
                       WILL_FAIL TRUE LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 600
                       ENVIRONMENT "BDSM_P3_WATCHDOG_S=5;TSAN_OPTIONS=abort_on_error=0:ignore_interceptors_accesses=0;ASAN_OPTIONS=abort_on_error=0")
  foreach(m M5 M7 M8 M9 M14 M22a M22b)
    bdsm_add_mutant(${m} test_mutants.cpp)
  endforeach()
  bdsm_add_mutant(M6b test_executor.cpp)
  # The protocol's again, on real clusters: several in one job (P3.5; t21/test_t21_joint_mutants.cpp).
  foreach(m M7 M8 M9 M22a M22b)
    bdsm_add_mutant(${m} t21/test_t21_joint_mutants.cpp SUFFIX _joint)
    target_include_directories(mutant_${m}_joint PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  endforeach()
  # And both the protocol's and the cluster's in chosen orders (P1.4; test_turns.cpp, t21/test_t21_turns.cpp):
  # those that change who may run a unit, or when. No two threads run at once there, so these fail at the same
  # place every time, on one core. (M22a passes there: it needs the claim order that its own cases set.)
  foreach(m M6a M7 M8 M9 M14 M22b)
    bdsm_add_mutant(${m} test_turns.cpp SUFFIX _turns)
  endforeach()
  foreach(m M1 M2 M3 M4 M10 M20)
    bdsm_add_mutant(${m} t21/test_t21_turns.cpp SUFFIX _turns)
    target_include_directories(mutant_${m}_turns PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  endforeach()
  # P3.3's mutants of the cluster's job path, the protocol's join and R9, and the code both paths call,
  # P3.4's of the board's ranges, the sub-stepped groups' runs and the trailing output unit, and P3.5's of
  # a split string's units (the P3 plan, "Mutants"): each built from t21/test_t21_mutants.cpp, whose cases
  # pass on the real headers (test_t21_mutants below) and must fail for its mutant (M18 and M19 must pass:
  # the frozen reference below and Leg B, scripts/level0, catch those). scripts/mutants/run.sh runs them.
  foreach(m M1 M2 M3 M4 M10 M11 M12a M12b M13 M15 M16 M17 M18 M19 M20 M21 M23 M24)
    bdsm_add_mutant(${m} t21/test_t21_mutants.cpp)
    target_include_directories(mutant_${m} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  endforeach()
  # P2's mutants of the live set (cluster_live.hpp; ADR-0003 7.4): M25a, M25b and M25c, a contact that can
  # close stays out of the step (its gap's floor, the rows' motion, the solve's forces not looked at), and
  # M26, an idle contact's compression frozen, built from test_live_set.cpp, whose cases tagged with their
  # names must fail on them (scripts/mutants/run.sh).
  foreach(m M25a M25b M25c M26)
    bdsm_add_mutant(${m} test_live_set.cpp)
    target_include_directories(mutant_${m} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  endforeach()
  # The quiet keys' (cluster_quiet.hpp): M27a, a certificate that forgets the jumps to come, M27b, a contact's
  # floor not looked at, and M28, a relation formed ahead that stands over a damper's commit, built from
  # test_quiet_keys.cpp, whose cases tagged with their names must fail on them (scripts/mutants/run.sh).
  foreach(m M27a M27b M28)
    bdsm_add_mutant(${m} test_quiet_keys.cpp)
  endforeach()
  # The block pool's mutants (the P6 plan, P6.1): patches of pools/include/bdsm/pools/block_pool.hpp, built
  # from test_block_pool.cpp, whose cases tagged [W1] .. [W6], [W20] and [W21] must fail on them
  # (scripts/mutants/run.sh).
  foreach(m W1 W2 W3a W3b W4 W5 W6a W6b W20 W21)
    bdsm_add_mutant(${m} test_block_pool.cpp)
  endforeach()
  # The real-time pool's (P6.2): W9 (a worker whose class failed admitted) of block_pool.hpp, W10 and W10b
  # (the clamp without its 50 ms ceiling, without its 50 us floor) of thread_class.hpp and W18 (a worker's
  # wait in a block that does not end, without its bound) and W19 (a worker's wait for work, without its
  # patience) of timed_spin.hpp, built from test_realtime_pool.cpp, whose cases tagged [W9], [W10], [W18] and
  # [W19] must fail on them (scripts/mutants/run.sh).
  foreach(m W9 W10 W10b W18 W19)
    bdsm_add_mutant(${m} test_realtime_pool.cpp)
  endforeach()
  # W8, begin_block's wake outside RealtimeOff: RealtimeSanitizer reports its futex call on Linux, where it
  # intercepts syscall (on macOS it does not intercept __ulock_wake). So in a Linux rtsan build W8 is built
  # with the real build, and ctest runs its case, which passes only if the sanitizer reports (the report is
  # the pass condition; the sanitizer is told not to abort, so that the case runs to its end).
  if("realtime" IN_LIST BDSM_SANITIZE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    bdsm_add_mutant(W8 test_realtime_pool.cpp ALL)
    add_test(NAME mutant_W8_wake COMMAND mutant_W8 "[W8]")
    set_tests_properties(mutant_W8_wake PROPERTIES ENVIRONMENT "RTSAN_OPTIONS=abort_on_error=0"
                         PASS_REGULAR_EXPRESSION "RealtimeSanitizer" LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 300)
  endif()
  # The facade's and the stub piano's job's (P6.4), patches of the core's sources: W13 (the keys mixed in the
  # order their units finished) of core/src/engine/stub_piano.cpp and W14 (the executor's block left open) of
  # core/src/engine/engine.cpp, built from test_engine_jobs.cpp, whose cases tagged [W13] and [W14] must fail on them
  # (scripts/mutants/run.sh).
  foreach(m W13 W14)
    bdsm_add_mutant(${m} test_engine_jobs.cpp)
  endforeach()
  # The plug-ins' pool's (P6.5): W17 (the render-thread rule decided by who called the last block, not by the
  # preparing thread's class) of plugin/common/worker_pool.hpp, built from test_worker_pool.cpp, whose case
  # tagged [W17] must fail on it (scripts/mutants/run.sh).
  bdsm_add_mutant(W17 test_worker_pool.cpp)
  target_include_directories(mutant_W17 PRIVATE ${PROJECT_SOURCE_DIR}/plugin/common)
  if(TARGET bdsm_pools_workgroups)
    target_link_libraries(mutant_W17 PRIVATE bdsm::pools_workgroups)
  endif()
  # The workgroups' (P6.3, macOS only): W11 (a join's failure ignored) and W16 (the start stamped with the
  # counter) of work_interval.hpp, W12 (a slot released while a worker is in it) and W15 (the replaced
  # workgroup released on the audio thread) of workgroup_ring.hpp, built from test_workgroups.cpp, whose cases
  # tagged with each name must fail on it (scripts/mutants/run.sh). In a macOS rtsan build W15 is built with
  # the real build too, and ctest runs it on real workgroups ("[W15rt]"), where the ring's reference is the
  # last one: that test passes only if RealtimeSanitizer reports the free, libdispatch's, by name.
  if(TARGET bdsm_pools_workgroups)
    set(w15_with_all "")
    if("realtime" IN_LIST BDSM_SANITIZE)
      set(w15_with_all ALL)
    endif()
    bdsm_add_mutant(W15 test_workgroups.cpp ${w15_with_all})
    foreach(m W11 W12 W16)
      bdsm_add_mutant(${m} test_workgroups.cpp)
    endforeach()
    foreach(m W11 W12 W15 W16)
      target_link_libraries(mutant_${m} PRIVATE bdsm::pools_workgroups objc)
    endforeach()
    if("realtime" IN_LIST BDSM_SANITIZE)
      add_test(NAME mutant_W15_free COMMAND mutant_W15 "[W15rt]")
      set_tests_properties(mutant_W15_free PROPERTIES ENVIRONMENT "RTSAN_OPTIONS=abort_on_error=0"
                           PASS_REGULAR_EXPRESSION "real-time unsafe function .free" LABELS "tsan"
                           RUN_SERIAL TRUE TIMEOUT 300)
    endif()
  endif()
else()
  message(STATUS "protocol and block pool mutants: not built (no python3 to apply their patches)")
endif()

# The Cortex-M7's job smoke (tests/embedded/firmware_job.cpp: a synthetic job through SerialExecutor with
# SerialSync, the only policy BDSM_EMBEDDED instantiates) built on the host with BDSM_EMBEDDED defined for its
# own translation unit, as the M7 build defines it for the core; header-only code, so no core object is
# linked. It runs: the job's bits are its units run directly in SerialSync's order (exit status 0). And
# its symbols get the M7's check (check_symbols.cmake): no pthread, std::thread, atomic wait or 64-bit
# atomic library call, as embedded-m7 checks the ELF it links. Not in Linux's sanitizer builds, which
# link their runtimes, pthread interceptors and all, into the binary; macOS's are libraries, and there a
# ThreadSanitizer build's every atomic is a call, so a 64-bit one (__tsan_atomic64_*) would show.
add_executable(embedded_job_host ${PROJECT_SOURCE_DIR}/tests/embedded/firmware_job.cpp)
target_include_directories(embedded_job_host PRIVATE ${PROJECT_SOURCE_DIR}/core/include)
target_compile_definitions(embedded_job_host PRIVATE BDSM_EMBEDDED=1 $<$<BOOL:${BDSM_FLOAT}>:BDSM_FLOAT=1>)
target_link_libraries(embedded_job_host PRIVATE bdsm_warnings bdsm_core_rules bdsm_fp_rules bdsm_sanitizers)
if(BDSM_HAS_WFUNCTION_EFFECTS)
  target_compile_options(embedded_job_host PRIVATE -Werror=function-effects)
endif()
add_test(NAME embedded_job_host COMMAND embedded_job_host)
set_tests_properties(embedded_job_host PROPERTIES TIMEOUT 300)
if(CMAKE_NM AND (NOT BDSM_SANITIZE OR APPLE))
  add_test(NAME embedded_job_host_symbols
           COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DFILE=$<TARGET_FILE:embedded_job_host>
                   -P ${PROJECT_SOURCE_DIR}/tests/embedded/check_symbols.cmake)
  set_tests_properties(embedded_job_host_symbols PROPERTIES TIMEOUT 300)
endif()
# The M7's three keys in one job (tests/embedded/firmware_multi.cpp; the P3 plan, P3.5), run on the host with
# the host's core: the three keys' outputs are a lone twin's bits (exit status 0).
add_executable(firmware_multi_host ${PROJECT_SOURCE_DIR}/tests/embedded/firmware_multi.cpp)
target_link_libraries(firmware_multi_host PRIVATE bdsm::core bdsm_warnings)
if(BDSM_HAS_WFUNCTION_EFFECTS)
  target_compile_options(firmware_multi_host PRIVATE -Werror=function-effects)
endif()
add_test(NAME firmware_multi_host COMMAND firmware_multi_host)
set_tests_properties(firmware_multi_host PROPERTIES TIMEOUT 120)

# The SIMD layer and the string kernels written with it (ADR-0003 6.2): every operation against
# the scalar reference, every kernel against the scalar kernels it replaced. On x86-64 the same
# tests build again at AVX2 and FMA (test_simd_avx2, header-only code: no core object is linked
# in), so CI's x86 jobs check the AVX2 backend against the scalar reference whatever level the
# build itself uses (with BDSM_SIMD_LEVEL=avx2, test_simd does; with scalar, neither is the
# backend's test). It needs a CPU with AVX2 and FMA.
bdsm_add_test(test_simd test_simd.cpp)
set(_bdsm_avx2_test_flags "")
if(NOT MSVC AND BDSM_SIMD_LEVEL STREQUAL "native")
  # The build's x86-64 targets, as BDSM_SIMD_LEVEL=avx2 finds them (cmake/BdsmSimdLevel.cmake): in a
  # universal build, option groups for the x86_64 slice only.
  bdsm_avx2_flags(_bdsm_avx2_test_flags "${APPLE}" "${CMAKE_SYSTEM_PROCESSOR}" "${CMAKE_OSX_ARCHITECTURES}"
                -DBDSM_TEST_SIMD_EXPECT_AVX2)
endif()
if(_bdsm_avx2_test_flags)
  bdsm_add_test(test_simd_avx2 test_simd.cpp)
  target_compile_options(test_simd_avx2 PRIVATE ${_bdsm_avx2_test_flags})
endif()
# The kernels' range form (mode_kernels.hpp, "The range form": mode-range and port-range units)
# against the whole kernels and against its width-1 instantiation, in its own file so that it
# compiles beside test_simd.cpp; at AVX2 and FMA too, as test_simd is (header-only code as well).
bdsm_add_test(test_mode_ranges test_mode_ranges.cpp)
if(_bdsm_avx2_test_flags)
  bdsm_add_test(test_mode_ranges_avx2 test_mode_ranges.cpp)
  target_compile_options(test_mode_ranges_avx2 PRIVATE ${_bdsm_avx2_test_flags})
endif()
# The range form at the string level (string_layout.hpp's and modal_bank.hpp's "The range form": a
# string's step in units, with the decisions and the rows) against the whole step; at AVX2 and FMA too.
# Its bank, string and layout code is header-only, instantiated in this file alone (the core objects
# it links are plain functions: the mode design).
bdsm_add_test(test_string_ranges test_string_ranges.cpp)
if(_bdsm_avx2_test_flags)
  bdsm_add_test(test_string_ranges_avx2 test_string_ranges.cpp)
  target_compile_options(test_string_ranges_avx2 PRIVATE ${_bdsm_avx2_test_flags})
endif()
# The generic range form (modal_bank.hpp, "The generic range form": a board's step in units for its host
# cluster's job, the P3 plan's P3.4) against free_pass and apply<false>, every partition of a short bank
# and random ones of long banks.
bdsm_add_test(test_board_ranges test_board_ranges.cpp)
# Exact zero signs: test_simd holds the kernels to the frozen negated kernels bit for bit, signed
# zeros included, in every build and configuration (test_simd.cpp, "Signs"; the negated columns
# left the compiler no sign of zero to choose), so no build needs a definition here.
# bdsm_avx2_flags itself, for the configurations it meets (an arm64 Mac with no architectures set
# among them, which once reached the compiler with -mavx2).
add_test(NAME simd_level_flags COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/check_simd_level.cmake")

# The SIMD guard (ADR-0003 6.2): every string kernel the audio path runs, its vector
# instructions counted in the build's own machine code (simd_guard.cpp, check_simd_guard.py).
# Optimized builds only (a Debug build inlines nothing), where CMake found objdump and nm and a
# Python 3 interpreter is on the path.
find_program(BDSM_PYTHON3 NAMES python3)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug" AND CMAKE_OBJDUMP AND CMAKE_NM AND BDSM_PYTHON3)
  add_executable(simd_guard simd_guard.cpp)
  target_link_libraries(simd_guard PRIVATE bdsm::core bdsm_warnings)
  add_test(NAME simd_guard COMMAND "${BDSM_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/check_simd_guard.py"
                                   $<TARGET_FILE:simd_guard> "${CMAKE_OBJDUMP}" "${CMAKE_NM}")
else()
  message(STATUS "simd_guard: not registered (Debug build, or no objdump, nm or python3)")
endif()

bdsm_add_test(test_modal_bank test_modal_bank.cpp)
bdsm_add_test(test_damper_pair test_damper_pair.cpp)
# Free strings that take 8, 16 or 32 samples in one visit (resonators/block_tables.hpp, block_kernels.hpp; ADR-0017),
# against the step in 32 digits, CBString and the whole piano.
bdsm_add_test(test_block_strings test_block_strings.cpp)
target_link_libraries(test_block_strings PRIVATE bdsm_rt_probe)  # T5's hook
target_include_directories(test_block_strings PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})  # exact/
# The same with a damper on them (junctions/block_damper.hpp, resonators/block_touch.hpp; ADR-0017 A.2).
bdsm_add_test(test_block_dampers test_block_dampers.cpp)
target_link_libraries(test_block_dampers PRIVATE bdsm_rt_probe)  # T5's hook
target_include_directories(test_block_dampers PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})  # exact/
# A string under a felt that moves, both of its directions at once (junctions/pair_damper.hpp).
bdsm_add_test(test_pair_damper test_pair_damper.cpp)
target_link_libraries(test_pair_damper PRIVATE bdsm_rt_probe)  # T5's hook
target_include_directories(test_pair_damper PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})  # exact/
# A string under a damper that rests, by the partials that both have together (resonators/own_partials.hpp;
# ADR-0017 question 2 and LV7).
bdsm_add_test(test_own_partials test_own_partials.cpp)
target_link_libraries(test_own_partials PRIVATE bdsm_rt_probe)  # T5's hook
target_include_directories(test_own_partials PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})  # exact/
target_compile_options(test_own_partials PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")  # see test_cluster_blocks
# Both directions of a string in one pass (resonators/pair_string.hpp, pair_body.hpp): the strings of the full
# soundboard, 32 samples at a time.
bdsm_add_test(test_pair_string test_pair_string.cpp)
target_link_libraries(test_pair_string PRIVATE bdsm_rt_probe)  # T5's hook
target_include_directories(test_pair_string PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})  # exact/
target_compile_options(test_pair_string PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")  # see test_cluster_blocks
# Struck keys (junctions/block_key.hpp, contact.hpp's SmallStepLaw; ADR-0017 3.3), one by one and among exact
# neighbours in the accuracy gate (exact/keys_in_blocks.hpp). In the default run on seven keys; all 88 at every
# rate are hidden: test_block_key "[.gate]".
bdsm_test_executable(test_block_key test_block_key.cpp)
target_include_directories(test_block_key PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_block_key PRIVATE bdsm_rt_probe)  # T5's hook
catch_discover_tests(test_block_key DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 900)
bdsm_add_test(test_local_touch test_local_touch.cpp)
target_include_directories(test_local_touch PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# T22: the roles that set a mode's level after its poles (mode_design.hpp's ModeRole), by mobility.
bdsm_add_test(test_mode_roles test_mode_roles.cpp)
bdsm_add_test(test_mode_column test_mode_column.cpp)
bdsm_add_test(test_fdn_tail test_fdn_tail.cpp)
bdsm_add_test(test_cluster test_cluster.cpp)
# A board with more than 32 ports, a place for every string (Cluster::Capacity::wide_ports; ADR-0004 4.6).
bdsm_add_test(test_wide_board test_wide_board.cpp)
# A cluster's job plan, its memory and its binding (junctions/{job_plan,cluster_job}.hpp; the P3 plan,
# P3.3 to P3.5), the API tier. It reads the groups' parts through T21's ClusterTestAccess (so the t21
# headers). The binding fuzz with threads runs the test pool (pools/, the probe's shim), in the tsan
# label, RUN_SERIAL; every case has a TIMEOUT, and the threaded one a watchdog.
bdsm_pools_test_executable(test_cluster_plan test_cluster_plan.cpp)
target_include_directories(test_cluster_plan PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_cluster_plan PRIVATE bdsm_rt_probe)
catch_discover_tests(test_cluster_plan DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 300)
catch_discover_tests(test_cluster_plan DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]~[timing-dependent]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
# The threaded cases whose work depends on thread timing (Catch2's [timing-dependent] tag: they run
# until a worker was held) get their tags as labels, tsan and timing-dependent among them: Leg B
# (scripts/level0/digests.py) compares such a test's exit status alone, since its kernel digest
# differs from run to run. ADD_TAGS_AS_LABELS, since PROPERTIES cannot pass a list of labels through
# catch_discover_tests (a ";" splits it into properties).
catch_discover_tests(test_cluster_plan DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan][timing-dependent]"
                     ADD_TAGS_AS_LABELS PROPERTIES RUN_SERIAL TRUE TIMEOUT 900)
# The cluster's job path (cluster_job.hpp: schedule S1's driver and row units, a split board's ranges,
# the groups' units, strings as units and split, the staged inputs, the hooks and their trailing unit; the
# P3 plan, P3.3 to P3.5), Leg A's smoke test: twins in lockstep, compared by T21's records after
# every job (so the t21 headers), through the serial executor and, in the tsan label (RUN_SERIAL,
# under the watchdog), the test pool's threads; the input log's API; the hooks' places; the
# unprepared cluster.
bdsm_pools_test_executable(test_cluster_job test_cluster_job.cpp)
target_include_directories(test_cluster_job PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_cluster_job PRIVATE bdsm_rt_probe)
catch_discover_tests(test_cluster_job DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 600)
catch_discover_tests(test_cluster_job DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
# Several clusters in one job (junctions/multi_cluster_job.hpp; the P3 plan, P3.5), the API tier: the job's
# memory, its refusals (one case per kind of object two clusters could share among them), who quiesces it, its
# members against serial twins, the assemblies in it, and the misuse fuzz, with threads too (the test pool, the
# probe's shim: in the tsan label, RUN_SERIAL, under the watchdog, its work timing-dependent as
# test_cluster_plan's). Every case has a TIMEOUT.
bdsm_pools_test_executable(test_multi_cluster test_multi_cluster.cpp)
target_include_directories(test_multi_cluster PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_multi_cluster PRIVATE bdsm_rt_probe)
catch_discover_tests(test_multi_cluster DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 300)
catch_discover_tests(test_multi_cluster DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan][timing-dependent]"
                     ADD_TAGS_AS_LABELS PROPERTIES RUN_SERIAL TRUE TIMEOUT 900)
# The assemblies' process() (assemblies/assembly_process.hpp; the P3 plan, P3.3): their per-sample work as
# functions, the observer of each sample's outputs in double, and process() through the cluster's jobs,
# against twins compared by T21's records (so the t21 headers). The threaded case runs the test pool
# (pools/, the probe's shim), in the tsan label, RUN_SERIAL, under the watchdog; every case has a TIMEOUT.
bdsm_pools_test_executable(test_assembly_process test_assembly_process.cpp)
target_include_directories(test_assembly_process PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_assembly_process PRIVATE bdsm_rt_probe)
catch_discover_tests(test_assembly_process DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 600)
catch_discover_tests(test_assembly_process DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
bdsm_add_test(test_string_layout test_string_layout.cpp)
bdsm_add_test(test_realtime test_realtime.cpp)
target_link_libraries(test_realtime PRIVATE bdsm_rt_probe)
# The probe's checks and positive controls (P1.1a): threaded, so in the tsan label.
bdsm_test_executable(test_rt_probe test_rt_probe.cpp)
target_link_libraries(test_rt_probe PRIVATE bdsm_rt_probe)
catch_discover_tests(test_rt_probe DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "tsan")

# T4: the discovered tests run 1000 scenes; fuzz-full runs the 10000 DESIGN.md asks for.
# T4_fuzz_quick runs BDSM_FUZZ_SCENES's short local count, 10 (1 in the other type), so a count
# that small stays a valid run. T4 with sub-stepped keys (ADR-0002 9.4) runs a tenth of each type's
# count: 100 double and 10 float scenes here, 1000 of each in fuzz-full, 1 in T4_fuzz_quick.
bdsm_test_executable(test_fuzz test_fuzz.cpp)
catch_discover_tests(test_fuzz DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "fuzz")
add_test(NAME T4_fuzz_quick COMMAND test_fuzz "[T4]")
set_tests_properties(T4_fuzz_quick PROPERTIES ENVIRONMENT "BDSM_FUZZ_SCENES=10" LABELS "fuzz")
add_test(NAME T4_fuzz_full_10k CONFIGURATIONS long COMMAND test_fuzz "[T4]")
set_tests_properties(T4_fuzz_full_10k PROPERTIES ENVIRONMENT "BDSM_FUZZ_SCENES=10000" LABELS "fuzz-full")
# ThreadSanitizer (the tsan preset runs only the tsan label, ADR-0003 7.4): the planted race must be
# flagged (an expected failure: ctest passes it on TSan's report), and T4 runs shortened as under
# ASan (300 scenes in double; the test's own tenths in float and with sub-stepped keys).
if("thread" IN_LIST BDSM_SANITIZE)
  add_executable(tsan_planted_race tsan_planted_race.cpp)
  target_link_libraries(tsan_planted_race PRIVATE bdsm_warnings bdsm_sanitizers Threads::Threads)
  add_test(NAME tsan_planted_race COMMAND tsan_planted_race)
  # abort_on_error=0: on macOS the sanitizers abort after a report by default (ctest's "Subprocess
  # aborted"), so the test would fail whatever it printed; TSan's exit status 66 instead. The other
  # option is the tsan preset's, which this list replaces.
  set_tests_properties(tsan_planted_race PROPERTIES LABELS "tsan"
                       ENVIRONMENT "TSAN_OPTIONS=abort_on_error=0:ignore_interceptors_accesses=0"
                       PASS_REGULAR_EXPRESSION "WARNING: ThreadSanitizer: data race")
  add_test(NAME T4_fuzz_tsan COMMAND test_fuzz "[T4]")
  set_tests_properties(T4_fuzz_tsan PROPERTIES ENVIRONMENT "BDSM_FUZZ_SCENES=300" LABELS "tsan")
endif()
bdsm_add_test(test_contact test_contact.cpp)
bdsm_add_test(test_string_key test_string_key.cpp)
bdsm_add_test(test_string_rod test_string_rod.cpp)
bdsm_add_test(test_substep test_substep.cpp)
bdsm_add_test(test_substep_review test_substep_review.cpp)
bdsm_add_test(test_substep_dampers test_substep_dampers.cpp)
bdsm_add_test(test_substep_contract test_substep_contract.cpp)
bdsm_add_test(test_substep_idle test_substep_idle.cpp)
# The short path of a sub-stepped key that nothing touches (junctions/cluster_quiet.hpp, substep_quiet.hpp):
# its pass against the idle passes, one key beside its double, its certificate beside the predicate. (Whole
# pianos of random keys, on against off, are test_live_set's.)
bdsm_add_test(test_quiet_keys test_quiet_keys.cpp)
# The configuration-sequence fuzz of sub-stepped groups: the discovered tests run 150 sequences and
# 100 with the fast clusters numbered anew (BDSM_SUBSTEP_FUZZ_SEQUENCES), the regression seeds, and 100
# with the hosts stepped in jobs on the test pool's threads (the P3 plan, P3.6: the tsan label, RUN_SERIAL,
# under the watchdog); fuzz-full runs 20000 of the first two and 5000 of the last.
bdsm_pools_test_executable(test_substep_fuzz test_substep_fuzz.cpp)
target_link_libraries(test_substep_fuzz PRIVATE bdsm_rt_probe)
catch_discover_tests(test_substep_fuzz DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES LABELS "fuzz")
catch_discover_tests(test_substep_fuzz DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
add_test(NAME substep_config_fuzz_full CONFIGURATIONS long COMMAND test_substep_fuzz "[config]~[tsan]")
set_tests_properties(substep_config_fuzz_full PROPERTIES ENVIRONMENT "BDSM_SUBSTEP_FUZZ_SEQUENCES=20000" LABELS "fuzz-full")
add_test(NAME substep_config_fuzz_full_pool CONFIGURATIONS long COMMAND test_substep_fuzz "[config][tsan]")
set_tests_properties(substep_config_fuzz_full_pool PROPERTIES ENVIRONMENT "BDSM_SUBSTEP_FUZZ_SEQUENCES=5000"
                     LABELS "fuzz-full" RUN_SERIAL TRUE TIMEOUT 7200)
bdsm_add_test(test_control test_control.cpp)
bdsm_add_test(test_control_layer test_control_layer.cpp)
# Tuning (ADR-0013): the readers of Scala's texts (control/scale_files.hpp), which take what comes from outside,
# and what a tuning makes of the keys and the strings (control/tuning.hpp, string_modes.hpp). The case of
# damaged texts tries 20,000 of them here and twenty million in fuzz-full (50 s on an M2 Pro).
bdsm_add_test(test_scale_files test_scale_files.cpp)
bdsm_add_test(test_tuning test_tuning.cpp)
add_test(NAME scale_files_fuzz_full CONFIGURATIONS long COMMAND test_scale_files "texts damaged at random are read whole or refused whole")
set_tests_properties(scale_files_fuzz_full PROPERTIES ENVIRONMENT "BDSM_TEXT_FUZZ=20000000" LABELS "fuzz-full" TIMEOUT 7200)
bdsm_add_test(test_engine test_engine.cpp)
bdsm_add_test(test_board_standin test_board_standin.cpp)
bdsm_add_test(test_safety_limiter test_safety_limiter.cpp)
bdsm_add_test(test_mic_desk test_mic_desk.cpp)
bdsm_add_test(test_bridge test_bridge.cpp)
# The full board (ADR-0004): the reader of the generator's tables, on a small one that the Python writer made
# (data/mode_table_sample.bdsmt), and the board that the engine makes of a table.
bdsm_add_test(test_sha256 test_sha256.cpp)
bdsm_add_test(test_mode_table test_mode_table.cpp)
target_compile_definitions(test_mode_table PRIVATE BDSM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
bdsm_add_test(test_full_board test_full_board.cpp)
# The same board's numbers for blocks of 32 samples (tables/loop_table.hpp), on the small tables that the Python tool
# made (data/small_board*.bdsmt).
bdsm_add_test(test_loop_table test_loop_table.cpp)
target_compile_definitions(test_loop_table PRIVATE BDSM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
# The board that plays them (junctions/block_board.hpp), its inner loops and the loop with the strings, against the
# same board done plainly. One case runs its units on threads.
bdsm_add_threaded_test(test_block_board test_block_board.cpp)
target_compile_definitions(test_block_board PRIVATE BDSM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
# The address sanitizer's build is not optimized, and the board's inner loops are many small functions: 24,000
# blocks of a board that rings until it rests took 165 seconds on an M2 Pro and ran out of their five minutes on a
# CI runner. A little optimization of this one file makes that 12 seconds, although it is the core that runs the
# board: those loops stand in a header, and the program keeps this file's copy of them. See test_cluster_blocks.
target_compile_options(test_block_board PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")
# One string on the full board against the continuous equations: ADR-0004's treble gate.
bdsm_add_test(test_treble_gate test_treble_gate.cpp)
# What strings and the full soundboard say to each other when they play in blocks (junctions/loop_contract.hpp),
# tried on a small board of the tests' own (dense_board.hpp).
bdsm_add_test(test_loop_contract test_loop_contract.cpp)
# The full soundboard under the contract's names (junctions/loop_board.hpp).
bdsm_add_test(test_loop_board test_loop_board.cpp)
target_compile_definitions(test_loop_board PRIVATE BDSM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
# The strings on it (junctions/loop_string.hpp, loop_strings.hpp), the struck keys (loop_key.hpp) and the strings that
# are so loud that they are stretched (loud_string.hpp, loud_key.hpp), against the same loop solved sample by sample on a
# small board (dense_board.hpp).
foreach(t test_string_along test_loop_string test_loop_strings test_loop_key test_loud_string test_loud_key)
  bdsm_add_test(${t} ${t}.cpp)
  target_link_libraries(${t} PRIVATE bdsm_rt_probe)  # T5's hook
  target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})  # exact/
  target_compile_options(${t} PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")  # see test_cluster_blocks
endforeach()
# What the whole piano in blocks takes with it: the case's knocks a block ahead (assemblies/case_ahead.hpp) and its
# microphones (loop_microphones.hpp).
foreach(t test_case_ahead test_loop_microphones)
  bdsm_add_test(${t} ${t}.cpp)
  target_link_libraries(${t} PRIVATE bdsm_rt_probe)  # T5's hook
  target_compile_definitions(${t} PRIVATE BDSM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
endforeach()
# The whole piano on the full soundboard (assemblies/full_piano.hpp) against the engine's, and whoever plays it in any
# buffers (full_player.hpp). The cases with threads run on the test pool (the probe's shim): RUN_SERIAL and in the
# tsan label, like the test pool's own cases.
foreach(t test_full_piano test_full_player)
  bdsm_pools_test_executable(${t} ${t}.cpp)
  target_link_libraries(${t} PRIVATE bdsm_rt_probe)
  target_compile_definitions(${t} PRIVATE BDSM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
  target_compile_options(${t} PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")  # see test_cluster_blocks
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 900)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                       PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
endforeach()
# The same piano on its board of record, which is no part of the repository: every case is skipped unless the
# environment names the table, as the file's header says. Then they take some minutes.
bdsm_test_executable(test_full_record test_full_record.cpp)
target_compile_definitions(test_full_record PRIVATE BDSM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_compile_options(test_full_record PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")  # see test_cluster_blocks
catch_discover_tests(test_full_record DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 1800)
# The simplified board in blocks of samples (assemblies/board_blocks.hpp; ADR-0017's step 3). One case runs its
# parts on threads.
bdsm_add_threaded_test(test_board_blocks test_board_blocks.cpp)
# Products with symmetric matrices of which half is stored, shared out by strips (la/symmetric_strips.hpp,
# header-only): what a push on the live board does some samples later. One case runs its strips on threads.
bdsm_add_threaded_test(test_symmetric_strips test_symmetric_strips.cpp)
# Products with a full matrix in strips, both ways (la/dense_strips.hpp): from the rows of the live board to
# the strings' ends, and back.
bdsm_add_test(test_dense_strips test_dense_strips.cpp)
# The live board (ADR-0012): from its table to one sample rate (assemblies/live_board.hpp), and in blocks of four
# samples, up to two blocks ahead (assemblies/live_blocks.hpp). One case of the second runs its pieces on
# threads.
bdsm_add_test(test_live_board test_live_board.cpp)
bdsm_add_threaded_test(test_live_blocks test_live_blocks.cpp)
# The whole live board under strings, solved in its rows (assemblies/live_body.hpp, with the keys' own modes,
# assemblies/own_blocks.hpp), against the board written out. One case runs its pieces on threads.
bdsm_add_threaded_test(test_live_body test_live_body.cpp)
# Work that is due later, by a group of threads of its own (rt/ahead_job.hpp), and the live board's passes as
# such work (assemblies/live_pass.hpp, live_ahead.hpp); and work in lists of units, one list after the other
# (rt/list_job.hpp): on the test pool with its seeded disturbances (the probe's shim), and on the engine's offline
# pool. RUN_SERIAL and in the tsan label, like the test pool's own cases.
foreach(t test_ahead_job test_list_job test_live_pass test_mic_rounds)
  bdsm_pools_test_executable(${t} ${t}.cpp)
  target_link_libraries(${t} PRIVATE bdsm_rt_probe)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES RUN_SERIAL TRUE TIMEOUT 300)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                       PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
endforeach()
bdsm_add_test(test_high_band test_high_band.cpp)
bdsm_add_test(test_wire test_wire.cpp)
bdsm_add_test(test_case_noise test_case_noise.cpp)
# The whole piano (A5): its strings' table, its wiring against BridgeKey, playing, energy, blocks.
bdsm_add_test(test_piano test_piano.cpp)
bdsm_add_test(test_piano_tuning test_piano_tuning.cpp)
# Each key's pitch as it sounds on a computed board (bridge_pull.hpp).
bdsm_add_test(test_bridge_pull test_bridge_pull.cpp)
# The piano on the full board: every string at a place of its own, held against the segments.
bdsm_add_test(test_piano_full_board test_piano_full_board.cpp)
# The piano through jobs (piano.hpp's "Through jobs"): a performance on several threads against the serial one,
# compared by T21's records (so the t21 headers), and the binding. The threaded cases run the test pool (pools/,
# the probe's shim), in the tsan label, RUN_SERIAL, under the watchdog; every case has a TIMEOUT.
# The second is the piano on the live board (ADR-0012), in blocks: against itself sample by sample, and on two
# groups of threads against one. Their jobs in blocks also run on threads that take turns (turns.hpp): a turn
# needs a free core at once, so alone.
foreach(t test_piano_jobs test_piano_live)
  bdsm_pools_test_executable(${t} ${t}.cpp)
  target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${t} PRIVATE bdsm_rt_probe)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]~[turns]" PROPERTIES TIMEOUT 600)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                       PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "[turns]" PROPERTIES RUN_SERIAL TRUE TIMEOUT 1800)
endforeach()
# The accuracy gate in it has the exact step's 32 digits, which the sanitizers' unoptimized build is slow with: see
# test_cluster_blocks.
target_compile_options(test_piano_live PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")

# What a listener is told of the live piano's bridges, and the microphones' filters (ADR-0007 13) that hear it, on
# the threads that make the board's passes.
bdsm_pools_test_executable(test_live_microphones test_live_microphones.cpp)
target_include_directories(test_live_microphones PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_live_microphones PRIVATE bdsm_rt_probe)
catch_discover_tests(test_live_microphones DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 600)
catch_discover_tests(test_live_microphones DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)

# And its sleep (A4): the bound it falls asleep by, tried where it is hardest; what it leaves out; a reset.
bdsm_add_test(test_piano_sleep test_piano_sleep.cpp)
# And what a player may turn while it plays (A9), against a piano built with those numbers.
bdsm_add_test(test_piano_turned test_piano_turned.cpp)
bdsm_add_test(test_host_updates test_host_updates.cpp)
bdsm_add_test(test_dampers test_dampers.cpp)
bdsm_add_test(test_dampers_rt test_dampers_rt.cpp)
target_link_libraries(test_dampers_rt PRIVATE bdsm_rt_probe)
bdsm_add_test(test_dampers_layout test_dampers_layout.cpp)
bdsm_add_test(test_dampers_review_r1 test_dampers_review_r1.cpp)
bdsm_add_test(test_dampers_review_r2 test_dampers_review_r2.cpp)
bdsm_add_test(test_dampers_review_r3 test_dampers_review_r3.cpp)
bdsm_add_test(test_dampers_review_r4 test_dampers_review_r4.cpp)
bdsm_add_test(test_host_updates_review test_host_updates_review.cpp)
bdsm_add_test(test_host_updates_rt test_host_updates_rt.cpp)
target_link_libraries(test_host_updates_rt PRIVATE bdsm_rt_probe)

# Level 0's tools (scripts/level0; ADR-0003 2.1, the P3 plan, P3.1). The digest hook: its atomic
# accumulators (threads fold the serial digest; under TSan the hook adds no race: the tsan label),
# and its words (signs alone tell, two in one pass too).
bdsm_test_executable(test_kernel_digest test_kernel_digest.cpp)
target_include_directories(test_kernel_digest PRIVATE ${PROJECT_SOURCE_DIR}/scripts/level0)
target_link_libraries(test_kernel_digest PRIVATE Threads::Threads)
catch_discover_tests(test_kernel_digest DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "tsan")
# Leg B's scene digest (scripts/level0/scene_digest.cpp), built here against this tree so that every
# build compiles it, and its self-test: the hashing (a one-ulp change, a zero's sign, a NaN's payload,
# flush-to-zero), the observed doubles (an assembly's outputs in double, a digest of their own) and
# T21's scene library (t21/: every scene builds at every length, applies its TSan cut's events, and
# gives one digest twice). scripts/level0/run.sh builds it against a base tree. (Its TIMEOUT: 1080 s under
# AddressSanitizer on one of CI's runners, 2026-12-24, and they differ by half in their speed.)
add_executable(scene_digest ${PROJECT_SOURCE_DIR}/scripts/level0/scene_digest.cpp)
target_include_directories(scene_digest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(scene_digest PRIVATE bdsm::core bdsm_warnings)
add_test(NAME scene_digest_self_test COMMAND scene_digest --self-test)
set_tests_properties(scene_digest_self_test PROPERTIES LABELS "level0" TIMEOUT 3000)
# T21's scene library, its own test (t21/test_t21_scenes.cpp): every scene at every length, each TSan
# cut's event kinds and phenomena against its scene's quick run, and the scenes' own facts.
bdsm_add_test(test_t21_scenes t21/test_t21_scenes.cpp)
target_include_directories(test_t21_scenes PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# The accuracy gate (exact/gate.hpp; ADR-0003 2.1, P1.6; ADR-0017's step 1) and the exact step it judges by, the
# coupled step in numbers of 32 digits (exact/exact_step.hpp, exact/dd.hpp). In the default run on a piano of
# seven keys; the whole piano's runs are hidden: test_gate "[.gate]".
bdsm_test_executable(test_gate test_gate.cpp)
target_include_directories(test_gate PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
catch_discover_tests(test_gate DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 900)
# Strings and bridge in blocks (junctions/cluster_blocks.hpp; ADR-0017's step 5) on pianos of seven keys, put
# through the gate too. The whole piano's runs are hidden: test_cluster_blocks "[.gate]".
bdsm_test_executable(test_cluster_blocks test_cluster_blocks.cpp)
target_include_directories(test_cluster_blocks PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# The address sanitizer's build is not optimized, and the exact step's numbers of 32 digits are then so slow that
# one case of this file took 16 minutes on an M2 Pro and ran out of its time on a CI runner. A little optimization
# of this one file makes that 42 seconds; the sanitizers' checks stay. (The second option: with so little of it
# clang does not unroll the loops that the kernels ask it to, and warns of each.)
target_compile_options(test_cluster_blocks PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")
catch_discover_tests(test_cluster_blocks DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 900)
# Damped strings by their own partials in the piano (resonators/own_partials.hpp in cluster_blocks.hpp; ADR-0017's
# question 2 and LV7). The whole piano's runs are hidden: test_own_in_blocks "[.gate]".
bdsm_test_executable(test_own_in_blocks test_own_in_blocks.cpp)
target_include_directories(test_own_in_blocks PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_own_in_blocks PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")  # as the file before
catch_discover_tests(test_own_in_blocks DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 900)
# T21's records and lockstep driver (t21/records.hpp, t21/driver.hpp: Leg A's frame), their self-test:
# the comparator on bit patterns, a slot's parts in record order, records filled without allocating
# (T5's hook), the reference driven twice on every scene (BDSM_T21_SIZE, BDSM_T21_SEEDS, BDSM_T21_SCENE),
# changes injected mid-run caught at their sample, and the driver's rules. Their TIMEOUT: under
# RealtimeSanitizer half the library driven twice took 1,025 s on a slow CI runner (2026-12-22).
bdsm_test_executable(test_t21_reference t21/test_t21_reference.cpp)
catch_discover_tests(test_t21_reference DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 3000)
target_include_directories(test_t21_reference PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_t21_reference PRIVATE bdsm_rt_probe)
# A cluster set to rest (Cluster::rest()) beside one that never moved: T4's random clusters, T21's records.
bdsm_test_executable(test_cluster_rest test_cluster_rest.cpp)
catch_discover_tests(test_cluster_rest DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 1200)
target_include_directories(test_cluster_rest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_cluster_rest PRIVATE bdsm_rt_probe)
# The live set (cluster_live.hpp; ADR-0003 4.4 and 7.4's "P2 on/off" and "Active lists"): a step without its
# resting hammers against one over everything, in lockstep, on T21's library and on random scenes made for it,
# by the serial step and as jobs; and its certificates' bound on strings shaken as hard as it allows. The
# threaded case in the tsan label, RUN_SERIAL, under the watchdog. (The others' TIMEOUT: T21's library took 892 s
# under AddressSanitizer on one of CI's runners, 2026-12-24.) fuzz-full runs 3000 of the random scenes of
# each kind (BDSM_LIVE_SCENES). The scenes that rest for longer than a certificate lasts have 80 000 samples, where
# the others have 3000, and take three quarters of the time: they are three tests, a thousand scenes each
# (BDSM_LIVE_SEED, the first). In one test it all took 1 h 58 min of the two hours that its TIMEOUT gives (the
# nightly of 2026-12-24).
bdsm_pools_test_executable(test_live_set test_live_set.cpp)
target_include_directories(test_live_set PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_live_set PRIVATE bdsm_rt_probe)
catch_discover_tests(test_live_set DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 2400)
catch_discover_tests(test_live_set DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
add_test(NAME live_set_full CONFIGURATIONS long COMMAND test_live_set "[random]~[rest]~[tsan]")
set_tests_properties(live_set_full PROPERTIES ENVIRONMENT "BDSM_LIVE_SCENES=3000" LABELS "fuzz-full" TIMEOUT 7200)
foreach(first 1 1001 2001)
  add_test(NAME live_set_full_rest_${first} CONFIGURATIONS long COMMAND test_live_set "[rest]")
  set_tests_properties(live_set_full_rest_${first} PROPERTIES
                       ENVIRONMENT "BDSM_LIVE_SCENES=1000;BDSM_LIVE_SEED=${first}" LABELS "fuzz-full" TIMEOUT 7200)
endforeach()
# T21 against the frozen reference (t21/test_t21_frozen.cpp, t21/frozen.hpp; tests/reference; the P1 plan,
# P1.2): today's serial step and the frozen code's on every scene, sample by sample. Not under ThreadSanitizer
# or RealtimeSanitizer: it has no threads, and the frozen code would be compiled there for nothing. fuzz-full
# runs it at full length with two seeds.
if(NOT BDSM_SANITIZE MATCHES "thread|realtime")
  add_subdirectory(${PROJECT_SOURCE_DIR}/tests/reference ${PROJECT_BINARY_DIR}/tests/reference)
  bdsm_test_executable(test_t21_frozen t21/test_t21_frozen.cpp)
  target_include_directories(test_t21_frozen PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(test_t21_frozen PRIVATE bdsm_frozen)
  catch_discover_tests(test_t21_frozen DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 1200)
  # M18 and M19 change code that the serial step and the job path both call, so Leg A passes them. Here today's
  # side has the mutant and the frozen side has not: the scenes must fail (scripts/mutants/run.sh).
  if(BDSM_PYTHON3)
    foreach(m M18 M19)
      bdsm_add_mutant(${m} t21/test_t21_frozen.cpp SUFFIX _frozen)
      target_include_directories(mutant_${m}_frozen PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
      target_link_libraries(mutant_${m}_frozen PRIVATE bdsm_frozen)
    endforeach()
  endif()
  foreach(prec double float)
    foreach(part 1 2 3 4)
      add_test(NAME T21_frozen_full_${prec}_${part} CONFIGURATIONS long COMMAND test_t21_frozen
               "t21 frozen: every scene against the frozen step\\, part ${part} of 4\\, ${prec}")
      set_tests_properties(T21_frozen_full_${prec}_${part} PROPERTIES
                           ENVIRONMENT "BDSM_T21_SIZE=full;BDSM_T21_SEEDS=2" LABELS "fuzz-full" TIMEOUT 7200)
    endforeach()
  endforeach()
endif()
# T21, Leg A (t21/test_t21.cpp; the P3 plan, P3.3): the cluster's job path (t21/candidates.hpp) against
# the serial step on every scene of the library, every sample and at the end. The serial executors'
# cases run no threads (each with a TIMEOUT); the test pool's cases run threads at P = 1 ..
# BDSM_T21_MAX_P, in the tsan label, RUN_SERIAL (spinning workers want the cores to themselves), each
# candidate under the watchdog. fuzz-full runs the library at full length with 8 seeds (T21_leg_a_full_*): the
# serial executors' eight parts beside the other fuzz-full tests (the fuzz-full preset runs four at once), the
# pool's four alone (BDSM_T21_PART: a precision's scenes in two halves), each in a job of its own in CI's nightly,
# as the other tests named *_full_pool* are in one of theirs. (The wired key's own threaded cases, and those of
# the scenes whose strings are units or split, are in the default suite only.) At one seed the serial eight took
# 385 s here and the pool's 430 s (2026-12-21, 31 scenes, the machine shared); P3.5's nine scenes add 68 s to
# the eight and, at P = 1, 73 s to the pool's (2026-12-22). In CI's nightly, with 42 scenes, each of the pool's
# four takes 35 to 48 minutes, and took 74 on a slow runner, of the 120 its TIMEOUT gives (2026-12-22).
# The serial parts' TIMEOUT: under RealtimeSanitizer one took 496 s on a slow CI runner (2026-12-22).
bdsm_pools_test_executable(test_t21 t21/test_t21.cpp)
target_include_directories(test_t21 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_t21 PRIVATE bdsm_rt_probe)
catch_discover_tests(test_t21 DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 1200)
catch_discover_tests(test_t21 DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 1800)
foreach(prec double float)
  foreach(part 1 2 3 4)
    add_test(NAME T21_leg_a_full_serial_${prec}_${part} CONFIGURATIONS long
             COMMAND test_t21 "t21 leg A: the serial executors\\, part ${part} of 4\\, ${prec}")
    set_tests_properties(T21_leg_a_full_serial_${prec}_${part} PROPERTIES
                         ENVIRONMENT "BDSM_T21_SIZE=full;BDSM_T21_SEEDS=8" LABELS "fuzz-full" TIMEOUT 7200)
  endforeach()
  # The pool's runs, one scene in two a part.
  foreach(part 1 2)
    add_test(NAME T21_leg_a_full_pool_${prec}_${part} CONFIGURATIONS long
             COMMAND test_t21 "t21 leg A: the test pool's threads\\, every P and policy\\, ${prec}")
    set_tests_properties(T21_leg_a_full_pool_${prec}_${part} PROPERTIES
                         ENVIRONMENT "BDSM_T21_SIZE=full;BDSM_T21_SEEDS=8;BDSM_T21_PART=${part}/2"
                         LABELS "fuzz-full" RUN_SERIAL TRUE TIMEOUT 7200)
  endforeach()
  # P3's exit (P3.6): every scene's TSan cut at every P, policy and FP mode, in four parts a precision; only
  # `ctest --preset exit-matrix` runs it. It wants eight threads, twice what the tests take by themselves.
  foreach(part 1 2 3 4)
    add_test(NAME T21_exit_${prec}_${part} CONFIGURATIONS long
             COMMAND test_t21 "t21 exit: every scene\\, P\\, policy and FP mode\\, ${prec}")
    set_tests_properties(T21_exit_${prec}_${part} PROPERTIES
                         ENVIRONMENT "BDSM_T21_MAX_P=8;BDSM_T21_PART=${part}/4"
                         LABELS "exit-matrix" RUN_SERIAL TRUE TIMEOUT 7200)
  endforeach()
endforeach()
# T21 on the job path: the real-time checks (the probe from block one; RealtimeSanitizer from a
# nonblocking block function), the elastic controls and the straggler, and the misuse list
# (t21/test_t21_rt.cpp; the P3 plan, P3.3, "Tests"). Every case runs threads: the tsan label,
# RUN_SERIAL, a TIMEOUT, the watchdog.
bdsm_pools_test_executable(test_t21_rt t21/test_t21_rt.cpp)
target_include_directories(test_t21_rt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_t21_rt PRIVATE bdsm_rt_probe)
catch_discover_tests(test_t21_rt DISCOVERY_MODE PRE_TEST TEST_SPEC "~[timing-dependent]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 1800)
# Its real-time cases run more blocks until every worker has entered a job (Catch2's
# [timing-dependent] tag): their tags as labels, tsan and timing-dependent among them, as
# test_cluster_plan's above.
catch_discover_tests(test_t21_rt DISCOVERY_MODE PRE_TEST TEST_SPEC "[timing-dependent]"
                     ADD_TAGS_AS_LABELS PROPERTIES RUN_SERIAL TRUE TIMEOUT 1800)
# Leg A for a job of several clusters (t21/test_t21_joint.cpp, t21/joint.hpp; the P3 plan, P3.5): each
# cluster of a joint scene against its own serial step, through the serial executors, then the test pool at
# P = 1 .. BDSM_T21_MAX_P, and the claim order; the threaded cases in the tsan label, RUN_SERIAL, under the
# watchdog. And the checks of the protocol's mutants on such jobs (t21/test_t21_joint_mutants.cpp), every
# case passing on the real headers. fuzz-full runs the joint scenes at full length too, at one seed.
foreach(t test_t21_joint test_t21_joint_mutants)
  bdsm_pools_test_executable(${t} t21/${t}.cpp)
  target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${t} PRIVATE bdsm_rt_probe)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 600)
  catch_discover_tests(${t} DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                       PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 1800)
endforeach()
foreach(prec double float)
  add_test(NAME T21_joint_full_serial_${prec} CONFIGURATIONS long
           COMMAND test_t21_joint "t21 joint: several clusters in one job\\, the serial executors\\, ${prec}")
  add_test(NAME T21_joint_full_pool_${prec} CONFIGURATIONS long
           COMMAND test_t21_joint "t21 joint: several clusters in one job\\, the test pool's threads\\, ${prec}")
  set_tests_properties(T21_joint_full_serial_${prec} T21_joint_full_pool_${prec} PROPERTIES
                       ENVIRONMENT "BDSM_T21_SIZE=full;BDSM_T21_SEEDS=1" LABELS "fuzz-full" TIMEOUT 7200)
  set_tests_properties(T21_joint_full_pool_${prec} PROPERTIES RUN_SERIAL TRUE)
endforeach()
# T4 under threads (t21/test_t21_random.cpp, t21/random_scene.hpp; the P3 plan, P3.6): T4's random clusters
# (t4_scenes.hpp) through the job path on the test pool, each at a P of its own, against their serial step:
# 100 scenes, 30 under a sanitizer, 1000 longer ones in fuzz-full (BDSM_T21_RANDOM_SCENES). The tsan label,
# RUN_SERIAL, under the watchdog.
bdsm_pools_test_executable(test_t21_random t21/test_t21_random.cpp)
target_include_directories(test_t21_random PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_t21_random PRIVATE bdsm_rt_probe)
catch_discover_tests(test_t21_random DISCOVERY_MODE PRE_TEST
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 900)
add_test(NAME T4_threads_full_pool CONFIGURATIONS long COMMAND test_t21_random "[random]")
set_tests_properties(T4_threads_full_pool PROPERTIES ENVIRONMENT "BDSM_T21_RANDOM_SCENES=1000"
                     LABELS "fuzz-full" RUN_SERIAL TRUE TIMEOUT 7200)
# The cluster's jobs in chosen orders (t21/test_t21_turns.cpp, turns.hpp; the P1 plan, P1.4): small clusters in
# every order that takes the turn a few times, T21's scenes in orders drawn from seeds, at 2 to 8 participants.
# One thread runs at a time, so a case takes one core, and in the default suite these run beside others: up to
# 1.9 million turns a case, 30 to 110 s on CI's runners, 15 minutes if every turn had to wait for a time slice
# (test_turns above). fuzz-full takes a second turn where the quick run takes one, and draws 8 orders a scene:
# each of those alone, the drawn scenes in the nightly's four jobs of Leg A's pool parts, by their names.
bdsm_pools_test_executable(test_t21_turns t21/test_t21_turns.cpp)
target_include_directories(test_t21_turns PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_t21_turns PRIVATE bdsm_rt_probe)
catch_discover_tests(test_t21_turns DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 1800)
add_test(NAME T21_turns_full_pool_every CONFIGURATIONS long COMMAND test_t21_turns "[every]")
set_tests_properties(T21_turns_full_pool_every PROPERTIES ENVIRONMENT "BDSM_TURNS_FULL=1"
                     LABELS "fuzz-full" RUN_SERIAL TRUE TIMEOUT 7200)
add_test(NAME T21_turns_full_pool_joint CONFIGURATIONS long COMMAND test_t21_turns "[joint]")
set_tests_properties(T21_turns_full_pool_joint PROPERTIES ENVIRONMENT "BDSM_T21_SEEDS=8"
                     LABELS "fuzz-full" RUN_SERIAL TRUE TIMEOUT 7200)
foreach(prec double float)
  foreach(part 1 2)
    add_test(NAME T21_turns_full_pool_${prec}_${part} CONFIGURATIONS long
             COMMAND test_t21_turns "t21 turns: every scene in drawn orders\\, part ${part} of 2\\, ${prec}")
    set_tests_properties(T21_turns_full_pool_${prec}_${part} PROPERTIES
                         ENVIRONMENT "BDSM_T21_SEEDS=8" LABELS "fuzz-full" RUN_SERIAL TRUE TIMEOUT 7200)
  endforeach()
endforeach()
# The checks of P3.3's to P3.5's mutants on the real headers (t21/test_t21_mutants.cpp): Leg A's
# lockstep where each mutant must be caught, every case passing here; the threaded ones in the tsan
# label, RUN_SERIAL.
bdsm_pools_test_executable(test_t21_mutants t21/test_t21_mutants.cpp)
target_include_directories(test_t21_mutants PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_t21_mutants PRIVATE bdsm_rt_probe)
catch_discover_tests(test_t21_mutants DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tsan]" PROPERTIES TIMEOUT 600)
catch_discover_tests(test_t21_mutants DISCOVERY_MODE PRE_TEST TEST_SPEC "[tsan]"
                     PROPERTIES LABELS "tsan" RUN_SERIAL TRUE TIMEOUT 1800)

# In the sanitizers' build, which is not optimized, a few programs take most of the time. With a little optimization
# their cases run up to twenty times faster (test_full_grand, "a parameter that moves": 273 s and 13 s), but a file
# takes three times as long to compile, on each of CI's four machines. So it is for the programs that run long, 11 to
# 63 minutes each of the 883 that all tests took there on 2026-12-29, and for two that compile in a moment
# (test_loop_microphones, test_mic_filters). T21's, test_live_set, test_wire and test_substep_dampers run long as
# well, but their compiler would want 4 to 6.5 GB for each: too much for four at once.
foreach(t test_bridge_pull test_full_grand test_grand_change test_grand_microphones test_grand_piano
          test_loop_microphones test_mic_filters test_mic_placer test_piano test_piano_jobs test_piano_sleep
          test_piano_turned test_treble_gate)
  target_compile_options(${t} PRIVATE "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")
endforeach()
