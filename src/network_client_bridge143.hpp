// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "network_startup.hpp"
#include "network_read_error.hpp"
#include "player_action.hpp"
#include <deque>
#include <functional>
#include <mutex>

namespace bf { class RemoteGameWorld; }
namespace bf::net {
struct RemotePlayerConstructed143 {uint8_t playerId;};
struct RemoteDatabaseConstructed143 {};
using RemoteClientCommand143=std::variant<RemotePlayerConstructed143,RemoteDatabaseConstructed143,EncodedStartupReply,PlayerAction>;
struct RemoteClientBatch143 {
    std::vector<StartupReceiveResult> packets;
    uint32_t serverTimeMilliseconds=0;
    std::optional<int> connectionType;
};
// Native thread handoff only: the worker owns UDP/reliable state and the
// rendering thread owns actual world objects. A generation never gets reused.
// Bounds prevent a stalled loader from accumulating an unlimited database.
class NetworkClientBridge143 {
    const uint64_t generation_;
    mutable std::mutex mutex_;
    std::vector<StartupReceiveResult> incoming_;
    std::vector<RemoteClientCommand143> outgoing_;
    size_t incomingBytes_=0;
    uint32_t serverTime_=0;
    std::optional<int> pendingConnectionType_;
    bool open_=true,databaseReady_=false,simulationAdvanced_=false;
    std::string error_;
    std::optional<NetworkReadFault> readFault_;
public:
    // Main-thread observation after reliable delivery, before applying events.
    std::function<void(const RemoteClientBatch143&)> recordDelivery;
    explicit NetworkClientBridge143(uint64_t generation):generation_(generation){}
    void setConnectionType(uint64_t generation,int type);
    bool receive(uint64_t,std::vector<StartupReceiveResult>,uint32_t serverTime);
    RemoteClientBatch143 takeReceived(uint64_t);
    std::vector<RemoteClientCommand143> takeCommands(uint64_t,bool* simulationAdvanced=nullptr);
    void noteSimulationFrames(uint64_t,int ticks);
    bool playerConstructed(uint64_t,uint8_t);
    bool databaseConstructed(uint64_t);
    bool submit(uint64_t,EncodedStartupReply);
    bool storePlayerInput(uint64_t,PlayerActionBuffer&,const AiPlayerInput&);
    void close(uint64_t,std::string error={},std::optional<NetworkReadFault> fault={});
    std::optional<NetworkReadFault> readFault(uint64_t)const;
    bool isOpen(uint64_t)const;
    bool ready(uint64_t)const;
    std::string error(uint64_t)const;
};
// All events in each packet run before that packet's ghosts. Completion ACKs
// derive from actual factory/registry completion, never received IDs alone.
void applyRemoteClientPackets143(RemoteGameWorld&,NetworkClientBridge143&,uint64_t,
    const std::function<void(const StartupEvent&)>& observed={});
}
