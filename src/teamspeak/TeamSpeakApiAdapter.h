#pragma once

#include <teamspeak/public_definitions.h>
#include <ts3_functions.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ts3ve {

enum class TsLogLevel {
    Debug,
    Info,
    Warn,
    Error,
};

struct RawClientInfo {
    anyID clientId = 0;
    std::string uid;
    std::string nickname;
    bool isSelf = false;
    bool isQueryClient = false;
};

class TeamSpeakApiAdapter {
public:
    void SetFunctions(const TS3Functions& funcs);
    bool IsReady() const noexcept { return ready_; }

    std::string GetClientLibVersion() const;
    std::uint64_t GetCurrentServerConnectionHandlerId() const;
    std::vector<std::uint64_t> GetServerConnectionHandlerList() const;
    bool IsConnectionEstablished(std::uint64_t handlerId) const;

    std::string GetServerName(std::uint64_t handlerId) const;
    std::optional<anyID> GetLocalClientId(std::uint64_t handlerId) const;
    std::optional<std::uint64_t> GetChannelOfClient(std::uint64_t handlerId, anyID clientId) const;
    std::string GetChannelName(std::uint64_t handlerId, std::uint64_t channelId) const;
    std::vector<anyID> GetChannelClientIds(std::uint64_t handlerId, std::uint64_t channelId) const;

    std::string GetClientNickname(std::uint64_t handlerId, anyID clientId) const;
    std::string GetClientUniqueIdentifier(std::uint64_t handlerId, anyID clientId) const;
    int GetClientType(std::uint64_t handlerId, anyID clientId) const;

    bool FetchCurrentChannelClients(std::uint64_t handlerId,
                                    std::string& outServerName,
                                    std::string& outChannelName,
                                    std::uint64_t& outChannelId,
                                    anyID& outLocalClientId,
                                    std::vector<RawClientInfo>& outClients) const;

    void LogToTeamSpeak(TsLogLevel severity, const char* message, std::uint64_t handlerId = 0) const;

private:
    std::string FreeAndCopy(char* ts3String) const;

    TS3Functions funcs_{};
    bool ready_ = false;
};

} // namespace ts3ve
