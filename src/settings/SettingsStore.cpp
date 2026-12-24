#include "settings/SettingsStore.h"

#include "common/Win32Helpers.h"

#include <system_error>

namespace ts3ve::settings {

SettingsStore::SettingsStore(std::filesystem::path dataDir)
    : filePath_(std::move(dataDir) / L"settings.json"),
      settings_(MakeDefaultSettings()) {}

LoadResult SettingsStore::Load() {
    std::lock_guard<std::mutex> lock(mutex_);
    LoadResult res;

    std::error_code ec;
    if (!std::filesystem::exists(filePath_, ec)) {
        settings_ = MakeDefaultSettings();
        return res;
    }

    std::string content;
    std::string readErr;
    if (!win32::ReadFileUtf8(filePath_, content, &readErr)) {
        settings_ = MakeDefaultSettings();
        res.ok = false;
        res.errorMessage = readErr;
        return res;
    }

    AppSettings parsed;
    std::string parseErr;
    if (!DeserializeSettings(content, parsed, &parseErr)) {
        // Preserve corrupt file for user inspection before resetting to defaults.
        auto bakPath = filePath_;
        bakPath += L".corrupt.bak";
        std::filesystem::remove(bakPath, ec);
        std::filesystem::rename(filePath_, bakPath, ec);

        settings_ = MakeDefaultSettings();
        res.recoveredCorrupt = true;
        res.errorMessage = parseErr;
        return res;
    }

    settings_ = std::move(parsed);
    return res;
}

bool SettingsStore::Save(std::string* outError) const {
    std::string jsonText;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jsonText = SerializeSettings(settings_);
    }
    return win32::AtomicWriteFileUtf8(filePath_, jsonText, outError);
}

AppSettings SettingsStore::Snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return settings_;
}

void SettingsStore::Replace(AppSettings newSettings) {
    ValidateAndClamp(newSettings);
    std::lock_guard<std::mutex> lock(mutex_);
    settings_ = std::move(newSettings);
}

} // namespace ts3ve::settings
