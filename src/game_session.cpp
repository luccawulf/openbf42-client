// SPDX-License-Identifier: GPL-3.0-or-later
#include "game_session.hpp"
#include "online_movement_log.hpp"
#include "network_bitstream.hpp"
#include "network_clock.hpp"
#include "network_delivery.hpp"
#include "network_events.hpp"
#include "network_login_startup.hpp"
#include "network_player_actions143.hpp"
#include "game_datagram.hpp"
#include <algorithm>
#include <deque>
#include <set>
#include <utility>

namespace bf::net {
namespace {
uint32_t little32(const uint8_t* p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}

}
struct GameSession::Impl {
    GameConnectionResult result;
    std::shared_ptr<OnlineMovementLog> movement;
    detail::GameDatagram socket{result.socketDiagnostics};
    const std::atomic_bool* cancelled{};
    detail::Clock::time_point began,lastFrame;
    NetworkClock clock;
    NetworkSendCadence cadence;
    int connectionType{};
    size_t packetCapacity{1400};
    std::unique_ptr<NetworkDelivery> delivery;
    NetworkStartupReceiver receiver;
    NetworkEventSender events;
    NetworkPlayerActions143 actions;
    std::deque<PlayerAction> pendingActions;
    uint32_t lastSentButtons{};
    struct PacketBinding{uint64_t token;uint8_t streams;std::vector<uint64_t> eventTokens;};
    std::deque<PacketBinding> bindings;
    std::vector<StartupReceiveResult> receivedPackets;
    size_t retainedEvents{},retainedBytes{};
    uint64_t nextPacket{},nextEvent{};
    uint64_t nextTransmittedPacket{};
    std::set<uint64_t> authenticationTokens,transmittedAuthenticationTokens;
    std::optional<uint64_t> levelReceiptToken;
    bool open{},playerRequested{},authenticationSent{};
    bool levelAcknowledged{},databaseAcknowledged{};
    std::set<uint8_t> acknowledgedPlayers;
    void setConnectionType(int type){
        const auto profile=originalConnectionProfile(type);
        if(!profile)return;
        auto event=serializeConnectionTypeEvent(uint8_t(type));
        events.enqueue({nextEvent++,std::move(event.bytes),event.bitCount});
        connectionType=type;
        cadence.setCommandRate(profile->commandRate);
        packetCapacity=size_t(profile->clientPacketBytes);
        result.startup.serverUpdateRate=uint8_t(profile->serverUpdateRate);
    }
    uint32_t now()const{return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(detail::Clock::now()-began).count());}
    void updateDiagnostics()noexcept{
        auto& snapshot=result.deliveryDiagnostics;
        if(delivery){const auto& stats=delivery->stats();snapshot.packetsSent=stats.sent;snapshot.packetReports=stats.confirmed;
            snapshot.packetsLost=stats.sendLost;snapshot.sendWindowStalls=stats.windowStalls;snapshot.pendingPackets=delivery->queuedCount();}
        snapshot.pendingEvents=events.pendingEvents();snapshot.lastReceiveMilliseconds=clock.lastReceiveTime();
    }
    bool transportEnded=false;
    void checkTimeout(uint32_t local){
        if(!clock.timedOut(local))return;
        transportEnded=true;
        throw std::runtime_error("Multiplayer server timed out");
    }
    void checkCancelled()const{if(cancelled&&cancelled->load(std::memory_order_relaxed))throw std::runtime_error("Network: cancelled");}
    void close()noexcept{
        if(!open)return;
        open=false;
        auto packet=encodeDisconnect(result.connectionId);
        for(unsigned i=0;i<3;++i)socket.sendCleanup(packet.data(),packet.size());
    }
    ~Impl(){close();}
    void sendControl(const uint8_t* bytes,size_t size){
        checkCancelled();socket.send(bytes,size);
    }
    void routeDelivery(){
        while(auto status=delivery->popDeliveryStatus()){
            if(bindings.empty())throw std::runtime_error("Multiplayer delivery has no owning packet");
            auto packet=bindings.front();
            if(packet.streams&2)for(auto token:events.handlePacketStatus(packet.token,*status)){
                if(authenticationTokens.count(token))++result.deliveryDiagnostics.authenticationEventsAcknowledged;
                if(levelReceiptToken==token)result.deliveryDiagnostics.levelReceipt=GameDeliveryDiagnostics::LevelReceipt::Delivered;
            }
            bindings.pop_front();
        }
    }
    void receive(const uint8_t* bytes,size_t size){
        if(size<7)return; // Original short datagrams do not refresh the timer.
        static constexpr uint8_t punkBuster[]{255,255,255,255,'P','B','_'};
        // Original update routes PB before refreshing the gameplay timer.
        if(std::equal(std::begin(punkBuster),std::end(punkBuster),bytes))return;
        ++result.deliveryDiagnostics.receivedPacketTypes[bytes[2]>>4];
        clock.noteReceived(now());
        auto reply=decodeConnectionReply(bytes,size);
        if(reply.kind==ConnectionReply::Kind::Accept){
            if(reply.connectionId!=result.connectionId)throw std::runtime_error("Server changed the accepted connection identifier");
            const auto ack=encodeConnectAcceptAck(result.connectionId);sendControl(ack.data(),ack.size());
        }else if(reply.kind==ConnectionReply::Kind::Disconnect){
            transportEnded=true;
            open=false;result.rejectionCode=reply.reason;
            result.message=serverDisconnectText(reply);
        }else if(reply.kind==ConnectionReply::Kind::Gameplay){
            const auto arrival=movement?OnlineMovementLog::nowUs():0;
            if(movement)movement->datagram(arrival);
            ++result.receivedGameplayPackets;
            if(result.firstGameplayPacket.empty())result.firstGameplayPacket.assign(bytes,bytes+size);
            auto retained=delivery->receiveData(bytes,size);
            if(!retained.acknowledgementsValid)throw std::runtime_error("Server acknowledged unsent multiplayer data");
            while(auto packet=delivery->popReceived()){
                if(packet->resultCode)throw std::runtime_error("Multiplayer receive queue error "+std::to_string(packet->resultCode));
                auto ready=receiver.receivePacket(packet->payload.data(),packet->payload.size());
                if(ready.ghosts)ready.ghosts->localDeliveryUs=arrival;
                if(retainedEvents+ready.events.size()>8192||retainedBytes+packet->payload.size()>8*1024*1024||receivedPackets.size()>=8192)
                    throw std::runtime_error("Multiplayer world messages were not consumed");
                result.startup.apply(ready.events);
                for(const auto& event:ready.events)if(std::holds_alternative<SetLevelEvent>(event)){
                    levelAcknowledged=false;databaseAcknowledged=false;acknowledgedPlayers.clear();
                    levelReceiptToken.reset();result.deliveryDiagnostics.levelReceipt=GameDeliveryDiagnostics::LevelReceipt::None;
                    actions=NetworkPlayerActions143{};pendingActions.clear();lastSentButtons=0;
                }else if(auto* departed=std::get_if<ServerDestroyPlayerEvent>(&event))acknowledgedPlayers.erase(departed->playerId);
                retainedEvents+=ready.events.size();retainedBytes+=packet->payload.size();receivedPackets.push_back(std::move(ready));
            }
        }else if((bytes[2]>>4)==7||(bytes[2]>>4)==8){
            ++result.deliveryDiagnostics.pingsReceived;
            const auto receivedAt=now();
            if(!delivery->receivePing(bytes,size))throw std::runtime_error("Server acknowledged unsent multiplayer data");
            if((bytes[2]>>4)==7){
                const auto pong=delivery->pingResponse(little32(bytes+8),clock.correctedTime(now()));sendControl(pong.data(),pong.size());++result.deliveryDiagnostics.pingsSent;
            }else{
                const auto rtt=receivedAt-little32(bytes+8);
                if(movement)movement->pong(rtt);
                clock.updateTimeSync(rtt,little32(bytes+12),clock.correctedTime(now()));
            }
        }
    }
    void transmitEvents(float elapsed,int simulationFrameCount){
        if(cadence.advance(elapsed,simulationFrameCount,connectionType)){
            // Original limit250 bytes added to ceil(current bits/8), bounded
            // by the selected profile's message buffer. Mask occupies6 bits.
            NetworkBitWriter writer(packetCapacity);writer.writeUnsigned(0,6);
            // The UI can deliver several fixed steps at once after a stalled draw.
            // Preserve an unsent button transition in the three-action packet.
            // With continuous controls, the peer still gets the newest input.
            auto window=actions;
            size_t consumed=pendingActions.size();
            const size_t width=window.actions().size();
            uint32_t previous=lastSentButtons;
            for(size_t i=0;i+width<consumed;++i){
                const uint32_t buttons=uint32_t(pendingActions[i].payload.buttons);
                if(buttons!=previous){consumed=i+width;break;}
                previous=buttons;
            }
            for(size_t i=0;i<consumed;++i)window.add(pendingActions[i]);
            uint8_t streams=window.transmit(writer)?1:0;
            auto block=events.prepareBlock(std::min(packetCapacity,writer.byteSize()+250)*8-writer.position());
            if(block){streams|=2;writer.writeBits(block->bytes().data(),block->bitCount());}
            if(streams){
                const auto end=writer.position();writer.seek(0);writer.writeUnsigned(streams,6);writer.seek(end);
                bindings.push_back({nextPacket,streams,block?block->eventTokens():std::vector<uint64_t>{}});
                auto resultCode=delivery->queueMessage(writer.bytes());
                if(resultCode){bindings.pop_back();if(resultCode!=15)throw std::runtime_error("Multiplayer message exceeds transport capacity");}
                else {
                    if(consumed){
                        lastSentButtons=uint32_t(pendingActions[consumed-1].payload.buttons);
                        pendingActions.erase(pendingActions.begin(),pendingActions.begin()+consumed);
                        actions=window;
                    }
                    if(block)events.commitBlock(*block,nextPacket);
                    ++nextPacket;
                }
            }
        }
        // NetClient send runs even on updates which construct no new message.
        while(auto bytes=delivery->nextDatagram()){
            socket.send(bytes->data(),bytes->size());delivery->markSent();
            // Diagnostic ownership follows the same queued datagram token;
            // neither queueing an event nor sending a ping counts as auth sent.
            const auto sentToken=nextTransmittedPacket++;
            for(const auto& binding:bindings)if(binding.token==sentToken){
                auto& snapshot=result.deliveryDiagnostics;
                for(auto token:binding.eventTokens){
                    if(levelReceiptToken==token&&snapshot.levelReceipt==GameDeliveryDiagnostics::LevelReceipt::Queued)
                        snapshot.levelReceipt=GameDeliveryDiagnostics::LevelReceipt::Sent;
                    if(authenticationTokens.count(token)&&transmittedAuthenticationTokens.insert(token).second){
                        if(!snapshot.authenticationEventsSent)snapshot.firstAuthenticationSendMilliseconds=now();
                        ++snapshot.authenticationEventsSent;
                    }
                }
                break;
            }
        }
    }
};
GameSession::GameSession(std::unique_ptr<Impl> impl):impl_(std::move(impl)){}
GameSession::~GameSession()=default;
std::unique_ptr<GameSession> GameSession::connect(const Endpoint& endpoint,const GameConnectionOptions& options,int connectionType){
    // setConnectionType(6) is ignored. A new owner's existing selected type is0;
    // connect still applies that selection, not the pre-profile ctor settings.
    if(connectionType==6)connectionType=0;
    originalConnectionProfile(connectionType); // Validate before opening the socket.
    const auto request=encodeConnectRequest(options.gameVersion,options.password,options.reconnectToken);
    DiscoveryOptions limits;limits.timeout=options.timeout;limits.cancelled=options.cancelled;detail::Deadline deadline(limits);
    const auto address=detail::resolve(endpoint,deadline);
    auto state=std::make_unique<Impl>();state->cancelled=options.cancelled;
    deadline.check();state->socket.setPeer(address);
    state->began=state->lastFrame=detail::Clock::now();
    auto nextRequest=state->began;
    const auto interval=std::max(std::chrono::milliseconds(1),options.timeout/3);unsigned attempts=0;
    std::array<uint8_t,1473> bytes{};
    while(!state->result.accepted){
        deadline.check();
        if(attempts<3&&detail::Clock::now()>=nextRequest){state->socket.send(request.data(),request.size());++attempts;nextRequest=detail::Clock::now()+interval;}
        pollfd poll{state->socket.fd(),POLLIN,0};auto ready=::poll(&poll,1,deadline.pollMilliseconds());
        if(ready<0){const int error=errno;if(error==EINTR)continue;throw std::system_error(error,std::generic_category(),"Connection receive wait failed");}
        if(!ready)continue;
        auto count=state->socket.receive(bytes.data(),bytes.size(),true);
        if(!count)continue;
        auto reply=decodeConnectionReply(bytes.data(),size_t(count));
        if(reply.kind==ConnectionReply::Kind::Reject){state->result.rejectionCode=reply.reason;state->result.message=connectionRejectionText(reply.reason);break;}
        if(reply.kind!=ConnectionReply::Kind::Accept)continue;
        state->socket.acceptReceivedPeer();
        state->open=true;state->result.connectionId=reply.connectionId;
        state->clock.accepted(state->now(),reply.serverTime);
        auto ack=encodeConnectAcceptAck(reply.connectionId);state->socket.send(ack.data(),ack.size());
        state->clock.noteReceived(state->now());
        state->result.accepted=true;state->result.serverTime=reply.serverTime;
        state->delivery=std::make_unique<NetworkDelivery>(reply.connectionId);
        // GameClient::connectToServer calls setConnectionType after creating
        // ClientConnection. That setter queues this event as well as applying
        // the local cadence/profile; omitting it loses server-side setup.
        state->setConnectionType(connectionType);
        state->result.message="Transport connected; waiting for server startup";
    }
    return std::unique_ptr<GameSession>(new GameSession(std::move(state)));
}
void GameSession::poll(std::chrono::milliseconds maximumWait,int simulationFrameCount){
    if(maximumWait.count()<0||maximumWait.count()>50)throw std::invalid_argument("Session poll wait must be between 0 and 50 milliseconds");
    if(simulationFrameCount<0)throw std::invalid_argument("Simulation frame count must not be negative");
    if(!impl_->open)return;
    try{
        auto& s=*impl_;s.checkCancelled();
        auto local=s.now();
        s.checkTimeout(local);
        const auto since=std::chrono::duration<float>(detail::Clock::now()-s.lastFrame).count();
        const float remaining=s.cadence.remainingSeconds()-since;
        int wait=int(maximumWait.count());
        if(remaining<=0||(simulationFrameCount>0&&s.connectionType!=0))wait=0;
        else if(remaining<.05f)wait=std::min(wait,int(remaining*1000)+1);
        // Wake on the first millisecond satisfying the original strict gate.
        const auto limitWait=[&](uint32_t threshold){
            if(local>threshold)wait=0;
            else wait=int(std::min(uint64_t(wait),uint64_t(threshold)-local+1));
        };
        limitWait(s.clock.lastPingTime()+s.clock.pingInterval());
        limitWait(s.clock.lastReceiveTime()+s.clock.receiveTimeout());
        pollfd socket{s.socket.fd(),POLLIN,0};int ready=::poll(&socket,1,wait);
        if(ready<0&&errno!=EINTR)throw std::system_error(errno,std::generic_category(),"Multiplayer receive wait failed");
        s.checkCancelled();local=s.now();
        s.checkTimeout(local);
        // NetClient checks timeout and sends a due ping BEFORE draining input.
        if(s.clock.pingDue(local)){
            s.clock.markPingAttempt(local);auto ping=s.delivery->pingRequest(local);s.sendControl(ping.data(),ping.size());
            ++s.result.deliveryDiagnostics.pingsSent;
        }
        if(ready>0){
            // Bounded native worker batch; subsequent polls keep wire order.
            for(size_t i=0;i<NetworkDelivery::receiveCapacity&&s.open;++i){
                std::array<uint8_t,1473> bytes{};
                auto count=s.socket.receive(bytes.data(),bytes.size());
                if(!count)break;
                s.receive(bytes.data(),size_t(count));
            }
        }
        if(!s.open)return;
        s.checkCancelled();s.routeDelivery();
        const auto frame=detail::Clock::now();const float elapsed=std::chrono::duration<float>(frame-s.lastFrame).count();s.lastFrame=frame;
        s.transmitEvents(elapsed,simulationFrameCount);
        if(s.movement){
            const auto& stats=s.delivery->stats();
            s.movement->transport(stats.receiveLost,stats.sendLost,stats.windowStalls);
        }
    }catch(const std::exception& error){impl_->result.message=error.what();impl_->close();throw;}
}
void GameSession::requestPlayer(std::string_view name,uint8_t team){
    auto& s=*impl_;
    if(!s.open||s.playerRequested||s.authenticationSent||s.result.startup.level)
        throw std::logic_error("A server player request is not awaiting submission");
    auto event=serializeCreatePlayerRequest(name,team);
    s.events.enqueue({s.nextEvent++,std::move(event.bytes),event.bitCount});
    s.playerRequested=true;
}
void GameSession::submitAuthentication(const std::vector<ChallengeResponseFields>& responses){
    auto& s=*impl_;
    if(!s.open||!s.playerRequested||!s.result.startup.challenge||s.authenticationSent||s.result.startup.level)
        throw std::logic_error("Authentication is not awaiting responses");
    const auto selector=s.result.startup.challenge->expansionId;
    if(responses.size()!=(selector==-1?1u:2u)||responses[0].selector!=-1||(selector!=-1&&responses[1].selector!=selector))
        throw std::invalid_argument("Authentication responses do not match the original base/product order");
    std::vector<EncodedChallengeResponse> encoded;
    for(const auto& response:responses)encoded.push_back(serializeChallengeResponse(response));
    try{for(auto& event:encoded){const auto token=s.nextEvent++;s.events.enqueue({token,std::move(event.bytes),event.bitCount});
        s.authenticationTokens.insert(token);++s.result.deliveryDiagnostics.authenticationEventsQueued;}}
    catch(...){s.close();throw;}
    s.authenticationSent=true;s.result.message="Authentication responses queued; awaiting server level announcement";
}
void GameSession::submitLevelLoaded(uint32_t verifiedContentChecksum){
    auto& s=*impl_;
    if(!s.open||!s.authenticationSent||!s.result.startup.level||s.levelAcknowledged)
        throw std::logic_error("No loaded server level is awaiting acknowledgment");
    auto event=serializeLevelAck(verifiedContentChecksum);
    const auto token=s.nextEvent++;
    s.events.enqueue({token,std::move(event.bytes),event.bitCount});
    s.levelReceiptToken=token;s.result.deliveryDiagnostics.levelReceipt=GameDeliveryDiagnostics::LevelReceipt::Queued;
    s.levelAcknowledged=true;s.result.message="Level content acknowledged; receiving server world";
}
void GameSession::submitPlayerCreated(uint8_t playerId){
    auto& s=*impl_;
    if(!s.open||!s.levelAcknowledged||!s.result.startup.announcedPlayers.count(playerId)||s.acknowledgedPlayers.count(playerId))
        throw std::logic_error("No constructed server player is awaiting acknowledgment");
    auto event=serializeCreatePlayerAck(playerId);
    s.events.enqueue({s.nextEvent++,std::move(event.bytes),event.bitCount});
    s.acknowledgedPlayers.insert(playerId);
    if(s.result.startup.localPlayerId==playerId)s.actions.bindConstructedPlayer(true);
}
int GameSession::connectionType()const noexcept{return impl_->connectionType;}
void GameSession::setConnectionType(int type){
    if(!impl_->open)throw std::logic_error("Connection speed requires an active session");
    impl_->setConnectionType(type);
}
void GameSession::submitDatabaseCreated(){
    auto& s=*impl_;
    if(!s.open||!s.levelAcknowledged||!s.result.startup.databaseComplete||s.databaseAcknowledged)
        throw std::logic_error("No constructed server database is awaiting acknowledgment");
    auto event=serializeDatabaseCompleteAck();
    s.events.enqueue({s.nextEvent++,std::move(event.bytes),event.bitCount});
    s.databaseAcknowledged=true;s.result.message="Server database acknowledged";
}
void GameSession::submitClientEvent(EncodedStartupReply event){
    auto& s=*impl_;
    if(!s.open||!s.databaseAcknowledged)
        throw std::logic_error("Gameplay events require this session's constructed server database");
    // A manager's 250-byte stream allowance starts after the six-bit mask.
    // Keep a single event small enough for the first original block instead
    // of retaining an event that the reliable scheduler can never transmit.
    constexpr size_t maximumEventBits=250*8+2-14;
    const size_t bytes=event.bitCount/8+(event.bitCount%8!=0);
    if(event.bitCount<7||event.bitCount>maximumEventBits||bytes!=event.bytes.size())
        throw std::invalid_argument("Invalid or oversized original client event");
    s.events.enqueue({s.nextEvent++,std::move(event.bytes),event.bitCount});
}
void GameSession::submitPlayerAction(const PlayerAction& action){
    auto& s=*impl_;
    if(!s.open||!s.databaseAcknowledged||!s.result.startup.localPlayerId||!s.acknowledgedPlayers.count(*s.result.startup.localPlayerId))
        throw std::logic_error("Player actions require this session's constructed local player and server database");
    if(!action.index)throw std::invalid_argument("Outgoing player action needs its original ActionBuffer sequence");
    if(s.pendingActions.size()>=8192)throw std::runtime_error("Remote player action sender did not drain its queue");
    s.pendingActions.push_back(action);
}
void GameSession::setMovementLog(std::shared_ptr<OnlineMovementLog> log){impl_->movement=std::move(log);}
void GameSession::disconnect()noexcept{impl_->close();}
bool GameSession::isOpen()const noexcept{return impl_->open;}
bool GameSession::lostTransport()const noexcept{return impl_->transportEnded;}
bool GameSession::shouldWaitForMapChange(bool restartAnnounced,bool allowUnreserved)const noexcept{
    if(!impl_->transportEnded)return false;
    switch(impl_->result.rejectionCode){
    case 25:return restartAnnounced||allowUnreserved;
    case 0:case 10:case 13:return restartAnnounced; // Timeout or ordinary transport close after status 5.
    default:return false;
    }
}
uint32_t GameSession::serverTimeMilliseconds()const noexcept{return impl_->clock.correctedTime(impl_->now());}
GameSession::Phase GameSession::phase()const noexcept{
    if(!impl_->open)return Phase::Disconnected;
    if(impl_->result.startup.level){
        if(impl_->result.startup.databaseComplete)return Phase::DatabaseAnnounced;
        return impl_->levelAcknowledged?Phase::ReceivingDatabase:Phase::LevelAnnounced;
    }
    if(impl_->authenticationSent)return Phase::AuthenticationSent;
    if(impl_->result.startup.challenge)return Phase::AuthenticationRequired;
    return Phase::TransportReady;
}
const GameConnectionResult& GameSession::result()const noexcept{impl_->updateDiagnostics();return impl_->result;}
std::vector<StartupReceiveResult> GameSession::takePackets(){
    impl_->retainedEvents=impl_->retainedBytes=0;return std::exchange(impl_->receivedPackets,{});
}
std::vector<StartupEvent> GameSession::takeEvents(){
    for(const auto& packet:impl_->receivedPackets)if(packet.ghosts)throw std::logic_error("Multiplayer ghost data requires the ordered packet consumer");
    std::vector<StartupEvent> events;events.reserve(impl_->retainedEvents);
    for(auto& packet:takePackets())for(auto& event:packet.events)events.push_back(std::move(event));
    return events;
}
size_t GameSession::pendingEvents()const noexcept{return impl_->events.pendingEvents();}
} // namespace bf::net
