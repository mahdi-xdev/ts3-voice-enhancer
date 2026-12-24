#pragma once

#include "dsp/DspTypes.h"

#include <array>

namespace ts3ve::dsp {

// RBJ Audio EQ Cookbook biquad filter using Direct Form II Transposed.
// Strictly real-time safe: zero allocations, denormal-flushed state.
class BiquadFilter {
public:
    BiquadFilter() noexcept = default;

    void SetBypass() noexcept;
    void SetHighPass(double sampleRate, float freqHz, float q = 0.70710678f) noexcept;
    void SetLowPass(double sampleRate, float freqHz, float q = 0.70710678f) noexcept;
    void SetLowShelf(double sampleRate, float freqHz, float q, float gainDb) noexcept;
    void SetBandPass(double sampleRate, float freqHz, float q) noexcept;
    void SetPeakingEQ(double sampleRate, float freqHz, float q, float gainDb) noexcept;

    void Reset() noexcept;

    float ProcessSample(float input, int channel) noexcept;

private:
    void SetNormalized(double b0, double b1, double b2, double a0, double a1, double a2) noexcept;

    bool bypass_ = true;
    float b0_ = 1.0f;
    float b1_ = 0.0f;
    float b2_ = 0.0f;
    float a1_ = 0.0f;
    float a2_ = 0.0f;

    std::array<float, kMaxChannels> z1_{};
    std::array<float, kMaxChannels> z2_{};
};

} // namespace ts3ve::dsp
