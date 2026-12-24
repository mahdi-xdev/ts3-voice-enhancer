#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace ts3ve::win32 {

std::filesystem::path GetAppDataDirectory();
bool EnsureDirectoryExists(const std::filesystem::path& dir);
bool ReadFileUtf8(const std::filesystem::path& path, std::string& outContent, std::string* outError = nullptr);
bool AtomicWriteFileUtf8(const std::filesystem::path& path, std::string_view content, std::string* outError = nullptr);
std::uint64_t GetMonotonicTickMs() noexcept;
unsigned int GetDpiForWindowSafe(void* hwnd) noexcept;

} // namespace ts3ve::win32
