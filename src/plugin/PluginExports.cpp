#include "common/Logger.h"
#include "common/Strings.h"
#include "plugin/PluginLifecycle.h"

#include <teamspeak/public_definitions.h>
#include <plugin_definitions.h>
#include <ts3_functions.h>
#include <plugin.h>

#include <Windows.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

struct PluginMenuItem* CreateMenuItem(enum PluginMenuType type, int id, const char* text) {
    auto* item = static_cast<struct PluginMenuItem*>(std::malloc(sizeof(struct PluginMenuItem)));
    if (!item) {
        return nullptr;
    }
    item->type = type;
    item->id = id;
    std::strncpy(item->text, text, PLUGIN_MENU_BUFSZ - 1);
    item->text[PLUGIN_MENU_BUFSZ - 1] = '\0';
    item->icon[0] = '\0';
    return item;
}

template <typename Fn>
void SafeCall(const char* name, Fn&& fn) {
    try {
        fn();
    } catch (...) {
        ts3ve::Logger::Instance().Error("ABI", std::string("Unhandled exception trapped in ") + name);
    }
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        ts3ve::plugin::SetModuleInstance(hinstDLL);
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}

extern "C" {

PLUGINS_EXPORTDLL const char* ts3plugin_name() {
    return ts3ve::strings::kPluginName;
}

PLUGINS_EXPORTDLL const char* ts3plugin_version() {
#ifdef TS3VE_VERSION_STRING
    return TS3VE_VERSION_STRING;
#else
    return "1.0.0";
#endif
}

PLUGINS_EXPORTDLL int ts3plugin_apiVersion() {
    return ts3ve::plugin::kPluginApiVersion;
}

PLUGINS_EXPORTDLL const char* ts3plugin_author() {
    return ts3ve::strings::kPluginAuthor;
}

PLUGINS_EXPORTDLL const char* ts3plugin_description() {
    return ts3ve::strings::kPluginDescription;
}

PLUGINS_EXPORTDLL void ts3plugin_setFunctionPointers(const struct TS3Functions funcs) {
    SafeCall("ts3plugin_setFunctionPointers", [&]() {
        ts3ve::plugin::SetFunctionPointers(funcs);
    });
}

PLUGINS_EXPORTDLL int ts3plugin_init() {
    try {
        return ts3ve::plugin::Initialize();
    } catch (...) {
        return 1;
    }
}

PLUGINS_EXPORTDLL void ts3plugin_shutdown() {
    SafeCall("ts3plugin_shutdown", []() {
        ts3ve::plugin::Shutdown();
    });
}

PLUGINS_EXPORTDLL int ts3plugin_offersConfigure() {
    return PLUGIN_OFFERS_CONFIGURE_QT_THREAD;
}

PLUGINS_EXPORTDLL void ts3plugin_configure(void*, void*) {
    SafeCall("ts3plugin_configure", []() {
        ts3ve::plugin::OpenSettings();
    });
}

PLUGINS_EXPORTDLL void ts3plugin_registerPluginID(const char* id) {
    SafeCall("ts3plugin_registerPluginID", [&]() {
        ts3ve::plugin::RegisterPluginId(id);
    });
}

PLUGINS_EXPORTDLL void ts3plugin_freeMemory(void* data) {
    std::free(data);
}

PLUGINS_EXPORTDLL int ts3plugin_requestAutoload() {
    return 0;
}

PLUGINS_EXPORTDLL void ts3plugin_initMenus(struct PluginMenuItem*** menuItems, char** menuIcon) {
    SafeCall("ts3plugin_initMenus", [&]() {
        if (!menuItems) {
            return;
        }
        constexpr std::size_t kCount = 5;
        auto** items = static_cast<struct PluginMenuItem**>(
            std::malloc(sizeof(struct PluginMenuItem*) * (kCount + 1)));
        if (!items) {
            *menuItems = nullptr;
            if (menuIcon) *menuIcon = nullptr;
            return;
        }
        items[0] = CreateMenuItem(PLUGIN_MENU_TYPE_GLOBAL, ts3ve::plugin::kMenuOpenSettings, ts3ve::strings::kMenuOpenSettings);
        items[1] = CreateMenuItem(PLUGIN_MENU_TYPE_GLOBAL, ts3ve::plugin::kMenuToggleBypass, ts3ve::strings::kMenuToggleBypass);
        items[2] = CreateMenuItem(PLUGIN_MENU_TYPE_GLOBAL, ts3ve::plugin::kMenuToggleMyMic,  ts3ve::strings::kMenuToggleMyMic);
        items[3] = CreateMenuItem(PLUGIN_MENU_TYPE_CLIENT, ts3ve::plugin::kMenuClientEdit,   ts3ve::strings::kMenuClientEdit);
        items[4] = CreateMenuItem(PLUGIN_MENU_TYPE_CLIENT, ts3ve::plugin::kMenuClientReset,  ts3ve::strings::kMenuClientReset);
        items[kCount] = nullptr;

        for (std::size_t i = 0; i < kCount; ++i) {
            if (!items[i]) {
                for (std::size_t j = 0; j < kCount; ++j) {
                    std::free(items[j]);
                }
                std::free(items);
                *menuItems = nullptr;
                if (menuIcon) {
                    *menuIcon = nullptr;
                }
                return;
            }
        }

        *menuItems = items;
        if (menuIcon) {
            *menuIcon = nullptr;
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onMenuItemEvent(uint64 serverConnectionHandlerID,
                                                 enum PluginMenuType type,
                                                 int menuItemID,
                                                 uint64 selectedItemID) {
    SafeCall("ts3plugin_onMenuItemEvent", [&]() {
        ts3ve::plugin::HandleMenuItem(static_cast<int>(type), menuItemID, selectedItemID, serverConnectionHandlerID);
    });
}

PLUGINS_EXPORTDLL void ts3plugin_currentServerConnectionChanged(uint64 serverConnectionHandlerID) {
    SafeCall("ts3plugin_currentServerConnectionChanged", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleServerChanged(serverConnectionHandlerID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onConnectStatusChangeEvent(uint64 serverConnectionHandlerID,
                                                            int newStatus,
                                                            unsigned int) {
    SafeCall("ts3plugin_onConnectStatusChangeEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleConnectStatusChanged(serverConnectionHandlerID, newStatus);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveEvent(uint64 serverConnectionHandlerID,
                                                   anyID clientID,
                                                   uint64,
                                                   uint64,
                                                   int,
                                                   const char*) {
    SafeCall("ts3plugin_onClientMoveEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleClientMoved(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveSubscriptionEvent(uint64 serverConnectionHandlerID,
                                                               anyID clientID,
                                                               uint64,
                                                               uint64,
                                                               int) {
    SafeCall("ts3plugin_onClientMoveSubscriptionEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleClientMoved(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveMovedEvent(uint64 serverConnectionHandlerID,
                                                        anyID clientID,
                                                        uint64,
                                                        uint64,
                                                        int,
                                                        anyID,
                                                        const char*,
                                                        const char*,
                                                        const char*) {
    SafeCall("ts3plugin_onClientMoveMovedEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleClientMoved(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveTimeoutEvent(uint64 serverConnectionHandlerID,
                                                          anyID clientID,
                                                          uint64,
                                                          uint64,
                                                          int,
                                                          const char*) {
    SafeCall("ts3plugin_onClientMoveTimeoutEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleClientMoved(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientKickFromChannelEvent(uint64 serverConnectionHandlerID,
                                                              anyID clientID,
                                                              uint64,
                                                              uint64,
                                                              int,
                                                              anyID,
                                                              const char*,
                                                              const char*,
                                                              const char*) {
    SafeCall("ts3plugin_onClientKickFromChannelEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleClientMoved(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientKickFromServerEvent(uint64 serverConnectionHandlerID,
                                                             anyID clientID,
                                                             uint64,
                                                             uint64,
                                                             int,
                                                             anyID,
                                                             const char*,
                                                             const char*,
                                                             const char*) {
    SafeCall("ts3plugin_onClientKickFromServerEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleClientMoved(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientBanFromServerEvent(uint64 serverConnectionHandlerID,
                                                            anyID clientID,
                                                            uint64,
                                                            uint64,
                                                            int,
                                                            anyID,
                                                            const char*,
                                                            const char*,
                                                            uint64,
                                                            const char*) {
    SafeCall("ts3plugin_onClientBanFromServerEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleClientMoved(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onServerStopEvent(uint64 serverConnectionHandlerID, const char*) {
    SafeCall("ts3plugin_onServerStopEvent", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleServerStop(serverConnectionHandlerID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientDisplayNameChanged(uint64 serverConnectionHandlerID,
                                                            anyID clientID,
                                                            const char* displayName,
                                                            const char* uniqueClientIdentifier) {
    SafeCall("ts3plugin_onClientDisplayNameChanged", [&]() {
        if (auto ctx = ts3ve::plugin::AcquireContext()) {
            ctx->registry.HandleDisplayNameChanged(serverConnectionHandlerID, clientID, displayName, uniqueClientIdentifier);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onTalkStatusChangeEvent(uint64 serverConnectionHandlerID,
                                                         int status,
                                                         int,
                                                         anyID clientID) {
    SafeCall("ts3plugin_onTalkStatusChangeEvent", [&]() {
        if (status == STATUS_TALKING) {
            if (auto ctx = ts3ve::plugin::AcquireContext()) {
                ctx->registry.EnsureClientBound(serverConnectionHandlerID, clientID);
            }
        }
    });
}

// High-frequency real-time audio callback (48 kHz, 16-bit PCM).
// Strictly noexcept, zero heap allocation, zero locks, zero TS3 API calls.
PLUGINS_EXPORTDLL void ts3plugin_onEditPlaybackVoiceDataEvent(uint64 serverConnectionHandlerID,
                                                              anyID clientID,
                                                              short* samples,
                                                              int sampleCount,
                                                              int channels) {
    ts3ve::plugin::ProcessIncomingAudio(
        serverConnectionHandlerID,
        clientID,
        reinterpret_cast<std::int16_t*>(samples),
        sampleCount,
        channels);
}

// High-frequency outgoing microphone capture callback (48 kHz, 16-bit PCM).
// Runs after TeamSpeak's built-in capture preprocessors; sets bit 0 (*edited |= 1)
// when outgoing enhancement modifies the buffer while preserving bit 1 (transmit flag).
PLUGINS_EXPORTDLL void ts3plugin_onEditCapturedVoiceDataEvent(uint64 serverConnectionHandlerID,
                                                              short* samples,
                                                              int sampleCount,
                                                              int channels,
                                                              int* edited) {
    ts3ve::plugin::ProcessOutgoingAudio(
        serverConnectionHandlerID,
        reinterpret_cast<std::int16_t*>(samples),
        sampleCount,
        channels,
        edited);
}

} // extern "C"
