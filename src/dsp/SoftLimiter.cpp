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

void SoftLimiter::Configure(double sampleRate, float ceilingDbfs, float lookaheadMs) noexcept {
    const double sr = (sampleRate > 0.0) ? sampleRate : static_cast<double>(kDefaultSampleRate);
    const float ceilDb = ClampFinite(ceilingDbfs, -6.0f, -0.3f, -1.0f);
    ceilingLinear_ = DbToLinear(ceilDb);
    kneeLinear_ = ceilingLinear_ * 0.80f;
    marginLinear_ = ceilingLinear_ - kneeLinear_;

    const float laMs = ClampFinite(lookaheadMs, 0.0f, 4.0f, 0.0f);
    const std::size_t desiredFrames = static_cast<std::size_t>(std::lround(sr * static_cast<double>(laMs) * 0.001));
    const std::size_t clampedFrames = std::min(desiredFrames, kMaxLookaheadFrames);
    if (clampedFrames != lookaheadFrames_) {
        lookaheadFrames_ = clampedFrames;
        Reset();
    }

    // With lookahead enabled, attack is tuned to reach target gain over the lookahead window.
    const float attackSec = (lookaheadFrames_ > 0)
        ? std::max(0.0003f, (static_cast<float>(lookaheadFrames_) / static_cast<float>(sr)) * 0.35f)
        : 0.0004f;
    attackCoeff_ = TimeCoeff(sr, attackSec);
    releaseCoeff_ = TimeCoeff(sr, 0.065f);
}

void SoftLimiter::Reset() noexcept {
    currentGain_ = 1.0f;
    writePos_ = 0;
    frameCounter_ = 0;
    dqHead_ = 0;
    dqTail_ = 0;
    for (auto& slot : delayBuf_) {
        slot.fill(0.0f);
    }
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

void SoftLimiter::ProcessFrame(float* frame, int channels) noexcept {
    if (!frame || channels <= 0 || channels > kMaxChannels) {
        return;
    }

    float inPeak = 0.0f;
    for (int c = 0; c < channels; ++c) {
        inPeak = std::max(inPeak, std::abs(SanitizeSample(frame[c])));
    }

    if (lookaheadFrames_ == 0) {
        const float g = ComputeGain(inPeak);
        for (int c = 0; c < channels; ++c) {
            frame[c] = SoftClip(frame[c] * g);
        }
        return;
    }

    // Read delayed output sample first, then overwrite slot with current input.
    std::array<float, kMaxChannels> delayed{};
    for (int c = 0; c < channels; ++c) {
        delayed[static_cast<std::size_t>(c)] = delayBuf_[writePos_][static_cast<std::size_t>(c)];
        delayBuf_[writePos_][static_cast<std::size_t>(c)] = SanitizeSample(frame[c]);
    }
    writePos_ = (writePos_ + 1) % lookaheadFrames_;

    // Push current peak into fixed circular monotonic deque (O(1) amortized).
    constexpr std::size_t kCap = kMaxLookaheadFrames + 1;
    while (dqHead_ != dqTail_) {
        const std::size_t backIdx = (dqTail_ + kCap - 1) % kCap;
        if (deque_[backIdx].peak <= inPeak) {
            dqTail_ = backIdx;
        } else {
            break;
        }
    }
    deque_[dqTail_] = { frameCounter_, inPeak };
    dqTail_ = (dqTail_ + 1) % kCap;

    // Pop peaks older than the lookahead window.
    const std::uint64_t minValid = (frameCounter_ >= lookaheadFrames_)
        ? (frameCounter_ - lookaheadFrames_)
        : 0;
    while (dqHead_ != dqTail_ && deque_[dqHead_].index < minValid) {
        dqHead_ = (dqHead_ + 1) % kCap;
    }

    const float windowPeak = (dqHead_ != dqTail_) ? deque_[dqHead_].peak : inPeak;
    const float g = ComputeGain(windowPeak);
    for (int c = 0; c < channels; ++c) {
        frame[c] = SoftClip(delayed[static_cast<std::size_t>(c)] * g);
    }

    ++frameCounter_;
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
