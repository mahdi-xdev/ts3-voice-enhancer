#pragma once

namespace ts3ve::strings {

inline constexpr const char* kPluginName = "TS3 Voice Enhancer";
inline constexpr const char* kPluginAuthor = "Mahdi Ebrahimi (mahdi-xdev)";
inline constexpr const char* kPluginDescription =
    "Strictly native C++17 studio voice clarity, FFT spectral denoise, leveling, de-esser, compressor & limiter for incoming users and outgoing mic (API 26).";

inline constexpr const char* kMenuOpenSettings = "Open Voice Enhancer...";
inline constexpr const char* kMenuToggleBypass = "Toggle Global A/B Bypass";
inline constexpr const char* kMenuToggleMyMic  = "Toggle My Mic Enhancer";
inline constexpr const char* kMenuClientEdit   = "Voice Enhancer: Configure User...";
inline constexpr const char* kMenuClientReset  = "Voice Enhancer: Reset User Profile";

inline constexpr const wchar_t* kWindowTitle = L"TS3 Voice Enhancer";
inline constexpr const wchar_t* kDataFolderName = L"ts3_voice_enhancer";

} // namespace ts3ve::strings
