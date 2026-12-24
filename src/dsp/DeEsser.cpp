#include "dsp/DeEsser.h"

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

void DeEsser::Configure(double sampleRate,
                        float thresholdDbfs,
                        float maxCutDb,
                        float centerHz) noexcept {
    const double sr = (sampleRate > 0.0) ? sampleRate : static_cast<double>(kDefaultSampleRate);
    thresholdDb_ = ClampFinite(thresholdDbfs, -45.0f, -10.0f, -26.0f);
    maxCutDb_ = ClampFinite(maxCutDb, -16.0f, 0.0f, -7.0f);

    const float clampedCenter = ClampFinite(centerHz, 4000.0f, 9500.0f, 6200.0f);
    if (static_cast<double>(clampedCenter) >= sr * 0.45) {
        // Sample rate too low to represent the sibilance band without hitting vowels.
        activeForSampleRate_ = false;
        sibilanceBand_.SetBypass();
        smoothedGrDb_ = 0.0f;
        return;
    }
    activeForSampleRate_ = true;
    sibilanceBand_.SetBandPass(sr, clampedCenter, 1.6f);

    envAttackCoeff_ = TimeCoeff(sr, 0.001f);
    envReleaseCoeff_ = TimeCoeff(sr, 0.025f);
    grAttackCoeff_ = TimeCoeff(sr, 0.0015f);
    grReleaseCoeff_ = TimeCoeff(sr, 0.055f);
}

void DeEsser::Reset() noexcept {
    envelope_ = 0.0f;
    smoothedGrDb_ = 0.0f;
    sibilanceBand_.Reset();
}

void DeEsser::ProcessFrame(float* frame, int channels) noexcept {
    if (!frame || channels <= 0 || channels > kMaxChannels || !activeForSampleRate_) {
        smoothedGrDb_ = 0.0f;
        return;
    }

    std::array<float, kMaxChannels> sib{};
    float linkedSibPeak = 0.0f;
    for (int c = 0; c < channels; ++c) {
        const float s = sibilanceBand_.ProcessSample(frame[c], c);
        sib[static_cast<std::size_t>(c)] = s;
        linkedSibPeak = std::max(linkedSibPeak, std::abs(s));
    }

    const float eCoeff = (linkedSibPeak > envelope_) ? envAttackCoeff_ : envReleaseCoeff_;
    envelope_ = FlushDenormal(eCoeff * envelope_ + (1.0f - eCoeff) * linkedSibPeak);

    const float sibDb = LinearToDb(envelope_);
    float targetGrDb = 0.0f;
    if (sibDb > thresholdDb_ && maxCutDb_ < 0.0f) {
        // 3:1 dynamic ducking only on the excess sibilant band.
        targetGrDb = std::clamp((thresholdDb_ - sibDb) * 0.67f, maxCutDb_, 0.0f);
    }

    const float gCoeff = (targetGrDb < smoothedGrDb_) ? grAttackCoeff_ : grReleaseCoeff_;
    smoothedGrDb_ = FlushDenormal(gCoeff * smoothedGrDb_ + (1.0f - gCoeff) * targetGrDb);
    smoothedGrDb_ = std::clamp(smoothedGrDb_, maxCutDb_, 0.0f);

    if (smoothedGrDb_ < -0.05f) {
        const float bandScale = DbToLinear(smoothedGrDb_) - 1.0f; // negative
        for (int c = 0; c < channels; ++c) {
            frame[c] = SanitizeSample(frame[c] + bandScale * sib[static_cast<std::size_t>(c)]);
        }
    }
}

} // namespace ts3ve::dsp
