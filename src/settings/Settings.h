#pragma once

#include "dsp/DspTypes.h"

#include <map>
#include <string>

namespace ts3ve::settings {

constexpr int kSettingsSchemaVersion = 2;

struct UserProfile {
    std::string displayNameHint;
    dsp::EnhancerParams params{};
};

struct AppSettings {
    int version = kSettingsSchemaVersion;
    bool globalEnabled = true;
    bool globalBypass = false;
    dsp::EnhancerParams defaultParams{};
    dsp::EnhancerParams outgoingParams{};
    std::map<std::string, UserProfile> userProfiles; // keyed by CLIENT_UNIQUE_IDENTIFIER
};

AppSettings MakeDefaultSettings();
void ValidateAndClamp(AppSettings& settings) noexcept;

// Resolves effective DSP parameters for a persistent client UID.
dsp::EnhancerParams ResolveParamsForUid(const AppSettings& settings, const std::string& uid);

std::string SerializeSettings(const AppSettings& settings);
bool DeserializeSettings(std::string_view jsonText, AppSettings& outSettings, std::string* outError = nullptr);

} // namespace ts3ve::settings
