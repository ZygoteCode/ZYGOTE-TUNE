#pragma once

namespace zygote::tune
{
/** Version of the ZVIA DSP library (kept equal to the project version in CMakeLists.txt). */
const char* dspVersion() noexcept;

/** Name of the architecture implemented by the library. */
const char* architectureName() noexcept;

} // namespace zygote::tune
