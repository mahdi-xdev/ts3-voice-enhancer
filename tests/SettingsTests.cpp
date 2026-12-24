#include "dsp/DspPresets.h"
#include "settings/Settings.h"
#include "settings/SettingsStore.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

using namespace ts3ve;
using namespace ts3ve::settings;

namespace {
int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

void TestRoundTripAndUidResolution() {
    AppSettings s = MakeDefaultSettings();
    s.globalBypass = true;
    s.defaultParams = dsp::GetPresetParams(dsp::PresetId::Studio);
    s.outgoingParams = dsp::GetPresetParams(dsp::PresetId::Broadcast);
    s.outgoingParams.enabled = true;
    s.outgoingParams.denoiseStrength = 0.85f;
    s.outgoingParams.warmthGainDb = 2.5f;

    UserProfile prof;
    prof.displayNameHint = "علی";
    prof.params = dsp::GetPresetParams(dsp::PresetId::WhisperBoost);
    prof.params.clarityGainDb = 5.5f;
    prof.params.preset = dsp::PresetId::Custom;
    s.userProfiles["uidBase64ABC=="] = prof;

    const std::string text = SerializeSettings(s);
    AppSettings loaded;
    std::string err;
    Check(DeserializeSettings(text, loaded, &err), "Serialized settings must deserialize cleanly");
    Check(loaded.globalBypass == true, "globalBypass must round-trip");
    Check(loaded.defaultParams.preset == dsp::PresetId::Studio, "Default preset must round-trip");
    Check(loaded.outgoingParams.preset == dsp::PresetId::Broadcast, "Outgoing preset must round-trip");
    Check(loaded.outgoingParams.enabled == true, "Outgoing enabled must round-trip");
    Check(std::abs(loaded.outgoingParams.denoiseStrength - 0.85f) < 1e-3f, "Outgoing denoiseStrength must round-trip");
    Check(std::abs(loaded.outgoingParams.warmthGainDb - 2.5f) < 1e-3f, "Outgoing warmthGainDb must round-trip");

    const auto resolvedKnown = ResolveParamsForUid(loaded, "uidBase64ABC==");
    Check(resolvedKnown.preset == dsp::PresetId::Custom, "Known UID should resolve custom profile");
    Check(std::abs(resolvedKnown.clarityGainDb - 5.5f) < 1e-3f, "Known UID clarityGainDb should match");

    const auto resolvedUnknown = ResolveParamsForUid(loaded, "otherUid==");
    Check(resolvedUnknown.preset == dsp::PresetId::Studio, "Unknown UID should fall back to global defaults");

    // Verify v1 JSON without outgoingParams upgrades cleanly with outgoing disabled.
    const std::string v1Json = R"({"version":1,"globalEnabled":true,"defaultParams":{"preset":"natural"}})";
    AppSettings upgraded;
    Check(DeserializeSettings(v1Json, upgraded), "v1 settings schema should upgrade cleanly");
    Check(upgraded.outgoingParams.enabled == false, "Upgraded v1 settings keep outgoing mic disabled initially");
    Check(upgraded.outgoingParams.preset == dsp::PresetId::Broadcast, "Upgraded v1 settings pre-load Broadcast preset");
}

void TestOutOfRangeClamping() {
    const std::string crazyJson = R"({
      "globalEnabled": true,
      "defaultParams": {
        "preset": "custom",
        "inputGainDb": 999.0,
        "highPassHz": -50.0,
        "clarityGainDb": 50.0,
        "limiterCeilingDbfs": 10.0,
        "maxBoostDb": 500.0
      }
    })";
    AppSettings s;
    Check(DeserializeSettings(crazyJson, s), "Out-of-range JSON should parse and clamp");
    Check(s.defaultParams.inputGainDb <= 12.0f, "inputGainDb clamped");
    Check(s.defaultParams.highPassHz >= 40.0f, "highPassHz clamped");
    Check(s.defaultParams.clarityGainDb <= 8.0f, "clarityGainDb clamped");
    Check(s.defaultParams.limiterCeilingDbfs <= -0.3f, "limiterCeilingDbfs clamped");
    Check(s.defaultParams.maxBoostDb <= 18.0f, "maxBoostDb clamped");
}

void TestSettingsStoreAtomicAndCorruptRecovery() {
    const auto tempDir = std::filesystem::temp_directory_path() / L"ts3ve_settings_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);

    {
        SettingsStore store(tempDir);
        auto loadRes = store.Load();
        Check(loadRes.ok && !loadRes.recoveredCorrupt, "Missing settings file should load defaults cleanly");

        AppSettings s = store.Snapshot();
        s.defaultParams = dsp::GetPresetParams(dsp::PresetId::AntiBoom);
        store.Replace(s);
        std::string saveErr;
        Check(store.Save(&saveErr), "Atomic save should succeed");
    }

    {
        SettingsStore store(tempDir);
        auto loadRes = store.Load();
        Check(loadRes.ok && !loadRes.recoveredCorrupt, "Saved settings file should reload cleanly");
        Check(store.Snapshot().defaultParams.preset == dsp::PresetId::AntiBoom, "Reloaded preset matches");

        // Corrupt the file and verify graceful recovery + backup creation.
        {
            std::ofstream corrupt(store.FilePath(), std::ios::binary | std::ios::trunc);
            corrupt << "{ not valid json !!!";
        }
        auto corruptRes = store.Load();
        Check(corruptRes.recoveredCorrupt, "Corrupt settings file must trigger recovery");
        Check(store.Snapshot().defaultParams.preset == dsp::PresetId::Natural, "Recovery resets to Natural preset");

        auto bakPath = store.FilePath();
        bakPath += L".corrupt.bak";
        Check(std::filesystem::exists(bakPath, ec), "Backup of corrupt file must be preserved");
    }

    std::filesystem::remove_all(tempDir, ec);
}

} // namespace

int main() {
    TestRoundTripAndUidResolution();
    TestOutOfRangeClamping();
    TestSettingsStoreAtomicAndCorruptRecovery();

    if (g_failures == 0) {
        std::printf("ALL SETTINGS TESTS PASSED.\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "%d SETTINGS TEST(S) FAILED.\n", g_failures);
    return EXIT_FAILURE;
}
