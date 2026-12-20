#pragma once

#include <array>
#include <cstdint>

namespace zygote::tune
{
/** Scale library of the ZYGOTE Harmonic Context Engine (docs/MATHEMATICAL_MODEL.md section 4).
    Each scale is a 12-bit pitch-class set relative to its root (bit i = root + i semitones).
    Definitions follow standard references (docs/RESEARCH.md); where Western sources disagree
    (Hirajoshi) the Kostka & Payne / Speed form is used and noted. */
struct ScaleDefinition
{
    const char* name;
    std::uint16_t mask;
};

namespace detail
{
    constexpr std::uint16_t bits (std::initializer_list<int> degrees)
    {
        std::uint16_t m = 0;
        for (int d : degrees)
            m = (std::uint16_t) (m | (1u << (d % 12)));
        return m;
    }
} // namespace detail

inline constexpr std::array<ScaleDefinition, 27> kScales {{
    { "Chromatic",          detail::bits ({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }) },
    { "Major",              detail::bits ({ 0, 2, 4, 5, 7, 9, 11 }) },
    { "Natural Minor",      detail::bits ({ 0, 2, 3, 5, 7, 8, 10 }) },
    { "Harmonic Minor",     detail::bits ({ 0, 2, 3, 5, 7, 8, 11 }) },
    { "Melodic Minor",      detail::bits ({ 0, 2, 3, 5, 7, 9, 11 }) },
    { "Major Pentatonic",   detail::bits ({ 0, 2, 4, 7, 9 }) },
    { "Minor Pentatonic",   detail::bits ({ 0, 3, 5, 7, 10 }) },
    { "Blues",              detail::bits ({ 0, 3, 5, 6, 7, 10 }) },
    { "Major Blues",        detail::bits ({ 0, 2, 3, 4, 7, 9 }) },
    { "Dorian",             detail::bits ({ 0, 2, 3, 5, 7, 9, 10 }) },
    { "Phrygian",           detail::bits ({ 0, 1, 3, 5, 7, 8, 10 }) },
    { "Lydian",             detail::bits ({ 0, 2, 4, 6, 7, 9, 11 }) },
    { "Mixolydian",         detail::bits ({ 0, 2, 4, 5, 7, 9, 10 }) },
    { "Locrian",            detail::bits ({ 0, 1, 3, 5, 6, 8, 10 }) },
    { "Phrygian Dominant",  detail::bits ({ 0, 1, 4, 5, 7, 8, 10 }) },
    { "Whole Tone",         detail::bits ({ 0, 2, 4, 6, 8, 10 }) },
    { "Diminished (H-W)",   detail::bits ({ 0, 1, 3, 4, 6, 7, 9, 10 }) },
    { "Diminished (W-H)",   detail::bits ({ 0, 2, 3, 5, 6, 8, 9, 11 }) },
    { "Augmented",          detail::bits ({ 0, 3, 4, 7, 8, 11 }) },
    { "Double Harmonic",    detail::bits ({ 0, 1, 4, 5, 7, 8, 11 }) },
    { "Hungarian Minor",    detail::bits ({ 0, 2, 3, 6, 7, 8, 11 }) },
    { "In (Miyako-bushi)",  detail::bits ({ 0, 1, 5, 7, 8 }) },
    { "Insen",              detail::bits ({ 0, 1, 5, 7, 10 }) },
    { "Iwato",              detail::bits ({ 0, 1, 5, 6, 10 }) },
    { "Yo",                 detail::bits ({ 0, 2, 5, 7, 9 }) },
    { "Hirajoshi",          detail::bits ({ 0, 2, 3, 7, 8 }) },
    { "Custom",             0 },
}};

inline constexpr int kChromaticScale = 0;
inline constexpr int kCustomScale = (int) kScales.size() - 1;

inline constexpr std::array<const char*, 12> kNoteNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

/** Absolute pitch-class mask (bit = pitch class, C = 0) of a scale on a root. */
[[nodiscard]] constexpr std::uint16_t absoluteMask (std::uint16_t relativeMask, int root) noexcept
{
    const int r = ((root % 12) + 12) % 12;
    const unsigned rotated = ((unsigned) relativeMask << r) | ((unsigned) relativeMask >> (12 - r));
    return (std::uint16_t) (rotated & 0xFFFu);
}

} // namespace zygote::tune
