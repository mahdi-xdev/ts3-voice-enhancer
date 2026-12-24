#pragma once

#include "dsp/DspTypes.h"

namespace ts3ve::dsp {

// Broadcast-style soft-knee vocal compressor with linked-channel detection.
// Smooths intra-word dynamics while AutoLeveler manages macro phrase loudness.
class VoiceCompressor {
public:
    VoiceCompressor() noexcept = default;

    void Configure(double sampleRate,
                   float thresholdDbfs,
                   float ratio,
                   float makeupGainDb,
                   float kneeDb = 6.0f,
                   float attackMs = 8.0f,
                   float releaseMs = 120.0f) noexcept;
    void Reset() noexcept;

    // Returns linear gain multiplier (includes makeup gain).
    float ProcessEnvelope(float linkedAbsSample) noexcept;

    float LastGainReductionDb() const noexcept { return smoothedGrDb_; }

private:
    float thresholdDb_ = -20.0f;
    float ratio_ = 3.0f;
    float kneeDb_ = 6.0f;
    float makeupDb_ = 2.0f;

    float attackCoeff_ = 0.0f;
    float releaseCoeff_ = 0.0f;
    float envAttackCoeff_ = 0.0f;
    float envReleaseCoeff_ = 0.0f;

    float envelope_ = 0.0f;
    float smoothedGrDb_ = 0.0f; // <= 0 dB
};

} // namespace ts3ve::dsp
