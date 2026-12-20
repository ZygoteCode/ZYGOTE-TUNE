#pragma once

#include "DSP/Resynthesis/TimeTrack.h"

namespace zygote::tune
{
/** Analysis track handed to the resynthesis: { F0 in Hz (0 = unvoiced), voicing 0..1 }. */
using F0Track = TimeTrack<1024, 2>;

/** Planned transformation track, input-aligned: { pitch shift in cents, formant ratio, wet mix 0..1 }.
    The wet mix is the voiced-path weight of the consonant-preservation crossfade. */
using ShiftTrack = TimeTrack<1024, 3>;

} // namespace zygote::tune
