// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "network_startup.hpp"
#include "artillery_hud.hpp"
#include "artillery_spotting.hpp"
#include "object_free_camera_owner.hpp"
#include "player_manager.hpp"
#include "player_score.hpp"
#include "player_network_registration.hpp"
#include "player_render_view.hpp"
namespace bf {
class RemoteActorWorld143;
class OnlineMovementLog;
class ObjectSimpleOwner136;
class StandardMeshInstance;
struct ObjectSoldierLife151;
class ObjectDestroyQueue136;
class RemoteSpawnPointManager;
class RemoteScoreManager;
struct SpawnMenuView;
struct HudView;
struct GameplayMapPlayer;
struct GameplayMapInfantry;
struct PlayerNameTagSubject;
struct GameplayMapVehicle;
struct SpawnMapProfile;
struct KitMenuProfile;
class ConquestCaptureMessages;
class MenuLexicon;
struct ObjectContact;
struct RemoteInfantryView {
    ObjectNode* soldier=nullptr;
    ObjectNode* weapon=nullptr;
    bool sampled=false;
    float fov=1;
    std::optional<float> worldFieldOfView;
    simd::float4x4 renderRoot=matrix_identity_float4x4;
};
enum class RemoteControlMap {None,Infantry,LandSea,Air,Camera};
struct ObjectiveManager161;
struct Terrain;
struct RemoteGameWorldSettings {
    simd::float2 bounds{};
    PlayerNetworkMemoryState* memorySettings=nullptr;
    FreeCameraNetworkMemory* networkMemory=nullptr;
    std::function<std::unique_ptr<RemoteActorWorld143>(const ObjectFreeCameraNetworkServices&)> makeActorWorld;
    bool isAiLevel=false;
    ObjectiveManager161* objectives=nullptr;
    uint8_t enableFreeCamera=0; // Original zero-initialized shared setting.
    // GameClient +0x189. Both modes send numbered input to the server.
    bool clientsidePrediction=true;
    float simulationFps=30;
    PlayerRenderView* localView=nullptr;
    std::function<float()> viewDistance;
    std::function<void()> languageDirectoryUpdate;
    std::function<void(const std::string&)> playerDisconnected;
    std::function<bool()> aiMainPresent;
    std::function<std::optional<PlayerManagerClassInfo>(uint32_t)> playerClass;
    std::function<std::optional<ObjectNetworkableClassInfo>(uint32_t)> networkClass;
    ObjectSoundInitializationServices sound;
    // The retained remote level supplies the SAME construction managers used
    // by ordered loading. The fallback belongs only to isolated legacy fixtures.
    std::function<ObjectFreeCameraServices(const ObjectFreeCameraNetworkServices&)> sharedCameraServices;
    // Existing level-lifetime managers populated by ordered loading. Neither
    // missing binding is replaced with an empty manager or guessed groups.
    RemoteSpawnPointManager* spawnPoints=nullptr;
    RemoteScoreManager* scores=nullptr;
    ObjectDestroyQueue136* destruction=nullptr;
    ObjectIdentityRegistry* levelObjectIdentities=nullptr;
    std::function<ObjectSimpleOwner136*(ObjectNode&)> placedObjectOwner;
    // Actual WorldPref clock in seconds, used by BFPlayer's same-team medic
    // notification. Ghost interpolation timestamps use milliseconds instead.
    std::function<double()> worldTime;
    std::function<void(uint8_t,int)> localScoutPlaced;
    std::function<float(float,float)> terrainHeight;
    const Terrain* infantryTerrain=nullptr;
    std::function<void(const ObjectContact&)> vehicleSoldierImpact;
    float vehicleSoldierImpactRange=std::numeric_limits<float>::infinity();
    std::function<double()> presentationTime;
    std::shared_ptr<OnlineMovementLog> movementLog;
    bool captureTheFlag=false;
};
// One actual remote world/identity/network registry. Its templates and metadata
// MUST be the original ordered level owners: renderer object IDs are unrelated.
// Unsupported components remain explicit; this does not run a local server.
class RemoteGameWorld {
    struct Impl;std::unique_ptr<Impl> impl_;
    void predict(float worldMs,float peerMs,float carrierMs);
    PlayerScoreState receivedPlayerScores(std::array<ScoreboardTeam,3>*)const;
    void scoutMarker(ObjectNode&,uint16_t,bool);
    void toggleScoutCamera(const ScoutCamera*,const std::function<void(net::EncodedStartupReply)>&);
public:
    RemoteGameWorld(ObjectTemplateRegistry&,NetworkableInfoManager&,RemoteGameWorldSettings);
    ~RemoteGameWorld();
    RemoteGameWorld(const RemoteGameWorld&)=delete;
    void applyEvent(const net::StartupEvent&);
    // Completes a previously received, unresolved CreateObject using the real
    // factory's initialized object/component. Does not fabricate an actor or
    // repeat construction. Its owner and all callback sources must outlive us.
    void completeConstructedObject(ObjectNode&,uint16_t serverNetworkId,
        const ObjectNetworkRegistrationServices&);
    void applyGhosts(const net::NetworkGhostBatch&);
    void setClientsidePrediction(bool);
    std::optional<uint8_t> gameStatus()const;
    bool simulationActive()const;
    std::optional<std::string> roundClockText()const;
    void advanceSimulationTick();
    void sampleEngineSounds();
    void sampleRotationSounds();
    void updateTemporaryCameras(float seconds);
    V3 soundRootVelocity(ObjectNode& root)const;
    ArtillerySelection::Context artilleryContext()const;
    const ArtillerySelection& artillerySelection()const;
    std::vector<ScoutCamera> scoutCameras()const;
    std::optional<ArtilleryHudInput> artilleryHudInput()const;
    bool scoutViewActive()const;
    std::string selectedScoutName()const;
    void updateArtilleryTimer();
    void filterArtilleryInput(AiPlayerInput&,const std::function<void(net::EncodedStartupReply)>&);
    void updateAircraftParts(float);
    void dispatchReplicatedWeaponTriggers();
    void updateReplicatedHandWeapons(float);
    void updateVehicleSprings(float);
    void solveVehicleWheels();
    void applyLocalStationInput(const AiPlayerInput&,float);
    bool localFreeCameraEnabled()const;
    void applyLocalCameraInput(const AiPlayerInput&,float);
    void checkProjectileMessages(float seconds);
    void updateControlledObjects(float seconds);
    void updateLocalFeedback(float seconds);
    void predictSimulationObjects();
    void setConnectionType(int type);
    M4 displayTransform(ObjectNode&)const;
    void predict(float worldTimeMilliseconds);
    ObjectResponseRegistration* constructionResponse(ObjectNode&)const;
    ObjectSimpleOwner136* simpleOwner(ObjectNode&)const;
    bool immediateDestroy(ObjectNode&);
    void finishObjectUpdate();
    void destroyObjects();
    void visitObjects(const std::function<void(ObjectNode&,const ObjectTemplateDeclaration&)>&)const;
    uint64_t geometryRevision()const;
    void visitMeshes(const std::function<void(ObjectNode&,const StandardMeshInstance&)>&,bool visibleOnly=false,bool allLodLevels=false,const RenderLodFrame* frame=nullptr)const;
    void visitDisplayedMeshes(const std::function<void(ObjectNode&,const StandardMeshInstance&,const simd::float4x4&)>&,bool detached=false,const simd::float4x4* recordedEye=nullptr)const;
    void bindDebriefingPlayers(SpawnMenuView&,const std::string& alliedFlag,const std::string& axisFlag)const;
    void bindScoreboard(SpawnMenuView&)const;
    std::array<int,5> kitClassCounts()const;
    void presentScore(const net::ServerScoreMessageEvent&,ConquestCaptureMessages&,const MenuLexicon&)const;
    void beginClientFrame(double seconds,int inputCount,double fractionalTick,const std::function<void()>& receivePackets);
    void advanceRenderTime(double seconds,int inputCount,double fractionalTick=0);
    RemoteInfantryView updateLocalInfantryView(float seconds,bool replay=false);
    void filterLocalInfantryInput(AiPlayerInput&);
    void applyLocalInfantryInput(const AiPlayerInput&,float seconds);
    std::optional<bool> environmentSoundEnabled()const;
    bool closedSeat()const; // as JeepLiveWorld::closedSeat: the rain is muffled there
    // Every aircraft in the world now (the player's own too), by its registry number: the clouds' holes.
    std::vector<std::pair<uint32_t,simd::float3>> aircraftPositions()const;
    // Every vehicle of a category now (0 land, 1 sea, 2 air): the boats' wakes (0.18.0).
    std::vector<std::pair<uint32_t,simd::float3>> vehiclePositions(int category)const;
    void finishLocalInfantryFrame(float seconds);
    bool bindLocalHud(HudView&,const KitMenuProfile* kits=nullptr)const;
    PlayerConstruction* localPlayer()const;
    const ObjectSoldierLife151* soldierLife(ObjectNode&)const;
    bool playSoldierVoice(ObjectNode&,unsigned patch);
    PlayerConstruction* player(uint8_t)const;
    ObjectFreeCameraOwner* camera(uint16_t networkId)const;
    const PlayerNetworkRegistration& network()const;
    // Present only after actual local construction, camera binding and player
    // registration. Caller may then send the explicit player-created ACK.
    std::optional<uint8_t> takeCreatedLocalPlayer();
    // anchor (drawing only): when the camera is the first-person cockpit pose, that pose as {what it
    // hangs on, its place there}, so the hands and cockpit can be drawn without map-sized floats.
    bool cameraTransform(simd::float4x4&,float renderSeconds=0,bool forDrawing=false,std::pair<M4,M4>* anchor=nullptr)const;
    // displayTransform() as {the drawn pose of its root (or of a node placed absolutely), the node in that frame}.
    std::pair<M4,M4> displayAnchor(ObjectNode&)const;
    std::optional<int32_t> lastConfirmedInput()const;
    bool databaseReady()const;
    RemoteControlMap controlMap()const;
    std::optional<int> occupiedVehicleCategory()const;
    GameplayMapPlayer localMapPlayer(bool collectMarkers=true)const;
    int observerKitType()const;
    std::vector<GameplayMapInfantry> friendlyMapInfantry()const;
    std::vector<PlayerNameTagSubject> nameTagSubjects()const;
    std::vector<GameplayMapVehicle> mapVehicles(const GameplayMapPlayer&)const;
    bool updateMapControlPoints(SpawnMapProfile&,const ObjectIdentityRegistry&)const;
    int localCrosshairCameraMode()const;
    bool localCameraShowsCrosshair()const;
    // GameClient::setSpawnGroup only submits for its local player and a
    // nonzero group. Caller queues this body through the reliable event owner;
    // only later server events/ghosts change actual deployment state.
    std::optional<net::EncodedStartupReply> requestSpawn(PlayerConstruction&,int group)const;
    net::EncodedStartupReply requestKit(uint8_t kit)const;
};
}
