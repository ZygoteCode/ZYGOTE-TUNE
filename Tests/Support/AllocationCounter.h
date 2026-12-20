#pragma once

#include <atomic>
#include <cstddef>

namespace zygote::test
{
/** Counts global operator new calls made on the current thread while a ScopedAllocationCounter is
    alive (the replacement operators live in AllocationCounter.cpp). Used to prove that the audio
    paths never allocate. */
struct AllocationCounter
{
    static std::size_t count() noexcept;
    static void begin() noexcept;
    static std::size_t end() noexcept;
};

struct ScopedAllocationCounter
{
    ScopedAllocationCounter() noexcept { AllocationCounter::begin(); }
    ~ScopedAllocationCounter() { AllocationCounter::end(); }
    [[nodiscard]] std::size_t allocations() const noexcept { return AllocationCounter::count(); }
};

} // namespace zygote::test
