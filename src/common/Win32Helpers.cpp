#include "common/Win32Helpers.h"

#include "common/Strings.h"

#include <Windows.h>
#include <ShlObj.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>

namespace ts3ve::win32 {

std::filesystem::path GetAppDataDirectory() {
    const DWORD needed = GetEnvironmentVariableW(L"TS3VE_DATA_DIR", nullptr, 0);
    if (needed > 1) {
        std::wstring overridePath(static_cast<std::size_t>(needed), L'\0');
        const DWORD copied = GetEnvironmentVariableW(L"TS3VE_DATA_DIR", overridePath.data(), needed);
        if (copied > 0 && copied < needed) {
            overridePath.resize(static_cast<std::size_t>(copied));
            return std::filesystem::path(overridePath);
        }
    }

    PWSTR appDataPath = nullptr;
    std::filesystem::path base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)) && appDataPath) {
        base = appDataPath;
        CoTaskMemFree(appDataPath);
    } else {
        base = std::filesystem::temp_directory_path();
    }
    return base / L"TS3Client" / L"plugins" / strings::kDataFolderName;
}

bool EnsureDirectoryExists(const std::filesystem::path& dir) {
    if (dir.empty()) {
        return false;
    }
    std::error_code ec;
    if (std::filesystem::exists(dir, ec)) {
        return std::filesystem::is_directory(dir, ec);
    }
    return std::filesystem::create_directories(dir, ec) || std::filesystem::is_directory(dir, ec);
}

bool ReadFileUtf8(const std::filesystem::path& path, std::string& outContent, std::string* outError) {
    outContent.clear();
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        if (outError) {
            *outError = "Failed to open file for reading.";
        }
        return false;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    if (!file.good() && !file.eof()) {
        if (outError) {
            *outError = "Error while reading file contents.";
        }
        return false;
    }
    outContent = ss.str();
    return true;
}

bool AtomicWriteFileUtf8(const std::filesystem::path& path, std::string_view content, std::string* outError) {
    const auto parent = path.parent_path();
    if (!parent.empty() && !EnsureDirectoryExists(parent)) {
        if (outError) {
            *outError = "Failed to create settings directory.";
        }
        return false;
    }

    auto tempPath = path;
    tempPath += L".tmp";

    HANDLE hFile = CreateFileW(tempPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        if (outError) {
            *outError = "Failed to create temporary file.";
        }
        return false;
    }

    std::size_t writtenTotal = 0;
    bool writeOk = true;
    while (writtenTotal < content.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(content.size() - writtenTotal, 65536));
        DWORD written = 0;
        if (!WriteFile(hFile, content.data() + writtenTotal, chunk, &written, nullptr) || written != chunk) {
            writeOk = false;
            break;
        }
        writtenTotal += written;
    }

    if (writeOk) {
        FlushFileBuffers(hFile);
    }
    CloseHandle(hFile);

    if (!writeOk) {
        DeleteFileW(tempPath.c_str());
        if (outError) {
            *outError = "Failed to write temporary file.";
        }
        return false;
    }

    if (!MoveFileExW(tempPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tempPath.c_str());
        if (outError) {
            *outError = "Failed to atomically replace target file.";
        }
        return false;
    }

    return true;
}

std::uint64_t GetMonotonicTickMs() noexcept {
    return static_cast<std::uint64_t>(GetTickCount64());
}

unsigned int GetDpiForWindowSafe(void* hwnd) noexcept {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static GetDpiForWindowFn fn = []() -> GetDpiForWindowFn {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (!user32) {
            return nullptr;
        }
        return reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
    }();

    if (fn && hwnd) {
        const UINT dpi = fn(static_cast<HWND>(hwnd));
        if (dpi > 0) {
            return dpi;
        }
    }

    HDC hdc = GetDC(static_cast<HWND>(hwnd));
    unsigned int dpi = 96;
    if (hdc) {
        dpi = static_cast<unsigned int>(GetDeviceCaps(hdc, LOGPIXELSX));
        ReleaseDC(static_cast<HWND>(hwnd), hdc);
    }
    return dpi > 0 ? dpi : 96u;
}

} // namespace ts3ve::win32
