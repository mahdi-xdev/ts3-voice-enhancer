#pragma once

#include "dsp/DspTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace ts3ve::dsp {

// Lookahead peak limiter with O(1) monotonic-deque window detector
// and C1-continuous soft-knee tanh ceiling guard.
// Zero dynamic allocation; guarantees |output| <= ceiling for all finite inputs.
class SoftLimiter {
public:
    static constexpr std::size_t kMaxLookaheadFrames = 256; // 5.33 ms @ 48 kHz

    SoftLimiter() noexcept = default;

    void Configure(double sampleRate, float ceilingDbfs, float lookaheadMs = 0.0f) noexcept;
    void Reset() noexcept;

    // Immediate zero-latency envelope gain (still useful directly in tests/non-delayed mode).
    float ComputeGain(float linkedAbsPeak) noexcept;

    // Processes an interleaved frame through the optional lookahead delay line
    // and applies limiting + C1 soft-knee ceiling protection in-place.
    void ProcessFrame(float* frame, int channels) noexcept;

    // Applies smooth C1 soft-knee ceiling protection to a single sample.
    float SoftClip(float sample) const noexcept;

    float CeilingLinear() const noexcept { return ceilingLinear_; }
    float LastReductionDb() const noexcept { return LinearToDb(currentGain_); }
    std::size_t LookaheadFrames() const noexcept { return lookaheadFrames_; }

private:
    struct PeakNode {
        std::uint64_t index = 0;
        float peak = 0.0f;
    };

    float ceilingLinear_ = 0.8912509f; // -1.0 dBFS
    float kneeLinear_ = 0.7130007f;    // 0.8 * ceiling
    float marginLinear_ = 0.1782502f;  // 0.2 * ceiling

    float attackCoeff_ = 0.0f;
    float releaseCoeff_ = 0.0f;
    float currentGain_ = 1.0f;

    std::size_t lookaheadFrames_ = 0;
    std::size_t writePos_ = 0;
    std::uint64_t frameCounter_ = 0;

    std::array<std::array<float, kMaxChannels>, kMaxLookaheadFrames> delayBuf_{};
    std::array<PeakNode, kMaxLookaheadFrames + 1> deque_{};
    std::size_t dqHead_ = 0;
    std::size_t dqTail_ = 0;
};

} // namespace ts3ve::dsp
