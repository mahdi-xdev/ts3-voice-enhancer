#include "teamspeak/TeamSpeakApiAdapter.h"

#include <teamspeak/public_errors.h>
#include <teamspeak/public_rare_definitions.h>

namespace ts3ve {

void TeamSpeakApiAdapter::SetFunctions(const TS3Functions& funcs) {
    funcs_ = funcs;
    ready_ = (funcs_.freeMemory != nullptr
           && funcs_.getClientID != nullptr
           && funcs_.getChannelOfClient != nullptr
           && funcs_.getChannelClientList != nullptr
           && funcs_.getClientVariableAsInt != nullptr
           && funcs_.getClientVariableAsString != nullptr
           && funcs_.getChannelVariableAsString != nullptr
           && funcs_.getServerVariableAsString != nullptr
           && funcs_.getConnectionStatus != nullptr);
}

std::string TeamSpeakApiAdapter::FreeAndCopy(char* ts3String) const {
    if (!ts3String) {
        return {};
    }
    std::string copy(ts3String);
    if (funcs_.freeMemory) {
        funcs_.freeMemory(ts3String);
    }
    return copy;
}

std::string TeamSpeakApiAdapter::GetClientLibVersion() const {
    if (!ready_ || !funcs_.getClientLibVersion) {
        return "Unknown";
    }
    char* ver = nullptr;
    if (funcs_.getClientLibVersion(&ver) != ERROR_ok || !ver) {
        return "Unknown";
    }
    return FreeAndCopy(ver);
}

std::uint64_t TeamSpeakApiAdapter::GetCurrentServerConnectionHandlerId() const {
    if (!ready_ || !funcs_.getCurrentServerConnectionHandlerID) {
        return 0;
    }
    return funcs_.getCurrentServerConnectionHandlerID();
}

std::vector<std::uint64_t> TeamSpeakApiAdapter::GetServerConnectionHandlerList() const {
    std::vector<std::uint64_t> handlers;
    if (!ready_ || !funcs_.getServerConnectionHandlerList) {
        return handlers;
    }
    uint64* list = nullptr;
    if (funcs_.getServerConnectionHandlerList(&list) != ERROR_ok || !list) {
        return handlers;
    }
    for (std::size_t i = 0; list[i] != 0; ++i) {
        handlers.push_back(list[i]);
    }
    funcs_.freeMemory(list);
    return handlers;
}

bool TeamSpeakApiAdapter::IsConnectionEstablished(std::uint64_t handlerId) const {
    if (!ready_ || handlerId == 0) {
        return false;
    }
    int status = STATUS_DISCONNECTED;
    if (funcs_.getConnectionStatus(handlerId, &status) != ERROR_ok) {
        return false;
    }
    return status == STATUS_CONNECTION_ESTABLISHED;
}

std::string TeamSpeakApiAdapter::GetServerName(std::uint64_t handlerId) const {
    if (!ready_ || handlerId == 0) {
        return {};
    }
    char* name = nullptr;
    if (funcs_.getServerVariableAsString(handlerId, VIRTUALSERVER_NAME, &name) != ERROR_ok || !name) {
        return {};
    }
    return FreeAndCopy(name);
}

std::optional<anyID> TeamSpeakApiAdapter::GetLocalClientId(std::uint64_t handlerId) const {
    if (!ready_ || handlerId == 0) {
        return std::nullopt;
    }
    anyID myId = 0;
    if (funcs_.getClientID(handlerId, &myId) != ERROR_ok || myId == 0) {
        return std::nullopt;
    }
    return myId;
}

std::optional<std::uint64_t> TeamSpeakApiAdapter::GetChannelOfClient(std::uint64_t handlerId, anyID clientId) const {
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return std::nullopt;
    }
    uint64 channelId = 0;
    if (funcs_.getChannelOfClient(handlerId, clientId, &channelId) != ERROR_ok || channelId == 0) {
        return std::nullopt;
    }
    return channelId;
}

std::string TeamSpeakApiAdapter::GetChannelName(std::uint64_t handlerId, std::uint64_t channelId) const {
    if (!ready_ || handlerId == 0 || channelId == 0) {
        return {};
    }
    char* name = nullptr;
    if (funcs_.getChannelVariableAsString(handlerId, channelId, CHANNEL_NAME, &name) != ERROR_ok || !name) {
        return {};
    }
    return FreeAndCopy(name);
}

std::vector<anyID> TeamSpeakApiAdapter::GetChannelClientIds(std::uint64_t handlerId, std::uint64_t channelId) const {
    std::vector<anyID> ids;
    if (!ready_ || handlerId == 0 || channelId == 0) {
        return ids;
    }
    anyID* list = nullptr;
    if (funcs_.getChannelClientList(handlerId, channelId, &list) != ERROR_ok || !list) {
        return ids;
    }
    for (std::size_t i = 0; list[i] != 0; ++i) {
        ids.push_back(list[i]);
    }
    funcs_.freeMemory(list);
    return ids;
}

std::string TeamSpeakApiAdapter::GetClientNickname(std::uint64_t handlerId, anyID clientId) const {
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return {};
    }
    char* name = nullptr;
    if (funcs_.getClientVariableAsString(handlerId, clientId, CLIENT_NICKNAME, &name) != ERROR_ok || !name) {
        return {};
    }
    return FreeAndCopy(name);
}

std::string TeamSpeakApiAdapter::GetClientUniqueIdentifier(std::uint64_t handlerId, anyID clientId) const {
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return {};
    }
    char* uid = nullptr;
    if (funcs_.getClientVariableAsString(handlerId, clientId, CLIENT_UNIQUE_IDENTIFIER, &uid) != ERROR_ok || !uid) {
        return {};
    }
    return FreeAndCopy(uid);
}

int TeamSpeakApiAdapter::GetClientType(std::uint64_t handlerId, anyID clientId) const {
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return 0;
    }
    int type = 0;
    if (funcs_.getClientVariableAsInt(handlerId, clientId, CLIENT_TYPE, &type) != ERROR_ok) {
        return 0;
    }
    return type;
}

bool TeamSpeakApiAdapter::FetchCurrentChannelClients(std::uint64_t handlerId,
                                                     std::string& outServerName,
                                                     std::string& outChannelName,
                                                     std::uint64_t& outChannelId,
                                                     anyID& outLocalClientId,
                                                     std::vector<RawClientInfo>& outClients) const {
    outServerName.clear();
    outChannelName.clear();
    outChannelId = 0;
    outLocalClientId = 0;
    outClients.clear();

    if (!IsConnectionEstablished(handlerId)) {
        return false;
    }

    const auto myIdOpt = GetLocalClientId(handlerId);
    if (!myIdOpt) {
        return false;
    }
    outLocalClientId = *myIdOpt;
    outServerName = GetServerName(handlerId);

    const auto chOpt = GetChannelOfClient(handlerId, outLocalClientId);
    if (!chOpt) {
        return true;
    }
    outChannelId = *chOpt;
    outChannelName = GetChannelName(handlerId, outChannelId);

    const auto cids = GetChannelClientIds(handlerId, outChannelId);
    outClients.reserve(cids.size());
    for (anyID cid : cids) {
        RawClientInfo info;
        info.clientId = cid;
        info.isSelf = (cid == outLocalClientId);
        info.isQueryClient = (GetClientType(handlerId, cid) != 0);
        info.uid = GetClientUniqueIdentifier(handlerId, cid);
        info.nickname = GetClientNickname(handlerId, cid);
        if (info.nickname.empty()) {
            info.nickname = "Client #" + std::to_string(cid);
        }
        outClients.push_back(std::move(info));
    }
    return true;
}

void TeamSpeakApiAdapter::LogToTeamSpeak(TsLogLevel severity, const char* message, std::uint64_t handlerId) const {
    if (!funcs_.logMessage || !message) {
        return;
    }
    ::LogLevel level = LogLevel_INFO;
    switch (severity) {
        case TsLogLevel::Debug: level = LogLevel_DEBUG; break;
        case TsLogLevel::Info:  level = LogLevel_INFO; break;
        case TsLogLevel::Warn:  level = LogLevel_WARNING; break;
        case TsLogLevel::Error: level = LogLevel_ERROR; break;
    }
    funcs_.logMessage(message, level, "TS3VoiceEnhancer", handlerId);
}

} // namespace ts3ve
