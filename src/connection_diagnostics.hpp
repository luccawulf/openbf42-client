// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "game_connection.hpp"
#include "network_read_error.hpp"
#include <array>
#include <ctime>
#include <sstream>
#include <string_view>
#include <system_error>

namespace bf::net {
// Native troubleshooting only; this does not affect the original protocol.
// Deliberately accepts no packet bytes, keys, challenge/response strings,
// passwords, server text or arbitrary exception messages.
struct ConnectionAttemptDiagnostic {
    enum class Stage {Connecting,ReceivingDetails,PreparingAuthentication,AwaitingMap,LoadingMap,MapLoaded};
    enum class Product {Unknown,BaseGame,RoadToRome,SecretWeapons,Other};
    // Retain the failed stage, never the underlying message. A menu or
    // script failure can include a local path, profile or server-supplied text.
    enum class ContentProblem {None,MenuVisit,MenuPicture,MenuStartup,World,Other};
    static ContentProblem classifyContentProblem(std::string_view boundary){
        auto starts=[&](std::string_view prefix){return boundary.substr(0,prefix.size())==prefix;};
        if(starts("Main or Internet menu paint requires"))return ContentProblem::MenuPicture;
        if(starts("Main-menu resource history")||starts("A fresh Main to Internet")||
           starts("Returning from Instant Battle")||starts("The first map shown after Instant Battle")||
           starts("The selected Instant Battle thumbnail"))return ContentProblem::MenuVisit;
        if(starts("Menu startup stopped")||starts("Original startup resource history")||
           starts("Original renderer hardware profile")||starts("Original VideoOptions::update"))return ContentProblem::MenuStartup;
        if(starts("Remote world initialization"))return ContentProblem::World;
        return ContentProblem::Other;
    }
    static const char* contentProblemName(ContentProblem problem){
        switch(problem){
        case ContentProblem::None:return "none";
        case ContentProblem::MenuVisit:return "menu_visit";
        case ContentProblem::MenuPicture:return "menu_picture";
        case ContentProblem::MenuStartup:return "menu_startup";
        case ContentProblem::World:return "world";
        case ContentProblem::Other:return "other";
        }return "other";
    }
    static Product classifyProduct(std::string_view text) {
        auto matches=[text](std::string_view expected){
            if(text.size()!=expected.size())return false;
            for(size_t i=0;i<text.size();++i){
                const unsigned char c=text[i];
                if((c>='A'&&c<='Z'?c+32:c)!=static_cast<unsigned char>(expected[i]))return false;
            }
            return true;
        };
        if(text.empty())return Product::Unknown;
        if(matches("bf1942"))return Product::BaseGame;
        if(matches("xpack1"))return Product::RoadToRome;
        if(matches("xpack2"))return Product::SecretWeapons;
        return Product::Other;
    }
    static const char* productName(Product product) {
        switch(product){
        case Product::Unknown:return "unknown";
        case Product::BaseGame:return "base";
        case Product::RoadToRome:return "road-to-rome";
        case Product::SecretWeapons:return "secret-weapons";
        case Product::Other:return "other";
        }return "unknown";
    }
    Endpoint endpoint;
    Stage stage=Stage::Connecting;
    uint64_t elapsedMilliseconds{};
    uint64_t authenticationPreparationMilliseconds{},authenticationQueuedMilliseconds{};
    bool cancelled{},failed{},contentIncomplete{};
    ContentProblem contentProblem=ContentProblem::None,browserProblem=ContentProblem::None;
    bool restartedMenu{};
    bool accepted{},contentReceived{},challengeReceived{},authenticationQueued{},levelReceived{},databaseReceived{};
    size_t gameplayPackets{};
    uint32_t rejectionCode{};
    uint32_t clientBuild{};
    uint32_t clientGameVersion{},compiledExecutableIdentity{};
    int systemError{};
    uint64_t receiveErrors{},sendErrors{},ignoredPeers{};
    int lastReceiveError{},lastSendError{};
    uint16_t acceptedPeerPort{};
    Product announcedProduct=Product::Unknown,challengeProduct=Product::Unknown;
    int32_t expansionSelector{};
    // Planned credential categories only: bit0=base, bit1=Road to Rome.
    // Zero means no supported plan was recorded; never a key or response digest.
    uint8_t plannedCredentialKinds{};
    GameDeliveryDiagnostics delivery;
    std::optional<NetworkReadFault> readFault;
    explicit ConnectionAttemptDiagnostic(Endpoint selected):endpoint(std::move(selected)){}
    void observe(const GameConnectionResult& result) {
        accepted=result.accepted;contentReceived=bool(result.startup.content);
        challengeReceived=bool(result.startup.challenge);levelReceived=bool(result.startup.level);
        databaseReceived=bool(result.startup.databaseComplete);gameplayPackets=result.receivedGameplayPackets;
        announcedProduct=result.startup.content?classifyProduct(result.startup.content->gameId):Product::Unknown;
        challengeProduct=result.startup.challenge?classifyProduct(result.startup.challenge->modName):Product::Unknown;
        expansionSelector=result.startup.challenge?result.startup.challenge->expansionId:0;
        rejectionCode=result.rejectionCode;
        receiveErrors=result.socketDiagnostics.receiveErrorCount;sendErrors=result.socketDiagnostics.sendErrorCount;
        ignoredPeers=result.socketDiagnostics.ignoredPeerDatagrams;
        lastReceiveError=result.socketDiagnostics.lastReceiveError;lastSendError=result.socketDiagnostics.lastSendError;
        acceptedPeerPort=result.socketDiagnostics.acceptedPeerPort;
        delivery=result.deliveryDiagnostics;
    }
    const char* stageName()const {
        switch(stage){
        case Stage::Connecting:return "connecting";
        case Stage::ReceivingDetails:return "receiving-details";
        case Stage::PreparingAuthentication:return "checking-game-files";
        case Stage::AwaitingMap:return "awaiting-map";
        case Stage::LoadingMap:return "loading-map";
        case Stage::MapLoaded:return "map-loaded";
        }return "unknown";
    }
    const char* failureContext()const {
        switch(stage){
        case Stage::Connecting:return "Could not establish a connection to the server.";
        case Stage::ReceivingDetails:return "The connection stopped while receiving the server's game details.";
        case Stage::PreparingAuthentication:return "The connection stopped while checking the installed game files.";
        case Stage::AwaitingMap:
            if(delivery.authenticationEventsQueued&&delivery.authenticationEventsAcknowledged==delivery.authenticationEventsQueued)
                return "The server received the login reply but did not announce a map.";
            if(delivery.authenticationEventsSent)
                return "The connection stopped after the login reply was transmitted, before the server announced a map.";
            return "The connection stopped before the queued login reply was transmitted.";
        case Stage::LoadingMap:return "The connection stopped while loading the server's map.";
        case Stage::MapLoaded:return "The connection stopped after the server's map loaded.";
        }return "The multiplayer connection stopped.";
    }
    std::string jsonLine()const {
        // Endpoint text comes from the selected address, not a server packet.
        // Bound and escape it so one malformed address cannot inject log lines.
        std::string host;static constexpr char hex[]="0123456789abcdef";
        for(size_t i=0;i<endpoint.host.size()&&i<253;++i){
            const auto c=static_cast<unsigned char>(endpoint.host[i]);
            if(c=='"'||c=='\\'){host+='\\';host+=char(c);}
            else if(c<32||c>=127){host+="\\u00";host+=hex[c>>4];host+=hex[c&15];}
            else host+=char(c);
        }
        std::ostringstream out;out<<std::boolalpha;
        const char* receipt="none";
        switch(delivery.levelReceipt){
        case GameDeliveryDiagnostics::LevelReceipt::None:break;
        case GameDeliveryDiagnostics::LevelReceipt::Queued:receipt="queued";break;
        case GameDeliveryDiagnostics::LevelReceipt::Sent:receipt="sent";break;
        case GameDeliveryDiagnostics::LevelReceipt::Delivered:receipt="delivered";break;
        }
        out<<"{\"schema\":6,\"client_build\":"<<clientBuild<<",\"unix_seconds\":"<<std::time(nullptr)<<",\"host\":\""<<host<<"\",\"port\":"<<endpoint.port
           <<",\"client_game_version\":"<<clientGameVersion<<",\"compiled_executable_identity\":"<<compiledExecutableIdentity
           <<",\"stage\":\""<<stageName()<<"\",\"elapsed_ms\":"<<elapsedMilliseconds
           <<",\"cancelled\":"<<cancelled<<",\"failed\":"<<failed<<",\"content_incomplete\":"<<contentIncomplete
           <<",\"content_problem\":\""<<contentProblemName(contentProblem)<<"\",\"restarted_menu\":"<<restartedMenu
           <<",\"browser_problem\":\""<<contentProblemName(browserProblem)<<"\""
           <<",\"accepted\":"<<accepted<<",\"content_received\":"<<contentReceived
           <<",\"challenge_received\":"<<challengeReceived<<",\"authentication_queued\":"<<authenticationQueued
           <<",\"announced_product\":\""<<productName(announcedProduct)<<"\",\"challenge_product\":\""<<productName(challengeProduct)<<"\""
           <<",\"expansion_selector\":"<<expansionSelector<<",\"planned_credential_kinds\":"<<unsigned(plannedCredentialKinds&7)
           <<",\"level_received\":"<<levelReceived<<",\"database_received\":"<<databaseReceived
           <<",\"level_receipt\":\""<<receipt<<"\""
           <<",\"gameplay_packets\":"<<gameplayPackets<<",\"rejection_code\":"<<rejectionCode
           <<",\"system_error\":"<<systemError<<",\"receive_errors\":"<<receiveErrors<<",\"send_errors\":"<<sendErrors
           <<",\"ignored_peers\":"<<ignoredPeers<<",\"last_receive_error\":"<<lastReceiveError
           <<",\"last_send_error\":"<<lastSendError<<",\"accepted_peer_port\":"<<acceptedPeerPort
           <<",\"auth_preparation_ms\":"<<authenticationPreparationMilliseconds<<",\"auth_queued_ms\":"<<authenticationQueuedMilliseconds
           <<",\"packets_sent\":"<<delivery.packetsSent<<",\"packet_reports\":"<<delivery.packetReports
           <<",\"packets_lost\":"<<delivery.packetsLost<<",\"send_window_stalls\":"<<delivery.sendWindowStalls
           <<",\"pings_sent\":"<<delivery.pingsSent<<",\"pings_received\":"<<delivery.pingsReceived
           <<",\"auth_events_queued\":"<<delivery.authenticationEventsQueued<<",\"auth_events_sent\":"<<delivery.authenticationEventsSent
           <<",\"auth_events_acknowledged\":"<<delivery.authenticationEventsAcknowledged
           <<",\"first_auth_send_ms\":"<<delivery.firstAuthenticationSendMilliseconds<<",\"last_receive_ms\":"<<delivery.lastReceiveMilliseconds
           <<",\"pending_events\":"<<delivery.pendingEvents<<",\"pending_packets\":"<<delivery.pendingPackets
           <<",\"received_packet_types\":[";
        for(size_t i=0;i<delivery.receivedPacketTypes.size();++i){if(i)out<<',';out<<delivery.receivedPacketTypes[i];}
        out<<"]";
        if(readFault){
            const auto& f=*readFault;
            out<<",\"read_fault\":{\"stage\":\""<<f.stageName()<<"\",\"id\":"<<f.id
               <<",\"property\":"<<f.property<<",\"template_class\":"<<f.templateClass
               <<",\"bit\":"<<f.bit<<",\"limit\":"<<f.limit<<",\"requested\":"<<f.requested<<"}";
        }
        out<<"}\n";
        return out.str();
    }
};
}
