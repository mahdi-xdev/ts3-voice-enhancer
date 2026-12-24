#pragma once

#include "dsp/BiquadFilter.h"
#include "dsp/DspTypes.h"

#include <array>

namespace ts3ve::dsp {

// Split-band dynamic sibilance controller (De-Esser) centered around 6.2 kHz.
// Subtracts only excess high-frequency harshness ("s"/"sh"/"z") while leaving
// vowel warmth and mid-range intelligibility untouched.
class DeEsser {
public:
    DeEsser() noexcept = default;

    void Configure(double sampleRate,
                   float thresholdDbfs,
                   float maxCutDb,
                   float centerHz = 6200.0f) noexcept;
    void Reset() noexcept;

    void ProcessFrame(float* frame, int channels) noexcept;
    float LastReductionDb() const noexcept { return smoothedGrDb_; }

private:
    float thresholdDb_ = -26.0f;
    float maxCutDb_ = -7.0f;

    float envAttackCoeff_ = 0.0f;
    float envReleaseCoeff_ = 0.0f;
    float grAttackCoeff_ = 0.0f;
    float grReleaseCoeff_ = 0.0f;

    float envelope_ = 0.0f;
    float smoothedGrDb_ = 0.0f;
    bool activeForSampleRate_ = true;
    BiquadFilter sibilanceBand_;
};

} // namespace ts3ve::dsp
