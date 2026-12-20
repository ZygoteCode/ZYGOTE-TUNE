#include "DSP/Formants/FormantAnalyzer.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

using namespace zygote::tune;
using namespace zygote::test;

TEST_CASE ("The formant monitor finds F1 and F2 of a low vowel and reports zero displacement for identity", "[formants]")
{
    const double fs = 48000.0;
    const auto x = vowel (fs, 1.0, [] (double) { return 120.0; }, 500.0, 1900.0, 2700.0); // /e/-like
    FormantAnalyzer fa;
    fa.prepare (fs);
    FormantSnapshot last;
    for (float v : x)
        if (fa.push (v, v, 120.0, 0.95))
            last = fa.snapshot();
    REQUIRE (last.valid);
    INFO ("F1 " << last.inputHz[0] << " Hz, F2 " << last.inputHz[1] << " Hz");
    CHECK (std::abs (last.inputHz[0] / 500.0 - 1.0) < 0.15);
    CHECK (std::abs (last.inputHz[1] / 1900.0 - 1.0) < 0.15);
    CHECK (last.displacementPct < 0.01f);
    CHECK (last.differenceDb < 0.01f);
    CHECK (last.confidence > 0.9f);
}

TEST_CASE ("The formant monitor lowers its confidence for high voices and never allocates", "[formants][realtime]")
{
    const double fs = 48000.0;
    const auto x = vowel (fs, 0.5, [] (double) { return 700.0; });
    FormantAnalyzer fa;
    fa.prepare (fs);
    std::size_t allocations = 0;
    FormantSnapshot last;
    {
        ScopedAllocationCounter counter;
        for (float v : x)
            if (fa.push (v, v, 700.0, 0.95))
                last = fa.snapshot();
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
    CHECK (last.confidence < 0.1f);
}
