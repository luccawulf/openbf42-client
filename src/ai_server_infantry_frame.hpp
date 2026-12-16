// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "player_manager.hpp"
#include "ai_server_passenger_frame.hpp"
#include "vehicle_weapons.hpp"
namespace bf {
inline bool originalAiHostedPrimaryWeaponSupported(const VehicleWeaponDefinition& gun){
    return (gun.magazineType==0||gun.magazineType==2)&&!gun.projectile.empty();
}
class AiFireWeapon;
bool originalAiHostedVirtualHandWeaponSupported(const AiFireWeapon&);
class JeepLiveWorld;
class AiServerPlacedSpawnWorld;
class VehicleCollisionGraph;
struct VehicleRootPhysics;
// Living BFPlayer phases for on-foot soldiers, passengers and landing craft drivers. The calling server
// retains the original per-player/ordinary-world phase order. The placed
// graph, existing inventory world and manager must all outlive the adapter.
class AiServerInfantryFrame {
    JeepLiveWorld& world_;
    AiServerPlacedSpawnWorld& placed_;
    PlayerManager& players_;
    AiServerSeatSwitch switchSeat_;
    using VehicleExit=std::function<bool(PlayerConstruction&,const std::function<bool(V3,V3)>&)>;
    VehicleExit vehicleExit_;
    std::function<bool(PlayerConstruction&)> vehicleEntry_;
    std::optional<std::map<int,uint32_t>> clientActionSequences_;
    bool finishOnFoot(SoldierPlayerOwner&,double gameTime,std::optional<uint32_t> actionIndex);
    std::vector<VehicleCollisionGraph*> placements_;
    std::function<std::vector<SoldierPreview*>()> localProjectileTargets_;
    SoldierPlayerOwner& active(PlayerConstruction&)const;
public:
    AiServerInfantryFrame(JeepLiveWorld&,AiServerPlacedSpawnWorld&,PlayerManager&);
    ~AiServerInfantryFrame();
    AiServerInfantryFrame(const AiServerInfantryFrame&)=delete;
    // The Mac AI action producer leaves its last word unwritten. Only the
    // playable client substitutes that player's own FIFO packet ordinal.
    void useClientActionSequences(){clientActionSequences_.emplace();}
    void bindLocalProjectileTargets(decltype(localProjectileTargets_) source){localProjectileTargets_=std::move(source);}
    void bindVehicleEntry(decltype(vehicleEntry_) enter){vehicleEntry_=std::move(enter);}
    void bindVehicleExit(VehicleExit exit){vehicleExit_=std::move(exit);}
    void bindSeatSwitch(AiServerSeatSwitch change){switchSeat_=std::move(change);}
    bool exitVehicle(PlayerConstruction&);
    bool inputAndNormal(PlayerConstruction&,float frameDelta,double gameTime);
    void addVehicle(VehicleCollisionGraph&,const VehicleRootPhysics&);
    void removeVehicle(VehicleCollisionGraph&);
    void integrate(PlayerConstruction&);
    // The admitted initial placements precede spawned soldier object IDs. All
    // collision culler changes precede both groups of AI notifications.
    void updateGrids(const std::function<void()>& notifyEarlierMovers={},const std::vector<SoldierPreview*>& corpses={});
    void collide(PlayerConstruction&);
};
}
