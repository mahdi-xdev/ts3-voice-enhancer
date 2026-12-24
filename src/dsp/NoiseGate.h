#pragma once

#include "dsp/DspTypes.h"

namespace ts3ve::dsp {

// Hysteresis downward expander / soft noise gate with hold time.
// Reduces room noise between phrases without chopping word tails.
class NoiseGate {
public:
    NoiseGate() noexcept = default;

    void Configure(double sampleRate, float thresholdDbfs, float reductionDb) noexcept;
    void Reset() noexcept;

    // Returns linear gain in [minGain_, 1.0f] for the current linked frame sample.
    float ProcessEnvelope(float linkedAbsSample) noexcept;

    float LastAttenuationDb() const noexcept { return LinearToDb(currentGain_); }
    bool IsOpen() const noexcept { return isOpen_; }

private:
    double sampleRate_ = kDefaultSampleRate;
    float openThreshold_ = 0.0f;
    float closeThreshold_ = 0.0f;
    float minGain_ = 1.0f;

    float envAttackCoeff_ = 0.0f;
    float envReleaseCoeff_ = 0.0f;
    float gainAttackCoeff_ = 0.0f;
    float gainReleaseCoeff_ = 0.0f;
    int holdSamples_ = 0;

    float envelope_ = 0.0f;
    float currentGain_ = 1.0f;
    int holdCounter_ = 0;
    bool isOpen_ = false;
};

} // namespace ts3ve::dsp
