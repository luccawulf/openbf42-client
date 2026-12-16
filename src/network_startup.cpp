// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_startup.hpp"
#include "network_bitstream.hpp"
#include "network_read_error.hpp"
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace bf::net {
namespace {
std::string readSizedText(NetworkBitReader& bits,size_t length,size_t maximum,const char* field) {
    // Enforce each original buffer capacity, including a terminator only when
    // the wire carries it. Retail deserializers omit these bounds checks.
    if(length>maximum)throw std::runtime_error(std::string("Server sent an overlong ")+field);
    std::string text(length,'\0');
    bits.readBits(reinterpret_cast<uint8_t*>(text.data()),length*8);
    // Keep authored byte strings, including non-ASCII bytes. Consumers must not
    // use these network identifiers as filesystem paths without validation.
    return text;
}
std::string readText(NetworkBitReader& bits,size_t maximum,const char* field) {
    return readSizedText(bits,bits.readUnsigned(8),maximum,field);
}
float readRawFloat(NetworkBitReader& bits) {
    // GameRules explicitly byte-reverses its two raw32-bit float payloads on
    // PPC; this is not BitStream's separate quantized-float serialization.
    static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559);
    const uint32_t raw=bits.readUnsigned(32);
    float value;
    std::memcpy(&value,&raw,sizeof(value));
    return value;
}
template<size_t N>std::string readFixedText(NetworkBitReader& bits,const char* field) {
    std::array<uint8_t,N> bytes{};
    bits.readBits(bytes.data(),N*8);
    const auto end=std::find(bytes.begin(),bytes.end(),0);
    // Original constructors append a terminator but send the whole buffer,
    // including its unwritten tail. Ignore the tail and reject a missing NUL
    // rather than reproducing the original consumer's string overread.
    if(end==bytes.end())throw std::runtime_error(std::string("Unterminated server ")+field);
    return std::string(bytes.begin(),end);
}
StartupEvent readEvent(NetworkBitReader& bits,unsigned type) {
    switch(type) {
    case 0x04:return ServerSimulationEvent{bits.readBool(),readRawFloat(bits)};
    case 0x18:return ServerResetMapEvent{bits.readUnsigned(32)};
    case 0x10:return ServerUpdateRateEvent{uint8_t(bits.readUnsigned(8))};
    case 0x05: {
        ServerCreateMultipleObjectsEvent event;
        event.templateId=bits.readUnsigned(32);
        event.firstNetworkId=uint16_t(bits.readUnsigned(16));
        event.count=uint8_t(bits.readUnsigned(4));
        return event;
    }
    case 0x06:return ServerDestroyObjectEvent{uint16_t(bits.readUnsigned(16))};
    case 0x0d: {
        auto name=readText(bits,33,"changed player name");
        const auto end=name.find('\0');
        if(end==std::string::npos)throw std::runtime_error("Unterminated server player name");
        name.resize(end);
        return ServerSetPlayerNameEvent{std::move(name),uint8_t(bits.readUnsigned(8))};
    }
    case 0x0e:return ServerTemporaryCameraEvent{uint16_t(bits.readUnsigned(16))};
    case 0x0c:return ServerDestroyPlayerEvent{uint8_t(bits.readUnsigned(8))};
    case 0x07: {
        ServerCreateObjectEvent event;
        event.templateId=bits.readUnsigned(32);
        event.networkId=uint16_t(bits.readUnsigned(16));
        if(bits.readBool()) {
            ServerCreateObjectEvent::Transform transform;
            for(auto& value:transform.position)value=readRawFloat(bits);
            for(auto& value:transform.rotation)value=readRawFloat(bits);
            event.transform=transform;
        }
        return event;
    }
    case 0x08: {
        ServerCreatePlayerEvent event;
        event.team=uint8_t(bits.readUnsigned(3));
        event.spawnGroup=uint8_t(bits.readUnsigned(4));
        event.remote=bits.readBool();
        event.playerId=uint8_t(bits.readUnsigned(8));
        event.networkId=uint16_t(bits.readUnsigned(16));
        event.defaultVehicleId=uint16_t(bits.readUnsigned(16));
        event.defaultCameraId=uint16_t(bits.readUnsigned(16));
        event.kitId=uint16_t(bits.readUnsigned(16));
        event.isAI=bits.readBool();
        event.name=readFixedText<32>(bits,"player name");
        return event;
    }
    case 0x09:case 0x0a: {
        ServerSetVehicleEvent event;
        event.playerId=uint8_t(bits.readUnsigned(8));
        event.vehicleId=uint16_t(bits.readUnsigned(16));event.makeDefault=type==0x09;
        return event;
    }
    case 0x0b:{
        const bool exitPlayer=bits.readBool();
        return ServerExitVehicleEvent{uint8_t(bits.readUnsigned(8)),exitPlayer};
    }
    case 0x1e:return ServerFlagHolderEvent{bits.readBool(),uint8_t(bits.readUnsigned(8))};
    case 0x23:{
        const auto player=uint8_t(bits.readUnsigned(8));
        return ServerHandlePickupEvent{player,uint16_t(bits.readUnsigned(16))};
    }
    case 0x1a: {
        ServerContentEvent event;
        event.gameId=readText(bits,15,"game identifier");
        event.modId=readText(bits,15,"mod identifier");
        event.mapId=readText(bits,15,"map content identifier");
        return event;
    }
    case 0x1b:return ServerNameEvent{readText(bits,31,"server name")};
    case 0x14: {
        ServerChallengeEvent event;
        bits.readBits(event.challenge.data(),80);
        event.expansionId=bits.readSigned(32); // original sign-magnitude encoding
        event.modName=readText(bits,15,"challenge mod name");
        bits.readBits(event.serverKey.data(),64);
        return event;
    }
    case 0x36: {
        SetLevelEvent event;
        event.levelPath=readFixedText<64>(bits,"level path");
        event.gameStartup=readFixedText<64>(bits,"game startup");
        event.timeAllowedOutsideWorld=uint8_t(bits.readUnsigned(8));
        event.maxNameTagDistance=uint8_t(bits.readUnsigned(8));
        event.maxNameTagDistanceScope=uint16_t(bits.readUnsigned(16));
        event.conFileCheckResult=uint8_t(bits.readUnsigned(8));
        event.team1Tickets=uint16_t(bits.readUnsigned(16));
        event.team2Tickets=uint16_t(bits.readUnsigned(16));
        event.minimumPlayers=uint8_t(bits.readUnsigned(8));
        event.timeLimit=bits.readUnsigned(32);
        event.gamePlayMode=bits.readUnsigned(32);
        return event;
    }
    case 0x37:return ServerSessionIdEvent{readFixedText<64>(bits,"session identifier")};
    case 0x12: {
        ServerVoteEvent vote;
        vote.target=uint8_t(bits.readUnsigned(8));vote.votesCast=uint8_t(bits.readUnsigned(8));
        vote.votesAgainst=uint8_t(bits.readUnsigned(8));vote.votesNeeded=uint8_t(bits.readUnsigned(8));vote.voter=uint8_t(bits.readUnsigned(8));
        vote.seconds=readRawFloat(bits);vote.status=uint8_t(bits.readUnsigned(3));vote.kind=uint8_t(bits.readUnsigned(3));
        return vote;
    }
    case 0x13: {
        ServerMapEvent event;
        event.addToMapList=bits.readBool();
        const auto mapLength=bits.readUnsigned(8);
        const auto modLength=bits.readUnsigned(8);
        event.gamePlayMode=uint8_t(bits.readUnsigned(8));
        event.mapName=readSizedText(bits,mapLength,63,"map name");
        event.modName=readSizedText(bits,modLength,31,"map mod name");
        return event;
    }
    case 0x16: {
        ServerGameRulesEvent event;
        event.soldierFriendlyFireRatio=readRawFloat(bits);
        event.externalViews=bits.readBool();
        event.allowNoseCam=bits.readBool();
        event.ticketRatioOrRounds=readRawFloat(bits);
        event.timeLimit=bits.readUnsigned(32);
        event.worldTime=bits.readUnsigned(32);
        event.crosshairCenterPoint=bits.readBool();
        return event;
    }
    case 0x17: {
        const auto length=bits.readUnsigned(8);
        auto text=readSizedText(bits,length,64,"welcome message");
        const auto end=text.find('\0');
        if(end==std::string::npos)throw std::runtime_error("Unterminated server welcome message");
        text.resize(end); // The original sender includes the terminator in length.
        return ServerWelcomeMessageEvent{bits.readSigned(8),std::move(text)};
    }
    case 0x24: {
        ServerGameStatusEvent event;
        event.status=uint8_t(bits.readUnsigned(8));
        if(event.status==5) {
            std::array<uint8_t,5> token{};
            bits.readBits(token.data(),40);
            token[4]=0; // Original deSerialize overwrites its fifth received byte.
            ServerGameStatusEvent::Restart restart;
            restart.reconnectToken=std::string(token.begin(),std::find(token.begin(),token.end(),0));
            restart.nextMod=readText(bits,31,"restart mod name");
            event.restart=std::move(restart);
        }
        return event;
    }
    case 0x29:return ServerTimerSyncEvent{bits.readUnsigned(32),bits.readUnsigned(32)};
    case 0x3b:return ServerTriggerObjectSpawnerEvent{uint8_t(bits.readUnsigned(8))};
    case 0x3c:return ServerHitFromPosEvent{uint8_t(bits.readUnsigned(3)),uint8_t(bits.readUnsigned(8))};
    // Retail's client dispatch for this notification returns immediately.
    // ControlPointNetworkable separately carries the authoritative team.
    case 0x25:return ServerControlPointCapturedEvent{{uint8_t(bits.readUnsigned(8)),uint8_t(bits.readUnsigned(8))}};
    case 0x27:return ServerSpecialGameEvent{uint8_t(bits.readUnsigned(2))};
    case 0x28: {
        ServerChatFragment event;event.first=bits.readBool();
        if(event.first){
            event.teamOnly=bits.readBool();event.anonymous=bits.readBool();event.serverNotice=bits.readBool();
            if(!event.anonymous)event.sender=int(bits.readUnsigned(8));
            event.totalBytes=uint8_t(bits.readUnsigned(8));
        }
        const auto count=bits.readUnsigned(4);event.bytes.resize(count);
        if(count)bits.readBits(reinterpret_cast<uint8_t*>(event.bytes.data()),count*8);
        return event;
    }
    case 0x2a: {
        ServerScoreMessageEvent event;
        // Original readUnsigned(0,10): smallest width with (2^width-1)>=11.
        // Its reader does not reject the unused four-bit values11..15.
        event.reason=uint8_t(bits.readUnsigned(4));
        event.playerId=uint8_t(bits.readUnsigned(8));
        if(event.reason==3||event.reason==6) {
            ServerScoreMessageEvent::Detail detail;
            detail.otherPlayerId=uint8_t(bits.readUnsigned(8));
            detail.objectTemplateId=bits.readUnsigned(32);
            detail.extra=uint8_t(bits.readUnsigned(8));
            event.detail=detail;
        }
        return event;
    }
    case 0x30: case 0x31: case 0x32: {
        ServerWeaponStatisticsEvent event;
        event.kind=static_cast<PlayerWeaponStatistic>(type-0x30);
        event.lastIndex=uint8_t(bits.readUnsigned(8));
        event.playerId=uint8_t(bits.readUnsigned(8));
        // All ten pairs are serialized even when just one is meaningful.
        for(auto& entry:event.entries){
            entry.templateId=bits.readUnsigned(32);
            entry.count=uint16_t(bits.readUnsigned(16));
        }
        return event;
    }
    case 0x34: {
        ServerDatabaseCompleteEvent event;
        event.spawnPointManagerId=uint16_t(bits.readUnsigned(16));
        event.scoreManagerId=uint16_t(bits.readUnsigned(16));
        return event;
    }
    case 0x39: {
        ServerSetTeamEvent event;
        event.team=uint8_t(bits.readUnsigned(8));
        event.playerId=uint8_t(bits.readUnsigned(8));
        return event;
    }
    case 0x3a:return ServerRadioMessageEvent{uint16_t(bits.readUnsigned(16)),bits.readBool(),uint8_t(bits.readUnsigned(8))};
    default:throw std::runtime_error("Multiplayer startup event "+std::to_string(type)+" is not implemented yet");
    }
}
}
EncodedStartupReply serializeLevelAck(uint32_t verifiedContentChecksum) {
    NetworkBitWriter bits(5);
    bits.writeUnsigned(0x02,7);
    bits.writeUnsigned(verifiedContentChecksum,32);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeCreatePlayerAck(uint8_t createdPlayerId) {
    NetworkBitWriter bits(2);
    bits.writeUnsigned(0x11,7);
    bits.writeUnsigned(createdPlayerId,8);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeDatabaseCompleteAck() {
    NetworkBitWriter bits(1);
    bits.writeUnsigned(0x35,7);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeVoteSelection(uint8_t kind,uint8_t target){
    if(kind>2)throw std::invalid_argument("Invalid vote response type");
    NetworkBitWriter bits(16);bits.writeUnsigned(0x12,7);bits.writeUnsigned(target,8);
    // The server reads target and kind, resolving the voter from this connection.
    // Retail leaves its server-only counter and timer fields unwritten in replies.
    bits.writeUnsigned(0,32);bits.writeUnsigned(0,32);bits.writeUnsigned(3,3);bits.writeUnsigned(kind,3);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeChatFragment(const ServerChatFragment& part){
    if(part.bytes.size()>15)throw std::invalid_argument("Chat fragment exceeds the four-bit length");
    NetworkBitWriter bits(20);bits.writeUnsigned(0x28,7);bits.writeBool(part.first);
    if(part.first){
        bits.writeBool(part.teamOnly);bits.writeBool(part.anonymous);bits.writeBool(part.serverNotice);
        if(!part.anonymous)bits.writeUnsigned(uint8_t(part.sender),8);
        bits.writeUnsigned(part.totalBytes,8);
    }
    bits.writeUnsigned(uint32_t(part.bytes.size()),4);
    if(!part.bytes.empty())bits.writeBits(reinterpret_cast<const uint8_t*>(part.bytes.data()),part.bytes.size()*8);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeSpawnRequest(uint8_t group,uint8_t kit) {
    // SpawnRequestEvent4126ac/getType894074: type7, two fixed-width bytes.
    NetworkBitWriter bits(3);bits.writeUnsigned(0x2f,7);
    bits.writeUnsigned(group,8);bits.writeUnsigned(kit,8);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeRadioMessage(const ServerRadioMessageEvent& radio){
    NetworkBitWriter bits(4);
    bits.writeUnsigned(0x3a,7);bits.writeUnsigned(radio.message,16);
    bits.writeBool(radio.broadcast);bits.writeUnsigned(radio.sender,8);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeSuicideRequest() {
    // SuicideEvent::serialize 0x414678 writes only getType (0x89411c).
    NetworkBitWriter bits(1);bits.writeUnsigned(0x33,7);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeScoutCameraRequest(uint8_t player,uint16_t object){
    NetworkBitWriter bits(4);bits.writeUnsigned(0x26,7);bits.writeUnsigned(player,8);bits.writeUnsigned(object,16);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeChangeKitRequest(uint8_t kit) {
    // ChangeKitEvent4151e4/getType894154: type7 followed by kit8.
    NetworkBitWriter bits(2);bits.writeUnsigned(0x3e,7);bits.writeUnsigned(kit,8);
    return {bits.bytes(),bits.bitSize()};
}
EncodedStartupReply serializeSetTeamRequest(uint8_t team,uint8_t playerId) {
    // Server3e8d48 case39 chooses the authenticated connection's player; this
    // explicit second byte avoids serializing the Mac caller's unwritten stack.
    NetworkBitWriter bits(3);bits.writeUnsigned(0x39,7);
    bits.writeUnsigned(team,8);bits.writeUnsigned(playerId,8);
    return {bits.bytes(),bits.bitSize()};
}
StartupEventBlock decodeStartupMessage(const uint8_t* data,size_t size,bool debugSequence) {
    if(size==0||size>1463)throw std::runtime_error("Invalid multiplayer startup message size");
    NetworkBitReader bits(data,size);
    StartupEventBlock result;
    if(debugSequence)result.debugSequence=bits.readUnsigned(32);
    const auto streams=bits.readUnsigned(6);
    // Manager ids are assigned in constructor order: player actions0, events1,
    // ghosts2, downloads3. Unsupported data is never silently consumed.
    if(streams&~uint32_t(6))throw std::runtime_error("Multiplayer startup stream mask "+std::to_string(streams)+" is not implemented yet");
    if(streams&2) {
        const size_t count=bits.readUnsigned(8);
        result.index=bits.readUnsigned(5);
        result.resent=bits.readBool();
        result.events.reserve(count);
        for(size_t i=0;i<count;++i){
            int type=-1;
            try{
                type=int(bits.readUnsigned(7)); // Original event range 0..64.
                result.events.push_back(readEvent(bits,unsigned(type)));
            }catch(const NetworkReadError& error){throw error.at(NetworkReadFault::Stage::Event,type);}
        }
    }
    if(streams&4)result.ghosts=readNetworkGhostStream(bits);
    // Byte rounding leaves at most seven bits. Retail does not initialize or
    // validate those bits, so their value is deliberately not constrained.
    if(bits.remainingBits()>7)throw std::runtime_error("Unexpected trailing multiplayer startup data");
    return result;
}
std::vector<StartupEvent> NetworkStartupReceiver::receiveMessage(const uint8_t* bytes,size_t size) {
    auto block=decodeStartupMessage(bytes,size);
    if(block.ghosts)throw std::runtime_error("Multiplayer ghost data requires a world-state consumer");
    return receiveBlock(std::move(block)).events;
}
StartupReceiveResult NetworkStartupReceiver::receivePacket(const uint8_t* bytes,size_t size) {
    return receiveBlock(decodeStartupMessage(bytes,size));
}
StartupReceiveResult NetworkStartupReceiver::receiveBlock(StartupEventBlock block) {
    StartupReceiveResult result;result.ghosts=std::move(block.ghosts);
    if(block.events.empty())return result; // count0 does not enter original block map
    if(pending_[block.index])throw std::runtime_error("Duplicate pending multiplayer event block");
    pending_[block.index]=std::move(block.events);
    while(pending_[nextBlock_]) {
        auto& events=*pending_[nextBlock_];
        for(auto& event:events)result.events.push_back(std::move(event));
        pending_[nextBlock_].reset();nextBlock_=(nextBlock_+1)&31;
    }
    return result;
}
size_t NetworkStartupReceiver::pendingBlocks()const {
    size_t count=0;for(const auto& block:pending_)count+=block.has_value();return count;
}
void ServerStartupState::apply(const std::vector<StartupEvent>& events) {
    for(const auto& event:events) {
        if(const auto* value=std::get_if<ServerContentEvent>(&event))content=*value;
        else if(const auto* value=std::get_if<ServerNameEvent>(&event))server=*value;
        else if(const auto* value=std::get_if<ServerChallengeEvent>(&event))challenge=*value;
        else if(const auto* value=std::get_if<SetLevelEvent>(&event)) {
            gameStatusAtLevel=gameStatus?std::optional<uint8_t>(gameStatus->status):std::nullopt;
            level=*value;timeLimit=value->timeLimit;
            announcedObjects.clear();announcedPlayers.clear();announcedVehicles.clear();
            localPlayerId.reset();databaseComplete.reset();
            lastCreatedObject.reset();lastCreatedPlayer.reset();lastVehicle.reset();
        }
        else if(const auto* value=std::get_if<ServerUpdateRateEvent>(&event))serverUpdateRate=value->rate;
        else if(const auto* value=std::get_if<ServerSessionIdEvent>(&event))sessionId=*value;
        else if(const auto* value=std::get_if<ServerMapEvent>(&event))lastMap=*value;
        else if(const auto* value=std::get_if<ServerGameRulesEvent>(&event)){rules=*value;timeLimit=value->timeLimit;}
        else if(const auto* value=std::get_if<ServerTimerSyncEvent>(&event)){
            // GameClient case 0x29 calls Game::setTimeLimit with the first
            // word. Reading the second word does not reset the client's clock.
            timeLimit=value->timeLimit;
            if(rules)rules->timeLimit=value->timeLimit;
        }
        else if(const auto* value=std::get_if<ServerWelcomeMessageEvent>(&event))lastWelcome=*value;
        else if(const auto* value=std::get_if<ServerGameStatusEvent>(&event))gameStatus=*value;
        else if(const auto* value=std::get_if<ServerScoreMessageEvent>(&event))lastScore=*value;
        else if(const auto* value=std::get_if<ServerDatabaseCompleteEvent>(&event))databaseComplete=*value;
        else if(const auto* value=std::get_if<ServerSetTeamEvent>(&event)) {
            lastTeam=*value;
            const auto player=announcedPlayers.find(value->playerId);
            if(player!=announcedPlayers.end())player->second.team=value->team;
        }
        else if(const auto* value=std::get_if<ServerCreateObjectEvent>(&event)) {
            lastCreatedObject=*value;announcedObjects[value->networkId]=*value;
        } else if(const auto* value=std::get_if<ServerCreateMultipleObjectsEvent>(&event)) {
            for(unsigned i=0;i<value->count;++i) {
                ServerCreateObjectEvent object;
                object.templateId=value->templateId;
                object.networkId=uint16_t(value->firstNetworkId+i);
                object.transform=ServerCreateObjectEvent::Transform{};
                announcedObjects[object.networkId]=std::move(object);
            }
        } else if(const auto* value=std::get_if<ServerDestroyObjectEvent>(&event)) {
            announcedObjects.erase(value->networkId);
        } else if(const auto* value=std::get_if<ServerDestroyPlayerEvent>(&event)){
            announcedPlayers.erase(value->playerId);announcedVehicles.erase(value->playerId);
            if(localPlayerId==value->playerId)localPlayerId.reset();
        } else if(const auto* value=std::get_if<ServerCreatePlayerEvent>(&event)) {
            lastCreatedPlayer=*value;announcedPlayers[value->playerId]=*value;
            announcedVehicles[value->playerId]=value->defaultVehicleId;
            if(!value->remote)localPlayerId=value->playerId;
        } else if(const auto* value=std::get_if<ServerSetVehicleEvent>(&event)) {
            lastVehicle=*value;announcedVehicles[value->playerId]=value->vehicleId;
        }else if(const auto* value=std::get_if<ServerExitVehicleEvent>(&event)){
            announcedVehicles.erase(value->playerId);
        }
        ++receivedEvents;
    }
}
} // namespace bf::net
