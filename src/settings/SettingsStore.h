#pragma once

#include "settings/Settings.h"

#include <filesystem>
#include <mutex>
#include <string>

namespace ts3ve::settings {

struct LoadResult {
    bool ok = true;
    bool recoveredCorrupt = false;
    std::string errorMessage;
};

class SettingsStore {
public:
    explicit SettingsStore(std::filesystem::path dataDir);

    LoadResult Load();
    bool Save(std::string* outError = nullptr) const;

    AppSettings Snapshot() const;
    void Replace(AppSettings newSettings);

    const std::filesystem::path& FilePath() const noexcept { return filePath_; }

private:
    std::filesystem::path filePath_;
    mutable std::mutex mutex_;
    AppSettings settings_;
};

} // namespace ts3ve::settings
