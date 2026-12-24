#pragma once

#include "dsp/DspTypes.h"

#include <array>
#include <atomic>
#include <cstddef>

namespace ts3ve::dsp {

// Pure C++17 STFT adaptive spectral noise suppressor.
// Uses an internal 512-point radix-2 Cooley-Tukey FFT (50% overlap-add with
// periodic sqrt-Hann window for exact unity reconstruction) and a
// decision-directed Ephraim-Malah / Wiener gain estimator to suppress steady
// background noise (fans, AC, mic hiss, hum) with minimal musical noise.
//
// Strictly real-time safe: zero heap allocations, zero locks, zero ML models.
class SpectralDenoiser {
public:
    static constexpr std::size_t kFftSize = 512;          // 10.67 ms @ 48 kHz
    static constexpr std::size_t kHopSize = kFftSize / 2; // 256 samples (5.33 ms)
    static constexpr std::size_t kNumBins = kFftSize / 2 + 1;
    static constexpr std::size_t kMaxStftChannels = 2;

    SpectralDenoiser() noexcept;

    void Configure(double sampleRate, float strength, float maxCutDb) noexcept;
    void Reset() noexcept;

    // Thread-safe trigger for manual silence calibration (e.g., 2s room noise capture).
    void BeginCalibration(int frameCount) noexcept;
    bool IsCalibrating() const noexcept {
        return calibSamplesRemaining_.load(std::memory_order_relaxed) > 0;
    }

    // Processes an interleaved audio frame in-place (supports 1 or 2 channels).
    // Latency is kFftSize samples (10.67 ms @ 48 kHz: 1 analysis hop + 1 OLA hop).
    void ProcessFrame(float* frame, int channels) noexcept;

    // Unity-bypass diagnostic: runs STFT analysis+synthesis with gain = 1.0 (for tests).
    void SetUnityTestMode(bool enabled) noexcept { unityTestMode_ = enabled; }

    float LastReductionDb() const noexcept { return lastReductionDb_; }
    float NoiseFloorDbfs() const noexcept { return lastNoiseFloorDb_; }

private:
    struct Complex {
        float re = 0.0f;
        float im = 0.0f;
    };

    struct ChannelState {
        std::array<float, kFftSize> inputRing{};
        std::array<float, kFftSize> olaBuf{};
        std::array<Complex, kFftSize> fftBuf{};
    };

    struct FftTables {
        std::array<float, kFftSize> window{};
        std::array<std::size_t, kFftSize> bitRev{};
        std::array<Complex, kFftSize / 2> twiddles{};
        FftTables() noexcept;
    };

    static const FftTables& Tables() noexcept;
    void ComputeFft(std::array<Complex, kFftSize>& buf, bool inverse) const noexcept;
    void ProcessHop(int activeChannels) noexcept;

    double sampleRate_ = kDefaultSampleRate;
    float strength_ = 0.65f;
    float gainFloor_ = 0.158489f; // -16 dB
    bool unityTestMode_ = false;

    std::atomic<int> calibSamplesRemaining_{0};
    bool noiseInitialized_ = false;
    int initFramesSeen_ = 0;
    int lastChannels_ = 0;

    std::size_t hopPos_ = 0;

    std::array<ChannelState, kMaxStftChannels> ch_{};
    std::array<float, kNumBins> noisePsd_{};
    std::array<float, kNumBins> prevPower_{};
    std::array<float, kNumBins> prevGain_{};
    std::array<float, kNumBins> curGain_{};

    float lastReductionDb_ = 0.0f;
    float lastNoiseFloorDb_ = kMinDb;
};

} // namespace ts3ve::dsp
