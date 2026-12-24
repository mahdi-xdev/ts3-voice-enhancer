#include "dsp/NoiseGate.h"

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

void NoiseGate::Configure(double sampleRate, float thresholdDbfs, float reductionDb) noexcept {
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : static_cast<double>(kDefaultSampleRate);

    const float openDb = ClampFinite(thresholdDbfs, -70.0f, -25.0f, -50.0f);
    const float closeDb = openDb - 4.0f; // 4 dB hysteresis prevents chatter
    const float redDb = ClampFinite(reductionDb, -36.0f, 0.0f, -14.0f);

    openThreshold_ = DbToLinear(openDb);
    closeThreshold_ = DbToLinear(closeDb);
    minGain_ = DbToLinear(redDb);

    envAttackCoeff_ = TimeCoeff(sampleRate_, 0.0015f);   // 1.5 ms
    envReleaseCoeff_ = TimeCoeff(sampleRate_, 0.035f);   // 35 ms
    gainAttackCoeff_ = TimeCoeff(sampleRate_, 0.002f);   // 2 ms open
    gainReleaseCoeff_ = TimeCoeff(sampleRate_, 0.140f);  // 140 ms smooth close
    holdSamples_ = static_cast<int>(sampleRate_ * 0.120); // 120 ms hold
}

void NoiseGate::Reset() noexcept {
    envelope_ = 0.0f;
    currentGain_ = minGain_;
    holdCounter_ = 0;
    isOpen_ = false;
}

float NoiseGate::ProcessEnvelope(float linkedAbsSample) noexcept {
    const float level = SanitizeSample(std::abs(linkedAbsSample));
    const float envCoeff = (level > envelope_) ? envAttackCoeff_ : envReleaseCoeff_;
    envelope_ = FlushDenormal(envCoeff * envelope_ + (1.0f - envCoeff) * level);

    if (envelope_ >= openThreshold_) {
        isOpen_ = true;
        holdCounter_ = holdSamples_;
    } else if (isOpen_) {
        if (envelope_ >= closeThreshold_) {
            holdCounter_ = holdSamples_;
        } else if (holdCounter_ > 0) {
            --holdCounter_;
        } else {
            isOpen_ = false;
        }
    }

    const float targetGain = isOpen_ ? 1.0f : minGain_;
    const float gCoeff = (targetGain > currentGain_) ? gainAttackCoeff_ : gainReleaseCoeff_;
    currentGain_ = FlushDenormal(gCoeff * currentGain_ + (1.0f - gCoeff) * targetGain);
    return std::clamp(currentGain_, minGain_, 1.0f);
}

} // namespace ts3ve::dsp
