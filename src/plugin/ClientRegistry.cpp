#include "plugin/ClientRegistry.h"

#include "common/Logger.h"
#include "common/Win32Helpers.h"

#include <teamspeak/public_definitions.h>

#include <algorithm>
#include <set>

namespace ts3ve {

ClientRegistry::ClientRegistry(TeamSpeakApiAdapter& api,
                               settings::SettingsStore& store,
                               dsp::StreamPool& streamPool)
    : api_(api), store_(store), streamPool_(streamPool) {
    const auto s = store_.Snapshot();
    streamPool_.SetGlobalState(s.globalEnabled, s.globalBypass);
    streamPool_.SetOutgoingParams(s.outgoingParams);
}

void ClientRegistry::SetNotifyCallback(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    notifyCb_ = std::move(cb);
}

void ClientRegistry::Notify() {
    std::function<void()> cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cb = notifyCb_;
    }
    if (cb) {
        cb();
    }
}

void ClientRegistry::SyncStreamPoolGlobalLocked() {
    const auto s = store_.Snapshot();
    streamPool_.SetGlobalState(s.globalEnabled, s.globalBypass);
    streamPool_.SetOutgoingParams(s.outgoingParams);
}

void ClientRegistry::ReapplyParamsLocked() {
    const auto settingsSnap = store_.Snapshot();
    streamPool_.SetGlobalState(settingsSnap.globalEnabled, settingsSnap.globalBypass);
    streamPool_.SetOutgoingParams(settingsSnap.outgoingParams);

    for (auto& [schId, server] : servers_) {
        for (auto& [cid, client] : server.clients) {
            (void)cid;
            const bool hasProfile = !client.uid.empty()
                && settingsSnap.userProfiles.find(client.uid) != settingsSnap.userProfiles.end();
            client.hasSavedProfile = hasProfile;
            client.activeParams = settings::ResolveParamsForUid(settingsSnap, client.uid);
            client.slotIndex = streamPool_.BindOrUpdateSlot(schId, client.clientId, client.activeParams, false);
        }
    }
}

void ClientRegistry::RebuildAll() {
    const auto activeId = api_.GetCurrentServerConnectionHandlerId();
    const auto handlers = api_.GetServerConnectionHandlerList();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeServerId_ = activeId;
        servers_.clear();
    }
    streamPool_.UnbindAll();

    for (auto schId : handlers) {
        RefreshServer(schId);
    }
    Notify();
}

void ClientRegistry::RefreshServer(std::uint64_t schId) {
    if (schId == 0) {
        return;
    }

    std::string serverName;
    std::string channelName;
    std::uint64_t channelId = 0;
    anyID localClientId = 0;
    std::vector<RawClientInfo> rawClients;

    if (!api_.FetchCurrentChannelClients(schId, serverName, channelName, channelId, localClientId, rawClients)) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            servers_.erase(schId);
            if (activeServerId_ == schId) {
                activeServerId_ = servers_.empty() ? 0 : servers_.begin()->first;
            }
        }
        streamPool_.UnbindServer(schId);
        Notify();
        return;
    }

    const auto settingsSnap = store_.Snapshot();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (activeServerId_ == 0) {
            activeServerId_ = schId;
        }
        auto& server = servers_[schId];
        server.serverName = std::move(serverName);
        server.channelName = std::move(channelName);
        server.channelId = channelId;
        server.localClientId = localClientId;

        std::set<std::uint16_t> present;
        for (const auto& rc : rawClients) {
            // v1.0 strictly enhances incoming remote voice users only (outgoing mic is v1.1).
            if (rc.isSelf || rc.isQueryClient || rc.clientId == 0) {
                continue;
            }
            present.insert(rc.clientId);

            auto& tc = server.clients[rc.clientId];
            const bool newlyAdded = (tc.clientId == 0 || tc.uid != rc.uid);
            tc.schId = schId;
            tc.clientId = rc.clientId;
            tc.uid = rc.uid;
            tc.nickname = rc.nickname;
            tc.hasSavedProfile = !tc.uid.empty()
                && settingsSnap.userProfiles.find(tc.uid) != settingsSnap.userProfiles.end();
            tc.activeParams = settings::ResolveParamsForUid(settingsSnap, tc.uid);
            tc.slotIndex = streamPool_.BindOrUpdateSlot(schId, rc.clientId, tc.activeParams, newlyAdded);
        }

        // Unbind clients who left this channel.
        for (auto it = server.clients.begin(); it != server.clients.end();) {
            if (present.find(it->first) == present.end()) {
                streamPool_.UnbindSlot(schId, it->first);
                it = server.clients.erase(it);
            } else {
                ++it;
            }
        }
    }

    Notify();
}

void ClientRegistry::HandleServerChanged(std::uint64_t schId) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeServerId_ = schId;
    }
    if (schId != 0) {
        RefreshServer(schId);
    } else {
        Notify();
    }
}

void ClientRegistry::HandleConnectStatusChanged(std::uint64_t schId, int newStatus) {
    if (newStatus == STATUS_CONNECTION_ESTABLISHED) {
        RefreshServer(schId);
    } else if (newStatus == STATUS_DISCONNECTED) {
        HandleServerStop(schId);
    }
}

void ClientRegistry::HandleClientMoved(std::uint64_t schId, anyID clientId) {
    (void)clientId;
    RefreshServer(schId);
}

void ClientRegistry::HandleServerStop(std::uint64_t schId) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        servers_.erase(schId);
        if (activeServerId_ == schId) {
            activeServerId_ = servers_.empty() ? 0 : servers_.begin()->first;
        }
    }
    streamPool_.UnbindServer(schId);
    Notify();
}

void ClientRegistry::HandleDisplayNameChanged(std::uint64_t schId,
                                              anyID clientId,
                                              const char* displayName,
                                              const char* uid) {
    if (!displayName || clientId == 0) {
        return;
    }
    const auto settingsSnap = store_.Snapshot();
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto sIt = servers_.find(schId);
        if (sIt != servers_.end()) {
            auto cIt = sIt->second.clients.find(clientId);
            if (cIt != sIt->second.clients.end()) {
                cIt->second.nickname = displayName;
                if (uid && uid[0] != '\0' && cIt->second.uid != uid) {
                    cIt->second.uid = uid;
                    cIt->second.hasSavedProfile =
                        settingsSnap.userProfiles.find(cIt->second.uid) != settingsSnap.userProfiles.end();
                    cIt->second.activeParams = settings::ResolveParamsForUid(settingsSnap, cIt->second.uid);
                    cIt->second.slotIndex = streamPool_.BindOrUpdateSlot(
                        schId, cIt->second.clientId, cIt->second.activeParams, false);
                }
                changed = true;
            }
        }
    }
    if (changed) {
        Notify();
    }
}

void ClientRegistry::EnsureClientBound(std::uint64_t schId, anyID clientId) {
    if (schId == 0 || clientId == 0) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto sIt = servers_.find(schId);
        if (sIt != servers_.end() && sIt->second.clients.find(clientId) != sIt->second.clients.end()) {
            return;
        }
    }
    // Client spoke before membership table synced — refresh from TeamSpeak SDK on control thread.
    RefreshServer(schId);
}

void ClientRegistry::ClearAll() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        servers_.clear();
        activeServerId_ = 0;
    }
    streamPool_.UnbindAll();
}

RegistrySnapshot ClientRegistry::GetSnapshot() const {
    const auto settingsSnap = store_.Snapshot();
    const auto nowTick = win32::GetMonotonicTickMs();
    RegistrySnapshot snap;
    snap.globalEnabled = settingsSnap.globalEnabled;
    snap.globalBypass = settingsSnap.globalBypass;
    snap.defaultParams = settingsSnap.defaultParams;
    snap.outgoingParams = settingsSnap.outgoingParams;
    snap.outgoingMeters = streamPool_.GetOutgoingMeters();
    dsp::DecayMetersForIdle(snap.outgoingMeters, nowTick);
    snap.outgoingCalibrating = streamPool_.IsOutgoingCalibrating();

    std::lock_guard<std::mutex> lock(mutex_);
    snap.activeServerId = activeServerId_;

    auto sIt = servers_.find(activeServerId_);
    if (sIt == servers_.end() && !servers_.empty()) {
        sIt = servers_.begin();
        snap.activeServerId = sIt->first;
    }

    if (sIt != servers_.end()) {
        snap.serverName = sIt->second.serverName;
        snap.channelName = sIt->second.channelName;
        snap.clients.reserve(sIt->second.clients.size());
        for (const auto& [cid, tc] : sIt->second.clients) {
            (void)cid;
            ClientView cv;
            cv.schId = tc.schId;
            cv.clientId = tc.clientId;
            cv.uid = tc.uid;
            cv.nickname = tc.nickname;
            cv.hasSavedProfile = tc.hasSavedProfile;
            cv.slotIndex = tc.slotIndex;
            cv.activeParams = tc.activeParams;
            cv.meters = streamPool_.GetSlotMeters(tc.slotIndex);
            dsp::DecayMetersForIdle(cv.meters, nowTick);
            snap.clients.push_back(std::move(cv));
        }
        std::sort(snap.clients.begin(), snap.clients.end(), [](const ClientView& a, const ClientView& b) {
            return a.nickname < b.nickname;
        });
    }

    snap.savedProfiles.reserve(settingsSnap.userProfiles.size());
    for (const auto& [uid, prof] : settingsSnap.userProfiles) {
        SavedProfileView pv;
        pv.uid = uid;
        pv.displayNameHint = prof.displayNameHint;
        pv.params = prof.params;
        snap.savedProfiles.push_back(std::move(pv));
    }

    return snap;
}

std::vector<std::pair<int, dsp::MeterSnapshot>> ClientRegistry::GetSlotMeters(const std::vector<int>& slotIndices) const {
    const auto nowTick = win32::GetMonotonicTickMs();
    std::vector<std::pair<int, dsp::MeterSnapshot>> out;
    out.reserve(slotIndices.size());
    for (int idx : slotIndices) {
        if (idx >= 0) {
            auto m = streamPool_.GetSlotMeters(idx);
            dsp::DecayMetersForIdle(m, nowTick);
            out.emplace_back(idx, m);
        }
    }
    return out;
}

void ClientRegistry::SetGlobalState(bool enabled, bool bypass, bool persist, bool notifyUi) {
    auto s = store_.Snapshot();
    s.globalEnabled = enabled;
    s.globalBypass = bypass;
    store_.Replace(s);
    streamPool_.SetGlobalState(enabled, bypass);

    if (persist) {
        std::string err;
        if (!store_.Save(&err)) {
            Logger::Instance().Warn("Registry", "Failed to persist global state: " + err);
        }
    }
    if (notifyUi) {
        Notify();
    }
}

void ClientRegistry::ToggleGlobalBypass() {
    const auto s = store_.Snapshot();
    SetGlobalState(s.globalEnabled, !s.globalBypass, true, true);
}

void ClientRegistry::UpdateDefaultParams(const dsp::EnhancerParams& params, bool persist, bool notifyUi) {
    auto s = store_.Snapshot();
    s.defaultParams = params;
    dsp::ClampEnhancerParams(s.defaultParams);
    store_.Replace(s);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        ReapplyParamsLocked();
    }

    if (persist) {
        std::string err;
        if (!store_.Save(&err)) {
            Logger::Instance().Warn("Registry", "Failed to persist default params: " + err);
        }
    }
    if (notifyUi) {
        Notify();
    }
}

void ClientRegistry::UpdateUserProfile(const std::string& uid,
                                       const std::string& displayNameHint,
                                       const dsp::EnhancerParams& params,
                                       bool persist,
                                       bool notifyUi) {
    if (uid.empty()) {
        return;
    }
    auto s = store_.Snapshot();
    settings::UserProfile prof;
    prof.displayNameHint = displayNameHint;
    prof.params = params;
    dsp::ClampEnhancerParams(prof.params);
    s.userProfiles[uid] = std::move(prof);
    store_.Replace(s);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        ReapplyParamsLocked();
    }

    if (persist) {
        std::string err;
        if (!store_.Save(&err)) {
            Logger::Instance().Warn("Registry", "Failed to persist user profile: " + err);
        }
    }
    if (notifyUi) {
        Notify();
    }
}

void ClientRegistry::ResetUserProfile(const std::string& uid, bool persist, bool notifyUi) {
    if (uid.empty()) {
        return;
    }
    auto s = store_.Snapshot();
    s.userProfiles.erase(uid);
    store_.Replace(s);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        ReapplyParamsLocked();
    }

    if (persist) {
        std::string err;
        if (!store_.Save(&err)) {
            Logger::Instance().Warn("Registry", "Failed to reset user profile: " + err);
        }
    }
    if (notifyUi) {
        Notify();
    }
}

void ClientRegistry::UpdateOutgoingParams(const dsp::EnhancerParams& params, bool persist, bool notifyUi) {
    auto s = store_.Snapshot();
    s.outgoingParams = params;
    dsp::ClampEnhancerParams(s.outgoingParams);
    store_.Replace(s);
    streamPool_.SetOutgoingParams(s.outgoingParams);

    if (persist) {
        std::string err;
        if (!store_.Save(&err)) {
            Logger::Instance().Warn("Registry", "Failed to persist outgoing mic params: " + err);
        }
    }
    if (notifyUi) {
        Notify();
    }
}

void ClientRegistry::ToggleOutgoingEnabled() {
    auto s = store_.Snapshot();
    s.outgoingParams.enabled = !s.outgoingParams.enabled;
    UpdateOutgoingParams(s.outgoingParams, true, true);
}

void ClientRegistry::StartOutgoingCalibration() {
    // 2 seconds at 48 kHz = 96,000 samples of room-noise learning.
    streamPool_.BeginOutgoingCalibration(dsp::kDefaultSampleRate * 2);
}

dsp::MeterSnapshot ClientRegistry::GetOutgoingMeters() const noexcept {
    auto m = streamPool_.GetOutgoingMeters();
    dsp::DecayMetersForIdle(m, win32::GetMonotonicTickMs());
    return m;
}

bool ClientRegistry::IsOutgoingCalibrating() const noexcept {
    return streamPool_.IsOutgoingCalibrating();
}

bool ClientRegistry::SaveNow(std::string* outError) {
    return store_.Save(outError);
}

bool ClientRegistry::LookupClientUid(std::uint64_t schId, anyID clientId, std::string& outUid, std::string& outNickname) const {
    outUid.clear();
    outNickname.clear();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto sIt = servers_.find(schId);
        if (sIt != servers_.end()) {
            auto cIt = sIt->second.clients.find(clientId);
            if (cIt != sIt->second.clients.end()) {
                outUid = cIt->second.uid;
                outNickname = cIt->second.nickname;
                return !outUid.empty();
            }
        }
    }
    // Fallback query on control thread if not cached.
    outUid = api_.GetClientUniqueIdentifier(schId, clientId);
    outNickname = api_.GetClientNickname(schId, clientId);
    return !outUid.empty();
}

} // namespace ts3ve
