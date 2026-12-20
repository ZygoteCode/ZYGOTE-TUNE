#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace zygote::tune
{
/** Single-producer / single-consumer FIFO (wait-free, no allocation). The producer drops items
    when the FIFO is full (the consumer, e.g. the GUI, may not be running). */
template <typename T, std::size_t Capacity>
class SpscFifo
{
    static_assert ((Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");

public:
    bool push (const T& item) noexcept
    {
        const auto w = write.load (std::memory_order_relaxed);
        if (w - read.load (std::memory_order_acquire) >= Capacity)
            return false;
        items[w & (Capacity - 1)] = item;
        write.store (w + 1, std::memory_order_release);
        return true;
    }

    bool pop (T& item) noexcept
    {
        const auto r = read.load (std::memory_order_relaxed);
        if (r == write.load (std::memory_order_acquire))
            return false;
        item = items[r & (Capacity - 1)];
        read.store (r + 1, std::memory_order_release);
        return true;
    }

    void clear() noexcept { read.store (write.load (std::memory_order_acquire), std::memory_order_release); }

private:
    std::array<T, Capacity> items {};
    std::atomic<std::size_t> write { 0 }, read { 0 };
};

/** Triple buffer: the writer publishes complete snapshots, the reader always gets the latest
    complete one; neither side blocks and no snapshot is ever read while being written. */
template <typename T>
class TripleBuffer
{
public:
    void write (const T& value) noexcept
    {
        buffers[back] = value;
        back = middle.exchange (back | kFresh, std::memory_order_acq_rel) & kIndex;
    }

    /** Returns true if a new snapshot was taken. */
    bool read (T& out) noexcept
    {
        if (middle.load (std::memory_order_acquire) & kFresh)
            front = middle.exchange (front, std::memory_order_acq_rel) & kIndex;
        out = buffers[front];
        return true;
    }

private:
    static constexpr int kFresh = 4, kIndex = 3;
    std::array<T, 3> buffers {};
    int back = 0, front = 1;
    std::atomic<int> middle { 2 };
};

} // namespace zygote::tune
