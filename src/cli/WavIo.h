#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ts3ve::wav {

struct WavData {
    std::uint32_t sampleRate = 48000;
    std::uint16_t channels = 1;
    std::vector<std::int16_t> samples; // interleaved PCM16
};

// Strictly native RIFF/WAVE 16-bit PCM reader & writer (handles arbitrary chunks).
bool ReadWavPcm16(const std::string& path, WavData& out, std::string* outError = nullptr);
bool WriteWavPcm16(const std::string& path, const WavData& data, std::string* outError = nullptr);

} // namespace ts3ve::wav
