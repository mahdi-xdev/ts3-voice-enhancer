#pragma once

#include "dsp/DspTypes.h"

namespace ts3ve::dsp {

// Speech-aware RMS auto-leveler (AGC).
// Only adapts while speech activity exceeds activityFloorDbfs, preventing
// background hiss from being boosted during silence.
class AutoLeveler {
public:
    AutoLeveler() noexcept = default;

    void Configure(double sampleRate,
                   float targetRmsDbfs,
                   float maxBoostDb,
                   float maxCutDb,
                   float activityFloorDbfs) noexcept;

    void Reset() noexcept;

    // Processes one linked frame power sample (mean squared across channels).
    // If gateOpen is false, upward boosting is inhibited so gated noise cannot lift gain.
    // Returns linear gain multiplier.
    float ProcessPower(float linkedPower, bool gateOpen = true) noexcept;

    float CurrentGainDb() const noexcept { return currentGainDb_; }
    float EstimatedRmsDb() const noexcept { return LinearToDb(std::sqrt(std::max(0.0f, rmsPower_))); }

private:
    float targetRmsDb_ = -20.0f;
    float maxBoostDb_ = 8.0f;
    float maxCutDb_ = -14.0f;
    float activityFloorPower_ = 0.0f;

    float rmsCoeff_ = 0.0f;
    float attackCoeff_ = 0.0f;   // Ducking loud speech (fast)
    float releaseCoeff_ = 0.0f;  // Boosting quiet speech (smooth)
    float idleCoeff_ = 0.0f;     // Gentle return toward 0 dB in silence

    float rmsPower_ = 0.0f;
    float currentGainDb_ = 0.0f;
};

} // namespace ts3ve::dsp
