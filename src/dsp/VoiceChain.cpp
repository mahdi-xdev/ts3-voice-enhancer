#include "dsp/VoiceChain.h"

#include "dsp/DspPresets.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ts3ve::dsp {

namespace {
constexpr int kScratchFrames = 128;
constexpr float kPcm16ToFloat = 1.0f / 32768.0f;
constexpr float kFloatToPcm16 = 32767.0f;
constexpr float kBypassRampSeconds = 0.005f; // 5 ms click-free A/B crossfade
constexpr float kActiveRmsFloorLin = 0.0005f; // ~ -66 dBFS

inline std::int16_t FloatToPcm16(float value) noexcept {
    const float clamped = std::clamp(SanitizeSample(value), -1.0f, 1.0f);
    const long rounded = std::lrintf(clamped * kFloatToPcm16);
    return static_cast<std::int16_t>(std::clamp(rounded, -32768L, 32767L));
}
} // namespace

VoiceChain::VoiceChain(double sampleRate) noexcept {
    SetSampleRate(sampleRate);
    Reset();
}

void VoiceChain::SetSampleRate(double sampleRate) noexcept {
    sampleRate_ = (sampleRate > 1000.0 && std::isfinite(sampleRate))
        ? sampleRate
        : static_cast<double>(kDefaultSampleRate);
    bypassStep_ = static_cast<float>(1.0 / (sampleRate_ * static_cast<double>(kBypassRampSeconds)));
    hasAppliedParams_ = false;
}

void VoiceChain::Reset() noexcept {
    hpf_.Reset();
    warmth_.Reset();
    deMud_.Reset();
    clarity_.Reset();
    lpf_.Reset();
    denoiser_.Reset();
    gate_.Reset();
    deEsser_.Reset();
    autoLeveler_.Reset();
    compressor_.Reset();
    limiter_.Reset();
    meters_.Reset();
    wetMix_ = 0.0f;
    hasAppliedParams_ = false;
    lastChannels_ = 0;
    dryWritePos_ = 0;
    for (auto& slot : dryDelayBuf_) {
        slot.fill(0.0f);
    }
}

void VoiceChain::UpdateDryDelayLength(int channels) noexcept {
    const bool denoiseActive = appliedParams_.denoiseEnabled
        && channels > 0
        && channels <= static_cast<int>(SpectralDenoiser::kMaxStftChannels);
    const std::size_t dnLat = denoiseActive ? SpectralDenoiser::kFftSize : 0;
    const std::size_t limLat = appliedParams_.limiterEnabled ? limiter_.LookaheadFrames() : 0;
    const std::size_t desired = std::min(dnLat + limLat, kMaxDryDelayFrames);

    if (desired != dryDelayLen_) {
        dryDelayLen_ = desired;
        dryWritePos_ = 0;
        for (auto& slot : dryDelayBuf_) {
            slot.fill(0.0f);
        }
    }
}

void VoiceChain::ApplyParamsIfChanged(const EnhancerParams& rawParams, int channels) noexcept {
    EnhancerParams p = rawParams;
    ClampEnhancerParams(p);

    if (lastChannels_ != 0 && lastChannels_ != channels) {
        const int savedCalib = denoiser_.IsCalibrating() ? static_cast<int>(sampleRate_) : 0;
        Reset();
        if (savedCalib > 0) {
            denoiser_.BeginCalibration(savedCalib);
        }
    }
    lastChannels_ = channels;

    if (hasAppliedParams_ && EnhancerParamsEqual(p, appliedParams_)) {
        UpdateDryDelayLength(channels);
        return;
    }

    inputGainLinear_ = DbToLinear(p.inputGainDb);

    if (p.hpfEnabled) {
        hpf_.SetHighPass(sampleRate_, p.highPassHz, 0.70710678f);
    } else {
        hpf_.SetBypass();
    }

    warmth_.SetLowShelf(sampleRate_, 130.0f, 0.70710678f, p.warmthGainDb);
    deMud_.SetPeakingEQ(sampleRate_, 280.0f, 1.1f, p.deMudGainDb);
    clarity_.SetPeakingEQ(sampleRate_, 3200.0f, 0.9f, p.clarityGainDb);

    if (p.lpfEnabled && p.lowPassHz < 19500.0f) {
        lpf_.SetLowPass(sampleRate_, p.lowPassHz, 0.70710678f);
    } else {
        lpf_.SetBypass();
    }

    if (p.denoiseEnabled && (!hasAppliedParams_ || !appliedParams_.denoiseEnabled)) {
        denoiser_.Reset();
    }
    denoiser_.Configure(sampleRate_, p.denoiseStrength, p.denoiseMaxCutDb);

    gate_.Configure(sampleRate_, p.gateThresholdDbfs, p.gateReductionDb);
    deEsser_.Configure(sampleRate_, p.deEsserThresholdDbfs, p.deEsserMaxCutDb, 6200.0f);

    const float activityFloorDb = std::clamp(p.gateThresholdDbfs - 2.0f, -62.0f, -24.0f);
    autoLeveler_.Configure(sampleRate_, p.targetRmsDbfs, p.maxBoostDb, p.maxCutDb, activityFloorDb);
    compressor_.Configure(sampleRate_, p.compThresholdDbfs, p.compRatio, p.compMakeupDb, 6.0f, 8.0f, 120.0f);
    limiter_.Configure(sampleRate_, p.limiterCeilingDbfs, p.limiterEnabled ? p.limiterLookaheadMs : 0.0f);

    const bool firstApply = !hasAppliedParams_;
    appliedParams_ = p;
    hasAppliedParams_ = true;
    if (firstApply) {
        wetMix_ = (p.enabled && !p.bypass) ? 1.0f : 0.0f;
    }
    UpdateDryDelayLength(channels);
}

void VoiceChain::ProcessFloat(float* interleaved,
                              int frameCount,
                              int channels,
                              const EnhancerParams& params,
                              std::uint64_t nowTickMs) noexcept {
    if (!interleaved || frameCount <= 0 || channels <= 0 || channels > kMaxChannels) {
        return;
    }

    ApplyParamsIfChanged(params, channels);

    const bool active = appliedParams_.enabled && !appliedParams_.bypass;
    const float targetWet = active ? 1.0f : 0.0f;

    double inPowerSum = 0.0;
    double outPowerSum = 0.0;
    float outPeak = 0.0f;
    float minGainReductionDb = 0.0f;
    float minCompGrDb = 0.0f;
    float minDeEsserGrDb = 0.0f;
    float minNoiseRedDb = 0.0f;
    float lastNoiseFloorDb = appliedParams_.denoiseEnabled
        ? denoiser_.NoiseFloorDbfs()
        : meters_.noiseFloorDb.load(std::memory_order_relaxed);
    float minGateAttenDb = 0.0f;
    float lastAutoGainDb = 0.0f;

    // Hard disabled (enabled == false) and fade-out finished -> zero-latency, zero-CPU pass-through.
    const bool hardDisabledIdle = (!appliedParams_.enabled && wetMix_ <= 1.0e-4f);
    if (hardDisabledIdle) {
        wetMix_ = 0.0f;
        const int totalSamples = frameCount * channels;
        for (int i = 0; i < totalSamples; ++i) {
            const float x = SanitizeSample(interleaved[i]);
            interleaved[i] = x;
            inPowerSum += static_cast<double>(x) * static_cast<double>(x);
            outPeak = std::max(outPeak, std::abs(x));
        }
        outPowerSum = inPowerSum;
    } else {
        // While enabled (including A/B Bypass), keep wet chain & dry latency delay warm and aligned
        // so toggling A/B Bypass is phase-coherent with zero comb-filtering and zero time jump.
        const bool denoiseActive = appliedParams_.denoiseEnabled
            && channels <= static_cast<int>(SpectralDenoiser::kMaxStftChannels);

        for (int f = 0; f < frameCount; ++f) {
            if (wetMix_ < targetWet) {
                wetMix_ = std::min(targetWet, wetMix_ + bypassStep_);
            } else if (wetMix_ > targetWet) {
                wetMix_ = std::max(targetWet, wetMix_ - bypassStep_);
            }

            float* frame = interleaved + static_cast<std::size_t>(f) * static_cast<std::size_t>(channels);
            std::array<float, kMaxChannels> dryAligned{};
            std::array<float, kMaxChannels> wet{};

            for (int c = 0; c < channels; ++c) {
                const float x = SanitizeSample(frame[c]);
                inPowerSum += static_cast<double>(x) * static_cast<double>(x);

                if (dryDelayLen_ == 0) {
                    dryAligned[static_cast<std::size_t>(c)] = x;
                } else {
                    dryAligned[static_cast<std::size_t>(c)] = dryDelayBuf_[dryWritePos_][static_cast<std::size_t>(c)];
                    dryDelayBuf_[dryWritePos_][static_cast<std::size_t>(c)] = x;
                }

                float s = x * inputGainLinear_;
                s = hpf_.ProcessSample(s, c);
                wet[static_cast<std::size_t>(c)] = s;
            }
            if (dryDelayLen_ > 0) {
                dryWritePos_ = (dryWritePos_ + 1) % dryDelayLen_;
            }

            // Studio signal order: remove rumble & noise FIRST, then gate, then shape tone/EQ.
            if (denoiseActive) {
                denoiser_.ProcessFrame(wet.data(), channels);
                minNoiseRedDb = std::min(minNoiseRedDb, denoiser_.LastReductionDb());
                lastNoiseFloorDb = denoiser_.NoiseFloorDbfs();
            }

            float linkedAbsPreGate = 0.0f;
            for (int c = 0; c < channels; ++c) {
                const float s = SanitizeSample(wet[static_cast<std::size_t>(c)]);
                wet[static_cast<std::size_t>(c)] = s;
                linkedAbsPreGate = std::max(linkedAbsPreGate, std::abs(s));
            }

            float gateGain = 1.0f;
            bool gateOpen = true;
            if (appliedParams_.gateEnabled) {
                gateGain = gate_.ProcessEnvelope(linkedAbsPreGate);
                gateOpen = gate_.IsOpen();
                minGateAttenDb = std::min(minGateAttenDb, gate_.LastAttenuationDb());
            }

            for (int c = 0; c < channels; ++c) {
                float s = SanitizeSample(wet[static_cast<std::size_t>(c)] * gateGain);
                s = warmth_.ProcessSample(s, c);
                s = deMud_.ProcessSample(s, c);
                s = clarity_.ProcessSample(s, c);
                s = lpf_.ProcessSample(s, c);
                wet[static_cast<std::size_t>(c)] = s;
            }

            if (appliedParams_.deEsserEnabled) {
                deEsser_.ProcessFrame(wet.data(), channels);
                minDeEsserGrDb = std::min(minDeEsserGrDb, deEsser_.LastReductionDb());
            }

            // Measure perceived post-EQ/De-Esser power and lock AGC boost when gate is closed.
            float linkedPowerPostEq = 0.0f;
            for (int c = 0; c < channels; ++c) {
                const float s = wet[static_cast<std::size_t>(c)];
                linkedPowerPostEq += s * s;
            }
            linkedPowerPostEq /= static_cast<float>(channels);

            const float agcGain = appliedParams_.autoLevelEnabled
                ? autoLeveler_.ProcessPower(linkedPowerPostEq, gateOpen)
                : 1.0f;
            if (appliedParams_.autoLevelEnabled) {
                lastAutoGainDb = autoLeveler_.CurrentGainDb();
                if (lastAutoGainDb < 0.0f) {
                    minGainReductionDb = std::min(minGainReductionDb, lastAutoGainDb);
                }
            }

            float linkedAbsAgc = 0.0f;
            for (int c = 0; c < channels; ++c) {
                const float s = SanitizeSample(wet[static_cast<std::size_t>(c)] * agcGain);
                wet[static_cast<std::size_t>(c)] = s;
                linkedAbsAgc = std::max(linkedAbsAgc, std::abs(s));
            }

            float compGain = 1.0f;
            if (appliedParams_.compressorEnabled) {
                compGain = compressor_.ProcessEnvelope(linkedAbsAgc);
                const float cGr = compressor_.LastGainReductionDb();
                minCompGrDb = std::min(minCompGrDb, cGr);
                minGainReductionDb = std::min(minGainReductionDb, cGr);
            }

            for (int c = 0; c < channels; ++c) {
                wet[static_cast<std::size_t>(c)] = SanitizeSample(wet[static_cast<std::size_t>(c)] * compGain);
            }

            if (appliedParams_.limiterEnabled) {
                limiter_.ProcessFrame(wet.data(), channels);
                minGainReductionDb = std::min(minGainReductionDb, limiter_.LastReductionDb());
            } else {
                for (int c = 0; c < channels; ++c) {
                    wet[static_cast<std::size_t>(c)] = std::clamp(SanitizeSample(wet[static_cast<std::size_t>(c)]), -1.0f, 1.0f);
                }
            }

            const float dryMix = 1.0f - wetMix_;
            for (int c = 0; c < channels; ++c) {
                const float out = SanitizeSample(dryAligned[static_cast<std::size_t>(c)] * dryMix
                                               + wet[static_cast<std::size_t>(c)] * wetMix_);
                frame[c] = out;
                outPowerSum += static_cast<double>(out) * static_cast<double>(out);
                outPeak = std::max(outPeak, std::abs(out));
            }
        }
    }

    const double invTotal = 1.0 / static_cast<double>(frameCount * channels);
    const float inRms = static_cast<float>(std::sqrt(std::max(0.0, inPowerSum * invTotal)));
    const float outRms = static_cast<float>(std::sqrt(std::max(0.0, outPowerSum * invTotal)));

    meters_.inputRmsDb.store(LinearToDb(inRms), std::memory_order_relaxed);
    meters_.outputRmsDb.store(LinearToDb(outRms), std::memory_order_relaxed);
    meters_.peakDb.store(LinearToDb(outPeak), std::memory_order_relaxed);
    meters_.gainReductionDb.store(minGainReductionDb, std::memory_order_relaxed);
    meters_.compressorGrDb.store(minCompGrDb, std::memory_order_relaxed);
    meters_.deEsserGrDb.store(minDeEsserGrDb, std::memory_order_relaxed);
    meters_.noiseReductionDb.store(minNoiseRedDb, std::memory_order_relaxed);
    meters_.noiseFloorDb.store(lastNoiseFloorDb, std::memory_order_relaxed);
    meters_.autoLevelGainDb.store(lastAutoGainDb, std::memory_order_relaxed);
    meters_.gateAttenuationDb.store(minGateAttenDb, std::memory_order_relaxed);
    meters_.processedFrames.fetch_add(static_cast<std::uint64_t>(frameCount), std::memory_order_relaxed);
    if (nowTickMs != 0) {
        meters_.lastCallbackTickMs.store(nowTickMs, std::memory_order_relaxed);
        if (inRms >= kActiveRmsFloorLin) {
            meters_.lastActiveTickMs.store(nowTickMs, std::memory_order_relaxed);
        }
    }
}

void VoiceChain::ProcessPcm16(std::int16_t* interleaved,
                              int frameCount,
                              int channels,
                              const EnhancerParams& params,
                              std::uint64_t nowTickMs) noexcept {
    if (!interleaved || frameCount <= 0 || channels <= 0 || channels > kMaxChannels) {
        return;
    }

    std::array<float, kScratchFrames * kMaxChannels> buffer{};
    int offsetFrames = 0;

    while (offsetFrames < frameCount) {
        const int chunkFrames = std::min(kScratchFrames, frameCount - offsetFrames);
        const int sampleCount = chunkFrames * channels;
        std::int16_t* chunkPtr = interleaved + static_cast<std::size_t>(offsetFrames) * static_cast<std::size_t>(channels);

        for (int i = 0; i < sampleCount; ++i) {
            buffer[static_cast<std::size_t>(i)] = static_cast<float>(chunkPtr[i]) * kPcm16ToFloat;
        }

        ProcessFloat(buffer.data(), chunkFrames, channels, params, nowTickMs);

        for (int i = 0; i < sampleCount; ++i) {
            chunkPtr[i] = FloatToPcm16(buffer[static_cast<std::size_t>(i)]);
        }

        offsetFrames += chunkFrames;
    }
}

} // namespace ts3ve::dsp
