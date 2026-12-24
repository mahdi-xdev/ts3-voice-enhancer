#include "common/Utf8.h"

#include <Windows.h>

namespace ts3ve::utf8 {

std::wstring ToWide(std::string_view input) {
    if (input.empty()) {
        return {};
    }
    const int srcLen = static_cast<int>(input.size());
    const int needed = MultiByteToWideChar(CP_UTF8, 0, input.data(), srcLen, nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, input.data(), srcLen, result.data(), needed);
    return result;
}

std::string ToUtf8(std::wstring_view input) {
    if (input.empty()) {
        return {};
    }
    const int srcLen = static_cast<int>(input.size());
    const int needed = WideCharToMultiByte(CP_UTF8, 0, input.data(), srcLen, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, input.data(), srcLen, result.data(), needed, nullptr, nullptr);
    return result;
}

std::wstring TruncateWide(std::wstring_view input, std::size_t maxChars) {
    if (input.size() <= maxChars || maxChars == 0) {
        return std::wstring(input);
    }
    if (maxChars == 1) {
        return L"\u2026";
    }
    std::wstring out(input.substr(0, maxChars - 1));
    out.push_back(L'\u2026');
    return out;
}

} // namespace ts3ve::utf8
