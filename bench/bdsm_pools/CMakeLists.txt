# The programs behind the pools' numbers of record on macOS (ADR-0003 7.5; the P6 plan, P6.7), on a live host's
# thread: bdsm_pools_live, the real-time pool itself; bdsm_pools_claims, who takes which unit of a job. Report-only,
# run by hand and by scripts/measure_pools.sh, for minutes and hours. Apart from bdsm_bench, which times one thread
# and has a baseline: here every number is about threads, and none is compared by CI. They need the workgroups, so
# macOS alone builds them (bench/CMakeLists.txt).
foreach(program IN ITEMS bdsm_pools_live bdsm_pools_claims)
  add_executable(${program} ${program}.cpp)
  target_link_libraries(${program} PRIVATE bdsm::pools_workgroups bdsm_warnings)
  target_include_directories(${program} PRIVATE ${PROJECT_SOURCE_DIR}/tests/cpp)  # run_guard.hpp; the claims' scene
  if(BDSM_HAS_WFUNCTION_EFFECTS)
    target_compile_options(${program} PRIVATE -Werror=function-effects)
  endif()
  # A moment of every measurement, so that the program keeps building and running; skipped where the machine was so
  # late that the program ended itself (status 4: run_guard.hpp).
  if(BDSM_BUILD_TESTS)
    add_test(NAME ${program}_smoke COMMAND ${program} --smoke)
    set_tests_properties(${program}_smoke PROPERTIES LABELS "bench" RUN_SERIAL TRUE SKIP_RETURN_CODE 4 TIMEOUT 300)
  endif()
endforeach()

# The claims' scene is T21's library's (tests/cpp/t21), as bdsm_bench's are.
# Its static gang needs a participant that runs its own units without claiming them, which the engine's job code
# has no way to do, and is not to have one for a measurement. So this program alone is built with a copy of
# rt/job.hpp that has gang_phase.inc after the line below, on an include path before the core's. A change of the
# header that moves or renames the line stops the configuration here, and not the measurement in the night.
set(header ${PROJECT_SOURCE_DIR}/core/include/bdsm/rt/job.hpp)
set(line "    if (ph.role == PhaseRole::continues) return run_held(c, r, ph, tb, sample);\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${header} ${CMAKE_CURRENT_SOURCE_DIR}/gang_phase.inc)
file(READ ${header} job)
file(READ gang_phase.inc gang)
string(REPLACE "${line}" "${line}${gang}" with_gang "${job}")
string(LENGTH "${job}${gang}" expected)
string(LENGTH "${with_gang}" length)
if(NOT length EQUAL expected)
  message(FATAL_ERROR "bench/bdsm_pools: ${header} does not hold this line once, where gang_phase.inc goes:\n${line}")
endif()
file(CONFIGURE OUTPUT with_gang/bdsm/rt/job.hpp CONTENT "${with_gang}" @ONLY)
target_include_directories(bdsm_pools_claims BEFORE PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/with_gang)
