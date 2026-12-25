# bdsm_avx2_flags (cmake/BdsmSimdLevel.cmake), the x86-64 targets' AVX2 flags of BDSM_SIMD_LEVEL=avx2
# and of test_simd_avx2, for the build configurations it meets. Run by ctest as `cmake -P`
# (simd_level_flags); a wrong answer is a CMake error, and cmake -P then exits non-zero.

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/BdsmSimdLevel.cmake")

# expect(<label> <apple> <CMAKE_SYSTEM_PROCESSOR> <CMAKE_OSX_ARCHITECTURES> <expected flags>)
function(expect label apple processor archs expected)
  bdsm_avx2_flags(got "${apple}" "${processor}" "${archs}" -DEXTRA)
  if(NOT "${got}" STREQUAL "${expected}")
    message(SEND_ERROR "${label}: got '${got}', expected '${expected}'")
  else()
    message(STATUS "${label}: '${got}'")
  endif()
endfunction()

set(plain "-mavx2;-mfma;-DEXTRA")
set(xarch "SHELL:-Xarch_x86_64 -mavx2;SHELL:-Xarch_x86_64 -mfma;SHELL:-Xarch_x86_64 -DEXTRA")

# No x86-64 target: no flags (BDSM_SIMD_LEVEL=avx2 stops at configure, test_simd_avx2 is not built).
expect("macOS on arm64, CMAKE_OSX_ARCHITECTURES unset" 1 arm64 "" "")
expect("macOS, the arm64 slice only" 1 arm64 "arm64" "")
expect("Linux aarch64" "" aarch64 "" "")
expect("the Cortex-M7 cross build" "" arm "" "")
# Every target x86-64: the plain flags.
expect("macOS on x86_64, CMAKE_OSX_ARCHITECTURES unset" 1 x86_64 "" "${plain}")
expect("macOS on arm64, the x86_64 slice only" 1 arm64 "x86_64" "${plain}")
expect("Linux x86_64" "" x86_64 "" "${plain}")
# A universal binary: one option group per flag, for the x86_64 slice only.
expect("macOS universal, arm64 first" 1 arm64 "arm64;x86_64" "${xarch}")
expect("macOS universal, x86_64 first" 1 x86_64 "x86_64;arm64" "${xarch}")
