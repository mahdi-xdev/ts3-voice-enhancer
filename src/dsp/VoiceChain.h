#pragma once

#include "dsp/AutoLeveler.h"
#include "dsp/BiquadFilter.h"
#include "dsp/DeEsser.h"
#include "dsp/DspTypes.h"
#include "dsp/NoiseGate.h"
#include "dsp/SoftLimiter.h"
#include "dsp/SpectralDenoiser.h"
#include "dsp/VoiceCompressor.h"

#include <cstdint>

namespace ts3ve::dsp {

// Complete per-stream real-time voice enhancement pipeline.
// Reusable for both incoming per-user playback (v1.0) and outgoing mic (v1.1).
// Strictly real-time safe: zero heap allocations, zero locks, NaN/denormal safe.
class VoiceChain {
public:
    explicit VoiceChain(double sampleRate = kDefaultSampleRate) noexcept;

    void SetSampleRate(double sampleRate) noexcept;
    double SampleRate() const noexcept { return sampleRate_; }

    void Reset() noexcept;

    void ProcessFloat(float* interleaved,
                      int frameCount,
                      int channels,
                      const EnhancerParams& params,
                      std::uint64_t nowTickMs = 0) noexcept;

    void ProcessPcm16(std::int16_t* interleaved,
                      int frameCount,
                      int channels,
                      const EnhancerParams& params,
                      std::uint64_t nowTickMs = 0) noexcept;

    MeterSnapshot GetMeters() const noexcept { return meters_.Snapshot(); }
    void ResetMeters() noexcept { meters_.Reset(); }

    // Trigger manual ambient room-noise learning (e.g., 2 seconds for outgoing mic).
    void BeginNoiseCalibration(int sampleFrames) noexcept { denoiser_.BeginCalibration(sampleFrames); }
    bool IsCalibratingNoise() const noexcept { return denoiser_.IsCalibrating(); }

private:
    void ApplyParamsIfChanged(const EnhancerParams& params) noexcept;

    double sampleRate_ = kDefaultSampleRate;
    float bypassStep_ = 0.0f;
    float wetMix_ = 1.0f;
    float inputGainLinear_ = 1.0f;

    bool hasAppliedParams_ = false;
    EnhancerParams appliedParams_{};

    BiquadFilter hpf_;
    BiquadFilter warmth_;
    BiquadFilter deMud_;
    BiquadFilter clarity_;
    BiquadFilter lpf_;
    SpectralDenoiser denoiser_;
    NoiseGate gate_;
    DeEsser deEsser_;
    AutoLeveler autoLeveler_;
    VoiceCompressor compressor_;
    SoftLimiter limiter_;

    MeterAtomic meters_;
};

} // namespace ts3ve::dsp
