# pm_core: dependency-free C++20. No JUCE, no exceptions, no RTTI.

if(MSVC)
  # CMake's default CMAKE_CXX_FLAGS for cl holds /EHsc, and pm_core_rules' /EHs-c- would
  # override it with a D9025 warning on every core file. Drop the default /EH flag here: the
  # change is scoped to this directory (pm_core, pm_core_header_check), so the tests,
  # benchmarks and bindings, added from other directories, keep /EHsc. CMake no longer adds
  # /GR (policy CMP0117), so /GR- overrides nothing.
  string(REGEX REPLACE "(^| )[/-]EH[-acrs]*" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

add_library(pm_core STATIC
  src/board_standin.cpp
  src/case_bank.cpp
  src/dampers.cpp
  src/engine.cpp
  src/fdn_tail.cpp
  src/mode_design.cpp
  src/orthotropic_plate.cpp
  src/piano_tables.cpp
  src/string_modes.cpp
  src/stub_piano.cpp
  src/substep_table.cpp
  src/substep_table_data.cpp
  src/synthetic_board.cpp
  src/version.cpp
)
add_library(pm::core ALIAS pm_core)
# The whole piano (piano.hpp and the three sources behind it) is not built for the Cortex-M7: its state alone
# is larger than the chip's memory, and its plan-time helpers use the heap arena, which that build leaves out.
if(NOT PM_EMBEDDED)
  target_sources(pm_core PRIVATE src/piano_spec.cpp src/piano_strings.cpp src/unison_table_data.cpp)
endif()

target_include_directories(pm_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(pm_core PUBLIC cxx_std_20)
target_compile_definitions(pm_core PUBLIC
  PM_VERSION_STRING="${PROJECT_VERSION}"
  $<$<BOOL:${PM_FLOAT}>:PM_FLOAT=1>
  $<$<BOOL:${PM_EMBEDDED}>:PM_EMBEDDED=1>)
target_link_libraries(pm_core PRIVATE pm_warnings pm_core_rules PUBLIC pm_sanitizers pm_fp_rules)

# The SIMD level (PM_SIMD_LEVEL, top-level CMakeLists.txt) is PUBLIC: every target that compiles
# core headers (tests, benchmarks, bindings, plugins) uses the core's one level.
if(PM_SIMD_LEVEL STREQUAL "scalar")
  target_compile_definitions(pm_core PUBLIC PM_SIMD_SCALAR=1)
elseif(PM_SIMD_LEVEL STREQUAL "avx2")
  if(MSVC)
    message(FATAL_ERROR "PM_SIMD_LEVEL=avx2 is for GCC-compatible compilers")
  endif()
  # The build's x86-64 targets (cmake/PmSimdLevel.cmake): an Apple build's
  # CMAKE_OSX_ARCHITECTURES, else CMAKE_SYSTEM_PROCESSOR (an arm64 Mac with no architectures
  # set builds for arm64, which has no -mavx2).
  pm_avx2_flags(_pm_avx2_flags "${APPLE}" "${CMAKE_SYSTEM_PROCESSOR}" "${CMAKE_OSX_ARCHITECTURES}")
  if(NOT _pm_avx2_flags)
    message(FATAL_ERROR "PM_SIMD_LEVEL=avx2 needs an x86_64 target; this build targets "
                        "CMAKE_SYSTEM_PROCESSOR '${CMAKE_SYSTEM_PROCESSOR}', CMAKE_OSX_ARCHITECTURES "
                        "'${CMAKE_OSX_ARCHITECTURES}'")
  endif()
  target_compile_options(pm_core PUBLIC ${_pm_avx2_flags})
endif()

if(NOT PM_EMBEDDED)
  # Compile every public header once with the core rules (no exceptions, no RTTI),
  # so a throw or typeid in a header fails the build even though tests use exceptions.
  file(GLOB_RECURSE PM_CORE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/pm/*.hpp")
  set(_pm_all_headers "${CMAKE_CURRENT_BINARY_DIR}/pm_all_headers.cpp")
  set(_pm_content "// Generated: includes every core header.\n")
  foreach(h IN LISTS PM_CORE_HEADERS)
    file(RELATIVE_PATH rel "${CMAKE_CURRENT_SOURCE_DIR}/include" "${h}")
    string(APPEND _pm_content "#include \"${rel}\"\n")
  endforeach()
  file(CONFIGURE OUTPUT "${_pm_all_headers}" CONTENT "${_pm_content}")
  add_library(pm_core_header_check OBJECT "${_pm_all_headers}")
  target_link_libraries(pm_core_header_check PRIVATE pm_core pm_warnings pm_core_rules)
endif()
