#pragma once

namespace pm {

/// Engine version, from the CMake project version.
const char* version() noexcept;

/// "float" or "double": the audio-path sample type of this build.
const char* sample_type_name() noexcept;

}  // namespace pm
