// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace bf::net {

struct Endpoint {
    std::string host;
    uint16_t port{};
    bool operator==(const Endpoint& other) const { return host == other.host && port == other.port; }
};

inline constexpr uint16_t masterServerPort = 28900;
inline constexpr char defaultMasterHost[] = "master.bf1942.org";
inline constexpr char openSpyMasterHost[] = "bfield1942.master.openspy.net";
Endpoint parseMasterAddress(std::string_view address);

struct DiscoveryOptions {
    std::chrono::milliseconds timeout{5000};
    size_t maxServers{4096};
    const std::atomic_bool* cancelled{}; // Owned by caller for the duration of this call.
};

struct ServerInfo {
    Endpoint queryEndpoint; // GameSpy UDP status port, distinct from gameplay.
    Endpoint gameEndpoint;  // Same resolved IPv4 address, advertised hostport.
    std::map<std::string, std::string> fields; // Lowercase keys, original value bytes.
    double pingMilliseconds{};
};

// Synchronous worker-thread APIs. DNS, connect and reads share one deadline;
// cancellation uses 50 ms socket/DNS wait granularity.
// Throws std::runtime_error with context; neither function joins a game.
std::vector<Endpoint> discoverServers(const Endpoint& master = {defaultMasterHost, masterServerPort},
                                     const DiscoveryOptions& options = {});
struct MasterDirectoryResult {
    std::vector<Endpoint> servers;
    std::string warning;
};
MasterDirectoryResult discoverCommunityServers(const Endpoint& primary, const Endpoint& openSpy,
                                              const DiscoveryOptions& options = {});
ServerInfo queryServer(const Endpoint& query, const DiscoveryOptions& options = {});

// Pure protocol helpers used by boundary/fixture tests. The public game key is
// a GameSpy discovery identifier, not a player credential or authentication key.
std::string masterValidation(std::string_view challenge, std::string_view gameKey, unsigned enctype);
std::vector<Endpoint> parseMasterList(std::string_view decoded, size_t maximumServers = 4096);
std::vector<uint8_t> decodeMasterList(std::string_view encrypted, std::string_view gameKey);
ServerInfo parseServerStatus(const Endpoint& query, const std::vector<std::string>& datagrams);

} // namespace bf::net
