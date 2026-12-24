#pragma once

#include "dsp/DspTypes.h"

namespace ts3ve::dsp {

// Smooth peak limiter with C1-continuous soft-knee tanh ceiling guard.
// Guarantees absolute output amplitude stays <= ceiling for all finite inputs
// while staying completely transparent below 80% of the ceiling.
class SoftLimiter {
public:
    SoftLimiter() noexcept = default;

    void Configure(double sampleRate, float ceilingDbfs) noexcept;
    void Reset() noexcept;

    // Computes linked envelope gain for the current frame peak.
    float ComputeGain(float linkedAbsPeak) noexcept;

    // Applies smooth C1 soft-knee ceiling protection to a single sample.
    float SoftClip(float sample) const noexcept;

    float CeilingLinear() const noexcept { return ceilingLinear_; }
    float LastReductionDb() const noexcept { return LinearToDb(currentGain_); }

private:
    float ceilingLinear_ = 0.8912509f; // -1.0 dBFS
    float kneeLinear_ = 0.7130007f;    // 0.8 * ceiling
    float marginLinear_ = 0.1782502f;  // 0.2 * ceiling

    float attackCoeff_ = 0.0f;
    float releaseCoeff_ = 0.0f;
    float currentGain_ = 1.0f;
};

} // namespace ts3ve::dsp
