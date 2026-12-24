#pragma once

#include "dsp/AutoLeveler.h"
#include "dsp/BiquadFilter.h"
#include "dsp/DeEsser.h"
#include "dsp/DspTypes.h"
#include "dsp/NoiseGate.h"
#include "dsp/SoftLimiter.h"
#include "dsp/SpectralDenoiser.h"
#include "dsp/VoiceCompressor.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace ts3ve::dsp {

// Complete per-stream real-time studio voice enhancement pipeline.
// Shared by incoming per-user playback and outgoing microphone capture.
// Strictly real-time safe: zero heap allocations, zero locks, NaN/denormal safe.
class VoiceChain {
public:
    static constexpr std::size_t kMaxDryDelayFrames =
        SpectralDenoiser::kFftSize + SoftLimiter::kMaxLookaheadFrames; // 768 frames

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

    std::size_t CurrentLatencyFrames() const noexcept { return dryDelayLen_; }
    bool IsCrossfading() const noexcept { return wetMix_ > 1.0e-4f && wetMix_ < 0.9999f; }
    float WetMix() const noexcept { return wetMix_; }

    // Trigger manual ambient room-noise learning (e.g., 2 seconds for outgoing mic).
    void BeginNoiseCalibration(int sampleFrames) noexcept { denoiser_.BeginCalibration(sampleFrames); }
    bool IsCalibratingNoise() const noexcept { return denoiser_.IsCalibrating(); }

private:
    void ApplyParamsIfChanged(const EnhancerParams& params, int channels) noexcept;
    void UpdateDryDelayLength(int channels) noexcept;

    double sampleRate_ = kDefaultSampleRate;
    float bypassStep_ = 0.0f;
    float wetMix_ = 1.0f;
    float inputGainLinear_ = 1.0f;
    int lastChannels_ = 0;

    bool hasAppliedParams_ = false;
    EnhancerParams appliedParams_{};

    // Latency-compensated dry delay line so A/B Bypass crossfades without comb-filtering
    // or 12 ms syllable time jumps when FFT denoise / lookahead limiter are active.
    std::size_t dryDelayLen_ = 0;
    std::size_t dryWritePos_ = 0;
    std::array<std::array<float, kMaxChannels>, kMaxDryDelayFrames> dryDelayBuf_{};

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
