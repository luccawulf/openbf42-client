// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_behaviors.hpp"
#include "ai_infantry_change.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_server_bot_movement.hpp"
#include "terrain.hpp"
#include "ai_cover_selection.hpp"
#include "ai_infantry_ground.hpp"
#include "ai_soldier_vision.hpp"
#include "ai_server_vehicle_score.hpp"
#include "ai_main_construction.hpp"
#include "ai_strategic_side.hpp"
#include "ai_server_spawn_selection.hpp"
#include "server_soldier_actor.hpp"

namespace bf {
namespace {
V3 stationPosition(const AiChangeInformation& station){
    const auto p=station.real?station.real->position():station.known->position();
    return {p[0],p[1],p[2]};
}
std::function<bool(V3&)> stationValidPosition(AiServerVehiclePositions& vehicle,const AiChangeInformation& station){
    if(!((station.real?station.real->flags:station.known->flags())&4u))return {};
    if(station.real)return [&vehicle,h=station.real->handle](V3& p){return vehicle.mobile().validPosition(h,p);};
    return [&vehicle,h=station.knownHandle](V3& p){return vehicle.knownValidPosition(h,p);};
}
}
std::function<std::optional<AiMoveToObjectTarget>(uint32_t)> originalAiServerMovementTargets(
        AiServerSoldierWorld& world,AiChangeObjects resolve,AiServerVehicleResolver vehicles,int side){
    return [resolve,vehicles,&world,side](uint32_t h)->std::optional<AiMoveToObjectTarget>{
        const auto* station=resolve(h);if(!station)return {};
        auto& object=station->real?*station->real->object:station->known->object();
        auto* vehicle=vehicles(object);
        AiMoveToObjectTarget target;
        target.position=[station]{return stationPosition(*station);};
        target.radius=station->radius;
        target.isPrimary=station->isPrimary;
        if(!vehicle){
            demand(world.primary().identity(object),"Change lost its target's Mobile component owner");
            if((station->real?station->real->flags:station->known->flags())&4u){
                target.mobileValidPosition=[station,h,&world,&object](V3& p){
                    return station->real?world.primary().mobile(object).validPosition(h,p):world.knowledge().mobile(h).validPosition(p);
                };
            }
            return target; // soldier Information is primary
        }
        target.mobileValidPosition=stationValidPosition(*vehicle,*station);
        target.primaryMobile=[resolve,vehicle,station,side]()->std::function<bool(V3&)>{
            const auto* hull=resolve(station->primaryInformation(side));
            return hull?stationValidPosition(*vehicle,*hull):std::function<bool(V3&)>{};
        };
        return target;
    };
}
std::shared_ptr<AiDecisionBehavior> AiServerSpawnBehaviorCatalog::ordinaryChange(
        const AiBehaviorDeclaration& d,AiRegisteredBot& registered,AiServerSoldierWorld& world,
        const AiServerVehicleResolver& vehicles,const AiBehaviorRegistry& registry){
    auto& bot=registered.bot();
    auto& player=registered.lifecycle().player();
    auto resolve=originalAiServerStationInformation(world,*actors_,*placements_,vehicles);
    AiInfantryChangePlanServices plan;
    plan.current=[resolve,&bot]{return resolve(bot.currentEquipment);};
    plan.resolve=resolve;
    plan.currentHandle=[&bot]{return bot.currentEquipment;};
    plan.side=[&bot]{return bot.side;};
    plan.clearContext=[&bot]{bot.clearScriptContext();};
    auto& own=player.soldier()->state().object;
    auto* passenger=player.soldier()->seated()?vehicles(*player.controlledObject()):nullptr;
    if(passenger){
        auto& control=passenger->control(*player.controlledObject());
        plan.vehicleControls=[&control](uint32_t h)->const auto&{return control.property(h);};
        const auto& definition=passenger->position(*player.controlledObject()).definition;
        if(definition.plugins[2]&&definition.plugins[5]&&definition.plugins[5]->control3d){
            plan.flight=originalAiServerPlaneMotion(bot,world,*passenger,*actorTerrain_,
                [this]{return actorMain_->clock().timeIncrease();});
        }
    }else{
        plan.control=&world.primary().control(own);
        plan.mobile=&world.primary().mobile(own);
    }
    plan.input=&bot.input;
    plan.isDead=registered.lifecycle().schedule().isDead;
    plan.conditions=[resolve](uint32_t h)->std::optional<AiConditionObject>{
        const auto* v=resolve(h);if(!v)return {};
        return AiConditionObject{[v]{return stationPosition(*v);},{},{}};
    };
    demand(navigation_.has_value(),"Infantry Change requires the level navigation");
    plan.navigation=&navigation_->pathfinding;
    plan.createMovement=[&bot](AiMoveToFindingArguments args){
        demand(bool(bot.movement),"Rear station approach lost its active movement");
        return bot.movement->moveToPoint(std::move(args));
    };
    plan.createMoveToObject=[this,&world,&bot,resolve,vehicles](AiMoveToObjectFindingArguments arguments){
        demand(bot.movement&&navigation_,"Infantry Change requires the bot's active navigation");
        return bot.movement->moveToObject(std::move(arguments),navigation_->pathfinding,
            originalAiServerMovementTargets(world,resolve,vehicles,bot.side));
    };
    AiOnFootChangeServices change;
    auto search=[this,&world,&registered,&bot,&player,resolve,vehicles,passenger](bool full){
        auto* actor=player.soldier();
        demand(actor&&actors_->crewPlayer(actor->state().object)==&player&&
            (passenger?actor->seated():player.controlledObject()==&actor->state().object),
            "Change lost the registered soldier or passenger station");
        // Only primary Unit records can enter these two grids. PrimaryShared
        // publishes to grid 0 during init. Neutral PrimaryReal publishes only
        // after a side lookup, observation or team transition. The corresponding
        // server paths validate that source when they execute.
        const auto& templates=world.primary().declarations();
        if(full)placements_->visitCollisionGraphs([&](VehicleCollisionGraph& graph,const VehicleRootPhysics&){
            for(size_t i=0;i<graph.nodes.size();++i){
                auto& object=graph.nodes[i]->object;
                if(world.information().initialized(object))continue;
                const auto& n=graph.model.nodes[i];auto name=n.properties.find("aitemplate");
                if(name==n.properties.end())continue;
                const auto* d=templates.definition(name->second);
                if(!d||d->secondary||!(d->pluginMask&8u))continue;
                if(d->commonKnowledge||world.information().attached(object)||
                    (n.type=="playercontrolobject"&&placements_->occupyingPlayer(object)))
                    throw std::runtime_error("Infantry Change requires published Unit grid registration for "+n.name);
            }
        });
        auto* grids=world.sources().grids();demand(grids,"Change requires the registered BFEnvironment grids");
        auto* side=actorMain_->strategicSide(bot.side);
        demand(side&&navigation_,"Infantry Change lost its strategic side and pathfinding");
        const auto& strengths=side->strengths();
        auto scores=originalAiServerVehicleUrgency(registered,world,vehicles,*placements_,*actorMain_,navigation_->areas,resolve,
            strengths.enemyBattle,strengths.enemyCategories);
        auto weights=originalAiChangeWeights(bot.inclinations.fire,bot.inclinations.movement);
        AiOnFootHardwareServices hardware;
        hardware.score=[&scores,weights](uint32_t h,bool other){
            return originalAiVehicleUrgency(h,other,weights.first,weights.second,scores);
        };
        auto soldier=world.knowledge().world().getInformation(actor->state().object,bot.side);
        hardware.soldierPathType=[&]{return world.primary().mobile(actor->state().object).searchType(soldier);};
        hardware.validPosition=[this](int type,V3 p){return navigation_->pathfinding.isValidPosition(type,{p.x,p.z});};
        hardware.traceValidPoint=[this](int type,AiMapPoint from,AiMapPoint to){
            AiMapPoint found;
            return originalAiCoverTraceValidPoint(navigation_->pathfinding,type,from,to,found);
        };
        hardware.radioStrength=[this,&bot](unsigned channel){
            auto* radio=navigation_->capacity.radio();demand(radio,"Infantry Change requires the registered radio");
            return radio->strength(channel,bot.id());
        };
        hardware.runwayClear=[&world,grids,&vehicles](const AiChangeInformation& aircraft,int side){
            auto& object=aircraft.real?*aircraft.real->object:aircraft.known->object();
            auto* vehicle=vehicles(object);
            demand(vehicle,"Runway check requires the aircraft's Physical component");
            const auto bounds=aircraft.real?vehicle->physical(object).localBounds(aircraft.real->handle):
                vehicle->knownLocalBounds(aircraft.knownHandle);
            const auto& matrix=aircraft.real?aircraft.real->transformation():aircraft.known->transformation();
            auto volume=originalAiRunwayFrustum(matrix,bounds.maximum-bounds.minimum);
            auto blocks=[&](void* token){
                if(token==aircraft.real||token==aircraft.known)return false;
                uint32_t types;
                if(auto* real=world.information().identify(token))types=real->types;
                else{
                    auto* known=world.knowledge().world().identify(token);
                    demand(known,"Runway grid contains an unknown generation");types=known->types();
                }
                return (types&0x4000u)&&!(types&(0x400000u|0x40u));
            };
            std::vector<uint32_t> obstacles;
            for(int gridSide:{0,side})grids->grid(gridSide,true).withinFrustum(volume,obstacles,blocks);
            return obstacles.empty();
        };
        hardware.terrainNormal=[this](float x,float z){return actorTerrain_->facetedCollisionSurfaceAt(x,z).normal;};
        hardware.equipmentPathType=[&world,&vehicles](const AiChangeInformation& candidate){
            auto& node=candidate.real?*candidate.real->object:candidate.known->object();
            if(auto* vehicle=vehicles(node))return vehicle->mobile().objectProperty().vehicleNumber;
            return world.primary().mobile(node).objectProperty().vehicleNumber;
        };
        if(passenger)return originalAiCheckMountedHardware(world.information(),world.knowledge(),*grids,bot.currentEquipment,soldier,
                bot.side,full,resolve,hardware);
        return originalAiCheckOnFootHardware(world.information(),world.knowledge(),*grids,bot.currentEquipment,bot.side,resolve,&hardware);
    };
    change.search=[search]{return search(true);};
    if(passenger)change.cheapPassengerSearch=[search]{return search(false);};
    change.equipmentAge=[&bot,&world]{
        demand(bot.refreshedAt.has_value(),"Change requires BotMain's last equipment update time");
        return float(world.time()-*bot.refreshedAt);
    };
    change.orderFactor=[&bot,id=d.id]{
        return bot.orders().isOrderedBehavior(id)&&bot.morale().takingOrders()&&bot.orders().targets(id).empty()?
            bot.memory().orderedFactor:1.f;
    };
    change.bailAllowed=[this,&bot,&world,&player,resolve]{
        auto* actor=player.soldier();
        demand(actor,"Change lost its soldier");
        auto& soldier=actor->state().object;
        const auto h=world.knowledge().world().getInformation(soldier,bot.side);
        const auto* infantry=resolve(h);
        if(!infantry)return false;
        const auto* own=world.information().lookup(bot.currentEquipment);
        demand(own&&own->object==player.controlledObject()&&navigation_,"Change lost the controlled equipment generation");
        const auto* seat=resolve(own->handle);
        const bool fixedPrimary=!(own->flags&4u)&&seat->isPrimary();
        if((infantry->real?infantry->real->flags:infantry->known->flags())&4u){
            auto& mobile=world.primary().mobile(soldier);
            const auto p=own->position();
            if(navigation_->pathfinding.isValidPosition(mobile.objectProperty().vehicleNumber,{p[0],p[2]}))
                mobile.setValidPosition({p[0],p[1],p[2]});
            else if(!seat->unitProperty().useNoPathfindingToGetToObject&&!fixedPrimary)return false;
        }
        // BBChange::isBailAllowed returns before the objects-below scan for fixed primaries.
        if(fixedPrimary)return true;
        auto radius=[&]{return seat->radius();};
        for(uint32_t object:originalAiObjectsBelow(bot,world,*own,radius)){
            const auto* under=resolve(object);
            if(under&&((under->real?under->real->types:under->known->types())&0x08000000u))return false;
        }
        return true;
    };
    change.missingEntryProvider=[this,resolve,vehicles,&registry,&bot](uint32_t h)->const char*{
        const auto* station=resolve(h);
        if(!station)return "Selected equipment Information has expired";
        auto& object=station->real?*station->real->object:station->known->object();
        auto* vehicle=vehicles?vehicles(object):nullptr;
        if(!vehicle)return "Selected equipment requires a vehicle station";
        const auto& graph=vehicle->graph();
        const auto pco=graph.modelIndex.controlOwner(graph.index(object));
        if(!pco)return "Selected station has no controllable ancestor";
        auto& controller=graph.nodes[*pco]->object;
        if(auto missing=placements_->missingBotStationProvider(controller,bot.side))return missing;
        if(!supportsMountedChange(*vehicle,controller,registry))
            return "Selected vehicle needs its mounted AI behaviors";
        return nullptr;
    };
    if(passenger){
        auto switchSeat=seatSwitchAdmission(registered,world,vehicles,registry);
        change.missingEntryProvider=[resolve,&bot,switchSeat,hasFlight=plan.flight.has_value()](uint32_t h)->const char*{
            const auto* seat=resolve(bot.currentEquipment);const auto* target=resolve(h);
            if(!seat||!target)return "Selected passenger equipment has expired";
            if(seat->primaryInformation(bot.side)==target->primaryInformation(bot.side))return switchSeat(h);
            if((seat->real->flags&4u)&&(seat->real->types&0x10u)&&!hasFlight)return "Airborne Change requires an authored 3D control component";
            // A non-Mobile passenger uses the standard exit before approaching another hull.
            return nullptr;
        };
    }
    return originalAiOnFootCurrentEquipmentChange(d,std::move(change),std::move(plan),&bot.decisions().updateEquipmentRequested);
}
}
