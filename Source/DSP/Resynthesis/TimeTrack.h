#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace zygote::tune
{
/** Fixed-capacity ring of time-stamped values with monotonic times (host-rate sample indices),
    linearly interpolated in time and held beyond both ends. Used to hand the analysis F0 track and
    the planned correction track to the resynthesis engine. No allocation. */
template <std::size_t Capacity, std::size_t Fields>
class TimeTrack
{
public:
    using Values = std::array<double, Fields>;

    void reset (const Values& initial = {}) noexcept
    {
        count = 0;
        head = 0;
        held = initial;
    }

    void push (double time, const Values& v) noexcept
    {
        if (count > 0 && time <= times[(head + Capacity - 1) % Capacity])
            return; // times must increase
        times[head] = time;
        values[head] = v;
        head = (head + 1) % Capacity;
        count = std::min (count + 1, Capacity);
        held = v;
    }

    [[nodiscard]] bool empty() const noexcept { return count == 0; }
    [[nodiscard]] double latestTime() const noexcept { return count ? times[(head + Capacity - 1) % Capacity] : -1.0e300; }
    [[nodiscard]] const Values& latest() const noexcept { return held; }

    /** Interpolated values at time t (held before the oldest and after the newest entry). */
    [[nodiscard]] Values at (double t) const noexcept
    {
        if (count == 0)
            return held;
        const std::size_t oldest = (head + Capacity - count) % Capacity;
        if (t <= times[oldest])
            return values[oldest];
        const std::size_t newest = (head + Capacity - 1) % Capacity;
        if (t >= times[newest])
            return values[newest];
        // binary search over the logical order 0..count-1
        std::size_t lo = 0, hi = count - 1;
        while (hi - lo > 1)
        {
            const std::size_t mid = (lo + hi) / 2;
            if (times[(oldest + mid) % Capacity] <= t)
                lo = mid;
            else
                hi = mid;
        }
        const std::size_t a = (oldest + lo) % Capacity, b = (oldest + hi) % Capacity;
        const double fr = (t - times[a]) / std::max (1.0e-9, times[b] - times[a]);
        Values out;
        for (std::size_t i = 0; i < Fields; ++i)
            out[i] = values[a][i] + fr * (values[b][i] - values[a][i]);
        return out;
    }

private:
    std::array<double, Capacity> times {};
    std::array<Values, Capacity> values {};
    std::size_t head = 0, count = 0;
    Values held {};
};

} // namespace zygote::tune
