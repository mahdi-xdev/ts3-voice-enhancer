#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace ts3ve::dsp {

constexpr int kDefaultSampleRate = 48000;
constexpr int kMaxChannels = 8;
constexpr float kMinDb = -90.0f;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDenormalThreshold = 1.0e-20f;

inline float FlushDenormal(float value) noexcept {
    return (std::abs(value) < kDenormalThreshold) ? 0.0f : value;
}

inline float SanitizeSample(float value) noexcept {
    if (!std::isfinite(value)) {
        return 0.0f;
    }
    return FlushDenormal(value);
}

inline float ClampFinite(float value, float minVal, float maxVal, float fallback) noexcept {
    if (!std::isfinite(value)) {
        return fallback;
    }
    return std::clamp(value, minVal, maxVal);
}

inline float DbToLinear(float db) noexcept {
    if (!std::isfinite(db) || db <= kMinDb) {
        return 0.0f;
    }
    return std::pow(10.0f, db * 0.05f);
}

inline float LinearToDb(float linear) noexcept {
    if (!std::isfinite(linear) || linear <= 1.0e-5f) {
        return kMinDb;
    }
    return std::max(kMinDb, 20.0f * std::log10(linear));
}

enum class PresetId : std::uint8_t {
    Natural = 0,
    Clarity = 1,
    AntiBoom = 2,
    WhisperBoost = 3,
    Studio = 4,
    Broadcast = 5,
    Custom = 6,
};

constexpr std::size_t kPresetCount = 7;

const char* PresetToKey(PresetId preset) noexcept;
const char* PresetDisplayName(PresetId preset) noexcept;
PresetId PresetFromKey(std::string_view key) noexcept;

struct EnhancerParams {
    bool enabled = true;
    bool bypass = false;
    PresetId preset = PresetId::Natural;

    float inputGainDb = 0.0f;          // [-12.0, +12.0]

    bool hpfEnabled = true;
    float highPassHz = 75.0f;          // [40.0, 180.0]

    float warmthGainDb = 0.0f;         // [-4.0, +6.0] low-shelf at 130 Hz
    float deMudGainDb = -1.0f;         // [-8.0, +4.0] peaking at 280 Hz
    float clarityGainDb = 1.5f;        // [-4.0, +8.0] peaking at 3200 Hz

    bool lpfEnabled = true;
    float lowPassHz = 14000.0f;        // [4000.0, 20000.0]

    // Pure C++17 FFT spectral noise suppression (enabled in Commit B).
    bool denoiseEnabled = false;
    float denoiseStrength = 0.65f;     // [0.0, 1.0]
    float denoiseMaxCutDb = -16.0f;    // [-28.0, -4.0]

    bool gateEnabled = true;
    float gateThresholdDbfs = -50.0f;  // [-70.0, -25.0]
    float gateReductionDb = -14.0f;    // [-36.0, 0.0]

    // Split-band dynamic sibilance control (6.2 kHz).
    bool deEsserEnabled = false;
    float deEsserThresholdDbfs = -26.0f; // [-45.0, -10.0]
    float deEsserMaxCutDb = -7.0f;       // [-16.0, 0.0]

    bool autoLevelEnabled = true;
    float targetRmsDbfs = -20.0f;      // [-30.0, -10.0]
    float maxBoostDb = 8.0f;           // [0.0, +18.0]
    float maxCutDb = -14.0f;           // [-24.0, 0.0]

    // Studio soft-knee vocal compressor.
    bool compressorEnabled = false;
    float compThresholdDbfs = -20.0f;  // [-40.0, -4.0]
    float compRatio = 3.0f;            // [1.0, 10.0]
    float compMakeupDb = 2.0f;         // [0.0, +12.0]

    bool limiterEnabled = true;
    float limiterCeilingDbfs = -1.0f;  // [-6.0, -0.3]
    float limiterLookaheadMs = 2.0f;   // [0.0, 4.0]
};

void ClampEnhancerParams(EnhancerParams& params) noexcept;
bool EnhancerParamsEqual(const EnhancerParams& a, const EnhancerParams& b) noexcept;

struct MeterSnapshot {
    float inputRmsDb = kMinDb;
    float outputRmsDb = kMinDb;
    float peakDb = kMinDb;
    float gainReductionDb = 0.0f;      // <= 0 dB (auto-level cut + comp + limiter)
    float compressorGrDb = 0.0f;       // <= 0 dB
    float deEsserGrDb = 0.0f;          // <= 0 dB
    float noiseReductionDb = 0.0f;     // <= 0 dB (average spectral attenuation)
    float noiseFloorDb = kMinDb;       // estimated ambient noise floor
    float autoLevelGainDb = 0.0f;      // [-24, +18] dB
    float gateAttenuationDb = 0.0f;    // <= 0 dB
    std::uint64_t processedFrames = 0;
    std::uint64_t lastActiveTickMs = 0;
    std::uint64_t lastCallbackTickMs = 0;
};

// Smoothly decays transient level/reduction bars when TeamSpeak stops sending
// voice packets for an idle speaker, preventing frozen meters in the UI.
inline void DecayMetersForIdle(MeterSnapshot& m,
                               std::uint64_t nowTickMs,
                               std::uint64_t holdMs = 120) noexcept {
    if (nowTickMs == 0 || m.lastCallbackTickMs == 0 || nowTickMs <= m.lastCallbackTickMs) {
        return;
    }
    const std::uint64_t elapsedMs = nowTickMs - m.lastCallbackTickMs;
    if (elapsedMs <= holdMs) {
        return;
    }
    const float decaySec = static_cast<float>(elapsedMs - holdMs) * 0.001f;
    const float levelDropDb = decaySec * 55.0f; // 55 dB/s smooth VU falloff
    const float grDropDb = decaySec * 36.0f;

    m.inputRmsDb = std::max(kMinDb, m.inputRmsDb - levelDropDb);
    m.outputRmsDb = std::max(kMinDb, m.outputRmsDb - levelDropDb);
    m.peakDb = std::max(kMinDb, m.peakDb - levelDropDb);
    m.gainReductionDb = std::min(0.0f, m.gainReductionDb + grDropDb);
    m.compressorGrDb = std::min(0.0f, m.compressorGrDb + grDropDb);
    m.deEsserGrDb = std::min(0.0f, m.deEsserGrDb + grDropDb);
    m.noiseReductionDb = std::min(0.0f, m.noiseReductionDb + grDropDb);
    m.gateAttenuationDb = std::min(0.0f, m.gateAttenuationDb + grDropDb);
}

struct MeterAtomic {
    std::atomic<float> inputRmsDb{kMinDb};
    std::atomic<float> outputRmsDb{kMinDb};
    std::atomic<float> peakDb{kMinDb};
    std::atomic<float> gainReductionDb{0.0f};
    std::atomic<float> compressorGrDb{0.0f};
    std::atomic<float> deEsserGrDb{0.0f};
    std::atomic<float> noiseReductionDb{0.0f};
    std::atomic<float> noiseFloorDb{kMinDb};
    std::atomic<float> autoLevelGainDb{0.0f};
    std::atomic<float> gateAttenuationDb{0.0f};
    std::atomic<std::uint64_t> processedFrames{0};
    std::atomic<std::uint64_t> lastActiveTickMs{0};
    std::atomic<std::uint64_t> lastCallbackTickMs{0};

    void Reset() noexcept {
        inputRmsDb.store(kMinDb, std::memory_order_relaxed);
        outputRmsDb.store(kMinDb, std::memory_order_relaxed);
        peakDb.store(kMinDb, std::memory_order_relaxed);
        gainReductionDb.store(0.0f, std::memory_order_relaxed);
        compressorGrDb.store(0.0f, std::memory_order_relaxed);
        deEsserGrDb.store(0.0f, std::memory_order_relaxed);
        noiseReductionDb.store(0.0f, std::memory_order_relaxed);
        noiseFloorDb.store(kMinDb, std::memory_order_relaxed);
        autoLevelGainDb.store(0.0f, std::memory_order_relaxed);
        gateAttenuationDb.store(0.0f, std::memory_order_relaxed);
        processedFrames.store(0, std::memory_order_relaxed);
        lastActiveTickMs.store(0, std::memory_order_relaxed);
        lastCallbackTickMs.store(0, std::memory_order_relaxed);
    }

    MeterSnapshot Snapshot() const noexcept {
        MeterSnapshot s;
        s.inputRmsDb = inputRmsDb.load(std::memory_order_relaxed);
        s.outputRmsDb = outputRmsDb.load(std::memory_order_relaxed);
        s.peakDb = peakDb.load(std::memory_order_relaxed);
        s.gainReductionDb = gainReductionDb.load(std::memory_order_relaxed);
        s.compressorGrDb = compressorGrDb.load(std::memory_order_relaxed);
        s.deEsserGrDb = deEsserGrDb.load(std::memory_order_relaxed);
        s.noiseReductionDb = noiseReductionDb.load(std::memory_order_relaxed);
        s.noiseFloorDb = noiseFloorDb.load(std::memory_order_relaxed);
        s.autoLevelGainDb = autoLevelGainDb.load(std::memory_order_relaxed);
        s.gateAttenuationDb = gateAttenuationDb.load(std::memory_order_relaxed);
        s.processedFrames = processedFrames.load(std::memory_order_relaxed);
        s.lastActiveTickMs = lastActiveTickMs.load(std::memory_order_relaxed);
        s.lastCallbackTickMs = lastCallbackTickMs.load(std::memory_order_relaxed);
        return s;
    }
};

} // namespace ts3ve::dsp
