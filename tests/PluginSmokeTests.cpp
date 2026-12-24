#include "plugin/PluginLifecycle.h"

#include <teamspeak/public_definitions.h>
#include <teamspeak/public_errors.h>
#include <teamspeak/public_rare_definitions.h>
#include <plugin_definitions.h>
#include <ts3_functions.h>

#include <Windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

char* DupTs3String(const char* s) {
    const std::size_t len = std::strlen(s);
    auto* copy = static_cast<char*>(std::malloc(len + 1));
    if (copy) {
        std::memcpy(copy, s, len + 1);
    }
    return copy;
}

unsigned int MockFreeMemory(void* ptr) {
    std::free(ptr);
    return ERROR_ok;
}

void MockLogMessage(const char*, enum LogLevel, const char*, uint64) {}

unsigned int MockGetClientLibVersion(char** result) {
    if (!result) return ERROR_parameter_invalid;
    *result = DupTs3String("3.6.2 [MockTest]");
    return ERROR_ok;
}

uint64 MockGetCurrentSchId() {
    return 1;
}

unsigned int MockGetSchList(uint64** result) {
    if (!result) return ERROR_parameter_invalid;
    auto* list = static_cast<uint64*>(std::malloc(sizeof(uint64) * 2));
    list[0] = 1;
    list[1] = 0;
    *result = list;
    return ERROR_ok;
}

unsigned int MockGetConnectionStatus(uint64 schId, int* result) {
    if (!result) return ERROR_parameter_invalid;
    *result = (schId == 1) ? STATUS_CONNECTION_ESTABLISHED : STATUS_DISCONNECTED;
    return ERROR_ok;
}

unsigned int MockGetClientId(uint64 schId, anyID* result) {
    if (!result || schId != 1) return ERROR_parameter_invalid;
    *result = 1; // local user is clientID 1
    return ERROR_ok;
}

unsigned int MockGetChannelOfClient(uint64 schId, anyID clientId, uint64* result) {
    if (!result || schId != 1 || clientId == 0) return ERROR_parameter_invalid;
    *result = 10; // channel 10
    return ERROR_ok;
}

unsigned int MockGetChannelClientList(uint64 schId, uint64 channelId, anyID** result) {
    if (!result || schId != 1 || channelId != 10) return ERROR_parameter_invalid;
    auto* list = static_cast<anyID*>(std::malloc(sizeof(anyID) * 3));
    list[0] = 1; // self
    list[1] = 7; // remote peer
    list[2] = 0;
    *result = list;
    return ERROR_ok;
}

unsigned int MockGetClientVarInt(uint64, anyID, size_t flag, int* result) {
    if (!result) return ERROR_parameter_invalid;
    if (flag == CLIENT_TYPE) {
        *result = 0; // normal voice user
        return ERROR_ok;
    }
    *result = 0;
    return ERROR_ok;
}

unsigned int MockGetClientVarString(uint64, anyID clientId, size_t flag, char** result) {
    if (!result) return ERROR_parameter_invalid;
    if (flag == CLIENT_UNIQUE_IDENTIFIER) {
        *result = DupTs3String(clientId == 7 ? "peerUidBase64==" : "selfUidBase64==");
        return ERROR_ok;
    }
    if (flag == CLIENT_NICKNAME) {
        *result = DupTs3String(clientId == 7 ? "RemoteSpeaker" : "LocalSelf");
        return ERROR_ok;
    }
    *result = DupTs3String("");
    return ERROR_ok;
}

unsigned int MockGetChannelVarString(uint64, uint64, size_t flag, char** result) {
    if (!result) return ERROR_parameter_invalid;
    *result = DupTs3String(flag == CHANNEL_NAME ? "Studio Lounge" : "");
    return ERROR_ok;
}

unsigned int MockGetServerVarString(uint64, size_t flag, char** result) {
    if (!result) return ERROR_parameter_invalid;
    *result = DupTs3String(flag == VIRTUALSERVER_NAME ? "Mahdi Native Test Server" : "");
    return ERROR_ok;
}

unsigned int MockLogMessageRet(const char* msg, enum LogLevel sev, const char* ch, uint64 id) {
    MockLogMessage(msg, sev, ch, id);
    return ERROR_ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: ts3ve_plugin_smoke_tests <path-to-ts3_voice_enhancer.dll>\n");
        return EXIT_FAILURE;
    }

    const auto tempDir = std::filesystem::temp_directory_path() / L"ts3ve_plugin_smoke_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);
    SetEnvironmentVariableW(L"TS3VE_DATA_DIR", tempDir.wstring().c_str());

    const int wlen = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
    std::wstring dllWide(static_cast<std::size_t>(wlen > 0 ? wlen : 1), L'\0');
    if (wlen > 0) {
        MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, dllWide.data(), wlen);
    }
    HMODULE mod = LoadLibraryW(dllWide.c_str());
    Check(mod != nullptr, "ts3_voice_enhancer.dll must load via LoadLibraryW");
    if (!mod) {
        return EXIT_FAILURE;
    }

    using StrFn = const char* (*)();
    using IntFn = int (*)();
    using VoidFn = void (*)();
    using SetFuncsFn = void (*)(struct TS3Functions);
    using RegIdFn = void (*)(const char*);
    using InitMenusFn = void (*)(struct PluginMenuItem***, char**);
    using FreeMemFn = void (*)(void*);
    using MenuEventFn = void (*)(uint64, enum PluginMenuType, int, uint64);
    using PlaybackFn = void (*)(uint64, anyID, short*, int, int);
    using CaptureFn = void (*)(uint64, short*, int, int, int*);
    using DisplayNameFn = void (*)(uint64, anyID, const char*, const char*);

    auto fnName       = reinterpret_cast<StrFn>(GetProcAddress(mod, "ts3plugin_name"));
    auto fnVersion    = reinterpret_cast<StrFn>(GetProcAddress(mod, "ts3plugin_version"));
    auto fnApiVer     = reinterpret_cast<IntFn>(GetProcAddress(mod, "ts3plugin_apiVersion"));
    auto fnSetFuncs   = reinterpret_cast<SetFuncsFn>(GetProcAddress(mod, "ts3plugin_setFunctionPointers"));
    auto fnRegId      = reinterpret_cast<RegIdFn>(GetProcAddress(mod, "ts3plugin_registerPluginID"));
    auto fnInit       = reinterpret_cast<IntFn>(GetProcAddress(mod, "ts3plugin_init"));
    auto fnShutdown   = reinterpret_cast<VoidFn>(GetProcAddress(mod, "ts3plugin_shutdown"));
    auto fnInitMenus  = reinterpret_cast<InitMenusFn>(GetProcAddress(mod, "ts3plugin_initMenus"));
    auto fnFreeMem    = reinterpret_cast<FreeMemFn>(GetProcAddress(mod, "ts3plugin_freeMemory"));
    auto fnMenuEvent  = reinterpret_cast<MenuEventFn>(GetProcAddress(mod, "ts3plugin_onMenuItemEvent"));
    auto fnPlayback   = reinterpret_cast<PlaybackFn>(GetProcAddress(mod, "ts3plugin_onEditPlaybackVoiceDataEvent"));
    auto fnCapture    = reinterpret_cast<CaptureFn>(GetProcAddress(mod, "ts3plugin_onEditCapturedVoiceDataEvent"));
    auto fnDispName   = reinterpret_cast<DisplayNameFn>(GetProcAddress(mod, "ts3plugin_onClientDisplayNameChanged"));

    Check(fnName && fnVersion && fnApiVer && fnSetFuncs && fnRegId && fnInit && fnShutdown
          && fnInitMenus && fnFreeMem && fnMenuEvent && fnPlayback && fnCapture && fnDispName,
          "All required TeamSpeak 3 ABI entry points must be exported");

    Check(fnApiVer() == 26, "ts3plugin_apiVersion must equal 26");
    Check(std::string(fnName()) == "TS3 Voice Enhancer", "ts3plugin_name must match");
    Check(std::string(fnVersion()) == "1.1.0", "ts3plugin_version must match 1.1.0");

    // Verify menu allocation & cleanup via ts3plugin_freeMemory.
    struct PluginMenuItem** menus = nullptr;
    char* menuIcon = nullptr;
    fnInitMenus(&menus, &menuIcon);
    Check(menus != nullptr, "ts3plugin_initMenus must allocate menu array");
    if (menus) {
        std::size_t count = 0;
        while (menus[count] != nullptr) {
            fnFreeMem(menus[count]);
            ++count;
        }
        fnFreeMem(menus);
        Check(count == 5, "ts3plugin_initMenus must register 5 menu items");
    }

    // Wire mock TS3Functions and initialize full plugin lifecycle + Win32 UI thread.
    TS3Functions funcs{};
    funcs.freeMemory = &MockFreeMemory;
    funcs.logMessage = &MockLogMessageRet;
    funcs.getClientLibVersion = &MockGetClientLibVersion;
    funcs.getCurrentServerConnectionHandlerID = &MockGetCurrentSchId;
    funcs.getServerConnectionHandlerList = &MockGetSchList;
    funcs.getConnectionStatus = &MockGetConnectionStatus;
    funcs.getClientID = &MockGetClientId;
    funcs.getChannelOfClient = &MockGetChannelOfClient;
    funcs.getChannelClientList = &MockGetChannelClientList;
    funcs.getClientVariableAsInt = &MockGetClientVarInt;
    funcs.getClientVariableAsString = &MockGetClientVarString;
    funcs.getChannelVariableAsString = &MockGetChannelVarString;
    funcs.getServerVariableAsString = &MockGetServerVarString;

    fnSetFuncs(funcs);
    fnRegId("smoke-test-plugin-id");
    Check(fnInit() == 0, "ts3plugin_init must succeed with Win32 UI thread and mock TS3 server");

    // Stream incoming audio for bound remote peer (clientID = 7).
    std::vector<short> origVoice(960);
    for (int i = 0; i < 960; ++i) {
        origVoice[static_cast<std::size_t>(i)] =
            static_cast<short>(6000.0f * std::sin(2.0f * 3.14159265f * 320.0f * static_cast<float>(i) / 48000.0f));
    }
    auto playBuf = origVoice;
    for (int pkt = 0; pkt < 25; ++pkt) {
        playBuf = origVoice;
        fnPlayback(1, 7, playBuf.data(), 960, 1);
    }
    Check(playBuf != origVoice, "Incoming playback hook must actively enhance bound channel peer audio");

    // Outgoing capture hook starts disabled by default (edited bitmask must remain unchanged).
    auto capBuf = origVoice;
    int edited = 2; // bit 1 (0x2) = TeamSpeak marked this frame for transmission
    fnCapture(1, capBuf.data(), 960, 1, &edited);
    Check(edited == 2, "Outgoing mic capture must preserve edited=2 (send, unmodified) while disabled");
    Check(capBuf == origVoice, "Outgoing mic capture must leave PCM samples untouched while disabled");

    // Enable outgoing mic via menu item event (kMenuToggleMyMic = 5) and verify bitmask contract:
    //   - bit 0 (0x1) MUST be set (samples modified)
    //   - bit 1 (0x2) MUST be preserved (2 -> 3 when transmitting, 0 -> 1 when silent)
    fnMenuEvent(1, PLUGIN_MENU_TYPE_GLOBAL, ts3ve::plugin::kMenuToggleMyMic, 0);
    edited = 2;
    fnCapture(1, capBuf.data(), 960, 1, &edited);
    Check(edited == 3, "Outgoing mic capture must set bit 0 AND preserve bit 1 (2 -> 3) when transmitting");

    edited = 0;
    fnCapture(1, capBuf.data(), 960, 1, &edited);
    Check(edited == 1, "Outgoing mic capture must set bit 0 without forcing transmit bit (0 -> 1) when silent");

    // Exercise live display-name/UID update event.
    fnDispName(1, 7, "RemoteSpeakerRenamed", "peerUidBase64==");

    // Clean shutdown (exercises audio drain, settings save, and PostMessageW(kMsgQuitLoop) UI thread join).
    fnShutdown();
    FreeLibrary(mod);

    Check(std::filesystem::exists(tempDir / L"settings.json", ec), "Shutdown must persist settings.json");
    Check(std::filesystem::exists(tempDir / L"ts3ve.log", ec), "Plugin must write ts3ve.log diagnostic log");

    SetEnvironmentVariableW(L"TS3VE_DATA_DIR", nullptr);
    std::filesystem::remove_all(tempDir, ec);

    if (g_failures == 0) {
        std::printf("ALL PLUGIN SMOKE TESTS PASSED.\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "%d PLUGIN SMOKE TEST(S) FAILED.\n", g_failures);
    return EXIT_FAILURE;
}
