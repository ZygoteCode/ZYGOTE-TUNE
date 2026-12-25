#pragma once

namespace zygote::tune::songmath
{
/** The inner loops of SongFilter with no key set, with AVX2 where there is it. What is believed is kept in groups: twelve keys, from C up, of the same kind and
    mode, with the reference of the singer at the same place; for each kLanes habits. */
constexpr int kKeysOfGroup = 12, kLanes = 24, kGroup = kKeysOfGroup * kLanes, kPaths = 5;

/** The keys r of a group with what was heard: x[r] *= says[r] * by. all[r] += the new x[r] * counts, lane by lane. The sum of the new x. */
[[nodiscard]] float hear (float* x, const float* const* says, float by, const float* counts, float* all) noexcept;

/** One stretch on, for a group: where the reference comes from, or the singer begins again, or the song is in another key. */
struct Step
{
    const float* from[kPaths];  // the groups two places below, one below, here, one above, two above, as they were
    const float* way;           // kPaths x kLanes: how much of each
    const float* all;           // the group summed over the places
    const float* jump;          // kLanes: how much of that
    const float* turn;          // 12: how much from the key so many semitones below
    const float* begin;         // kLanes: anybody
    float anew;                 // how much of that
};
void step (const Step& s, float* to) noexcept;

/** Adds the keys r of a group to to[r]; sum[r] and counted[r]: of x[r], and of x[r] * counts. */
void gather (const float* x, const float* counts, float* const* to, float* sum, float* counted) noexcept;
} // namespace zygote::tune::songmath
