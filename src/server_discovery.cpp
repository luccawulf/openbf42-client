// SPDX-License-Identifier: GPL-3.0-or-later
#include "server_discovery.hpp"
#include "network_transport.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <fcntl.h>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <poll.h>
#include <set>
#include <stdexcept>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <arpa/inet.h>

namespace bf::net {
namespace {
using detail::Clock;
using detail::Deadline;
using detail::Socket;
using detail::resolve;
using detail::connectSocket;
using detail::sendAll;
using detail::receive;
using detail::addressText;
constexpr std::string_view gameName = "bfield1942", gameKey = "HpWx9z";
constexpr size_t maximumBytes = 1024 * 1024;
constexpr size_t maximumPackets = 128;
constexpr std::string_view finalToken = "\\final\\";
[[noreturn]] void fail(const std::string& message) { throw std::runtime_error("Server discovery: " + message); }
uint32_t number(std::string_view text, uint32_t limit, const char* label) {
    if (text.empty()) fail(std::string("missing ") + label);
    uint32_t result = 0;
    for (unsigned char c : text) {
        if (c < '0' || c > '9' || uint32_t(c - '0') > limit || result > (limit - uint32_t(c - '0')) / 10)
            fail(std::string("invalid ") + label);
        result = result * 10 + c - '0';
        if (result > limit) fail(std::string("invalid ") + label);
    }
    return result;
}
// Challenge transform and enctype2 stream transform follow the published
// GSMSALG/encshare protocol implementation by Luigi Auriemma, copyright
// 2004-2008, GPL-2.0-or-later, as retained in OpenSpy. Adapted to bounded C++
// values and explicit little-endian stream bytes. See SERVER_DISCOVERY_BUILD127.md.
uint32_t rotate8(uint32_t v) { return (v << 8) | (v >> 24); }
uint32_t rotate24(uint32_t v) { return (v << 24) | (v >> 8); }
class ListCipher {
    std::array<uint32_t, 309> table{};
    std::array<uint8_t, 64> stream{};
    size_t position{63};
    void refill() {
        uint32_t depth = table[304], x = table[305], y = table[306], z = table[307];
        for (size_t word = 0; word < 16; ++word) {
            while (z < 65536) {
                if (depth >= 16) fail("invalid encrypted-list cipher state");
                x += z; y += x; x += y;
                table[256 + depth] = x; table[272 + depth] = y; table[288 + depth] = z;
                ++depth; z <<= 1;
                uint32_t t = rotate24(y);
                x ^= table[x & 255]; t ^= table[t & 255]; y = rotate24(t);
                t = rotate8(x); t ^= table[t & 255]; y ^= table[y & 255]; x = rotate8(t);
            }
            uint32_t value = x ^ y;
            for (size_t byte = 0; byte < 4; ++byte) stream[word * 4 + byte] = uint8_t(value >> (byte * 8));
            if (!depth) fail("encrypted-list cipher exhausted");
            --depth;
            x = ~table[256 + depth]; z = table[272 + depth];
            uint32_t t = rotate24(x); t ^= table[t & 255]; z ^= table[z & 255];
            x = rotate24(t); t = rotate8(z); x ^= table[x & 255]; t ^= table[t & 255];
            y = rotate8(t); z = (table[288 + depth] << 1) + 1;
        }
        table[304] = depth; table[305] = x; table[306] = y; table[307] = z;
        position = 0;
    }
public:
    explicit ListCipher(const std::vector<uint8_t>& seed) {
        if (seed.empty()) fail("empty encrypted-list key");
        for (uint8_t pass = 0; pass < 4; ++pass) {
            for (uint32_t i = 0; i < 256; ++i) table[i] = (table[i] << 8) + i;
            uint8_t p = pass;
            for (int twice = 0; twice < 2; ++twice) for (size_t i = 0; i < 256; ++i) {
                p = uint8_t(p + table[i] + seed[i % seed.size()]);
                std::swap(table[i], table[p]);
            }
        }
        for (uint32_t i = 0; i < 256; ++i) table[i] ^= i;
        uint32_t x = 0, y = 0, z = 1;
        for (size_t depth = 0; depth < 16; ++depth) {
            x += z; y += x; x += y;
            table[256 + depth] = x; table[272 + depth] = y; table[288 + depth] = z;
            uint32_t t = rotate24(y); x ^= table[x & 255]; t ^= table[t & 255]; y = rotate24(t);
            t = rotate8(x); t ^= table[t & 255]; y ^= table[y & 255]; x = rotate8(t); z <<= 1;
        }
        table[304] = 16; table[305] = x; table[306] = y; table[307] = z;
    }
    uint8_t decode(uint8_t value) { if (position == 63) refill(); return value ^ stream[position++]; }
};
struct StatusPacket {
    std::map<std::string, std::string> fields;
    uint32_t group{}, part{};
    bool final{};
};
StatusPacket statusPacket(std::string_view data) {
    if (data.empty() || data.size() > 65507 || data.front() != '\\') fail("invalid server status packet");
    if (data.back() == '\0') data.remove_suffix(1);
    if (data.find('\0') != std::string_view::npos) fail("embedded NUL in server status packet");
    StatusPacket result;
    size_t offset = 1;
    while (offset < data.size()) {
        size_t endKey = data.find('\\', offset);
        if (endKey == std::string_view::npos) fail("unterminated server status key");
        std::string key(data.substr(offset, endKey - offset));
        if (key.empty() || key.size() > 256) fail("invalid server status key");
        for (char& c : key) {
            if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) >= 127) fail("invalid server status key bytes");
            if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
        }
        size_t endValue = data.find('\\', endKey + 1);
        if (endValue == std::string_view::npos) endValue = data.size();
        std::string value(data.substr(endKey + 1, endValue - endKey - 1));
        if (value.size() > 8192) fail("server status value too long");
        if (key == "final") {
            if (!value.empty()) fail("invalid final status marker");
            result.final = true;
        } else if (key == "queryid") {
            size_t dot = value.find('.');
            if (dot == std::string::npos) fail("missing server status sequence");
            result.group = number(std::string_view(value).substr(0, dot), std::numeric_limits<uint32_t>::max(), "query ID");
            result.part = number(std::string_view(value).substr(dot + 1), maximumPackets, "query sequence");
            if (!result.part) fail("invalid query sequence");
        } else result.fields[std::move(key)] = std::move(value);
        offset = endValue + 1;
    }
    if (!result.part) fail("missing server status query ID");
    return result;
}
class StatusCollector {
    std::map<uint32_t, std::pair<std::string, StatusPacket>> packets;
    uint32_t last{}, group{};
    size_t bytes{};
public:
    bool add(std::string data) {
        auto packet = statusPacket(data);
        if (!packets.empty() && packet.group != group) return false;
        group = packet.group;
        auto old = packets.find(packet.part);
        if (old != packets.end()) {
            if (old->second.first != data) fail("conflicting duplicate status packet");
        } else {
            bytes += data.size();
            if (bytes > maximumBytes || packets.size() >= maximumPackets) fail("server status exceeds limit");
            if (packet.final) {
                if (last && last != packet.part) fail("conflicting final status sequence");
                last = packet.part;
            }
            if (last && packet.part > last) fail("status packet after final sequence");
            packets.emplace(packet.part, std::make_pair(std::move(data), std::move(packet)));
        }
        if (!last || packets.size() != last) return false;
        uint32_t expected = 1;
        for (const auto& entry : packets) if (entry.first != expected++) return false;
        return true;
    }
    ServerInfo result(const Endpoint& endpoint) const {
        if (!last || packets.size() != last) fail("incomplete server status response");
        ServerInfo result; result.queryEndpoint = endpoint;
        for (const auto& entry : packets) for (const auto& field : entry.second.second.fields)
            result.fields[field.first] = field.second;
        auto game = result.fields.find("gamename");
        if (game == result.fields.end() || game->second != gameName) fail("endpoint is not a Battlefield 1942 server");
        auto port = result.fields.find("hostport");
        if (port == result.fields.end()) fail("server did not advertise its gameplay port");
        uint32_t gamePort = number(port->second, 65535, "gameplay port");
        if (!gamePort) fail("invalid gameplay port");
        result.gameEndpoint = {endpoint.host, uint16_t(gamePort)};
        return result;
    }
};
} // namespace

Endpoint parseMasterAddress(std::string_view address) {
    const auto colon = address.find(':');
    auto host = address.substr(0, colon);
    if (!host.empty() && host.back() == '.') host.remove_suffix(1);
    bool valid = !host.empty() && host.size() <= 253;
    size_t label = 0;
    for (size_t i = 0; valid && i < host.size(); ++i) {
        const char c = host[i];
        if (c == '.') {
            valid = label > 0 && host[i-1] != '-';
            label = 0;
        } else {
            valid = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || (c == '-' && label > 0)) && ++label <= 63;
        }
    }
    if (!valid || !label || host.back() == '-') fail("enter an IPv4 address or hostname");
    std::string normalized(host);
    for (char& c : normalized) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    in_addr ip{};
    if (normalized.find_first_not_of("0123456789.") == std::string::npos &&
        inet_pton(AF_INET, normalized.c_str(), &ip) != 1) fail("invalid IPv4 address");
    const uint32_t port = colon == address.npos ? masterServerPort : number(address.substr(colon+1),65535,"master port");
    if (!port) fail("master port must be between 1 and 65535");
    return {std::move(normalized),uint16_t(port)};
}

std::string masterValidation(std::string_view challenge, std::string_view key, unsigned enctype) {
    if (challenge.empty() || challenge.size() > 65 || key.empty() || key.size() > 256 || (enctype != 0 && enctype != 2))
        fail("invalid master challenge parameters");
    std::array<uint8_t, 256> state{};
    for (size_t i = 0; i < state.size(); ++i) state[i] = uint8_t(i);
    uint8_t a = 0, b = 0;
    for (size_t i = 0; i < state.size(); ++i) {
        a = uint8_t(a + state[i] + uint8_t(key[i % key.size()]));
        std::swap(state[i], state[a]);
    }
    a = 0;
    std::vector<uint8_t> transformed;
    for (uint8_t c : challenge) {
        if (!c || c == '\\') fail("invalid master challenge bytes");
        a = uint8_t(a + c + 1); b = uint8_t(b + state[a]);
        std::swap(state[a], state[b]);
        transformed.push_back(c ^ state[uint8_t(state[a] + state[b])]);
    }
    while (transformed.size() % 3) transformed.push_back(0);
    if (enctype == 2) for (size_t i = 0; i < transformed.size(); ++i) transformed[i] ^= uint8_t(key[i % key.size()]);
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for (size_t i = 0; i < transformed.size(); i += 3) {
        uint32_t value = (uint32_t(transformed[i]) << 16) | (uint32_t(transformed[i + 1]) << 8) | transformed[i + 2];
        for (int shift = 18; shift >= 0; shift -= 6) result += alphabet[(value >> shift) & 63];
    }
    return result;
}
std::vector<uint8_t> decodeMasterList(std::string_view encrypted, std::string_view key) {
    if (encrypted.empty() || encrypted.size() > maximumBytes || key.empty()) fail("invalid encrypted server list");
    size_t header = uint8_t(encrypted[0]) ^ 0xec;
    if (header < key.size() || header + 1 > encrypted.size()) fail("truncated encrypted server-list key");
    std::vector<uint8_t> seed(encrypted.begin() + 1, encrypted.begin() + 1 + header);
    for (size_t i = 0; i < key.size(); ++i) seed[i] ^= uint8_t(key[i]);
    ListCipher cipher(seed);
    std::vector<uint8_t> result; result.reserve(encrypted.size() - header - 1);
    for (size_t i = header + 1; i < encrypted.size(); ++i) result.push_back(cipher.decode(uint8_t(encrypted[i])));
    return result;
}
std::vector<Endpoint> parseMasterList(std::string_view data, size_t limit) {
    if (!limit || limit > 65536 || data.size() > maximumBytes) fail("invalid master list limits");
    if (data.size() < finalToken.size() || data.substr(data.size() - finalToken.size()) != finalToken)
        fail("master list has no completion marker");
    data.remove_suffix(finalToken.size());
    if (data.size() % 6) fail("partial endpoint in master list");
    if (data.size() / 6 > limit) fail("master list exceeds server limit");
    std::vector<Endpoint> result;
    std::set<std::pair<uint32_t, uint16_t>> seen;
    for (size_t at = 0; at < data.size(); at += 6) {
        in_addr ip{}; std::memcpy(&ip.s_addr, data.data() + at, 4);
        uint16_t port = uint16_t((uint16_t(uint8_t(data[at + 4])) << 8) | uint8_t(data[at + 5]));
        uint32_t address = ntohl(ip.s_addr);
        // Ignore non-unicast/zero endpoints, not whole valid lists. Loopback and
        // private LAN ranges remain usable for configurable local test masters.
        if (!port || !address || (address >> 24) >= 224) continue;
        if (!seen.emplace(ip.s_addr, port).second) continue;
        char host[INET_ADDRSTRLEN]{};
        if (!inet_ntop(AF_INET, &ip, host, sizeof(host))) fail("invalid list address");
        result.push_back({host, port});
    }
    return result;
}
ServerInfo parseServerStatus(const Endpoint& query, const std::vector<std::string>& datagrams) {
    StatusCollector collector;
    bool complete = false;
    for (const auto& data : datagrams) complete = collector.add(data) || complete;
    if (!complete) fail("incomplete server status response");
    return collector.result(query);
}
std::vector<Endpoint> discoverServers(const Endpoint& master, const DiscoveryOptions& options) {
    Deadline deadline(options);
    sockaddr_in address = resolve(master, deadline);
    Socket connection(SOCK_STREAM); connectSocket(connection.fd, address, deadline);
    std::string greeting;
    std::array<char, 8192> buffer{};
    std::string challenge;
    while (challenge.empty()) {
        ssize_t count = receive(connection.fd, buffer.data(), buffer.size(), deadline);
        if (!count) fail("master closed before challenge");
        greeting.append(buffer.data(), size_t(count));
        if (greeting.size() > 1024) fail("master challenge exceeds limit");
        auto at = greeting.find("\\secure\\");
        if (at == std::string::npos) continue;
        at += 8;
        // GameSpy v1 emits exactly six challenge characters without a delimiter.
        if (greeting.size() >= at + 6) challenge = greeting.substr(at, 6);
    }
    // The SDK's directory handshake uses GameSpy protocol revision 2.
    // The subsequent list request is a separate message on the same TCP stream.
    const auto hello=std::string(R"(\gamename\)")+std::string(gameName)+R"(\gamever\2\location\0\validate\)"+
        masterValidation(challenge,gameKey,2)+R"(\enctype\2\final\\queryid\1.1\)";
    sendAll(connection.fd,hello,deadline);
    sendAll(connection.fd,std::string(R"(\list\cmp\gamename\)")+std::string(gameName)+R"(\final\)",deadline);
    std::string headerBytes, decoded;
    std::unique_ptr<ListCipher> cipher;
    size_t receivedBytes = 0;
    while (true) {
        ssize_t count = receive(connection.fd, buffer.data(), buffer.size(), deadline);
        if (!count) break;
        receivedBytes += size_t(count);
        if (receivedBytes > maximumBytes) fail("master response exceeds byte limit");
        std::string_view chunk(buffer.data(), size_t(count));
        if (!cipher) {
            headerBytes.append(chunk);
            size_t header = uint8_t(headerBytes.front()) ^ 0xec;
            if (header < gameKey.size()) fail("invalid encrypted server-list header");
            if (headerBytes.size() < header + 1) continue;
            std::vector<uint8_t> seed(headerBytes.begin() + 1, headerBytes.begin() + 1 + header);
            for (size_t i = 0; i < gameKey.size(); ++i) seed[i] ^= uint8_t(gameKey[i]);
            cipher = std::make_unique<ListCipher>(seed);
            chunk = std::string_view(headerBytes).substr(header + 1);
        }
        for (uint8_t byte : chunk) decoded += char(cipher->decode(byte));
        // Keep the cipher state across arbitrary TCP fragmentation. No repeated
        // decrypt-from-start work, even for a master sending one byte at a time.
        if (decoded.size() >= finalToken.size() &&
            (decoded.size() - finalToken.size()) % 6 == 0 &&
            std::string_view(decoded).substr(decoded.size() - finalToken.size()) == finalToken)
            return parseMasterList(decoded, options.maxServers);
    }
    if (!cipher) fail("master closed before encrypted list header");
    return parseMasterList(decoded, options.maxServers);
}
MasterDirectoryResult discoverCommunityServers(const Endpoint& primary, const Endpoint& openSpy,
                                              const DiscoveryOptions& options) {
    const std::array<Endpoint,2> directories{primary,openSpy};
    const size_t count = primary == openSpy ? 1 : 2;
    std::array<std::future<std::vector<Endpoint>>,2> requests;
    for (size_t i=0;i<count;++i)
        requests[i] = std::async(std::launch::async, discoverServers, directories[i], options);
    MasterDirectoryResult result;
    std::array<std::vector<Endpoint>,2> lists;
    size_t successes=0;
    for (size_t i=0;i<count;++i) {
        try {
            lists[i]=requests[i].get();
            ++successes;
        } catch (const std::exception& error) {
            if (!result.warning.empty()) result.warning += ". ";
            result.warning += directories[i].host + ":" + std::to_string(directories[i].port) + " — " + error.what();
        }
    }
    if (!successes) fail(result.warning);
    std::set<std::pair<std::string,uint16_t>> seen;
    // Alternate directories so an unresponsive tail in either list cannot
    // consume the whole status-query budget before the other has a turn.
    for (size_t row=0;row<std::max(lists[0].size(),lists[1].size());++row) {
        for (const auto& list:lists) {
            if (row<list.size() && seen.emplace(list[row].host,list[row].port).second)
                result.servers.push_back(list[row]);
        }
    }
    return result;
}
ServerInfo queryServer(const Endpoint& query, const DiscoveryOptions& options) {
    Deadline deadline(options);
    sockaddr_in address = resolve(query, deadline);
    Socket connection(SOCK_DGRAM); connectSocket(connection.fd, address, deadline);
    Endpoint resolved{addressText(address), query.port};
    Clock::time_point started = Clock::now();
    sendAll(connection.fd, "\\status\\", deadline);
    StatusCollector collector;
    std::array<char, 65536> buffer{};
    for (;;) {
        ssize_t count = receive(connection.fd, buffer.data(), buffer.size(), deadline);
        if (!count) continue;
        if (collector.add(std::string(buffer.data(), size_t(count)))) {
            auto result = collector.result(resolved);
            result.pingMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
            return result;
        }
    }
}
} // namespace bf::net
