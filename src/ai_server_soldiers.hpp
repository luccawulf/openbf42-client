// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_server_spawned_bot.hpp"
#include "ai_server_vehicle_sight.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_server_spawn_selection.hpp"
#include "jeep_live.hpp"
#include "server_soldier_actor.hpp"
namespace bf {
class AiServerPlacedSpawnWorld;
class AiBotObjectMap;
class PlayerManager;
class AiMainConstruction;
struct AiServerDamageHit;
class AiServerSoldiers {
    Vfs& assets_;
    SoldierPlayerOwners& players_;
    Scene scene_;
    ContactMaterialLoad contacts_;
    DamageMaterials damage_;
    SoldierInventoryCatalog inventory_;
    VehicleWeaponCatalog weapons_;
    VehicleModels inventoryWorldModels_; // Vehicle placements belong to the one AiServerPlacedSpawnWorld.
    JeepLiveWorld kits_;
    JeepLiveWorld* localProjectileWorld_=nullptr;
    std::function<ObjectNode*(int)> priorLocalProjectileControl_;
    AiTemplateRegistry templates_;
    AiWeaponTemplateRegistry weaponTemplates_;
    std::vector<AiStartupDiagnostic> declarationIssues_;
    AiHandWeaponWorld hand_;
    std::function<double()> time_;
    std::optional<AiServerSeatTail> seatTail_;
    const AiPathfindingSetup& path_;
    AiVehicleTemplateCaches vehicleTemplates_;
    std::vector<std::unique_ptr<AiRealPositions>> topologies_;
    std::vector<std::unique_ptr<AiServerVehiclePositions>> vehicles_;
    std::map<ObjectNode*,AiServerVehiclePositions*> vehicleObjects_;
    std::map<const VehicleCollisionGraph*,MountedSoldierIkBindings> mountedBindings_;
public:
    std::unique_ptr<AiInfantryEncounterSight> makeSight(Vfs&,const Terrain&,AiServerPlacedSpawnWorld&,AiBotObjectMap&,
        AiBotRuntime&,std::function<float()> sharedUniform,const std::vector<AiServerVehicleSight::Registration>* ordered=nullptr);
    void registerStaticCover(AiInfantryEncounterSight&);
    const auto& declarationIssues() const{return declarationIssues_;}
    ServerSoldierActors actors;
    AiServerSoldierWorld soldiers;
    AiServerSoldiers(Vfs& assets,const Terrain& terrain,const SoldierSpawnCatalog& spawns,
            SoldierPlayerOwners& players,ObjectIdentityRegistry& ids,AiKitRegistry& aiKits,
            AiLiveInformationWorld& live,const AiPathfindingSetup& path,ParticleRandom& random,
            const std::function<uint32_t()>& word,AiServerSoldierWorldSources services,const VehicleModels* placedModels=nullptr);
    ~AiServerSoldiers();
    AiServerSoldiers(const AiServerSoldiers&)=delete;
    std::unique_ptr<SoldierPreview> create(const IndependentSoldierSpawn&);
    // Called at vehicle creation, before any observer asks for side-specific Information.
    AiServerVehiclePositions& initializeVehicle(AiServerPlacedSpawnWorld&,VehicleCollisionGraph&);
    AiServerVehiclePositions* initializeVehicleIfPresent(AiServerPlacedSpawnWorld&,VehicleCollisionGraph&);
    AiServerVehiclePositions* vehicle(ObjectNode&)const;
    void removeVehicle(VehicleCollisionGraph&);
    void unbindHostedKits(){kits_.unbindHostedKitWorld(players_);}
    JeepLiveWorld& inventoryWorld(){return kits_;}
    void bindProjectileEvents(std::vector<AiRegisteredBot*>,AiMainConstruction&,std::function<float()> uniform,JeepLiveWorld* local=nullptr);
    void giveVirtualDamage(const AiServerDamageHit&,AiServerPlacedSpawnWorld&);
    void equip(SoldierPlayerOwner&,const std::string&);
    void bindSeatTail(AiServerSeatTail services){seatTail_.emplace(std::move(services));}
    // Local participants precede the subsequently registered AI players in
    // the one server poll. Each spawn transaction uses its actual owner.
    void updateBotSpawns(float dt,RespawnClock&,PlayerManager&,AiServerPlacedSpawnWorld&,
        const SoldierSpawnCatalog&,const ConquestState&,const PlayerControlServices&,
        const std::function<uint32_t()>& random,const std::function<void(SoldierPlayerOwner&)>& spawned,
        const std::function<void(SoldierPlayerOwner&,std::unique_ptr<SoldierPreview>)>& retain,
        const AiServerPlacedSpawnWorld::AdmitSpawnStation& admitSeat,
        std::vector<RespawnPlayer*> localPlayers,const RespawnClock::SpawnAttempt& spawnLocal);
};
}
