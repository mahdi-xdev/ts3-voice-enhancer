#pragma once

#include <string>
#include <string_view>

namespace ts3ve::utf8 {

std::wstring ToWide(std::string_view input);
std::string ToUtf8(std::wstring_view input);
std::wstring TruncateWide(std::wstring_view input, std::size_t maxChars);

} // namespace ts3ve::utf8
