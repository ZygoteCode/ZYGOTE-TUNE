#include "DSP/Core/DspInfo.h"
#include "DSP/Core/MathUtils.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace zygote::tune;

TEST_CASE ("DSP library reports its version and architecture", "[smoke]")
{
    REQUIRE (std::string (dspVersion()) == "0.2.0");
    REQUIRE (std::string (architectureName()).find ("ZVIA") != std::string::npos);
}

TEST_CASE ("Pitch conversions follow the MIDI-cents convention", "[smoke][math]")
{
    CHECK (hzToCents (440.0) == Catch::Approx (6900.0).margin (1.0e-9));
    CHECK (centsToHz (6000.0) == Catch::Approx (261.6255653005986).epsilon (1.0e-12));
    CHECK (centsToRatio (1200.0) == Catch::Approx (2.0).epsilon (1.0e-15));
    CHECK (hzToCents (centsToHz (5123.4)) == Catch::Approx (5123.4).margin (1.0e-9));
}
