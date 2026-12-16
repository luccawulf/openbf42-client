// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "game_connection.hpp"
#include "network_auth.hpp"
#include "player_action.hpp"
#include <memory>

namespace bf { class OnlineMovementLog; }
namespace bf::net {
// Worker-thread owner for one original remote transport/event session. Polling
// never runs simulation or constructs a local hosted match. Credentials and
// content selection remain explicit caller responsibilities.
class GameSession {
public:
    enum class Phase {TransportReady,AuthenticationRequired,AuthenticationSent,LevelAnnounced,ReceivingDatabase,DatabaseAnnounced,Disconnected};
    static std::unique_ptr<GameSession> connect(const Endpoint&,const GameConnectionOptions& = {},int connectionType=0);
    ~GameSession();
    GameSession(const GameSession&)=delete;
    GameSession& operator=(const GameSession&)=delete;

    // Bounded wait (0..50ms); processes retained messages and original timers.
    // Errors/cancellation close this session before throwing. Peer disconnects
    // are recorded in result() without creating another connection.
    // simulationFrameCount comes from the owning original frame scheduler;
    // this network component never invents simulation frames to force sends.
    void poll(std::chrono::milliseconds maximumWait=std::chrono::milliseconds(0),int simulationFrameCount=0);
    // Internet/LAN join requests a server player before processing login.
    // The server assigns IDs and world objects; this queues only the original
    // request. Initial Internet join uses team0, independently of menu speed.
    void requestPlayer(std::string_view originalNameBytes,uint8_t team);
    void setConnectionType(int type);
    int connectionType()const noexcept;
    // Requires a received challenge and explicit, fully established fields.
    // Base selector -1 precedes the server-selected extra product, if any.
    // No stored keys, synthetic values or authentication success are inferred.
    void submitAuthentication(const std::vector<ChallengeResponseFields>& responses);
    // Call only after the original ordered content loader has produced this
    // checksum. A renderer finishing or a server announcing a map is not enough.
    void submitLevelLoaded(uint32_t verifiedContentChecksum);
    // Caller has constructed and registered the announced native player/world
    // objects. These never infer construction from received metadata alone.
    void submitPlayerCreated(uint8_t playerId);
    void submitDatabaseCreated();
    // Recovered gameplay owners serialize these events; the transport only
    // queues them after this level's actual database construction was ACKed.
    // Session replacement/cancellation must also be gated by its UI owner.
    void submitClientEvent(EncodedStartupReply);
    // Already numbered by the actual local player's action buffer. This does
    // not synthesize controls, run prediction or advance a simulation tick.
    void submitPlayerAction(const PlayerAction&);
    void setMovementLog(std::shared_ptr<OnlineMovementLog>);
    void disconnect() noexcept;
    bool isOpen()const noexcept;
    bool lostTransport()const noexcept;
    bool shouldWaitForMapChange(bool restartAnnounced,bool allowUnreserved)const noexcept;
    Phase phase()const noexcept;
    const GameConnectionResult& result()const noexcept;
    std::vector<StartupEvent> takeEvents();
    // Preserves event-before-ghost ordering within every original message.
    // takeEvents() is the legacy events-only adapter and rejects pending ghosts.
    std::vector<StartupReceiveResult> takePackets();
    size_t pendingEvents()const noexcept;
    uint32_t serverTimeMilliseconds()const noexcept;
private:
    struct Impl;
    explicit GameSession(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};
} // namespace bf::net
