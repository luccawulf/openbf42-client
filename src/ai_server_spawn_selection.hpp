// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_strategic_runtime.hpp"
#include "ai_real_positions.hpp"
#include "soldier_lifecycle.hpp"
namespace bf {
struct Terrain;
struct ObjectWorldGridParameters;
struct VehicleRootPhysics;
class ArmorState;
class VehicleDynamics;
class ContactMaterials;
class VehicleCollisionGraph;
struct ObjectNode;
struct AiServerSpawnSeat;
struct VehiclePosition;
class VehicleSeatCamera;
struct AiServerOccupiedStation {
    VehicleCollisionGraph& graph;
    const VehiclePosition& position;
    VehicleSeatCamera& camera;
    std::map<size_t,VehicleSeatCamera>& registeredCameras;
    const std::vector<VehiclePosition>& registeredPositions;
};
class SoldierPlayerOwner;
class SoldierPreview;
class PlayerConstruction;
struct PlayerControlServices;
struct ObjectFreeCameraNetworkServices;
class PlayerControlNetworkable;
class SimpleObjectNetworkable;
struct AiMainGlobals;
struct AiEnvironmentGlobals;

// Ordinary static point, real terrain and global bounds. Vehicle points require
// their live generation, transform, armor and an actual entry query if reached.
SpawnPointInputs originalServerGroundSpawnInputs(const SoldierSpawnPoint&,const Terrain&);

class PlayerNetworkServerClients;
class PlayerManager;
class AiLiveInformationWorld;
struct AiServerSeatTail {
    PlayerNetworkServerClients& clients;
    std::function<bool()> aiEnabled;
    // BotManager's getBotByPlayerId, then the actual registered AIPlayer/BFPlayer.
    std::function<SoldierPlayerOwner*(int)> registeredBotPlayer;
    // Optional Setup+624 game-event logger. Absent in the dedicated snapshot.
    std::function<void(PlayerConstruction&,const AiServerSpawnSeat&)> logEntry;
    std::function<void(PlayerConstruction&,ObjectNode*)> changedVehicle={};
    std::function<double()> worldTime={};
    std::function<void(PlayerConstruction&)> reenterSoldier={};
    std::function<void(SoldierPlayerOwner&)> suspendHand={};
};
// Supplied placements start unoccupied, then accept canonical server entries.
// Models, terrain and attached actors must outlive this placement world.
class JeepLiveWorld;
class AiServerPlacedSpawnWorld {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::function<void()> prepareLivingExit(PlayerConstruction&,AiServerOccupiedStation,const M4&,
        const PlayerControlServices&,AiLiveInformationWorld&,const PlayerManager&,const AiServerSeatTail&,bool fake=false);
public:
    AiServerPlacedSpawnWorld(const VehicleModels&,const Terrain&);
    // Physical placements retain the ordinary vehicle providers and materials for their whole lifetime.
    AiServerPlacedSpawnWorld(const VehicleModels&,const Terrain&,const ContactMaterials&);
    // In a listen server, vehicle ownership stays with the client world. All AI
    // queries and simulation phases use those exact graph and Armor objects.
    AiServerPlacedSpawnWorld(const VehicleModels&,const Terrain&,JeepLiveWorld&);
    bool borrowsVehicleBodies() const;
    JeepLiveWorld* localWorld() const;
    bool seatOccupied(const VehicleCollisionGraph&,size_t owner) const;
    const SoldierPlayerOwner* mapVehicleOccupant(const VehicleDynamics&) const;
    // BFfindEntryPoint's separate occupied fallback. The caller first tries
    // its empty result; team/AI/liveness belong to BotManager, after selection.
    SoldierPlayerOwner* occupiedEntryCandidate(V3 position,float searchRadius=3) const;
    int rootTeam(const VehicleCollisionGraph&) const;
    int rootCollisionPlayer(const VehicleCollisionGraph&,double worldTime) const;
    void bindLocalSoldierInformation(AiLiveInformationWorld*);
    void setLocalSeat(VehicleCollisionGraph&,size_t owner,bool occupied,bool fake=false);
    ~AiServerPlacedSpawnWorld();
    // InitNetworkableComp uses the PCO class only for nested PCOs. Root PCO
    // networkables dispatch through the separate SimpleObject factory.
    void addHostedVehicle(size_t,const ObjectFreeCameraNetworkServices&);
    void removeHostedEntry(VehicleCollisionGraph&);
    void initializeNestedPcoNetworks(const ObjectFreeCameraNetworkServices&);
    const PlayerControlNetworkable* nestedNetwork(ObjectNode&)const;
    void initializeRootPcoNetworks(const ObjectFreeCameraNetworkServices&);
    const SimpleObjectNetworkable* rootNetwork(ObjectNode&)const;
    // The supplied position owner stays alive across entry; actual Real side
    // providers are required when the PCO reaches its root AI side transition.
    void bindRealPositions(AiRealPositions&,AiRealPositions::SideOwner,
        std::function<bool(ObjectNode&,int)> canPublishLocalTeam={});
    void unbindRealPositions(AiRealPositions&);
    SpawnPointInputs inputs(const SoldierSpawnPoint&,int groupTeam)const;
    // Enumerates the actual placed object generations in declaration order.
    void visitCollisionGraphs(const std::function<void(VehicleCollisionGraph&,const VehicleRootPhysics&)>&)const;
    // Catalogue enumeration only. The manager caller supplies its established runtime object order.
    VehicleDynamics* dynamics(const VehicleCollisionGraph&) const;
    void visitDynamics(const std::function<void(VehicleDynamics&)>&) const;
    void refreshEntryCuller(VehicleCollisionGraph&);
    void dropSpawnedObject(VehicleCollisionGraph&);
    bool spawnerHolding(VehicleCollisionGraph&) const;
    // Tail of one live, admitted ObjectSpawner frame after its slot loop, separate from simulation ticks.
    bool updateAdmittedSpawnerHold(VehicleCollisionGraph&);
    bool pcoOccupied(ObjectNode&) const;
    int pcoCameraIndex(const VehicleCollisionGraph&,size_t owner) const;
    int pcoTeam(ObjectNode&) const; // PCO+190 on this station, distinct from its root.
    SoldierPlayerOwner* occupyingPlayer(ObjectNode& pco)const;
    // The selected PCO, its physical SeatObject and its entry-initialized camera.
    AiServerOccupiedStation occupiedStation(SoldierPlayerOwner&) const;
    ObjectWorldGridParameters gridParameters() const;
    VehicleRootPhysics& rootBody(VehicleCollisionGraph&);
    // Direct CID_Armor component on this object, without an ancestor walk.
    const ArmorState* directArmor(ObjectNode&)const;
    M4 pointWorld(const SoldierSpawnPoint&)const;
    // Reads the current parent root transform and linear/angular velocity at this world position.
    V3 pointVelocity(const SoldierSpawnPoint&,V3 worldPosition)const;
    // Called after physical attachment. Returns the outer GameServer::enterVehicle
    // result, which checks the current controlled object's networkable. Canonical
    // BFPlayer control independently identifies successful PCO::enter.
    bool transferControl(PlayerConstruction&,const AiServerSpawnSeat&,const PlayerControlServices& nonVehicle,
        AiLiveInformationWorld&,const PlayerManager&,const AiServerSeatTail*);
    void enterGuidedControl(PlayerConstruction&,VehicleCollisionGraph&,bool fake,const PlayerControlServices&,
        AiLiveInformationWorld&,const PlayerManager&,const AiServerSeatTail&);
    void exitGuidedControl(PlayerConstruction&,bool fake,const PlayerControlServices&,
        AiLiveInformationWorld&,const PlayerManager&,const AiServerSeatTail&);
    bool switchNumberedSeat(PlayerConstruction&,const VehiclePosition&,const PlayerControlServices&,
        AiLiveInformationWorld&,const PlayerManager&,const AiServerSeatTail&);
    std::function<void()> releaseDeadStation(PlayerConstruction&,ObjectNode& deathCamera,const PlayerControlServices&,double time);
    // SimpleObject lifetime expiry reaches GameServer::destroyObject before
    // collision queries. Release the corpse attachment, disable it now and
    // return its deferred completion; an already replaced occupant is untouched.
    std::function<void()> destroyExpiredSoldier(SoldierPreview&);
    void exitForReSpawn(PlayerConstruction&,const PlayerControlServices&,AiLiveInformationWorld&,
        const PlayerManager&,const AiServerSeatTail&);
    bool toggleOccupiedSeat(PlayerConstruction&,const PlayerControlServices&,AiLiveInformationWorld&,
        const PlayerManager&,const AiServerSeatTail&,const std::function<bool(V3,V3)>& blocked);
    using EnterControl=std::function<bool(SoldierPlayerOwner&,const AiServerSpawnSeat&)>;
    using AdmitSpawnStation=std::function<bool(SoldierPlayerOwner&,ObjectNode&)>;
    bool enterAtSpawn(SoldierPlayerOwner&,double worldTime,const EnterControl&,const AdmitSpawnStation& admit={});
    // The ordinary AI toggle asks BotManager for the exact Change target. Only the
    // forced, enter-on-spawn variant searches the entry grid for a nearby station.
    bool enterRequested(SoldierPlayerOwner&,double worldTime,const std::function<ObjectNode*()>& requested,const EnterControl&);
    const char* missingBotStationProvider(ObjectNode& pco,int side) const;
};

class AiServerSpawnSelection {
public:
    using PointInputs=std::function<SpawnPointInputs(const SoldierSpawnPoint&)>;
    AiServerSpawnSelection(const SoldierSpawnCatalog&,const std::vector<AiStrategicAreaRuntime*>&,
        const AiMainGlobals&,const AiEnvironmentGlobals&,PointInputs,std::function<float()> sharedUniform);
    AiServerSpawnSelection(const AiServerSpawnSelection&)=delete;
    AiSpawnEnvironment environment();
    void markGroupPositionDirty(int group);
private:
    const SoldierSpawnCatalog& catalog_;
    const std::vector<AiStrategicAreaRuntime*>& areas_;
    const AiMainGlobals& main_;const AiEnvironmentGlobals& environment_;
    PointInputs pointInputs_;std::function<float()> uniform_;
    std::vector<int> groupScratch_;
    struct CachedPosition {uint64_t membershipRevision;AiSpawnWorldPosition position;};
    std::map<int,CachedPosition> groupPositions_;
    std::map<const AiStrategicAreaRuntime*,AiSpawnStrategicObject> areaViews_;
    const std::vector<int>& groups(int side);
    bool active(int side,int group)const;
    AiSpawnWorldPosition position(int group);
    const AiSpawnStrategicObject* area(int id);
    const AiSpawnStrategicObject* closest(AiSpawnWorldPosition,int side);
};
}
