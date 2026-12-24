#include "dsp/AutoLeveler.h"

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

void AutoLeveler::Configure(double sampleRate,
                            float targetRmsDbfs,
                            float maxBoostDb,
                            float maxCutDb,
                            float activityFloorDbfs) noexcept {
    const double sr = (sampleRate > 0.0) ? sampleRate : static_cast<double>(kDefaultSampleRate);

    targetRmsDb_ = ClampFinite(targetRmsDbfs, -30.0f, -10.0f, -20.0f);
    maxBoostDb_ = ClampFinite(maxBoostDb, 0.0f, 18.0f, 8.0f);
    maxCutDb_ = ClampFinite(maxCutDb, -24.0f, 0.0f, -14.0f);

    const float floorDb = ClampFinite(activityFloorDbfs, -64.0f, -22.0f, -48.0f);
    const float floorLin = DbToLinear(floorDb);
    activityFloorPower_ = floorLin * floorLin;

    rmsCoeff_ = TimeCoeff(sr, 0.055f);     // 55 ms speech RMS integration
    attackCoeff_ = TimeCoeff(sr, 0.065f);  // 65 ms fast cut on loud speakers
    releaseCoeff_ = TimeCoeff(sr, 0.320f); // 320 ms gentle boost on quiet speakers
    idleCoeff_ = TimeCoeff(sr, 2.500f);    // 2.5 s slow return to 0 dB in silence
}

void AutoLeveler::Reset() noexcept {
    rmsPower_ = 0.0f;
    currentGainDb_ = 0.0f;
}

float AutoLeveler::ProcessPower(float linkedPower, bool gateOpen) noexcept {
    const float p = std::max(0.0f, SanitizeSample(linkedPower));
    rmsPower_ = FlushDenormal(rmsCoeff_ * rmsPower_ + (1.0f - rmsCoeff_) * p);

    float desiredGainDb = 0.0f;
    float coeff = idleCoeff_;

    if (gateOpen && rmsPower_ >= activityFloorPower_) {
        const float rmsDb = LinearToDb(std::sqrt(rmsPower_));
        desiredGainDb = std::clamp(targetRmsDb_ - rmsDb, maxCutDb_, maxBoostDb_);
        // If reducing gain (desiredGainDb < currentGainDb_), respond faster to avoid loud bursts.
        coeff = (desiredGainDb < currentGainDb_) ? attackCoeff_ : releaseCoeff_;
    } else {
        // Silence/hiss: slowly relax gain back toward 0 dB instead of boosting noise.
        desiredGainDb = 0.0f;
        coeff = idleCoeff_;
    }

    currentGainDb_ = FlushDenormal(coeff * currentGainDb_ + (1.0f - coeff) * desiredGainDb);
    currentGainDb_ = std::clamp(currentGainDb_, maxCutDb_, maxBoostDb_);
    return DbToLinear(currentGainDb_);
}

} // namespace ts3ve::dsp
