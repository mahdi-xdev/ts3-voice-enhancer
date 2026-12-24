#pragma once

#include "dsp/DspTypes.h"
#include "dsp/StreamPool.h"
#include "settings/Settings.h"
#include "settings/SettingsStore.h"
#include "teamspeak/TeamSpeakApiAdapter.h"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace ts3ve {

struct ClientView {
    std::uint64_t schId = 0;
    std::uint16_t clientId = 0;
    std::string uid;
    std::string nickname;
    bool hasSavedProfile = false;
    int slotIndex = -1;
    dsp::EnhancerParams activeParams{};
    dsp::MeterSnapshot meters{};
};

struct SavedProfileView {
    std::string uid;
    std::string displayNameHint;
    dsp::EnhancerParams params{};
};

struct RegistrySnapshot {
    std::uint64_t activeServerId = 0;
    std::string serverName;
    std::string channelName;
    bool globalEnabled = true;
    bool globalBypass = false;
    dsp::EnhancerParams defaultParams{};
    dsp::EnhancerParams outgoingParams{};
    dsp::MeterSnapshot outgoingMeters{};
    bool outgoingCalibrating = false;
    std::vector<ClientView> clients;
    std::vector<SavedProfileView> savedProfiles;
};

// Control-thread coordinator linking TeamSpeak channel membership, persistent
// UID profiles (SettingsStore), and pre-allocated audio slots (StreamPool).
// Never called from the audio callback.
class ClientRegistry {
public:
    ClientRegistry(TeamSpeakApiAdapter& api,
                   settings::SettingsStore& store,
                   dsp::StreamPool& streamPool);

    void SetNotifyCallback(std::function<void()> cb);

    // TeamSpeak lifecycle / events (control thread).
    void RebuildAll();
    void RefreshServer(std::uint64_t schId);
    void HandleServerChanged(std::uint64_t schId);
    void HandleConnectStatusChanged(std::uint64_t schId, int newStatus);
    void HandleClientMoved(std::uint64_t schId, anyID clientId);
    void HandleServerStop(std::uint64_t schId);
    void HandleDisplayNameChanged(std::uint64_t schId, anyID clientId, const char* displayName, const char* uid);
    void EnsureClientBound(std::uint64_t schId, anyID clientId);
    void ClearAll();

    // UI actions (UI thread).
    RegistrySnapshot GetSnapshot() const;
    std::vector<std::pair<int, dsp::MeterSnapshot>> GetSlotMeters(const std::vector<int>& slotIndices) const;

    void SetGlobalState(bool enabled, bool bypass, bool persist = true, bool notifyUi = true);
    void ToggleGlobalBypass();
    void UpdateDefaultParams(const dsp::EnhancerParams& params, bool persist = true, bool notifyUi = true);
    void UpdateUserProfile(const std::string& uid,
                           const std::string& displayNameHint,
                           const dsp::EnhancerParams& params,
                           bool persist = true,
                           bool notifyUi = true);
    void ResetUserProfile(const std::string& uid, bool persist = true, bool notifyUi = true);

    // Outgoing microphone studio controls (v1.1).
    void UpdateOutgoingParams(const dsp::EnhancerParams& params, bool persist = true, bool notifyUi = true);
    void ToggleOutgoingEnabled();
    void StartOutgoingCalibration();
    dsp::MeterSnapshot GetOutgoingMeters() const noexcept;
    bool IsOutgoingCalibrating() const noexcept;

    bool SaveNow(std::string* outError = nullptr);

    // Helper for context menu: returns UID and nickname for a clientId on schId.
    bool LookupClientUid(std::uint64_t schId, anyID clientId, std::string& outUid, std::string& outNickname) const;

private:
    struct TrackedClient {
        std::uint64_t schId = 0;
        std::uint16_t clientId = 0;
        std::string uid;
        std::string nickname;
        int slotIndex = -1;
        bool hasSavedProfile = false;
        dsp::EnhancerParams activeParams{};
    };

    struct ServerState {
        std::string serverName;
        std::string channelName;
        std::uint64_t channelId = 0;
        anyID localClientId = 0;
        std::map<std::uint16_t, TrackedClient> clients;
    };

    void ReapplyParamsLocked();
    void SyncStreamPoolGlobalLocked();
    void Notify();

    TeamSpeakApiAdapter& api_;
    settings::SettingsStore& store_;
    dsp::StreamPool& streamPool_;

    mutable std::mutex mutex_;
    std::uint64_t activeServerId_ = 0;
    std::map<std::uint64_t, ServerState> servers_;
    std::function<void()> notifyCb_;
};

} // namespace ts3ve
