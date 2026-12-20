#include "WavFile.h"

#include <cstdint>
#include <cstring>
#include <fstream>

namespace zygote::tools
{
namespace
{
    std::uint16_t readU16 (const unsigned char* p) { return (std::uint16_t) (p[0] | (p[1] << 8)); }
    std::uint32_t readU32 (const unsigned char* p)
    {
        return (std::uint32_t) p[0] | ((std::uint32_t) p[1] << 8) | ((std::uint32_t) p[2] << 16) | ((std::uint32_t) p[3] << 24);
    }

    void putU16 (std::ofstream& f, std::uint16_t v)
    {
        const unsigned char b[2] = { (unsigned char) (v & 0xff), (unsigned char) (v >> 8) };
        f.write ((const char*) b, 2);
    }

    void putU32 (std::ofstream& f, std::uint32_t v)
    {
        const unsigned char b[4] = { (unsigned char) (v & 0xff), (unsigned char) ((v >> 8) & 0xff),
                                     (unsigned char) ((v >> 16) & 0xff), (unsigned char) (v >> 24) };
        f.write ((const char*) b, 4);
    }
} // namespace

bool readWav (const std::string& path, AudioData& out, std::string& error)
{
    std::ifstream f (path, std::ios::binary);
    if (! f)
    {
        error = "cannot open " + path;
        return false;
    }
    std::vector<unsigned char> bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    if (bytes.size() < 12 || std::memcmp (bytes.data(), "RIFF", 4) != 0 || std::memcmp (bytes.data() + 8, "WAVE", 4) != 0)
    {
        error = "not a RIFF/WAVE file";
        return false;
    }

    int format = 0, channels = 0, bits = 0;
    double rate = 0.0;
    const unsigned char* data = nullptr;
    std::size_t dataSize = 0;

    std::size_t pos = 12;
    while (pos + 8 <= bytes.size())
    {
        const unsigned char* chunk = bytes.data() + pos;
        const std::uint32_t size = readU32 (chunk + 4);
        const std::size_t body = pos + 8;
        if (body + size > bytes.size())
        {
            // Tolerate a truncated final data chunk.
            if (std::memcmp (chunk, "data", 4) == 0)
            {
                data = bytes.data() + body;
                dataSize = bytes.size() - body;
            }
            break;
        }

        if (std::memcmp (chunk, "fmt ", 4) == 0 && size >= 16)
        {
            format   = readU16 (chunk + 8);
            channels = readU16 (chunk + 10);
            rate     = (double) readU32 (chunk + 12);
            bits     = readU16 (chunk + 22);
            if (format == 0xFFFE && size >= 40)
                format = readU16 (chunk + 8 + 24); // first two bytes of the sub-format GUID
        }
        else if (std::memcmp (chunk, "data", 4) == 0)
        {
            data = bytes.data() + body;
            dataSize = size;
        }
        pos = body + size + (size & 1u);
    }

    if (data == nullptr || channels <= 0 || rate <= 0.0)
    {
        error = "missing fmt or data chunk";
        return false;
    }
    const bool isPcm = format == 1, isFloat = format == 3;
    if (! (isPcm && (bits == 16 || bits == 24 || bits == 32)) && ! (isFloat && (bits == 32 || bits == 64)))
    {
        error = "unsupported sample format (format " + std::to_string (format) + ", " + std::to_string (bits) + " bits)";
        return false;
    }

    const int bytesPerSample = bits / 8;
    const std::size_t frames = dataSize / ((std::size_t) bytesPerSample * (std::size_t) channels);
    out.sampleRate = rate;
    out.channels.assign ((std::size_t) channels, std::vector<float> (frames));

    for (std::size_t n = 0; n < frames; ++n)
    {
        for (int c = 0; c < channels; ++c)
        {
            const unsigned char* p = data + (n * (std::size_t) channels + (std::size_t) c) * (std::size_t) bytesPerSample;
            float v = 0.0f;
            if (isFloat && bits == 32)
            {
                std::memcpy (&v, p, 4);
            }
            else if (isFloat && bits == 64)
            {
                double d;
                std::memcpy (&d, p, 8);
                v = (float) d;
            }
            else if (bits == 16)
            {
                v = (float) (std::int16_t) readU16 (p) / 32768.0f;
            }
            else if (bits == 24)
            {
                std::int32_t s = (std::int32_t) ((std::uint32_t) p[0] << 8 | (std::uint32_t) p[1] << 16 | (std::uint32_t) p[2] << 24) >> 8;
                v = (float) s / 8388608.0f;
            }
            else
            {
                v = (float) ((double) (std::int32_t) readU32 (p) / 2147483648.0);
            }
            out.channels[(std::size_t) c][n] = v;
        }
    }
    return true;
}

bool writeWavFloat32 (const std::string& path, const AudioData& d, std::string& error)
{
    std::ofstream f (path, std::ios::binary);
    if (! f)
    {
        error = "cannot write " + path;
        return false;
    }
    const auto channels = (std::uint16_t) d.numChannels();
    const auto frames = (std::uint32_t) d.numSamples();
    const std::uint32_t dataBytes = frames * channels * 4u;

    f.write ("RIFF", 4);
    putU32 (f, 36u + dataBytes);
    f.write ("WAVE", 4);
    f.write ("fmt ", 4);
    putU32 (f, 16);
    putU16 (f, 3); // IEEE float
    putU16 (f, channels);
    putU32 (f, (std::uint32_t) d.sampleRate);
    putU32 (f, (std::uint32_t) d.sampleRate * channels * 4u);
    putU16 (f, (std::uint16_t) (channels * 4u));
    putU16 (f, 32);
    f.write ("data", 4);
    putU32 (f, dataBytes);

    std::vector<float> interleaved ((std::size_t) frames * channels);
    for (std::uint32_t n = 0; n < frames; ++n)
        for (std::uint16_t c = 0; c < channels; ++c)
            interleaved[(std::size_t) n * channels + c] = d.channels[c][n];
    f.write ((const char*) interleaved.data(), (std::streamsize) (interleaved.size() * sizeof (float)));

    if (! f)
    {
        error = "write failed for " + path;
        return false;
    }
    return true;
}

bool writeNpyFloat32 (const std::string& path, const std::vector<float>& rowMajor, int rows, int cols, std::string& error)
{
    std::ofstream f (path, std::ios::binary);
    if (! f)
    {
        error = "cannot write " + path;
        return false;
    }
    std::string header = "{'descr': '<f4', 'fortran_order': False, 'shape': (" + std::to_string (rows) + ", " + std::to_string (cols) + "), }";
    const std::size_t preamble = 10; // magic (6) + version (2) + header length (2)
    while ((preamble + header.size() + 1) % 64 != 0)
        header += ' ';
    header += '\n';

    const unsigned char magic[8] = { 0x93, 'N', 'U', 'M', 'P', 'Y', 1, 0 };
    f.write ((const char*) magic, 8);
    putU16 (f, (std::uint16_t) header.size());
    f.write (header.data(), (std::streamsize) header.size());
    f.write ((const char*) rowMajor.data(), (std::streamsize) (rowMajor.size() * sizeof (float)));
    if (! f)
    {
        error = "write failed for " + path;
        return false;
    }
    return true;
}

} // namespace zygote::tools
