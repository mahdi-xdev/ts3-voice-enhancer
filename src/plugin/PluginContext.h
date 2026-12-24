#pragma once

#include "dsp/StreamPool.h"
#include "plugin/ClientRegistry.h"
#include "settings/SettingsStore.h"
#include "teamspeak/TeamSpeakApiAdapter.h"
#include "ui/UiThread.h"

#include <Windows.h>

#include <filesystem>
#include <string>

namespace ts3ve::plugin {

struct PluginContext {
    explicit PluginContext(const std::filesystem::path& dataDir)
        : settingsStore(dataDir),
          streamPool(dsp::kDefaultSampleRate),
          registry(api, settingsStore, streamPool),
          uiThread(registry) {}

    HINSTANCE moduleInstance = nullptr;
    std::string pluginId;
    std::string clientLibVersion;

    TeamSpeakApiAdapter api;
    settings::SettingsStore settingsStore;
    dsp::StreamPool streamPool;
    ClientRegistry registry;
    UiThread uiThread;
};

} // namespace ts3ve::plugin
