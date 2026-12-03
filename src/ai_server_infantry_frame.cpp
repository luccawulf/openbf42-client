// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_infantry_frame.hpp"
#include "ai_soldier_armament_runtime.hpp"
#include "ai_server_passenger_frame.hpp"
#include "ai_server_spawn_selection.hpp"
#include "jeep_live.hpp"
#include "server_numbered_seat.hpp"
namespace bf {
bool originalAiHostedVirtualHandWeaponSupported(const AiFireWeapon& weapon){
    const auto& gun=weapon.firearm().definition();
    return originalAiHostedPrimaryWeaponSupported(gun)||(weapon.definition().healing&&gun.magazineType==1);
}

AiServerInfantryFrame::AiServerInfantryFrame(JeepLiveWorld& kits,AiServerPlacedSpawnWorld& placed,PlayerManager& manager)
    :world_(kits),placed_(placed),players_(manager){
    try{
        placed.visitCollisionGraphs([this](VehicleCollisionGraph& graph,const VehicleRootPhysics& physics){
            addVehicle(graph,physics);
        });
    }catch(...){
        for(auto* graph:placements_)world_.collisions.remove(*graph);
        throw;
    }
}
void AiServerInfantryFrame::addVehicle(VehicleCollisionGraph& graph,const VehicleRootPhysics& physics){
    if(auto* dynamics=placed_.dynamics(graph))world_.collisions.add(graph,dynamics);
    else world_.collisions.addPlaced(graph,physics);
    placements_.push_back(&graph);
}
void AiServerInfantryFrame::removeVehicle(VehicleCollisionGraph& graph){
    world_.collisions.remove(graph);placements_.erase(std::find(placements_.begin(),placements_.end(),&graph));
}
AiServerInfantryFrame::~AiServerInfantryFrame(){
    for(auto* graph:placements_)world_.collisions.remove(*graph);
}
SoldierPlayerOwner& AiServerInfantryFrame::active(PlayerConstruction& player)const{
    demand(players_.findId(player.identity().id())==&player,"Server infantry requires its registered BFPlayer identity");
    auto* owner=player.nativeOwner();
    demand(owner&&owner->bot&&player.isAi()&&owner->player.alive&&owner->soldier(),
        "Living infantry phases require a materialized living AI BFPlayer");
    // simulatePlayerPhysics/Collisions re-query the current controlled object.
    auto* controlled=player.controlState().controlled;
    demand(controlled&&owner->controlledObject()==controlled,"Server player phase lost its controlled object");
    if(!owner->soldier()->seated())demand(controlled==&owner->soldier()->state().object,
        "On-foot server input requires control of the player's soldier");
    return *owner;
}
bool AiServerInfantryFrame::exitVehicle(PlayerConstruction& player){
    demand(bool(vehicleExit_),"Vehicle Use requires the original toggleEntryPoint");
    auto station=placed_.occupiedStation(active(player));
    return vehicleExit_(player,[&](V3 a,V3 b){
        return world_.scenery.intersectsLine(a,b)||world_.collisions.intersectsLine(a,b,station.graph.nodes.front()->object);
    });
}
bool AiServerInfantryFrame::inputAndNormal(PlayerConstruction& player,float dt,double gameTime){
    demand(dt==1.f/30,"Canonical infantry input requires the supported original 30 Hz simulation");
    auto& owner=active(player);
    auto& queue=player.identity().actions();
    const auto* next=queue.nextQueued();
    std::optional<uint32_t> actionIndex=next?next->index:std::nullopt;
    uint32_t* sequence=clientActionSequences_&&next?&(*clientActionSequences_)[owner.player.id]:nullptr;
    if(sequence&&!actionIndex)actionIndex=*sequence;
    if(owner.soldier()->seated()){
        auto use=[this](PlayerConstruction& p){return exitVehicle(p);};
        const bool updated=originalServerPassengerInputAndNormal(player,players_,placed_,dt,gameTime,switchSeat_,use,[&]{
            world_.validateIndependentEquipment(owner,true);
            return finishOnFoot(owner,gameTime,actionIndex);
        },actionIndex);
        if(sequence)++*sequence;
        return updated;
    }
    demand(owner.soldier()->canBeginPlayerSimulation(),"Server infantry cannot begin another root input phase");
    // Preflight unsupported controls before mutating the actual FIFO. An
    // empty FIFO decodes retained input then clears every value in consume().
    if(next){
        // The normal toggle gate precedes any on-foot entry lookup. A held Use
        // after a successful exit can legitimately arrive inside that cooldown.
        auto check=*next;
        if(check.payload.buttons&(uint64_t(1)<<(10-8))){
            demand(vehicleEntry_||!originalServerVehicleToggleReady(gameTime,owner.player.lastVehicleToggle),"On-foot Use requires the requested bot vehicle entry");
            check.payload.buttons&=~(uint64_t(1)<<(10-8));
        }
        if(check.payload.buttons&1u){
            auto* item=owner.hand.inventory?owner.hand.inventory->selectedItem():nullptr;
            demand(item,"Primary input requires an equipped item");
            const auto& state=item->firearms();const auto& gun=state.definition();
            // Magazine type 1 sends the equipped item's recovery message.
            // Repair and medic packs have no projectile or dispersion input.
            if(gun.magazineType!=1){
                demand(actionIndex||state.fakeFire()||state.deviation()<=.009999999776482582f,
                    "Dispersed shot requires the player's input index");
                if(!originalAiHostedPrimaryWeaponSupported(gun))throw std::runtime_error("Bot "+std::to_string(owner.player.id)+
                    " primary input reached "+gun.name+" (projectile "+gun.projectile+", mag "+std::to_string(gun.magazineType)+
                    ", delay "+std::to_string(gun.fireDelay)+", hide "+std::to_string(gun.hideDuringFireTime)+")");
            }
        }
        world_.validateMovementAction(check,true);
        // For another controlled PCO these bits request vehicle seats at
        // 0x3f6d34. Only the default Soldier's numbered messages are bound.
        if(next->payload.buttons&(uint64_t(0xff)<<(14-8)))
            demand(player.identity().defaultVehicle()==player.controlState().controlled,
                "Numbered server input requires the vehicle seat dispatcher");
    }
    world_.validateIndependentEquipment(owner,true);
    owner.aiInput=queue.consume().input;
    if(sequence)++*sequence;
    if(owner.aiInput.test(10)&&originalServerVehicleToggleReady(gameTime,owner.player.lastVehicleToggle)){
        demand(player.identity().defaultVehicle()==player.controlState().controlled,"On-foot Use requires the soldier as default PCO");
        vehicleEntry_(player);
        // A missing networkable can make enterVehicle return false even after
        // BFPlayer changed PCO. The input phase follows the actual controlled object.
        if(owner.soldier()->seated())
            return originalServerNewStationInputAndNormal(player,players_,placed_,dt,gameTime,switchSeat_,actionIndex);
    }
    return finishOnFoot(owner,gameTime,actionIndex);
}
bool AiServerInfantryFrame::finishOnFoot(SoldierPlayerOwner& owner,double gameTime,std::optional<uint32_t> actionIndex){
    demand(owner.soldier()->canBeginPlayerSimulation(),"Restored soldier cannot begin its server input phase");
    // simulatePlayerUpdate calls checkPlayerTriggers at 0x402ba8, before
    // the soldier's own input at 0x402bc4 and its normal subtree at 0x402c08.
    auto& actor=*owner.soldier();
    world_.fireIndependentHand(owner,owner.aiInput.test(8),actionIndex);
    if(owner.aiInput.test(25))world_.pickupIndependentItem(owner);
    if(owner.aiInput.test(24))world_.reloadIndependentHand(owner);
    for(unsigned action=14;action<=21;++action){
        if(!owner.aiInput.test(action))continue;
        const auto lower=actor.lowerAnimation()->flags();
        if(actor.dead()||(lower&2))continue;
        actor.recoveryState().beginMessage();
        owner.hand.inventory->selectNumbered(int(action-13),lower,gameTime,owner.hand.recoil.remaining);
    }
    demand(world_.beginIndependentPlayerNormal(owner,owner.aiInput,gameTime),"Server infantry input stopped before its original normal-update completion");
    return true; // 0x402c34 publishes +163 and this Playing/AI branch returns one.
}
void AiServerInfantryFrame::integrate(PlayerConstruction& player){
    auto& actor=*active(player).soldier();
    if(actor.seated())originalServerPassengerPhysics(player,players_,placed_);
    else actor.integratePlayerSimulation();
}
void AiServerInfantryFrame::updateGrids(const std::function<void()>& notifyEarlierMovers,const std::vector<SoldierPreview*>& corpses){
    std::vector<SoldierPreview*> cohort,mounted;
    for(auto* actor:corpses)if(!actor->removed()){
        (actor->seated()?mounted:cohort).push_back(actor);
    }
    for(auto* player:players_.players()){
        auto* owner=player->nativeOwner();
        demand(owner&&owner->bot,"Server infantry grids require a materialized AI player list");
        if(!owner->soldier()||owner->soldier()->removed())continue;
        auto& actor=*owner->soldier();
        // Seat attachment removes the child from both the culler and the
        // ordinary mobile map. Its PCO remains a child of the vehicle root.
        const bool registered=actor.registeredCollisionMover();
        demand(registered!=actor.seated(),"Soldier grid membership disagrees with its physical attachment");
        if(registered)cohort.push_back(&actor);
        else mounted.push_back(&actor);
    }
    auto ordered=SoldierPreview::prepareGridCohort(cohort);
    auto actors=ordered;actors.insert(actors.end(),mounted.begin(),mounted.end());
    world_.collisions.beginServerFrame(actors,localProjectileTargets_?localProjectileTargets_():std::vector<SoldierPreview*>{});
    if(notifyEarlierMovers)notifyEarlierMovers();
    SoldierPreview::finishGridCohort(ordered);
}
void AiServerInfantryFrame::collide(PlayerConstruction& player){
    auto& actor=*active(player).soldier();
    if(actor.seated()){
        originalServerPassengerCollisions(player,players_,placed_,[this](VehicleDynamics& body){
            world_.scenery.beginVehicle();world_.collisions.beginVehicle(body);
        });
        return;
    }
    actor.finishPlayerSimulation(world_.collisions.frameStamp(),[this,&actor](float dt){world_.collisions.gatherSoldier(actor,dt);});
}
}
