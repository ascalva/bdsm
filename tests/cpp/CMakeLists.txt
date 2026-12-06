include(PmDependencies)
pm_fetch_catch2()
include(Catch)
# The tests read the environment (std::getenv), which MSVC deprecates (C4996: an error
# under /WX). Set after Catch2 is added, so this reaches only the test targets below.
if(MSVC)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

# One executable per area keeps rebuilds small; every test is registered with ctest.
function(pm_add_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE pm::core pm_warnings Catch2::Catch2WithMain)
  catch_discover_tests(${name} DISCOVERY_MODE PRE_TEST)
endfunction()

pm_add_test(test_rt test_rt.cpp)
pm_add_test(test_modal_bank test_modal_bank.cpp)
pm_add_test(test_fdn_tail test_fdn_tail.cpp)
pm_add_test(test_cluster test_cluster.cpp)
pm_add_test(test_string_layout test_string_layout.cpp)
pm_add_test(test_realtime test_realtime.cpp)

# T4: the discovered tests run 1000 scenes; fuzz-full runs the 10000 DESIGN.md asks for.
add_executable(test_fuzz test_fuzz.cpp)
target_link_libraries(test_fuzz PRIVATE pm::core pm_warnings Catch2::Catch2WithMain)
catch_discover_tests(test_fuzz DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "fuzz")
add_test(NAME T4_fuzz_full_10k COMMAND test_fuzz "[T4]")
set_tests_properties(T4_fuzz_full_10k PROPERTIES ENVIRONMENT "PM_FUZZ_SCENES=10000" LABELS "fuzz-full")
pm_add_test(test_contact test_contact.cpp)
pm_add_test(test_string_key test_string_key.cpp)
pm_add_test(test_control test_control.cpp)
pm_add_test(test_control_layer test_control_layer.cpp)
pm_add_test(test_engine test_engine.cpp)
pm_add_test(test_board_standin test_board_standin.cpp)
pm_add_test(test_safety_limiter test_safety_limiter.cpp)
pm_add_test(test_bridge test_bridge.cpp)
pm_add_test(test_high_band test_high_band.cpp)
pm_add_test(test_case_noise test_case_noise.cpp)
