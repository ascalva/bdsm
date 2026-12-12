include(PmDependencies)
pm_fetch_catch2()
include(Catch)
# The tests read the environment (std::getenv), which MSVC deprecates (C4996: an error
# under /WX). Set after Catch2 is added, so this reaches only the test targets below.
if(MSVC)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

# One executable per area keeps rebuilds small; every test is registered with ctest.
#
# The sinks, hooks and callbacks a test hands to PM_NONBLOCKING code (ControlLayer::process,
# the cluster's commit hooks) are checked where that code instantiates them, in the test's own
# translation unit, and an allocation there fails CI's rtsan job (-Werror). So in the tests
# -Wfunction-effects is an error wherever the compiler has it, not only under PM_WERROR: the
# dev preset stops at such a violation too.
function(pm_test_executable name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE pm::core pm_warnings Catch2::Catch2WithMain)
  if(PM_HAS_WFUNCTION_EFFECTS)
    target_compile_options(${name} PRIVATE -Werror=function-effects)
  endif()
endfunction()

function(pm_add_test name)
  pm_test_executable(${name} ${ARGN})
  catch_discover_tests(${name} DISCOVERY_MODE PRE_TEST)
endfunction()

pm_add_test(test_rt test_rt.cpp)

# The SIMD layer and the string kernels written with it (ADR-0003 6.2): every operation against
# the scalar reference, every kernel against the scalar kernels it replaced. On x86-64 the same
# tests build again at AVX2 and FMA (test_simd_avx2, header-only code: no core object is linked
# in), so CI's x86 jobs check the AVX2 backend against the scalar reference whatever level the
# build itself uses (with PM_SIMD_LEVEL=avx2, test_simd does; with scalar, neither is the
# backend's test). It needs a CPU with AVX2 and FMA.
pm_add_test(test_simd test_simd.cpp)
set(_pm_avx2_test_flags "")
if(NOT MSVC AND PM_SIMD_LEVEL STREQUAL "native")
  if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    if("x86_64" IN_LIST CMAKE_OSX_ARCHITECTURES)
      list(LENGTH CMAKE_OSX_ARCHITECTURES _pm_arch_count)
      if(_pm_arch_count GREATER 1)
        # Option groups (SHELL:): CMake de-duplicates options, which would drop the repeated
        # -Xarch_x86_64 and hand the arm64 slice -mfma and the AVX2 expectation.
        set(_pm_avx2_test_flags "SHELL:-Xarch_x86_64 -mavx2" "SHELL:-Xarch_x86_64 -mfma"
                                "SHELL:-Xarch_x86_64 -DPM_TEST_SIMD_EXPECT_AVX2")
      else()
        set(_pm_avx2_test_flags -mavx2 -mfma -DPM_TEST_SIMD_EXPECT_AVX2)
      endif()
    endif()
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(_pm_avx2_test_flags -mavx2 -mfma -DPM_TEST_SIMD_EXPECT_AVX2)
  endif()
endif()
if(_pm_avx2_test_flags)
  pm_add_test(test_simd_avx2 test_simd.cpp)
  target_compile_options(test_simd_avx2 PRIVATE ${_pm_avx2_test_flags})
endif()

# The SIMD guard (ADR-0003 6.2): every string kernel the audio path runs, its vector
# instructions counted in the build's own machine code (simd_guard.cpp, check_simd_guard.py).
# Optimized builds only (a Debug build inlines nothing), where CMake found objdump and nm and a
# Python 3 interpreter is on the path.
find_program(PM_PYTHON3 NAMES python3)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug" AND CMAKE_OBJDUMP AND CMAKE_NM AND PM_PYTHON3)
  add_executable(simd_guard simd_guard.cpp)
  target_link_libraries(simd_guard PRIVATE pm::core pm_warnings)
  add_test(NAME simd_guard COMMAND "${PM_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/check_simd_guard.py"
                                   $<TARGET_FILE:simd_guard> "${CMAKE_OBJDUMP}" "${CMAKE_NM}")
else()
  message(STATUS "simd_guard: not registered (Debug build, or no objdump, nm or python3)")
endif()

pm_add_test(test_modal_bank test_modal_bank.cpp)
pm_add_test(test_fdn_tail test_fdn_tail.cpp)
pm_add_test(test_cluster test_cluster.cpp)
pm_add_test(test_string_layout test_string_layout.cpp)
pm_add_test(test_realtime test_realtime.cpp)

# T4: the discovered tests run 1000 scenes; fuzz-full runs the 10000 DESIGN.md asks for.
# T4_fuzz_quick runs PM_FUZZ_SCENES's short local count, 10 (1 in the other type), so a count
# that small stays a valid run. T4 with sub-stepped keys (ADR-0002 9.4) runs a tenth of each type's
# count: 100 double and 10 float scenes here, 1000 of each in fuzz-full, 1 in T4_fuzz_quick.
pm_test_executable(test_fuzz test_fuzz.cpp)
catch_discover_tests(test_fuzz DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "fuzz")
add_test(NAME T4_fuzz_quick COMMAND test_fuzz "[T4]")
set_tests_properties(T4_fuzz_quick PROPERTIES ENVIRONMENT "PM_FUZZ_SCENES=10" LABELS "fuzz")
add_test(NAME T4_fuzz_full_10k COMMAND test_fuzz "[T4]")
set_tests_properties(T4_fuzz_full_10k PROPERTIES ENVIRONMENT "PM_FUZZ_SCENES=10000" LABELS "fuzz-full")
pm_add_test(test_contact test_contact.cpp)
pm_add_test(test_string_key test_string_key.cpp)
pm_add_test(test_substep test_substep.cpp)
pm_add_test(test_substep_review test_substep_review.cpp)
pm_add_test(test_substep_dampers test_substep_dampers.cpp)
pm_add_test(test_substep_contract test_substep_contract.cpp)
# The configuration-sequence fuzz of sub-stepped groups: the discovered tests run 150 sequences and
# 100 with the fast clusters numbered anew (PM_SUBSTEP_FUZZ_SEQUENCES), and the regression seeds;
# fuzz-full runs 20000 of each.
pm_test_executable(test_substep_fuzz test_substep_fuzz.cpp)
catch_discover_tests(test_substep_fuzz DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "fuzz")
add_test(NAME substep_config_fuzz_full COMMAND test_substep_fuzz "[config]")
set_tests_properties(substep_config_fuzz_full PROPERTIES ENVIRONMENT "PM_SUBSTEP_FUZZ_SEQUENCES=20000" LABELS "fuzz-full")
pm_add_test(test_control test_control.cpp)
pm_add_test(test_control_layer test_control_layer.cpp)
pm_add_test(test_engine test_engine.cpp)
pm_add_test(test_board_standin test_board_standin.cpp)
pm_add_test(test_safety_limiter test_safety_limiter.cpp)
pm_add_test(test_bridge test_bridge.cpp)
pm_add_test(test_high_band test_high_band.cpp)
pm_add_test(test_wire test_wire.cpp)
pm_add_test(test_case_noise test_case_noise.cpp)
pm_add_test(test_host_updates test_host_updates.cpp)
pm_add_test(test_dampers test_dampers.cpp)
pm_add_test(test_dampers_rt test_dampers_rt.cpp)
pm_add_test(test_dampers_layout test_dampers_layout.cpp)
pm_add_test(test_dampers_review_r1 test_dampers_review_r1.cpp)
pm_add_test(test_dampers_review_r2 test_dampers_review_r2.cpp)
pm_add_test(test_dampers_review_r3 test_dampers_review_r3.cpp)
pm_add_test(test_dampers_review_r4 test_dampers_review_r4.cpp)
pm_add_test(test_host_updates_review test_host_updates_review.cpp)
pm_add_test(test_host_updates_rt test_host_updates_rt.cpp)
