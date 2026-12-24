#pragma once

#include "plugin/PluginContext.h"

#include <Windows.h>

#include <cstdint>
#include <memory>

namespace ts3ve::plugin {

inline constexpr int kPluginApiVersion = 26;

enum MenuItemId : int {
    kMenuOpenSettings = 1,
    kMenuToggleBypass = 2,
    kMenuClientEdit   = 3,
    kMenuClientReset  = 4,
};

void SetModuleInstance(HINSTANCE instance);
void SetFunctionPointers(const TS3Functions& funcs);
void RegisterPluginId(const char* id);

int Initialize();
void Shutdown();

void OpenSettings(const std::string& focusUid = {});
void HandleMenuItem(int menuType, int menuItemId, std::uint64_t selectedItemId, std::uint64_t schId);

// Race-free audio-thread entry point (zero mutex, zero allocation).
void ProcessIncomingAudio(std::uint64_t schId,
                          anyID clientId,
                          std::int16_t* samples,
                          int sampleCount,
                          int channels) noexcept;

std::shared_ptr<PluginContext> AcquireContext();

} // namespace ts3ve::plugin
