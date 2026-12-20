#pragma once

#include <string>
#include <vector>

namespace zygote::tools
{
/** Minimal, dependency-free WAV I/O for the offline renderer.
    Reads PCM 16/24/32-bit integer and IEEE float 32/64-bit (plain or WAVE_FORMAT_EXTENSIBLE);
    writes IEEE float 32-bit. Samples are de-interleaved: channels[c][n]. */
struct AudioData
{
    double sampleRate = 48000.0;
    std::vector<std::vector<float>> channels;

    [[nodiscard]] int numChannels() const noexcept { return (int) channels.size(); }
    [[nodiscard]] int numSamples() const noexcept { return channels.empty() ? 0 : (int) channels[0].size(); }
};

bool readWav (const std::string& path, AudioData& out, std::string& error);
bool writeWavFloat32 (const std::string& path, const AudioData& data, std::string& error);

/** Writes a 2-D little-endian float32 array (rows x cols, C order) in NumPy .npy v1.0 format. */
bool writeNpyFloat32 (const std::string& path, const std::vector<float>& rowMajor, int rows, int cols, std::string& error);

} // namespace zygote::tools
