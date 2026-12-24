#include "settings/Settings.h"

#include "dsp/DspPresets.h"
#include "settings/MiniJson.h"

namespace ts3ve::settings {

namespace {

json::Value ParamsToJson(const dsp::EnhancerParams& p) {
    json::Value obj = json::Value::MakeObject();
    obj.Set("enabled", p.enabled);
    obj.Set("bypass", p.bypass);
    obj.Set("preset", dsp::PresetToKey(p.preset));
    obj.Set("inputGainDb", static_cast<double>(p.inputGainDb));
    obj.Set("hpfEnabled", p.hpfEnabled);
    obj.Set("highPassHz", static_cast<double>(p.highPassHz));
    obj.Set("warmthGainDb", static_cast<double>(p.warmthGainDb));
    obj.Set("deMudGainDb", static_cast<double>(p.deMudGainDb));
    obj.Set("clarityGainDb", static_cast<double>(p.clarityGainDb));
    obj.Set("lpfEnabled", p.lpfEnabled);
    obj.Set("lowPassHz", static_cast<double>(p.lowPassHz));
    obj.Set("denoiseEnabled", p.denoiseEnabled);
    obj.Set("denoiseStrength", static_cast<double>(p.denoiseStrength));
    obj.Set("denoiseMaxCutDb", static_cast<double>(p.denoiseMaxCutDb));
    obj.Set("gateEnabled", p.gateEnabled);
    obj.Set("gateThresholdDbfs", static_cast<double>(p.gateThresholdDbfs));
    obj.Set("gateReductionDb", static_cast<double>(p.gateReductionDb));
    obj.Set("deEsserEnabled", p.deEsserEnabled);
    obj.Set("deEsserThresholdDbfs", static_cast<double>(p.deEsserThresholdDbfs));
    obj.Set("deEsserMaxCutDb", static_cast<double>(p.deEsserMaxCutDb));
    obj.Set("autoLevelEnabled", p.autoLevelEnabled);
    obj.Set("targetRmsDbfs", static_cast<double>(p.targetRmsDbfs));
    obj.Set("maxBoostDb", static_cast<double>(p.maxBoostDb));
    obj.Set("maxCutDb", static_cast<double>(p.maxCutDb));
    obj.Set("compressorEnabled", p.compressorEnabled);
    obj.Set("compThresholdDbfs", static_cast<double>(p.compThresholdDbfs));
    obj.Set("compRatio", static_cast<double>(p.compRatio));
    obj.Set("compMakeupDb", static_cast<double>(p.compMakeupDb));
    obj.Set("limiterEnabled", p.limiterEnabled);
    obj.Set("limiterCeilingDbfs", static_cast<double>(p.limiterCeilingDbfs));
    obj.Set("limiterLookaheadMs", static_cast<double>(p.limiterLookaheadMs));
    return obj;
}

void JsonToParams(const json::Value& obj, dsp::EnhancerParams& p) {
    if (!obj.IsObject()) {
        return;
    }
    if (const auto* v = obj.Find("preset"); v && v->IsString()) {
        p.preset = dsp::PresetFromKey(v->AsString());
        if (p.preset != dsp::PresetId::Custom) {
            p = dsp::GetPresetParams(p.preset);
        }
    }
    if (const auto* v = obj.Find("enabled"); v && v->IsBool()) p.enabled = v->AsBool();
    if (const auto* v = obj.Find("bypass"); v && v->IsBool()) p.bypass = v->AsBool();
    if (const auto* v = obj.Find("inputGainDb"); v && v->IsNumber()) p.inputGainDb = v->AsFloat();
    if (const auto* v = obj.Find("hpfEnabled"); v && v->IsBool()) p.hpfEnabled = v->AsBool();
    if (const auto* v = obj.Find("highPassHz"); v && v->IsNumber()) p.highPassHz = v->AsFloat();
    if (const auto* v = obj.Find("warmthGainDb"); v && v->IsNumber()) p.warmthGainDb = v->AsFloat();
    if (const auto* v = obj.Find("deMudGainDb"); v && v->IsNumber()) p.deMudGainDb = v->AsFloat();
    if (const auto* v = obj.Find("clarityGainDb"); v && v->IsNumber()) p.clarityGainDb = v->AsFloat();
    if (const auto* v = obj.Find("lpfEnabled"); v && v->IsBool()) p.lpfEnabled = v->AsBool();
    if (const auto* v = obj.Find("lowPassHz"); v && v->IsNumber()) p.lowPassHz = v->AsFloat();
    if (const auto* v = obj.Find("denoiseEnabled"); v && v->IsBool()) p.denoiseEnabled = v->AsBool();
    if (const auto* v = obj.Find("denoiseStrength"); v && v->IsNumber()) p.denoiseStrength = v->AsFloat();
    if (const auto* v = obj.Find("denoiseMaxCutDb"); v && v->IsNumber()) p.denoiseMaxCutDb = v->AsFloat();
    if (const auto* v = obj.Find("gateEnabled"); v && v->IsBool()) p.gateEnabled = v->AsBool();
    if (const auto* v = obj.Find("gateThresholdDbfs"); v && v->IsNumber()) p.gateThresholdDbfs = v->AsFloat();
    if (const auto* v = obj.Find("gateReductionDb"); v && v->IsNumber()) p.gateReductionDb = v->AsFloat();
    if (const auto* v = obj.Find("deEsserEnabled"); v && v->IsBool()) p.deEsserEnabled = v->AsBool();
    if (const auto* v = obj.Find("deEsserThresholdDbfs"); v && v->IsNumber()) p.deEsserThresholdDbfs = v->AsFloat();
    if (const auto* v = obj.Find("deEsserMaxCutDb"); v && v->IsNumber()) p.deEsserMaxCutDb = v->AsFloat();
    if (const auto* v = obj.Find("autoLevelEnabled"); v && v->IsBool()) p.autoLevelEnabled = v->AsBool();
    if (const auto* v = obj.Find("targetRmsDbfs"); v && v->IsNumber()) p.targetRmsDbfs = v->AsFloat();
    if (const auto* v = obj.Find("maxBoostDb"); v && v->IsNumber()) p.maxBoostDb = v->AsFloat();
    if (const auto* v = obj.Find("maxCutDb"); v && v->IsNumber()) p.maxCutDb = v->AsFloat();
    if (const auto* v = obj.Find("compressorEnabled"); v && v->IsBool()) p.compressorEnabled = v->AsBool();
    if (const auto* v = obj.Find("compThresholdDbfs"); v && v->IsNumber()) p.compThresholdDbfs = v->AsFloat();
    if (const auto* v = obj.Find("compRatio"); v && v->IsNumber()) p.compRatio = v->AsFloat();
    if (const auto* v = obj.Find("compMakeupDb"); v && v->IsNumber()) p.compMakeupDb = v->AsFloat();
    if (const auto* v = obj.Find("limiterEnabled"); v && v->IsBool()) p.limiterEnabled = v->AsBool();
    if (const auto* v = obj.Find("limiterCeilingDbfs"); v && v->IsNumber()) p.limiterCeilingDbfs = v->AsFloat();
    if (const auto* v = obj.Find("limiterLookaheadMs"); v && v->IsNumber()) p.limiterLookaheadMs = v->AsFloat();
    dsp::ClampEnhancerParams(p);
}

} // namespace

AppSettings MakeDefaultSettings() {
    AppSettings s;
    s.version = kSettingsSchemaVersion;
    s.globalEnabled = true;
    s.globalBypass = false;
    s.defaultParams = dsp::GetPresetParams(dsp::PresetId::Natural);
    s.outgoingParams = dsp::GetPresetParams(dsp::PresetId::Broadcast);
    // Disabled by default so users can disable TS3 built-in NS/AGC before enabling.
    s.outgoingParams.enabled = false;
    return s;
}

void ValidateAndClamp(AppSettings& settings) noexcept {
    settings.version = kSettingsSchemaVersion;
    dsp::ClampEnhancerParams(settings.defaultParams);
    dsp::ClampEnhancerParams(settings.outgoingParams);
    for (auto& [uid, profile] : settings.userProfiles) {
        (void)uid;
        dsp::ClampEnhancerParams(profile.params);
    }
}

dsp::EnhancerParams ResolveParamsForUid(const AppSettings& settings, const std::string& uid) {
    if (!uid.empty()) {
        const auto it = settings.userProfiles.find(uid);
        if (it != settings.userProfiles.end()) {
            dsp::EnhancerParams resolved = it->second.params;
            dsp::ClampEnhancerParams(resolved);
            return resolved;
        }
    }
    dsp::EnhancerParams resolved = settings.defaultParams;
    dsp::ClampEnhancerParams(resolved);
    return resolved;
}

std::string SerializeSettings(const AppSettings& settings) {
    AppSettings safe = settings;
    ValidateAndClamp(safe);

    json::Value root = json::Value::MakeObject();
    root.Set("version", safe.version);
    root.Set("globalEnabled", safe.globalEnabled);
    root.Set("globalBypass", safe.globalBypass);
    root.Set("defaultParams", ParamsToJson(safe.defaultParams));
    root.Set("outgoingParams", ParamsToJson(safe.outgoingParams));

    json::Value profiles = json::Value::MakeObject();
    for (const auto& [uid, profile] : safe.userProfiles) {
        if (uid.empty()) {
            continue;
        }
        json::Value entry = json::Value::MakeObject();
        entry.Set("displayNameHint", profile.displayNameHint);
        entry.Set("params", ParamsToJson(profile.params));
        profiles.Set(uid, std::move(entry));
    }
    root.Set("userProfiles", std::move(profiles));

    return json::Stringify(root, 2);
}

bool DeserializeSettings(std::string_view jsonText, AppSettings& outSettings, std::string* outError) {
    const auto parsed = json::Parse(jsonText);
    if (!parsed.ok) {
        if (outError) {
            *outError = parsed.error;
        }
        return false;
    }
    if (!parsed.root.IsObject()) {
        if (outError) {
            *outError = "Settings root must be a JSON object.";
        }
        return false;
    }

    AppSettings loaded = MakeDefaultSettings();
    if (const auto* v = parsed.root.Find("globalEnabled"); v && v->IsBool()) {
        loaded.globalEnabled = v->AsBool();
    }
    if (const auto* v = parsed.root.Find("globalBypass"); v && v->IsBool()) {
        loaded.globalBypass = v->AsBool();
    }
    if (const auto* v = parsed.root.Find("defaultParams"); v && v->IsObject()) {
        JsonToParams(*v, loaded.defaultParams);
    }
    if (const auto* v = parsed.root.Find("outgoingParams"); v && v->IsObject()) {
        JsonToParams(*v, loaded.outgoingParams);
    }
    if (const auto* profiles = parsed.root.Find("userProfiles"); profiles && profiles->IsObject()) {
        for (const auto& [uid, entry] : profiles->AsObject()) {
            if (uid.empty() || !entry.IsObject()) {
                continue;
            }
            UserProfile prof;
            prof.params = loaded.defaultParams;
            if (const auto* name = entry.Find("displayNameHint"); name && name->IsString()) {
                prof.displayNameHint = name->AsString();
            }
            if (const auto* params = entry.Find("params"); params && params->IsObject()) {
                JsonToParams(*params, prof.params);
            }
            loaded.userProfiles[uid] = std::move(prof);
        }
    }

    ValidateAndClamp(loaded);
    outSettings = std::move(loaded);
    return true;
}

} // namespace ts3ve::settings
