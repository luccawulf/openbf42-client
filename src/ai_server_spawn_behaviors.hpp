// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_server_spawned_bot.hpp"
#include "ai_infantry_scout_behavior.hpp"
#include "ai_infantry_decision.hpp"
#include "ai_infantry_take_cover_behavior.hpp"
#include "ai_server_infantry_navigation.hpp"

namespace bf {
class AiMainConstruction;
class ServerSoldierActors;
class AiServerPlacedSpawnWorld;
struct Terrain;
// Keeps the globally constructed BBScout declaration owners distinct from
// each bot's slot within them. Attach constructed() before reading AIBehaviour CON.
class AiServerSpawnBehaviorCatalog {
    AiLiveInformationWorld& world_;
    const AiInterpreterSetup* settings_;
    std::function<int()> maxBots_;
    std::optional<AiServerInfantryNavigationWorld> navigation_;
    const ServerSoldierActors* actors_=nullptr;
    const AiServerPlacedSpawnWorld* placements_=nullptr;
    AiPlayerCameraServices camera_;
    AiMainConstruction* actorMain_=nullptr;
    const Terrain* actorTerrain_=nullptr;
    AiInfantryEncounterSight* coverSight_=nullptr;
    AiInfantryTakeCoverPlanServices onFootCoverPlan(AiRegisteredBot&,AiServerSoldierWorld&,const AiInfantryTakeCoverBehaviorServices&);
    std::shared_ptr<AiDecisionBehavior> groundVehicleCover(const AiBehaviorDeclaration&,AiRegisteredBot&,
        AiServerSoldierWorld&,AiServerVehiclePositions&,const AiServerVehicleResolver&,const AiInfantryFireDecisionServices&);
    std::shared_ptr<AiDecisionBehavior> onFootScout(const AiBehaviorDeclaration&,AiRegisteredBot&,AiServerSoldierWorld&,AiScoutDummyWorld&,AiFireTargetServices);
    std::function<const char*(uint32_t)> seatSwitchAdmission(AiRegisteredBot&,AiServerSoldierWorld&,
        AiServerVehicleResolver,const AiBehaviorRegistry&);
    std::shared_ptr<AiDecisionBehavior> ordinaryChange(const AiBehaviorDeclaration&,AiRegisteredBot&,AiServerSoldierWorld&,
        const AiServerVehicleResolver&,const AiBehaviorRegistry&);
    std::shared_ptr<AiDecisionBehavior> landingCraftChange(const AiBehaviorDeclaration&,AiRegisteredBot&,
        AiServerSoldierWorld&,const AiServerVehicleResolver&,const AiBehaviorRegistry&);
    std::shared_ptr<AiDecisionBehavior> vehicleScout(const AiBehaviorDeclaration&,AiRegisteredBot&,
        AiServerSoldierWorld&,const AiServerVehicleResolver&,AiScoutDummyWorld&);
    std::shared_ptr<AiDecisionBehavior> onFootMedic(const AiBehaviorDeclaration&,AiRegisteredBot&,AiServerSoldierWorld&,const AiServerVehicleResolver&);
    using Key=std::pair<int,int>;
    std::shared_ptr<AiDecisionBehavior> fixedSeatMovement(const AiBehaviorDeclaration&,AiBotMainOwner&,
        AiServerSoldierWorld&,AiServerVehiclePositions&,int equipment);
    std::map<Key,std::vector<float>> fixedMovement_;
    std::vector<std::unique_ptr<AiScoutDummyWorld>> scoutOwners_;
    std::map<Key,AiScoutDummyWorld*> activeScouts_;
    std::vector<std::unique_ptr<AiFireTargetShared>> fireOwners_;
    std::map<Key,AiFireTargetShared*> activeFire_;
public:
    AiServerSpawnBehaviorCatalog(AiLiveInformationWorld& world,std::function<int()> maxBots,const AiInterpreterSetup* settings=nullptr)
        :world_(world),settings_(settings),maxBots_(std::move(maxBots)){}
    // Admission follows the station Unit, its plug-ins and its installed interpreter.
    bool supportsMountedChange(AiServerVehiclePositions&,ObjectNode&,const AiBehaviorRegistry&)const;
    void bindInfantryWorld(const AiBotCapacitySettings& c,const AiStrategicAreaRegistry& areas,
            const AiPathfindingSetup& path,std::function<float()> uniform){
        navigation_.emplace(AiServerInfantryNavigationWorld{c,areas,path,std::move(uniform)});
    }
    void bindInfantryActorWorld(const ServerSoldierActors& actors,const AiServerPlacedSpawnWorld& placements,
            AiPlayerCameraServices camera,AiMainConstruction& main,const Terrain& terrain){
        actors_=&actors;placements_=&placements;camera_=std::move(camera);actorMain_=&main;actorTerrain_=&terrain;
    }
    void bindInfantryFireWorld(const Terrain&,AiMainConstruction&,AiBotProjectileSlots&,const ServerSoldierActors&,
        std::function<float()> viewDistance,AiServerVehicleResolver);
    // Bind services owned by this registered soldier for full decision passes.
    std::function<void(SoldierPlayerOwner&)> teleportBot;
    std::function<AiInfantryFireDecisionServices(AiRegisteredBot&,AiServerSoldierWorld&)> infantryFire;
    std::function<AiInfantryTakeCoverBehaviorServices(AiRegisteredBot&,AiServerSoldierWorld&)> infantryCover;
    void bindInfantryCoverWorld(const Terrain&,AiMainConstruction&,const ServerSoldierActors&,AiInfantryEncounterSight&,
        AiServerVehicleResolver);
    void constructed(int vehicle,const AiBehaviorDeclaration&);
    const AiScoutDummyWorld* scout(int vehicle,int behavior)const;
    AiScoutDummyWorld& requireScout(int vehicle,int behavior){return *activeScouts_.at({vehicle,behavior});}
    AiFireTargetShared& requireFire(int vehicle,int behavior){return *activeFire_.at({vehicle,behavior});}
    std::unique_ptr<AiBotBehaviorSet> controlled(AiRegisteredBot&,AiServerSoldierWorld&,
        const AiBehaviorRegistry&,AiInterpreterSetup&,const AiServerVehicleResolver&);
    std::unique_ptr<AiBotBehaviorSet> soldier(AiRegisteredBot&,AiServerSoldierWorld&,
        const AiBehaviorRegistry&,AiInterpreterSetup&);
};
}
