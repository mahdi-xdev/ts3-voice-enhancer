#include "plugin/PluginLifecycle.h"

#include "common/Logger.h"
#include "common/Strings.h"
#include "common/Win32Helpers.h"

#include <atomic>
#include <mutex>
#include <thread>

namespace ts3ve::plugin {

namespace {

std::mutex g_lifecycleMutex;
HINSTANCE g_moduleInstance = nullptr;
TS3Functions g_pendingFuncs{};
bool g_hasFuncs = false;
std::string g_pendingPluginId;
std::shared_ptr<PluginContext> g_context;

// Lock-free shutdown drain for the TeamSpeak audio thread.
std::atomic<dsp::StreamPool*> g_audioPool{nullptr};
std::atomic<std::int64_t> g_audioInFlight{0};

const char* GetPluginVersion() noexcept {
#ifdef TS3VE_VERSION_STRING
    return TS3VE_VERSION_STRING;
#else
    return "1.0.0";
#endif
}

} // namespace

void SetModuleInstance(HINSTANCE instance) {
    g_moduleInstance = instance;
}

void SetFunctionPointers(const TS3Functions& funcs) {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    g_pendingFuncs = funcs;
    g_hasFuncs = true;
    if (g_context) {
        g_context->api.SetFunctions(funcs);
    }
}

void RegisterPluginId(const char* id) {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    g_pendingPluginId = id ? std::string(id) : std::string();
    if (g_context) {
        g_context->pluginId = g_pendingPluginId;
    }
}

int Initialize() {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    if (g_context) {
        return 0;
    }
    if (!g_hasFuncs) {
        return 1;
    }

    const auto dataDir = win32::GetAppDataDirectory();
    Logger::Instance().Initialize(dataDir);
    Logger::Instance().Info("Lifecycle",
        std::string("Initializing ") + strings::kPluginName + " v" + GetPluginVersion()
        + " (Plugin API " + std::to_string(kPluginApiVersion) + ")");

    auto ctx = std::make_shared<PluginContext>(dataDir);
    ctx->moduleInstance = g_moduleInstance;
    ctx->pluginId = g_pendingPluginId;
    ctx->api.SetFunctions(g_pendingFuncs);

    if (!ctx->api.IsReady()) {
        Logger::Instance().Error("Lifecycle", "TS3Functions table is missing required entry points.");
        ctx->api.LogToTeamSpeak(TsLogLevel::Error, "TS3 Voice Enhancer failed: incomplete TS3Functions table.");
        Logger::Instance().Shutdown();
        return 1;
    }

    ctx->clientLibVersion = ctx->api.GetClientLibVersion();
    Logger::Instance().Info("Lifecycle", "TeamSpeak ClientLib version: " + ctx->clientLibVersion);

    const auto loadRes = ctx->settingsStore.Load();
    if (loadRes.recoveredCorrupt) {
        Logger::Instance().Warn("Lifecycle", "Recovered from malformed settings.json: " + loadRes.errorMessage);
    } else if (!loadRes.ok) {
        Logger::Instance().Warn("Lifecycle", "Failed to read settings.json: " + loadRes.errorMessage);
    }

    // Apply loaded global & outgoing state right away.
    const auto initialSettings = ctx->settingsStore.Snapshot();
    ctx->streamPool.SetGlobalState(initialSettings.globalEnabled, initialSettings.globalBypass);
    ctx->streamPool.SetOutgoingParams(initialSettings.outgoingParams);

    UiThread* uiPtr = &ctx->uiThread;
    ctx->registry.SetNotifyCallback([uiPtr]() {
        uiPtr->PostNotifyStateChanged();
    });

    ctx->registry.RebuildAll();

    if (!ctx->uiThread.Start(g_moduleInstance)) {
        Logger::Instance().Error("Lifecycle", "Failed to start UI thread.");
        ctx->api.LogToTeamSpeak(TsLogLevel::Error, "TS3 Voice Enhancer failed to start UI thread.");
        ctx->registry.SetNotifyCallback(nullptr);
        Logger::Instance().Shutdown();
        return 1;
    }

    // Publish StreamPool pointer to the audio thread after everything is ready.
    g_audioPool.store(&ctx->streamPool, std::memory_order_release);

    g_context = std::move(ctx);
    g_context->api.LogToTeamSpeak(TsLogLevel::Info, "TS3 Voice Enhancer initialized (v1.1.0: Studio Incoming + Outgoing DSP).");
    return 0;
}

void Shutdown() {
    std::shared_ptr<PluginContext> local;
    {
        std::lock_guard<std::mutex> lock(g_lifecycleMutex);
        if (!g_context) {
            return;
        }
        local = std::move(g_context);
    }

    Logger::Instance().Info("Lifecycle", "Shutting down TS3 Voice Enhancer.");

    // Detach audio thread first and wait for any in-flight callback to drain.
    g_audioPool.store(nullptr, std::memory_order_release);
    while (g_audioInFlight.load(std::memory_order_acquire) > 0) {
        std::this_thread::yield();
    }

    local->registry.SetNotifyCallback(nullptr);
    local->uiThread.Stop();

    std::string saveErr;
    if (!local->registry.SaveNow(&saveErr)) {
        Logger::Instance().Warn("Lifecycle", "Failed to save settings on shutdown: " + saveErr);
    }

    local->registry.ClearAll();
    local->api.LogToTeamSpeak(TsLogLevel::Info, "TS3 Voice Enhancer shut down.");
    local.reset();
    Logger::Instance().Shutdown();
}

void OpenSettings(const std::string& focusUid) {
    if (auto ctx = AcquireContext()) {
        ctx->uiThread.PostOpenSettings(focusUid);
    }
}

void HandleMenuItem(int menuType, int menuItemId, std::uint64_t selectedItemId, std::uint64_t schId) {
    auto ctx = AcquireContext();
    if (!ctx) {
        return;
    }

    if (menuType == PLUGIN_MENU_TYPE_GLOBAL) {
        switch (menuItemId) {
            case kMenuOpenSettings:
                ctx->uiThread.PostOpenSettings({});
                break;
            case kMenuToggleBypass:
                ctx->registry.ToggleGlobalBypass();
                break;
            case kMenuToggleMyMic:
                ctx->registry.ToggleOutgoingEnabled();
                break;
            default:
                break;
        }
    } else if (menuType == PLUGIN_MENU_TYPE_CLIENT) {
        std::string uid;
        std::string nickname;
        const auto cid = static_cast<anyID>(selectedItemId);
        if (!ctx->registry.LookupClientUid(schId, cid, uid, nickname)) {
            return;
        }
        switch (menuItemId) {
            case kMenuClientEdit:
                ctx->uiThread.PostOpenSettings(uid);
                break;
            case kMenuClientReset:
                ctx->registry.ResetUserProfile(uid, true);
                break;
            default:
                break;
        }
    }
}

void ProcessIncomingAudio(std::uint64_t schId,
                          anyID clientId,
                          std::int16_t* samples,
                          int sampleCount,
                          int channels) noexcept {
    g_audioInFlight.fetch_add(1, std::memory_order_acq_rel);
    if (auto* pool = g_audioPool.load(std::memory_order_acquire)) {
        pool->ProcessPlaybackPcm16(schId, clientId, samples, sampleCount, channels, win32::GetMonotonicTickMs());
    }
    g_audioInFlight.fetch_sub(1, std::memory_order_release);
}

void ProcessOutgoingAudio(std::uint64_t schId,
                          std::int16_t* samples,
                          int sampleCount,
                          int channels,
                          int* edited) noexcept {
    (void)schId;
    g_audioInFlight.fetch_add(1, std::memory_order_acq_rel);
    if (auto* pool = g_audioPool.load(std::memory_order_acquire)) {
        if (pool->ProcessOutgoingPcm16(samples, sampleCount, channels, win32::GetMonotonicTickMs())) {
            // TeamSpeak's `edited` parameter is a bitmask:
            //   bit 0 (0x1) = samples buffer was modified by plugin
            //   bit 1 (0x2) = packet is scheduled to be transmitted (clearing it mutes the mic!)
            if (edited) {
                *edited |= 1;
            }
        }
    }
    g_audioInFlight.fetch_sub(1, std::memory_order_release);
}

std::shared_ptr<PluginContext> AcquireContext() {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    return g_context;
}

} // namespace ts3ve::plugin
