#include "common/Logger.h"

#include "common/Win32Helpers.h"

#include <Windows.h>

#include <cstdio>
#include <system_error>

namespace ts3ve {

namespace {
constexpr std::uintmax_t kMaxLogBytes = 512 * 1024;
}

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

void Logger::Initialize(const std::filesystem::path& dataDir) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
        return;
    }
    if (!win32::EnsureDirectoryExists(dataDir)) {
        return;
    }
    logPath_ = dataDir / L"ts3ve.log";
    RotateIfNeededLocked();
    stream_.open(logPath_, std::ios::out | std::ios::app | std::ios::binary);
    initialized_ = stream_.is_open();
}

void Logger::Shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }
    initialized_ = false;
}

void Logger::Info(std::string_view tag, std::string_view message) {
    Write("INFO", tag, message);
}

void Logger::Warn(std::string_view tag, std::string_view message) {
    Write("WARN", tag, message);
}

void Logger::Error(std::string_view tag, std::string_view message) {
    Write("ERROR", tag, message);
}

void Logger::RotateIfNeededLocked() {
    std::error_code ec;
    if (!std::filesystem::exists(logPath_, ec)) {
        return;
    }
    const auto size = std::filesystem::file_size(logPath_, ec);
    if (ec || size < kMaxLogBytes) {
        return;
    }
    auto bakPath = logPath_;
    bakPath += L".1";
    std::filesystem::remove(bakPath, ec);
    std::filesystem::rename(logPath_, bakPath, ec);
}

void Logger::Write(const char* level, std::string_view tag, std::string_view message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_ || !stream_.is_open()) {
        return;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char header[96];
    std::snprintf(header, sizeof(header),
                  "%04u-%02u-%02u %02u:%02u:%02u.%03u [%s] ",
                  st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                  level);

    stream_ << header << '[' << tag << "] " << message << "\r\n";
    stream_.flush();
}

} // namespace ts3ve
