# The x86-64 targets of a build at AVX2 with FMA: BDSM_SIMD_LEVEL=avx2 (core/CMakeLists.txt) and
# test_simd_avx2 (tests/cpp). tests/cpp/check_simd_level.cmake checks it (ctest simd_level_flags).
#
# bdsm_avx2_flags(<out> <apple> <system_processor> <osx_architectures> [<flag>...]) sets <out> to
# the options that compile the build's x86-64 targets with -mavx2 -mfma and the flags:
#   - empty when the build has no x86-64 target;
#   - -mavx2 -mfma <flag>... when every target is x86-64;
#   - one option group "SHELL:-Xarch_x86_64 <option>" per option when an Apple build also has
#     another architecture (a universal binary). Option groups because CMake de-duplicates
#     options: a repeated -Xarch_x86_64 would go, and the other slices would get the rest.
# The targets: an Apple build's CMAKE_OSX_ARCHITECTURES when it is set, else the processor
# CMake builds for (CMAKE_SYSTEM_PROCESSOR: the host's, or a cross toolchain's).
function(bdsm_avx2_flags out apple system_processor osx_architectures)
  if(apple AND NOT osx_architectures STREQUAL "")
    set(archs ${osx_architectures})
  else()
    set(archs ${system_processor})
  endif()
  set(x86 FALSE)
  set(other FALSE)
  foreach(arch IN LISTS archs)
    if(arch MATCHES "^(x86_64|AMD64|amd64)$")
      set(x86 TRUE)
    else()
      set(other TRUE)
    endif()
  endforeach()
  set(flags -mavx2 -mfma ${ARGN})
  if(NOT x86)
    set(flags "")
  elseif(other)
    set(groups "")
    foreach(flag IN LISTS flags)
      list(APPEND groups "SHELL:-Xarch_x86_64 ${flag}")
    endforeach()
    set(flags ${groups})
  endif()
  set(${out} "${flags}" PARENT_SCOPE)
endfunction()
