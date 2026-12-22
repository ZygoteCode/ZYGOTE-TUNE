#pragma once

#include <array>
#include <cmath>
#include <string>

namespace zygote::tune
{
/** A twelve-note tuning (0.7.0): the deviation, in cents, of each degree of the key from equal temperament
    (degree 0 is the key's root and stays where it is). */
struct TuningTable
{
    std::array<double, 12> cents {};

    [[nodiscard]] bool isEqual() const noexcept
    {
        for (const double c : cents)
            if (c != 0.0)
                return false;
        return true;
    }
};

struct TuningPreset
{
    const char* name;
    std::array<double, 12> cents;
};

/** The tunings offered by the plug-in, in the order of its Tuning parameter. The last entry, Custom, is a placeholder:
    its table comes from a Scala file. */
inline constexpr std::array<TuningPreset, 9> kTunings {{
    { "Equal", { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
    // 1/1 16/15 9/8 6/5 5/4 4/3 45/32 3/2 8/5 5/3 9/5 15/8
    { "Just", { 0, 11.731, 3.910, 15.641, -13.686, -1.955, -9.776, 1.955, 13.686, -15.641, 17.596, -11.731 } },
    // 1/1 256/243 9/8 32/27 81/64 4/3 729/512 3/2 128/81 27/16 16/9 243/128
    { "Pythagorean", { 0, -9.775, 3.910, -5.865, 7.820, -1.955, 11.730, 1.955, -7.820, 5.865, -3.910, 9.775 } },
    // quarter-comma meantone, eleven pure-ish fifths from Eb to G#
    { "Meantone 1/4", { 0, -23.950, -6.843, 10.265, -13.686, 3.422, -20.529, -3.422, -27.373, -10.265, 6.843, -17.108 } },
    { "Werckmeister III", { 0, -9.775, -7.820, -5.865, -9.775, -1.955, -11.730, -3.910, -7.820, -11.730, -3.910, -7.820 } },
    { "Kirnberger III", { 0, -9.775, -6.843, -5.865, -13.686, -1.955, -9.775, -3.422, -7.820, -10.265, -3.910, -11.731 } },
    // maqam Rast on the root: the third and the seventh a quarter tone flat
    { "Rast (quarter tones)", { 0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50 } },
    // maqam Bayati on the root: the second a quarter tone flat
    { "Bayati (quarter tones)", { 0, 0, -50, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
    { "Custom (Scala)", { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
}};
inline constexpr int kCustomTuning = (int) kTunings.size() - 1;

/** Reads a Scala (.scl) scale: twelve degrees whose last is the octave (2/1 or 1200 cents). Pitch lines with a period are
    cents, others ratios (a/b or an integer). The deviation of a degree from equal temperament must stay inside +-60 cents
    and the degrees must rise by at least 20 cents. Returns false with a message in `error` when the file is not such a scale;
    `name` gets its description line. */
bool parseScala (const std::string& text, TuningTable& table, std::string& name, std::string& error);

/** The pitch axis seen by the note logic: a piecewise-linear, monotonic map that sends each degree of a tuning to the
    equal-tempered note it stands for, so the note logic, Rescue, chords and the Studio keep working on semitones. With
    the equal tuning the processor bypasses it altogether. */
class PitchWarp
{
public:
    /** root: the key (0..11). offsetCents: the reference pitch's offset from A4 = 440 Hz (the note grid of the planner). */
    void set (const TuningTable& t, int root, double offsetCents) noexcept
    {
        table = t;
        keyRoot = ((root % 12) + 12) % 12;
        offset = offsetCents;
        active = ! t.isEqual();
    }
    [[nodiscard]] bool isActive() const noexcept { return active; }

    /** Real pitch (cents, MIDI x 100) -> the equal-tempered pitch the note logic works on. */
    [[nodiscard]] double toGrid (double cents) const noexcept
    {
        long long n = noteBelow (cents);
        if (cents >= node (n + 1))
            ++n;
        else if (cents < node (n))
            --n;
        const double a = node (n), b = node (n + 1);
        return 100.0 * (double) n + offset + (cents - a) * 100.0 / (b - a);
    }

    /** Inverse of toGrid. */
    [[nodiscard]] double fromGrid (double grid) const noexcept
    {
        const long long n = (long long) std::floor ((grid - offset) / 100.0);
        const double a = node (n), b = node (n + 1);
        return a + (grid - (100.0 * (double) n + offset)) * (b - a) / 100.0;
    }

private:
    [[nodiscard]] double node (long long n) const noexcept
    {
        return 100.0 * (double) n + offset + table.cents[(std::size_t) ((((n - keyRoot) % 12) + 12) % 12)];
    }
    [[nodiscard]] long long noteBelow (double cents) const noexcept { return (long long) std::floor ((cents - offset) / 100.0); }

    TuningTable table {};
    int keyRoot = 0;
    double offset = 0.0;
    bool active = false;
};

} // namespace zygote::tune
