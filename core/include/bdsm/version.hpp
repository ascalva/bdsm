#pragma once

namespace bdsm {

/// Engine version, from the CMake project version.
const char* version() noexcept;

/// The audio-path sample type of this build: "double" (the default) or "float" (the float
/// configuration, BDSM_FLOAT).
const char* sample_type_name() noexcept;

}  // namespace bdsm
