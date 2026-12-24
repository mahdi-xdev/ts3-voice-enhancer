#include "dsp/SoftLimiter.h"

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

void SoftLimiter::Configure(double sampleRate, float ceilingDbfs) noexcept {
    const double sr = (sampleRate > 0.0) ? sampleRate : static_cast<double>(kDefaultSampleRate);
    const float ceilDb = ClampFinite(ceilingDbfs, -6.0f, -0.3f, -1.0f);
    ceilingLinear_ = DbToLinear(ceilDb);
    kneeLinear_ = ceilingLinear_ * 0.80f;
    marginLinear_ = ceilingLinear_ - kneeLinear_;

    attackCoeff_ = TimeCoeff(sr, 0.0004f); // 0.4 ms fast transient catch
    releaseCoeff_ = TimeCoeff(sr, 0.065f); // 65 ms smooth recovery
}

void SoftLimiter::Reset() noexcept {
    currentGain_ = 1.0f;
}

float SoftLimiter::ComputeGain(float linkedAbsPeak) noexcept {
    const float peak = SanitizeSample(std::abs(linkedAbsPeak));
    const float targetGain = (peak > ceilingLinear_ && peak > 1.0e-6f)
        ? (ceilingLinear_ / peak)
        : 1.0f;

    const float coeff = (targetGain < currentGain_) ? attackCoeff_ : releaseCoeff_;
    currentGain_ = FlushDenormal(coeff * currentGain_ + (1.0f - coeff) * targetGain);
    currentGain_ = std::clamp(currentGain_, 0.01f, 1.0f);
    return currentGain_;
}

float SoftLimiter::SoftClip(float sample) const noexcept {
    const float x = SanitizeSample(sample);
    const float ax = std::abs(x);
    if (ax <= kneeLinear_) {
        return x;
    }
    const float excess = ax - kneeLinear_;
    const float shaped = kneeLinear_ + marginLinear_ * std::tanh(excess / marginLinear_);
    const float clamped = std::min(shaped, ceilingLinear_);
    return (x >= 0.0f) ? clamped : -clamped;
}

} // namespace ts3ve::dsp
