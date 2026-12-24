#include "dsp/VoiceCompressor.h"

#include <algorithm>
#include <cmath>

namespace ts3ve::dsp {

namespace {
float TimeCoeff(double sampleRate, float timeSeconds) noexcept {
    if (sampleRate <= 0.0 || timeSeconds <= 1.0e-5f) {
        return 0.0f;
    }
    return static_cast<float>(std::exp(-1.0 / (sampleRate * static_cast<double>(timeSeconds))));
}
} // namespace

void VoiceCompressor::Configure(double sampleRate,
                                float thresholdDbfs,
                                float ratio,
                                float makeupGainDb,
                                float kneeDb,
                                float attackMs,
                                float releaseMs) noexcept {
    const double sr = (sampleRate > 0.0) ? sampleRate : static_cast<double>(kDefaultSampleRate);
    thresholdDb_ = ClampFinite(thresholdDbfs, -40.0f, -4.0f, -20.0f);
    ratio_ = ClampFinite(ratio, 1.0f, 10.0f, 3.0f);
    makeupDb_ = ClampFinite(makeupGainDb, 0.0f, 12.0f, 2.0f);
    kneeDb_ = ClampFinite(kneeDb, 0.0f, 18.0f, 6.0f);

    envAttackCoeff_ = TimeCoeff(sr, 0.002f);
    envReleaseCoeff_ = TimeCoeff(sr, 0.045f);
    attackCoeff_ = TimeCoeff(sr, ClampFinite(attackMs, 0.5f, 80.0f, 8.0f) * 0.001f);
    releaseCoeff_ = TimeCoeff(sr, ClampFinite(releaseMs, 20.0f, 600.0f, 120.0f) * 0.001f);
}

void VoiceCompressor::Reset() noexcept {
    envelope_ = 0.0f;
    smoothedGrDb_ = 0.0f;
}

float VoiceCompressor::ProcessEnvelope(float linkedAbsSample) noexcept {
    const float level = SanitizeSample(std::abs(linkedAbsSample));
    const float eCoeff = (level > envelope_) ? envAttackCoeff_ : envReleaseCoeff_;
    envelope_ = FlushDenormal(eCoeff * envelope_ + (1.0f - eCoeff) * level);

    const float envDb = LinearToDb(envelope_);
    const float overDb = envDb - thresholdDb_;
    const float invSlope = (1.0f / ratio_) - 1.0f; // negative when ratio > 1

    float targetGrDb = 0.0f;
    if (ratio_ > 1.001f) {
        if (2.0f * overDb < -kneeDb_) {
            targetGrDb = 0.0f;
        } else if (kneeDb_ > 0.0f && 2.0f * std::abs(overDb) <= kneeDb_) {
            const float x = overDb + kneeDb_ * 0.5f;
            targetGrDb = invSlope * (x * x) / (2.0f * kneeDb_);
        } else {
            targetGrDb = invSlope * overDb;
        }
    }
    targetGrDb = std::clamp(targetGrDb, -24.0f, 0.0f);

    // Faster attack when cutting deeper; smoother release when returning toward 0 dB.
    const float gCoeff = (targetGrDb < smoothedGrDb_) ? attackCoeff_ : releaseCoeff_;
    smoothedGrDb_ = FlushDenormal(gCoeff * smoothedGrDb_ + (1.0f - gCoeff) * targetGrDb);
    smoothedGrDb_ = std::clamp(smoothedGrDb_, -24.0f, 0.0f);

    return DbToLinear(smoothedGrDb_ + makeupDb_);
}

} // namespace ts3ve::dsp
