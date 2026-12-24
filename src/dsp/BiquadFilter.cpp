#include "dsp/BiquadFilter.h"

#include <algorithm>
#include <cmath>

namespace ts3ve::dsp {

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
}

void BiquadFilter::SetBypass() noexcept {
    bypass_ = true;
    b0_ = 1.0f;
    b1_ = 0.0f;
    b2_ = 0.0f;
    a1_ = 0.0f;
    a2_ = 0.0f;
}

void BiquadFilter::SetNormalized(double b0, double b1, double b2, double a0, double a1, double a2) noexcept {
    if (std::abs(a0) < 1.0e-12 || !std::isfinite(a0)) {
        SetBypass();
        return;
    }
    const double invA0 = 1.0 / a0;
    b0_ = static_cast<float>(b0 * invA0);
    b1_ = static_cast<float>(b1 * invA0);
    b2_ = static_cast<float>(b2 * invA0);
    a1_ = static_cast<float>(a1 * invA0);
    a2_ = static_cast<float>(a2 * invA0);
    bypass_ = false;
}

void BiquadFilter::SetHighPass(double sampleRate, float freqHz, float q) noexcept {
    if (sampleRate <= 0.0 || !std::isfinite(freqHz) || freqHz <= 1.0f) {
        SetBypass();
        return;
    }
    const double fc = std::clamp(static_cast<double>(freqHz), 10.0, sampleRate * 0.45);
    const double qSafe = std::clamp(static_cast<double>(q), 0.1, 10.0);
    const double w0 = kTwoPi * fc / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * qSafe);

    const double b0 = (1.0 + cosW0) * 0.5;
    const double b1 = -(1.0 + cosW0);
    const double b2 = (1.0 + cosW0) * 0.5;
    const double a0 = 1.0 + alpha;
    const double a1 = -2.0 * cosW0;
    const double a2 = 1.0 - alpha;

    SetNormalized(b0, b1, b2, a0, a1, a2);
}

void BiquadFilter::SetLowPass(double sampleRate, float freqHz, float q) noexcept {
    if (sampleRate <= 0.0 || !std::isfinite(freqHz) || freqHz >= static_cast<float>(sampleRate * 0.48)) {
        SetBypass();
        return;
    }
    const double fc = std::clamp(static_cast<double>(freqHz), 20.0, sampleRate * 0.45);
    const double qSafe = std::clamp(static_cast<double>(q), 0.1, 10.0);
    const double w0 = kTwoPi * fc / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * qSafe);

    const double b0 = (1.0 - cosW0) * 0.5;
    const double b1 = 1.0 - cosW0;
    const double b2 = (1.0 - cosW0) * 0.5;
    const double a0 = 1.0 + alpha;
    const double a1 = -2.0 * cosW0;
    const double a2 = 1.0 - alpha;

    SetNormalized(b0, b1, b2, a0, a1, a2);
}

void BiquadFilter::SetLowShelf(double sampleRate, float freqHz, float q, float gainDb) noexcept {
    if (sampleRate <= 0.0 || !std::isfinite(gainDb) || std::abs(gainDb) < 0.05f) {
        SetBypass();
        return;
    }
    const double fc = std::clamp(static_cast<double>(freqHz), 20.0, sampleRate * 0.45);
    const double qSafe = std::clamp(static_cast<double>(q), 0.1, 10.0);
    const double A = std::pow(10.0, std::clamp(static_cast<double>(gainDb), -18.0, 18.0) / 40.0);
    const double w0 = kTwoPi * fc / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * qSafe);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    const double b0 = A * ((A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha);
    const double b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosW0);
    const double b2 = A * ((A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha);
    const double a0 = (A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha;
    const double a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosW0);
    const double a2 = (A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha;

    SetNormalized(b0, b1, b2, a0, a1, a2);
}

void BiquadFilter::SetBandPass(double sampleRate, float freqHz, float q) noexcept {
    if (sampleRate <= 0.0 || !std::isfinite(freqHz) || freqHz <= 10.0f) {
        SetBypass();
        return;
    }
    const double fc = std::clamp(static_cast<double>(freqHz), 20.0, sampleRate * 0.45);
    const double qSafe = std::clamp(static_cast<double>(q), 0.1, 10.0);
    const double w0 = kTwoPi * fc / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * qSafe);

    SetNormalized(alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * cosW0, 1.0 - alpha);
}

void BiquadFilter::SetPeakingEQ(double sampleRate, float freqHz, float q, float gainDb) noexcept {
    if (sampleRate <= 0.0 || !std::isfinite(gainDb) || std::abs(gainDb) < 0.05f) {
        SetBypass();
        return;
    }
    const double fc = std::clamp(static_cast<double>(freqHz), 20.0, sampleRate * 0.45);
    const double qSafe = std::clamp(static_cast<double>(q), 0.1, 10.0);
    const double A = std::pow(10.0, std::clamp(static_cast<double>(gainDb), -18.0, 18.0) / 40.0);
    const double w0 = kTwoPi * fc / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * qSafe);

    const double b0 = 1.0 + alpha * A;
    const double b1 = -2.0 * cosW0;
    const double b2 = 1.0 - alpha * A;
    const double a0 = 1.0 + alpha / A;
    const double a1 = -2.0 * cosW0;
    const double a2 = 1.0 - alpha / A;

    SetNormalized(b0, b1, b2, a0, a1, a2);
}

void BiquadFilter::Reset() noexcept {
    z1_.fill(0.0f);
    z2_.fill(0.0f);
}

float BiquadFilter::ProcessSample(float input, int channel) noexcept {
    if (bypass_) {
        return input;
    }
    const auto ch = static_cast<std::size_t>(std::clamp(channel, 0, kMaxChannels - 1));
    const float x = SanitizeSample(input);
    const float y = b0_ * x + z1_[ch];
    const float nextZ1 = b1_ * x - a1_ * y + z2_[ch];
    const float nextZ2 = b2_ * x - a2_ * y;
    z1_[ch] = SanitizeSample(nextZ1);
    z2_[ch] = SanitizeSample(nextZ2);
    return SanitizeSample(y);
}

} // namespace ts3ve::dsp
