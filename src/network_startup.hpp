// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "network_chat161.hpp"
#include "player_weapon_statistics.hpp"
#include "network_ghost.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace bf::net {
struct ServerContentEvent {
    // mapId is the original content identity, not a SetLevel path/map name.
    std::string gameId, modId, mapId;
};
struct ServerNameEvent { std::string name; };
struct ServerResetMapEvent {uint32_t highestNetworkId;};
struct ServerTimerSyncEvent {uint32_t timeLimit{},secondWord{};};
struct ServerSimulationEvent {bool active{};float worldTimeSeconds{};};
struct ServerUpdateRateEvent {uint8_t rate{};};
struct ServerTriggerObjectSpawnerEvent {uint8_t objectId{};};
struct ServerHitFromPosEvent {
    uint8_t sector{},strength{};
    unsigned hudDirection()const{return unsigned(sector)+1;}
    float hudAlpha()const{return float(strength)/255.f;}
};
struct ServerRadioMessageEvent {uint16_t message;bool broadcast;uint8_t sender;};
struct ServerControlPointCapturedEvent {std::array<uint8_t,2> fields{};};
struct ServerChallengeEvent {
    std::array<uint8_t,10> challenge{};
    int32_t expansionId{-1};
    std::string modName;
    std::array<uint8_t,8> serverKey{};
};
// Authenticated level descriptor only. These network strings have not been
// validated as local paths, and receiving this event does not load a map.
struct SetLevelEvent {
    std::string levelPath, gameStartup;
    uint8_t timeAllowedOutsideWorld{};
    uint8_t maxNameTagDistance{};
    uint16_t maxNameTagDistanceScope{};
    uint8_t conFileCheckResult{}; // Server's Game::checkAllConFiles result.
    uint16_t team1Tickets{}, team2Tickets{};
    uint8_t minimumPlayers{};
    uint32_t timeLimit{}, gamePlayMode{};
};
struct ServerSessionIdEvent { std::string sessionId; };
struct ServerVoteEvent {
    uint8_t target{},votesCast{},votesAgainst{},votesNeeded{},voter{};
    float seconds{};
    uint8_t status{},kind{};
};
struct ServerMapEvent {
    bool addToMapList{};
    uint8_t gamePlayMode{};
    std::string mapName, modName;
};
struct ServerGameRulesEvent {
    float soldierFriendlyFireRatio{};
    bool externalViews{}, allowNoseCam{};
    // The authentication sender uses ticket ratio for modes2/4, attacker ratio
    // for mode5, and number of rounds for the other modes.
    float ticketRatioOrRounds{};
    uint32_t timeLimit{}, worldTime{};
    bool crosshairCenterPoint{};
};
struct ServerSpecialGameEvent { uint8_t kind{}; };
struct ServerWelcomeMessageEvent { int32_t index{}; std::string message; };
struct ServerGameStatusEvent {
    uint8_t status{};
    struct Restart { std::string reconnectToken, nextMod; };
    std::optional<Restart> restart; // Only present for original status5.
};
struct ServerScoreMessageEvent {
    uint8_t reason{}, playerId{};
    struct Detail {
        uint8_t otherPlayerId{};
        uint32_t objectTemplateId{};
        uint8_t extra{};
    };
    std::optional<Detail> detail; // Only transmitted for reasons3 and6.
};
struct ServerWeaponStatisticsEvent {
    PlayerWeaponStatistic kind;
    uint8_t lastIndex{},playerId{};
    struct Entry { uint32_t templateId{};uint16_t count{}; };
    std::array<Entry,10> entries{};
};
struct ServerDatabaseCompleteEvent {
    uint16_t spawnPointManagerId{}, scoreManagerId{};
};
struct ServerSetPlayerNameEvent {std::string name;uint8_t playerId{};};
struct ServerSetTeamEvent { uint8_t team{}, playerId{}; };
// These events describe server-owned objects/players. IDs are retained exactly;
// construction and registration belong to the receiving world, not this codec.
struct ServerCreateObjectEvent {
    uint32_t templateId{};
    uint16_t networkId{};
    struct Transform { std::array<float,3> position{}, rotation{}; };
    std::optional<Transform> transform;
};
struct ServerCreateMultipleObjectsEvent {
    uint32_t templateId{};
    uint16_t firstNetworkId{};
    uint8_t count{}; // Four bits; zero is legal and creates no objects.
};
struct ServerDestroyObjectEvent { uint16_t networkId{}; };
struct ServerDestroyPlayerEvent { uint8_t playerId{}; };
struct ServerCreatePlayerEvent {
    uint8_t team{}, spawnGroup{};
    bool remote{};
    uint8_t playerId{};
    uint16_t networkId{}, defaultVehicleId{}, defaultCameraId{}, kitId{};
    bool isAI{};
    std::string name;
};
struct ServerSetVehicleEvent { uint8_t playerId{}; uint16_t vehicleId{}; bool makeDefault=false; };
struct ServerTemporaryCameraEvent {uint16_t networkId{};};
struct ServerExitVehicleEvent { uint8_t playerId{}; bool exitPlayer=false; };
struct ServerHandlePickupEvent { uint8_t playerId{}; uint16_t itemNetworkId{}; };
struct ServerFlagHolderEvent { bool holding{}; uint8_t playerId{}; };

// Pure event encodings, including the seven-bit type, without block/datagram
// framing. Calling these does not prove that the relevant world work is done.
struct EncodedStartupReply { std::vector<uint8_t> bytes; size_t bitCount{}; };
EncodedStartupReply serializeLevelAck(uint32_t verifiedContentChecksum);
EncodedStartupReply serializeCreatePlayerAck(uint8_t createdPlayerId);
EncodedStartupReply serializeDatabaseCompleteAck();
// Client requests: no local actor creation or server-owned state changes.
EncodedStartupReply serializeSpawnRequest(uint8_t group,uint8_t kit);
EncodedStartupReply serializeSuicideRequest();
EncodedStartupReply serializeRadioMessage(const ServerRadioMessageEvent&);
EncodedStartupReply serializeChangeKitRequest(uint8_t kit);
EncodedStartupReply serializeScoutCameraRequest(uint8_t player,uint16_t object);
// SetTeamEvent4145b0. Client caller must be the actual local player and ignore
// team=-1 before narrowing, as GameClient404d14 does. The original leaves the
// second byte unwritten; native callers explicitly supply the local player ID.
EncodedStartupReply serializeSetTeamRequest(uint8_t team,uint8_t playerId);
EncodedStartupReply serializeVoteSelection(uint8_t kind,uint8_t target);
EncodedStartupReply serializeChatFragment(const ServerChatFragment&);
using StartupEvent=std::variant<ServerSpecialGameEvent,ServerChatFragment,ServerRadioMessageEvent,ServerVoteEvent,ServerContentEvent,ServerNameEvent,ServerChallengeEvent,
                                SetLevelEvent,ServerSessionIdEvent,ServerMapEvent,ServerResetMapEvent,
                                ServerGameRulesEvent,ServerWelcomeMessageEvent,ServerTimerSyncEvent,ServerHitFromPosEvent,ServerTriggerObjectSpawnerEvent,ServerControlPointCapturedEvent,
                                ServerSimulationEvent,ServerUpdateRateEvent,
                                ServerGameStatusEvent,ServerScoreMessageEvent,ServerWeaponStatisticsEvent,
                                ServerDatabaseCompleteEvent,ServerSetTeamEvent,ServerCreateObjectEvent,
                                ServerCreatePlayerEvent,ServerSetPlayerNameEvent,ServerSetVehicleEvent,ServerExitVehicleEvent,ServerTemporaryCameraEvent,ServerHandlePickupEvent,
                                ServerCreateMultipleObjectsEvent,ServerDestroyObjectEvent,ServerDestroyPlayerEvent,
                                ServerFlagHolderEvent>; // Append only. Match recordings retain the variant index.
struct StartupEventBlock {
    uint8_t index{};
    bool resent{};
    std::optional<uint32_t> debugSequence;
    std::vector<StartupEvent> events;
    std::optional<NetworkGhostBatch> ghosts;
};
struct StartupReceiveResult {
    std::vector<StartupEvent> events;
    std::optional<NetworkGhostBatch> ghosts;
};
// Original ClientConnection six-bit stream mask, then GameEventManager's
// 8/5/1-bit event count/block/resend header and seven-bit event type. All fields
// are contiguous. Unknown stream/event types are explicit errors: there is no
// length field with which they can safely be skipped. Startup supports only the
// recovered initial events and server metadata; this is not a
// world-update decoder or a complete authenticated server-database decoder.
StartupEventBlock decodeStartupMessage(const uint8_t*,size_t,bool debugSequence=false);

// Original received event-block ordering (32 block identifiers, initially0).
// Parsing is transactional; malformed packets cannot partially change state.
// Packet retransmission/loss belongs to NetworkDelivery and the sending event
// manager. The resend flag is informational to this receiver, as in retail.
class NetworkStartupReceiver {
public:
    // Events-only callers explicitly reject ghost data rather than dropping it.
    std::vector<StartupEvent> receiveMessage(const uint8_t*,size_t);
    // Apply returned ready events first, then this packet's ghost batch. Ghosts
    // are not delayed with a noncontiguous event block in the original client.
    StartupReceiveResult receivePacket(const uint8_t*,size_t);
    uint8_t nextBlockIndex()const{return nextBlock_;}
    size_t pendingBlocks()const;
private:
    StartupReceiveResult receiveBlock(StartupEventBlock);
    uint8_t nextBlock_{};
    std::array<std::optional<std::vector<StartupEvent>>,32> pending_;
};
struct ServerStartupState {
    std::optional<ServerContentEvent> content;
    std::optional<ServerNameEvent> server;
    std::optional<ServerChallengeEvent> challenge;
    std::optional<SetLevelEvent> level;
    std::optional<uint8_t> gameStatusAtLevel;
    std::optional<ServerSessionIdEvent> sessionId;
    // Last-observed summaries only. The ordered event result retains every
    // announcement for future consumers without growing a session history here.
    std::optional<ServerMapEvent> lastMap;
    std::optional<ServerGameRulesEvent> rules;
    std::optional<uint32_t> timeLimit;
    std::optional<uint8_t> serverUpdateRate;
    std::optional<ServerWelcomeMessageEvent> lastWelcome;
    std::optional<ServerGameStatusEvent> gameStatus;
    std::optional<ServerScoreMessageEvent> lastScore;
    std::optional<ServerDatabaseCompleteEvent> databaseComplete;
    std::optional<ServerSetTeamEvent> lastTeam;
    std::optional<ServerCreateObjectEvent> lastCreatedObject;
    std::optional<ServerCreatePlayerEvent> lastCreatedPlayer;
    std::optional<ServerSetVehicleEvent> lastVehicle;
    // Bounded by the original wire ID spaces. These are announcements only,
    // not a native world registry and not proof that database ACK is safe.
    std::map<uint16_t,ServerCreateObjectEvent> announcedObjects;
    std::map<uint8_t,ServerCreatePlayerEvent> announcedPlayers;
    std::map<uint8_t,uint16_t> announcedVehicles;
    std::optional<uint8_t> localPlayerId;
    size_t receivedEvents{};
    void apply(const std::vector<StartupEvent>&);
};
} // namespace bf::net
