# bdsm_core: dependency-free C++20. No JUCE, no exceptions, no RTTI.

if(MSVC)
  # CMake's default CMAKE_CXX_FLAGS for cl holds /EHsc, and bdsm_core_rules' /EHs-c- would
  # override it with a D9025 warning on every core file. Drop the default /EH flag here: the
  # change is scoped to this directory (bdsm_core, bdsm_core_header_check), so the tests,
  # benchmarks and bindings, added from other directories, keep /EHsc. CMake no longer adds
  # /GR (policy CMP0117), so /GR- overrides nothing.
  string(REGEX REPLACE "(^| )[/-]EH[-acrs]*" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

add_library(bdsm_core STATIC
  src/assemblies/board_blocks.cpp
  src/assemblies/board_standin.cpp
  src/assemblies/case_bank.cpp
  src/assemblies/dampers.cpp
  src/assemblies/live_blocks.cpp
  src/assemblies/live_board.cpp
  src/assemblies/live_body.cpp
  src/assemblies/own_blocks.cpp
  src/control/scale_files.cpp
  src/control/tuning.cpp
  src/engine/engine.cpp
  src/resonators/fdn_tail.cpp
  src/resonators/mode_design.cpp
  src/resonators/orthotropic_plate.cpp
  src/assemblies/piano_tables.cpp
  src/resonators/string_modes.cpp
  src/engine/stub_piano.cpp
  src/assemblies/substep_table.cpp
  src/assemblies/data/substep_table_data.cpp
  src/assemblies/synthetic_board.cpp
  src/version.cpp
)
add_library(bdsm::core ALIAS bdsm_core)
# The whole piano (piano.hpp and the three sources behind it) is not built for the Cortex-M7: its state alone
# is larger than the chip's memory, and its plan-time helpers use the heap arena, which that build leaves out.
# Nor are the tables of strings in blocks (block_tables.hpp), which only the piano will use, nor the full
# soundboard, nor the microphones' filters (mic_filters.hpp), whose tables have 9 MB each, and the builder of
# those tables (mic_builder.hpp), which reads files of some hundred megabytes.
if(NOT BDSM_EMBEDDED)
  target_sources(bdsm_core PRIVATE src/assemblies/piano_spec.cpp src/assemblies/piano_strings.cpp src/assemblies/piano_tuning.cpp src/assemblies/bridge_pull.cpp
    src/assemblies/data/unison_table_data.cpp)
  target_sources(bdsm_core PRIVATE src/resonators/block_tables.cpp src/resonators/block_touch.cpp src/resonators/own_partials.cpp
    src/resonators/pair_body.cpp src/junctions/pair_damper.cpp)
  target_sources(bdsm_core PRIVATE src/output/mic_filters.cpp src/output/mic_builder.cpp
    src/output/mic_ways.cpp src/output/mic_band.cpp src/output/mic_low.cpp src/output/mic_tables.cpp
    src/output/mic_kernels.cpp src/output/mic_placer.cpp src/output/mic_level.cpp)
  # The full soundboard in blocks (junctions/block_board.hpp): its tables have 50 MB.
  target_sources(bdsm_core PRIVATE src/junctions/board_rows.cpp src/junctions/closed_loop.cpp
    src/junctions/block_board.cpp)
  # The piano's strings, felts and hammers on it, and what the whole of it is made from (assemblies/full_piano.hpp).
  target_sources(bdsm_core PRIVATE src/resonators/string_along.cpp src/junctions/loop_string.cpp
    src/junctions/loop_strings.cpp src/junctions/loop_key.cpp src/junctions/loud_string.cpp
    src/junctions/loud_key.cpp src/assemblies/loop_sources.cpp)
  # The piano behind the facade: engine/grand_piano.hpp, and its microphones, engine/grand_microphones.hpp.
  target_sources(bdsm_core PRIVATE src/engine/grand_piano.cpp src/engine/grand_microphones.cpp)
endif()
# These five make the tables of a piano in blocks, with 32 digits (la/dd.hpp), when it is built. In a build
# without any optimization, the sanitizers', that would take half a minute for every whole piano that a test
# makes; with a little of it, three seconds.
if(NOT MSVC)
  set_source_files_properties(
    src/assemblies/board_blocks.cpp src/resonators/block_tables.cpp src/resonators/block_touch.cpp
    src/resonators/own_partials.cpp src/junctions/pair_damper.cpp
    PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-O1>")
  # And these play it: the tests of the full piano would take many minutes in such a build. (At -O1 clang does not
  # unroll the loops that the kernels ask it to, and warns of each.)
  set_source_files_properties(
    src/junctions/loop_string.cpp src/junctions/loop_strings.cpp src/junctions/loop_key.cpp
    src/junctions/loud_string.cpp src/junctions/loud_key.cpp
    PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-O1;-Wno-pass-failed>")
endif()

target_include_directories(bdsm_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(bdsm_core PUBLIC cxx_std_20)
target_compile_definitions(bdsm_core PUBLIC
  BDSM_VERSION_STRING="${PROJECT_VERSION}"
  $<$<BOOL:${BDSM_FLOAT}>:BDSM_FLOAT=1>
  $<$<BOOL:${BDSM_EMBEDDED}>:BDSM_EMBEDDED=1>)
target_link_libraries(bdsm_core PRIVATE bdsm_warnings bdsm_core_rules PUBLIC bdsm_sanitizers bdsm_fp_rules)

# The SIMD level (BDSM_SIMD_LEVEL, top-level CMakeLists.txt) is PUBLIC: every target that compiles
# core headers (tests, benchmarks, bindings, plugins) uses the core's one level.
if(BDSM_SIMD_LEVEL STREQUAL "scalar")
  target_compile_definitions(bdsm_core PUBLIC BDSM_SIMD_SCALAR=1)
elseif(BDSM_SIMD_LEVEL STREQUAL "avx2")
  if(MSVC)
    message(FATAL_ERROR "BDSM_SIMD_LEVEL=avx2 is for GCC-compatible compilers")
  endif()
  # The build's x86-64 targets (cmake/BdsmSimdLevel.cmake): an Apple build's
  # CMAKE_OSX_ARCHITECTURES, else CMAKE_SYSTEM_PROCESSOR (an arm64 Mac with no architectures
  # set builds for arm64, which has no -mavx2).
  bdsm_avx2_flags(_bdsm_avx2_flags "${APPLE}" "${CMAKE_SYSTEM_PROCESSOR}" "${CMAKE_OSX_ARCHITECTURES}")
  if(NOT _bdsm_avx2_flags)
    message(FATAL_ERROR "BDSM_SIMD_LEVEL=avx2 needs an x86_64 target; this build targets "
                        "CMAKE_SYSTEM_PROCESSOR '${CMAKE_SYSTEM_PROCESSOR}', CMAKE_OSX_ARCHITECTURES "
                        "'${CMAKE_OSX_ARCHITECTURES}'")
  endif()
  target_compile_options(bdsm_core PUBLIC ${_bdsm_avx2_flags})
endif()

if(NOT BDSM_EMBEDDED)
  # Compile every public header once with the core rules (no exceptions, no RTTI),
  # so a throw or typeid in a header fails the build even though tests use exceptions.
  file(GLOB_RECURSE BDSM_CORE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/bdsm/*.hpp")
  set(_bdsm_all_headers "${CMAKE_CURRENT_BINARY_DIR}/bdsm_all_headers.cpp")
  set(_bdsm_content "// Generated: includes every core header.\n")
  foreach(h IN LISTS BDSM_CORE_HEADERS)
    file(RELATIVE_PATH rel "${CMAKE_CURRENT_SOURCE_DIR}/include" "${h}")
    string(APPEND _bdsm_content "#include \"${rel}\"\n")
  endforeach()
  file(CONFIGURE OUTPUT "${_bdsm_all_headers}" CONTENT "${_bdsm_content}")
  add_library(bdsm_core_header_check OBJECT "${_bdsm_all_headers}")
  target_link_libraries(bdsm_core_header_check PRIVATE bdsm_core bdsm_warnings bdsm_core_rules)
endif()
