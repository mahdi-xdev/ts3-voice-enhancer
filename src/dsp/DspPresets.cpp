#include "dsp/DspPresets.h"

#include <cmath>

namespace ts3ve::dsp {

const char* PresetToKey(PresetId preset) noexcept {
    switch (preset) {
        case PresetId::Natural:      return "natural";
        case PresetId::Clarity:      return "clarity";
        case PresetId::AntiBoom:     return "anti_boom";
        case PresetId::WhisperBoost: return "whisper_boost";
        case PresetId::Studio:       return "studio";
        case PresetId::Broadcast:    return "broadcast";
        case PresetId::Custom:       return "custom";
    }
    return "natural";
}

const char* PresetDisplayName(PresetId preset) noexcept {
    switch (preset) {
        case PresetId::Natural:      return "Natural";
        case PresetId::Clarity:      return "Clarity";
        case PresetId::AntiBoom:     return "Anti-Boom";
        case PresetId::WhisperBoost: return "Whisper Boost";
        case PresetId::Studio:       return "Studio";
        case PresetId::Broadcast:    return "Broadcast";
        case PresetId::Custom:       return "Custom";
    }
    return "Natural";
}

PresetId PresetFromKey(std::string_view key) noexcept {
    if (key == "natural")       return PresetId::Natural;
    if (key == "clarity")       return PresetId::Clarity;
    if (key == "anti_boom")     return PresetId::AntiBoom;
    if (key == "whisper_boost") return PresetId::WhisperBoost;
    if (key == "studio")        return PresetId::Studio;
    if (key == "broadcast")     return PresetId::Broadcast;
    if (key == "custom")        return PresetId::Custom;
    return PresetId::Natural;
}

void ClampEnhancerParams(EnhancerParams& p) noexcept {
    const auto presetVal = static_cast<std::uint8_t>(p.preset);
    if (presetVal >= kPresetCount) {
        p.preset = PresetId::Natural;
    }

    p.inputGainDb          = ClampFinite(p.inputGainDb, -12.0f, 12.0f, 0.0f);
    p.highPassHz           = ClampFinite(p.highPassHz, 40.0f, 180.0f, 75.0f);
    p.warmthGainDb         = ClampFinite(p.warmthGainDb, -4.0f, 6.0f, 0.0f);
    p.deMudGainDb          = ClampFinite(p.deMudGainDb, -8.0f, 4.0f, -1.0f);
    p.clarityGainDb        = ClampFinite(p.clarityGainDb, -4.0f, 8.0f, 1.5f);
    p.lowPassHz            = ClampFinite(p.lowPassHz, 4000.0f, 20000.0f, 14000.0f);
    p.denoiseStrength      = ClampFinite(p.denoiseStrength, 0.0f, 1.0f, 0.65f);
    p.denoiseMaxCutDb      = ClampFinite(p.denoiseMaxCutDb, -28.0f, -4.0f, -16.0f);
    p.gateThresholdDbfs    = ClampFinite(p.gateThresholdDbfs, -70.0f, -25.0f, -50.0f);
    p.gateReductionDb      = ClampFinite(p.gateReductionDb, -36.0f, 0.0f, -14.0f);
    p.deEsserThresholdDbfs = ClampFinite(p.deEsserThresholdDbfs, -45.0f, -10.0f, -26.0f);
    p.deEsserMaxCutDb      = ClampFinite(p.deEsserMaxCutDb, -16.0f, 0.0f, -7.0f);
    p.targetRmsDbfs        = ClampFinite(p.targetRmsDbfs, -30.0f, -10.0f, -20.0f);
    p.maxBoostDb           = ClampFinite(p.maxBoostDb, 0.0f, 18.0f, 8.0f);
    p.maxCutDb             = ClampFinite(p.maxCutDb, -24.0f, 0.0f, -14.0f);
    p.compThresholdDbfs    = ClampFinite(p.compThresholdDbfs, -40.0f, -4.0f, -20.0f);
    p.compRatio            = ClampFinite(p.compRatio, 1.0f, 10.0f, 3.0f);
    p.compMakeupDb         = ClampFinite(p.compMakeupDb, 0.0f, 12.0f, 2.0f);
    p.limiterCeilingDbfs   = ClampFinite(p.limiterCeilingDbfs, -6.0f, -0.3f, -1.0f);
    p.limiterLookaheadMs   = ClampFinite(p.limiterLookaheadMs, 0.0f, 4.0f, 2.0f);
}

bool EnhancerParamsEqual(const EnhancerParams& a, const EnhancerParams& b) noexcept {
    constexpr float kEps = 1.0e-4f;
    return a.enabled == b.enabled
        && a.bypass == b.bypass
        && a.preset == b.preset
        && a.hpfEnabled == b.hpfEnabled
        && a.lpfEnabled == b.lpfEnabled
        && a.denoiseEnabled == b.denoiseEnabled
        && a.gateEnabled == b.gateEnabled
        && a.deEsserEnabled == b.deEsserEnabled
        && a.autoLevelEnabled == b.autoLevelEnabled
        && a.compressorEnabled == b.compressorEnabled
        && a.limiterEnabled == b.limiterEnabled
        && std::abs(a.inputGainDb - b.inputGainDb) < kEps
        && std::abs(a.highPassHz - b.highPassHz) < kEps
        && std::abs(a.warmthGainDb - b.warmthGainDb) < kEps
        && std::abs(a.deMudGainDb - b.deMudGainDb) < kEps
        && std::abs(a.clarityGainDb - b.clarityGainDb) < kEps
        && std::abs(a.lowPassHz - b.lowPassHz) < kEps
        && std::abs(a.denoiseStrength - b.denoiseStrength) < kEps
        && std::abs(a.denoiseMaxCutDb - b.denoiseMaxCutDb) < kEps
        && std::abs(a.gateThresholdDbfs - b.gateThresholdDbfs) < kEps
        && std::abs(a.gateReductionDb - b.gateReductionDb) < kEps
        && std::abs(a.deEsserThresholdDbfs - b.deEsserThresholdDbfs) < kEps
        && std::abs(a.deEsserMaxCutDb - b.deEsserMaxCutDb) < kEps
        && std::abs(a.targetRmsDbfs - b.targetRmsDbfs) < kEps
        && std::abs(a.maxBoostDb - b.maxBoostDb) < kEps
        && std::abs(a.maxCutDb - b.maxCutDb) < kEps
        && std::abs(a.compThresholdDbfs - b.compThresholdDbfs) < kEps
        && std::abs(a.compRatio - b.compRatio) < kEps
        && std::abs(a.compMakeupDb - b.compMakeupDb) < kEps
        && std::abs(a.limiterCeilingDbfs - b.limiterCeilingDbfs) < kEps
        && std::abs(a.limiterLookaheadMs - b.limiterLookaheadMs) < kEps;
}

EnhancerParams GetPresetParams(PresetId preset) noexcept {
    EnhancerParams p{};
    p.enabled = true;
    p.bypass = false;
    p.preset = preset;

    switch (preset) {
        case PresetId::Natural:
            p.inputGainDb = 0.0f;
            p.hpfEnabled = true;
            p.highPassHz = 75.0f;
            p.warmthGainDb = 0.0f;
            p.deMudGainDb = -1.0f;
            p.clarityGainDb = 1.5f;
            p.lpfEnabled = true;
            p.lowPassHz = 14000.0f;
            p.denoiseEnabled = false;
            p.denoiseStrength = 0.50f;
            p.denoiseMaxCutDb = -12.0f;
            p.gateEnabled = true;
            p.gateThresholdDbfs = -50.0f;
            p.gateReductionDb = -14.0f;
            p.deEsserEnabled = false;
            p.deEsserThresholdDbfs = -25.0f;
            p.deEsserMaxCutDb = -6.0f;
            p.autoLevelEnabled = true;
            p.targetRmsDbfs = -20.0f;
            p.maxBoostDb = 8.0f;
            p.maxCutDb = -14.0f;
            p.compressorEnabled = false;
            p.compThresholdDbfs = -20.0f;
            p.compRatio = 2.5f;
            p.compMakeupDb = 1.5f;
            p.limiterEnabled = true;
            p.limiterCeilingDbfs = -1.0f;
            p.limiterLookaheadMs = 2.0f;
            break;

        case PresetId::Clarity:
            p.inputGainDb = 0.0f;
            p.hpfEnabled = true;
            p.highPassHz = 95.0f;
            p.warmthGainDb = 0.0f;
            p.deMudGainDb = -3.0f;
            p.clarityGainDb = 4.0f;
            p.lpfEnabled = true;
            p.lowPassHz = 12500.0f;
            p.denoiseEnabled = true;
            p.denoiseStrength = 0.65f;
            p.denoiseMaxCutDb = -16.0f;
            p.gateEnabled = true;
            p.gateThresholdDbfs = -46.0f;
            p.gateReductionDb = -18.0f;
            p.deEsserEnabled = true;
            p.deEsserThresholdDbfs = -26.0f;
            p.deEsserMaxCutDb = -7.0f;
            p.autoLevelEnabled = true;
            p.targetRmsDbfs = -19.0f;
            p.maxBoostDb = 10.0f;
            p.maxCutDb = -16.0f;
            p.compressorEnabled = true;
            p.compThresholdDbfs = -21.0f;
            p.compRatio = 2.8f;
            p.compMakeupDb = 2.0f;
            p.limiterEnabled = true;
            p.limiterCeilingDbfs = -1.0f;
            p.limiterLookaheadMs = 2.0f;
            break;

        case PresetId::AntiBoom:
            p.inputGainDb = 0.0f;
            p.hpfEnabled = true;
            p.highPassHz = 130.0f;
            p.warmthGainDb = -2.0f;
            p.deMudGainDb = -5.0f;
            p.clarityGainDb = 1.5f;
            p.lpfEnabled = true;
            p.lowPassHz = 11500.0f;
            p.denoiseEnabled = true;
            p.denoiseStrength = 0.60f;
            p.denoiseMaxCutDb = -14.0f;
            p.gateEnabled = true;
            p.gateThresholdDbfs = -46.0f;
            p.gateReductionDb = -18.0f;
            p.deEsserEnabled = false;
            p.deEsserThresholdDbfs = -25.0f;
            p.deEsserMaxCutDb = -6.0f;
            p.autoLevelEnabled = true;
            p.targetRmsDbfs = -20.0f;
            p.maxBoostDb = 8.0f;
            p.maxCutDb = -16.0f;
            p.compressorEnabled = true;
            p.compThresholdDbfs = -22.0f;
            p.compRatio = 2.5f;
            p.compMakeupDb = 1.5f;
            p.limiterEnabled = true;
            p.limiterCeilingDbfs = -1.0f;
            p.limiterLookaheadMs = 2.0f;
            break;

        case PresetId::WhisperBoost:
            p.inputGainDb = 2.0f;
            p.hpfEnabled = true;
            p.highPassHz = 85.0f;
            p.warmthGainDb = 0.5f;
            p.deMudGainDb = -1.5f;
            p.clarityGainDb = 3.0f;
            p.lpfEnabled = true;
            p.lowPassHz = 12000.0f;
            p.denoiseEnabled = true;
            p.denoiseStrength = 0.72f;
            p.denoiseMaxCutDb = -18.0f;
            p.gateEnabled = true;
            p.gateThresholdDbfs = -54.0f;
            p.gateReductionDb = -12.0f;
            p.deEsserEnabled = true;
            p.deEsserThresholdDbfs = -28.0f;
            p.deEsserMaxCutDb = -6.0f;
            p.autoLevelEnabled = true;
            p.targetRmsDbfs = -17.0f;
            p.maxBoostDb = 16.0f;
            p.maxCutDb = -14.0f;
            p.compressorEnabled = true;
            p.compThresholdDbfs = -24.0f;
            p.compRatio = 3.5f;
            p.compMakeupDb = 3.0f;
            p.limiterEnabled = true;
            p.limiterCeilingDbfs = -0.8f;
            p.limiterLookaheadMs = 2.0f;
            break;

        case PresetId::Studio:
            p.inputGainDb = 0.0f;
            p.hpfEnabled = true;
            p.highPassHz = 80.0f;
            p.warmthGainDb = 1.5f;
            p.deMudGainDb = -2.2f;
            p.clarityGainDb = 2.5f;
            p.lpfEnabled = true;
            p.lowPassHz = 16000.0f;
            p.denoiseEnabled = true;
            p.denoiseStrength = 0.70f;
            p.denoiseMaxCutDb = -16.0f;
            p.gateEnabled = true;
            p.gateThresholdDbfs = -48.0f;
            p.gateReductionDb = -16.0f;
            p.deEsserEnabled = true;
            p.deEsserThresholdDbfs = -26.0f;
            p.deEsserMaxCutDb = -7.0f;
            p.autoLevelEnabled = true;
            p.targetRmsDbfs = -18.0f;
            p.maxBoostDb = 12.0f;
            p.maxCutDb = -18.0f;
            p.compressorEnabled = true;
            p.compThresholdDbfs = -20.0f;
            p.compRatio = 3.2f;
            p.compMakeupDb = 2.5f;
            p.limiterEnabled = true;
            p.limiterCeilingDbfs = -0.8f;
            p.limiterLookaheadMs = 2.5f;
            break;

        case PresetId::Broadcast:
            p.inputGainDb = 0.0f;
            p.hpfEnabled = true;
            p.highPassHz = 85.0f;
            p.warmthGainDb = 2.2f;
            p.deMudGainDb = -2.8f;
            p.clarityGainDb = 3.0f;
            p.lpfEnabled = true;
            p.lowPassHz = 15500.0f;
            p.denoiseEnabled = true;
            p.denoiseStrength = 0.75f;
            p.denoiseMaxCutDb = -18.0f;
            p.gateEnabled = true;
            p.gateThresholdDbfs = -45.0f;
            p.gateReductionDb = -20.0f;
            p.deEsserEnabled = true;
            p.deEsserThresholdDbfs = -25.0f;
            p.deEsserMaxCutDb = -8.0f;
            p.autoLevelEnabled = true;
            p.targetRmsDbfs = -17.5f;
            p.maxBoostDb = 10.0f;
            p.maxCutDb = -16.0f;
            p.compressorEnabled = true;
            p.compThresholdDbfs = -19.0f;
            p.compRatio = 3.8f;
            p.compMakeupDb = 1.5f;
            p.limiterEnabled = true;
            p.limiterCeilingDbfs = -1.0f;
            p.limiterLookaheadMs = 2.5f;
            break;

        case PresetId::Custom:
            p = GetPresetParams(PresetId::Natural);
            p.preset = PresetId::Custom;
            break;
    }

    return p;
}

const char* PresetDescription(PresetId preset) noexcept {
    switch (preset) {
        case PresetId::Natural:      return "Gentle cleanup, leveling, and peak safety.";
        case PresetId::Clarity:      return "Lifts muffled headsets, reduces noise, tames harsh sibilance.";
        case PresetId::AntiBoom:     return "Removes desk rumble, plosives, and heavy bass boom.";
        case PresetId::WhisperBoost: return "Brings up very quiet voices while keeping background noise down.";
        case PresetId::Studio:       return "Balanced warm studio voice with denoise, de-esser, and compression.";
        case PresetId::Broadcast:    return "Full radio/podcast vocal chain tailored for outgoing microphones.";
        case PresetId::Custom:       return "User-customized DSP parameters.";
    }
    return "";
}

} // namespace ts3ve::dsp
