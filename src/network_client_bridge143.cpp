// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_client_bridge143.hpp"
#include <stdexcept>
#include <utility>

namespace bf::net {
namespace {
constexpr size_t maximumPackets=8192,maximumBytes=16*1024*1024,maximumCommands=8192;
size_t retainedBytes(const StartupReceiveResult& packet){
    size_t n=sizeof(packet)+packet.events.size()*sizeof(StartupEvent);
    for(const auto& event:packet.events)std::visit([&](const auto& value){
        using T=std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<T,ServerContentEvent>)n+=value.gameId.size()+value.modId.size()+value.mapId.size();
        else if constexpr(std::is_same_v<T,ServerNameEvent>)n+=value.name.size();
        else if constexpr(std::is_same_v<T,ServerChallengeEvent>)n+=value.modName.size();
        else if constexpr(std::is_same_v<T,SetLevelEvent>)n+=value.levelPath.size()+value.gameStartup.size();
        else if constexpr(std::is_same_v<T,ServerSessionIdEvent>)n+=value.sessionId.size();
        else if constexpr(std::is_same_v<T,ServerMapEvent>)n+=value.mapName.size()+value.modName.size();
        else if constexpr(std::is_same_v<T,ServerWelcomeMessageEvent>)n+=value.message.size();
        else if constexpr(std::is_same_v<T,ServerGameStatusEvent>){if(value.restart)n+=value.restart->reconnectToken.size()+value.restart->nextMod.size();}
        else if constexpr(std::is_same_v<T,ServerCreatePlayerEvent>)n+=value.name.size();
    },event);
    if(packet.ghosts){n+=packet.ghosts->records.size()*sizeof(NetworkGhostRecord);
        if(packet.ghosts->control)n+=packet.ghosts->control->state.bytes.size();
        for(const auto& r:packet.ghosts->records)n+=r.state.bytes.size();}
    return n;
}
}
bool NetworkClientBridge143::receive(uint64_t generation,std::vector<StartupReceiveResult> packets,uint32_t time){
    std::lock_guard lock(mutex_);if(generation!=generation_||!open_)return false;
    size_t size=0;for(const auto& packet:packets){const auto bytes=retainedBytes(packet);if(bytes>maximumBytes-size)throw std::runtime_error("Remote client packet queue byte limit reached");size+=bytes;}
    if(packets.size()>maximumPackets-incoming_.size()||size>maximumBytes-incomingBytes_)
        throw std::runtime_error("Remote client world is not consuming its bounded packet queue");
    incoming_.reserve(incoming_.size()+packets.size());
    for(auto& packet:packets)incoming_.push_back(std::move(packet));
    incomingBytes_+=size;serverTime_=time;return true;
}
void NetworkClientBridge143::setConnectionType(uint64_t generation,int type){
    std::lock_guard lock(mutex_);
    if(generation==generation_&&open_)pendingConnectionType_=type;
}
RemoteClientBatch143 NetworkClientBridge143::takeReceived(uint64_t generation){
    RemoteClientBatch143 batch;
    {
        std::lock_guard lock(mutex_);if(generation!=generation_||!open_)return {};
        incomingBytes_=0;batch={std::exchange(incoming_,{}),serverTime_,std::exchange(pendingConnectionType_,std::nullopt)};
    }
    if(recordDelivery&&!batch.packets.empty())recordDelivery(batch);
    return batch;
}
std::vector<RemoteClientCommand143> NetworkClientBridge143::takeCommands(uint64_t generation,bool* simulationAdvanced){
    std::lock_guard lock(mutex_);
    const bool active=generation==generation_&&open_;
    if(simulationAdvanced)*simulationAdvanced=active&&std::exchange(simulationAdvanced_,false);
    return active?std::exchange(outgoing_,{}):std::vector<RemoteClientCommand143>{};
}
void NetworkClientBridge143::noteSimulationFrames(uint64_t generation,int ticks){
    if(ticks<=0)return;
    std::lock_guard lock(mutex_);
    if(generation==generation_&&open_)simulationAdvanced_=true;
}
bool NetworkClientBridge143::playerConstructed(uint64_t generation,uint8_t player){
    std::lock_guard lock(mutex_);if(generation!=generation_||!open_)return false;
    if(outgoing_.size()>=maximumCommands)throw std::runtime_error("Remote client command queue limit reached");
    outgoing_.emplace_back(RemotePlayerConstructed143{player});return true;
}
bool NetworkClientBridge143::databaseConstructed(uint64_t generation){
    std::lock_guard lock(mutex_);if(generation!=generation_||!open_||databaseReady_)return false;
    if(outgoing_.size()>=maximumCommands)throw std::runtime_error("Remote client command queue limit reached");
    outgoing_.emplace_back(RemoteDatabaseConstructed143{});databaseReady_=true;return true;
}
bool NetworkClientBridge143::submit(uint64_t generation,EncodedStartupReply event){
    std::lock_guard lock(mutex_);if(generation!=generation_||!open_||!databaseReady_)return false;
    if(event.bitCount<7||event.bitCount>1988||event.bytes.size()!=(event.bitCount+7)/8)
        throw std::invalid_argument("Invalid original remote client event");
    if(outgoing_.size()>=maximumCommands)throw std::runtime_error("Remote client command queue limit reached");
    outgoing_.emplace_back(std::move(event));return true;
}
bool NetworkClientBridge143::storePlayerInput(uint64_t generation,PlayerActionBuffer& buffer,const AiPlayerInput& input){
    std::lock_guard lock(mutex_);
    if(generation!=generation_||!open_||!databaseReady_)return false;
    if(outgoing_.size()>=maximumCommands||buffer.size()>=maximumCommands)throw std::runtime_error("Remote player action queue limit reached");
    // GameClient::updatePlayers uses the same six 12-bit axes and button bits
    // as AIPlayer. storeAndSendPlayerAction numbers them in the BFPlayer's
    // own buffer before giving the identical numbered copy to the sender.
    const auto payload=originalAiPlayerAction(input);
    outgoing_.emplace_back(PlayerAction{});
    try{std::get<PlayerAction>(outgoing_.back())=buffer.add(payload);}
    catch(...){outgoing_.pop_back();throw;}
    return true;
}
void NetworkClientBridge143::close(uint64_t generation,std::string error,std::optional<NetworkReadFault> fault){
    std::lock_guard lock(mutex_);if(generation!=generation_)return;
    if(fault)readFault_=fault;
    open_=false;databaseReady_=false;incoming_.clear();incomingBytes_=0;outgoing_.clear();error_=std::move(error);
}
std::optional<NetworkReadFault> NetworkClientBridge143::readFault(uint64_t generation)const{
    std::lock_guard lock(mutex_);return generation==generation_?readFault_:std::nullopt;
}
bool NetworkClientBridge143::isOpen(uint64_t generation)const{std::lock_guard lock(mutex_);return generation==generation_&&open_;}
bool NetworkClientBridge143::ready(uint64_t generation)const{std::lock_guard lock(mutex_);return generation==generation_&&open_&&databaseReady_;}
std::string NetworkClientBridge143::error(uint64_t generation)const{std::lock_guard lock(mutex_);return generation==generation_?error_:std::string{};}
}
