#include "DSP/HarmonicContext/Tunings.h"

#include <cmath>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace zygote::tune
{
namespace
{
    std::string trim (const std::string& s)
    {
        const auto a = s.find_first_not_of (" \t\r\n");
        if (a == std::string::npos)
            return {};
        const auto b = s.find_last_not_of (" \t\r\n");
        return s.substr (a, b - a + 1);
    }

    /** One pitch line of a Scala file in cents; false when it is not a number. */
    bool pitchOf (const std::string& line, double& cents)
    {
        std::string t = trim (line);
        const auto space = t.find_first_of (" \t");
        if (space != std::string::npos)
            t = t.substr (0, space); // anything after the value is a comment
        if (t.empty())
            return false;
        char* end = nullptr;
        if (t.find ('.') != std::string::npos)
        {
            cents = std::strtod (t.c_str(), &end);
            return end != nullptr && *end == '\0';
        }
        const auto slash = t.find ('/');
        const double num = std::strtod (t.substr (0, slash).c_str(), &end);
        if (end == nullptr || *end != '\0' || ! (num > 0.0))
            return false;
        double den = 1.0;
        if (slash != std::string::npos)
        {
            den = std::strtod (t.substr (slash + 1).c_str(), &end);
            if (end == nullptr || *end != '\0' || ! (den > 0.0))
                return false;
        }
        cents = 1200.0 * std::log2 (num / den);
        return true;
    }
} // namespace

bool parseScala (const std::string& text, TuningTable& table, std::string& name, std::string& error)
{
    std::istringstream in (text);
    std::vector<std::string> lines;
    for (std::string line; std::getline (in, line);)
        if (const auto t = trim (line); t.empty() || t[0] != '!')
            lines.push_back (line);
    if (lines.size() < 2)
    {
        error = "Not a Scala file: no description and note count.";
        return false;
    }
    name = trim (lines[0]);
    const int count = std::atoi (trim (lines[1]).c_str());
    if (count != 12)
    {
        error = "This scale has " + std::to_string (count) + " notes: only twelve-note scales can be used.";
        return false;
    }
    if ((int) lines.size() < 2 + count)
    {
        error = "The file ends before its twelve notes.";
        return false;
    }
    std::array<double, 12> pitch {};
    for (int k = 0; k < count; ++k)
        if (! pitchOf (lines[(std::size_t) (2 + k)], pitch[(std::size_t) k]))
        {
            error = "Note " + std::to_string (k + 1) + " is not a pitch: " + trim (lines[(std::size_t) (2 + k)]);
            return false;
        }
    if (std::abs (pitch[11] - 1200.0) > 0.01)
    {
        error = "The last note is not the octave (2/1 or 1200 cents).";
        return false;
    }
    TuningTable t;
    double previous = 0.0;
    for (int k = 1; k < 12; ++k)
    {
        const double c = pitch[(std::size_t) (k - 1)];
        if (std::abs (c - 100.0 * k) > 60.0 || c - previous < 20.0)
        {
            error = "Degree " + std::to_string (k) + " is " + std::to_string ((int) std::lround (c))
                    + " cents: each degree must stay within 60 cents of its semitone and rise by at least 20 cents.";
            return false;
        }
        t.cents[(std::size_t) k] = c - 100.0 * k;
        previous = c;
    }
    if (1200.0 - previous < 20.0)
    {
        error = "The last degree is too close to the octave.";
        return false;
    }
    table = t;
    error.clear();
    return true;
}

} // namespace zygote::tune
