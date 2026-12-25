#pragma once

namespace pm {

/// Engine version, from the CMake project version.
const char* version() noexcept;

/// The audio-path sample type of this build: "double" (the default) or "float" (the float
/// configuration, PM_FLOAT).
const char* sample_type_name() noexcept;

}  // namespace pm
