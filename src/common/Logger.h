#pragma once

#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>

namespace ts3ve {

// Thread-safe rotating file logger for control/UI threads only.
// Never call Logger from the TeamSpeak audio thread.
class Logger {
public:
    static Logger& Instance();

    void Initialize(const std::filesystem::path& dataDir);
    void Shutdown();

    void Info(std::string_view tag, std::string_view message);
    void Warn(std::string_view tag, std::string_view message);
    void Error(std::string_view tag, std::string_view message);

private:
    Logger() = default;
    void Write(const char* level, std::string_view tag, std::string_view message);
    void RotateIfNeededLocked();

    std::mutex mutex_;
    std::filesystem::path logPath_;
    std::ofstream stream_;
    bool initialized_ = false;
};

} // namespace ts3ve
