// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_behaviors.hpp"
#include "ai_infantry_special.hpp"
#include "ai_server_infantry_frame.hpp"
#include "ai_cover_selection.hpp"
#include "ai_infantry_encounter_sight.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_main_construction.hpp"
#include "ai_server_bot_movement.hpp"
#include "terrain.hpp"

namespace bf {
namespace {
V3 medicPosition(const AiMedicInformation& view){
    const auto p=view.real?view.real->position():view.known->position();return {p[0],p[1],p[2]};
}
// The friendly-grid predicate reads side and flags before it asks for any
// component. Scenery and enemy observations can therefore be filtered here
// without constructing a soldier view or reading an enemy's live health.
class MedicWorld {
    AiServerSoldierWorld& world_;
    AiServerVehicleResolver vehicles_;
    std::map<uint32_t,AiMedicInformation> views_;
    std::function<bool(V3&)> mobilePosition(const AiMedicInformation& view,uint32_t h){
        if(!((view.real?view.real->flags:view.known->flags())&4u))return {};
        auto& object=view.real?*view.real->object:view.known->object();
        if(world_.primary().identity(object)){
            if(view.real)return [this,&object,h](V3& p){return world_.primary().mobile(object).validPosition(h,p);};
            return [this,h](V3& p){return world_.knowledge().mobile(h).validPosition(p);};
        }
        auto* v=vehicles_?vehicles_(object):nullptr;demand(v,"Medic approach requires its target Mobile");
        if(view.real)return [v,h](V3& p){return v->mobile().validPosition(h,p);};
        return [v,h](V3& p){return v->knownValidPosition(h,p);};
    }
public:
    MedicWorld(AiServerSoldierWorld& world,AiServerVehicleResolver vehicles)
        :world_(world),vehicles_(std::move(vehicles)){}
    const AiMedicInformation* resolve(uint32_t h){
        const auto* real=world_.information().lookup(h);
        const auto* known=real?nullptr:world_.knowledge().world().lookup(h);
        if(!real&&!known){views_.erase(h);return nullptr;}
        auto& v=views_[h];
        if(v.real==real&&v.known==known)return &v;
        v={};v.real=real;v.known=known;v.knownHandle=h;
        auto& object=real?*real->object:known->object();
        auto& primary=world_.primary();
        if(primary.identity(object)){
            if(real){
                auto& physical=primary.physical(object);
                v.health=[&physical,h]{return physical.health(h);};
                v.radius=[&physical,h]{return physical.radius(h);};
                v.strengthType=[&physical,h]{return physical.strengthType(h);};
                v.updateObject=[&primary,&object]{primary.updateObject(object);};
            }else{
                auto& physical=world_.knowledge().physical(h);
                v.health=[&physical]{return physical.health();};
                v.radius=[&physical]{return physical.radius();};
                v.strengthType=[&physical]{return physical.strengthType();};
            }
            v.unitProperty=[this,&object]()->const AiUnitProperty&{
                const auto* own=world_.information().information(object);
                demand(own,"Medic target lost its soldier's Unit");
                return world_.primary().unit(object).property(own->handle);
            };
        }else if(auto* vehicle=vehicles_?vehicles_(object):nullptr){
            demand(vehicle->owns(object),"Medic vehicle resolver returned another object");
            if(real){
                v.strengthType=[vehicle,&object,h]{return vehicle->physical(object).strengthType(h);};
                v.health=[vehicle,&object,h]{return vehicle->physical(object).health(h);};
                v.radius=[vehicle,&object,h]{return vehicle->physical(object).radius(h);};
            }else{
                v.strengthType=[vehicle,h]{return vehicle->knownStrengthType(h);};
                v.health=[vehicle,h]{return vehicle->knownHealth(h);};
                v.radius=[vehicle,h]{return vehicle->knownRadius(h);};
            }
            v.unitProperty=[vehicle,&object]()->const AiUnitProperty&{return vehicle->unit(object).objectProperty();};
        }
        return &v;
    }
    std::optional<AiMoveToObjectTarget> movementTarget(uint32_t h,int side){
        const auto* view=resolve(h);if(!view)return {};
        auto& object=view->real?*view->real->object:view->known->object();
        return AiMoveToObjectTarget{[view]{return medicPosition(*view);},view->radius,mobilePosition(*view,h),
            [this,&object]{return world_.information().isPrimary(object);},
            [this,&object,side]()->std::function<bool(V3&)>{
                auto* v=vehicles_?vehicles_(object):nullptr;demand(v,"Medic approach requires the selected secondary's primary");
                auto* primary=v->position(object).primary;if(!primary)return {};
                const auto h=v->informationForSide(primary->object,side);
                const auto* root=resolve(h);return root?mobilePosition(*root,h):std::function<bool(V3&)>{};
            }};
    }
    const AiMedicInformation& gridInformation(void* token){
        if(const auto* real=world_.information().identify(token))return *resolve(real->handle);
        auto& knowledge=world_.knowledge().world();const auto* known=knowledge.identify(token);
        demand(known,"Medic grid contains an unregistered Information generation");
        return *resolve(knowledge.getInformation(known->object(),known->observerSide()));
    }
};
}

std::shared_ptr<AiDecisionBehavior> AiServerSpawnBehaviorCatalog::onFootMedic(
        const AiBehaviorDeclaration& d,AiRegisteredBot& registered,AiServerSoldierWorld& world,
        const AiServerVehicleResolver& vehicles){
    auto& bot=registered.bot();auto& player=registered.lifecycle().player();
    auto* controlled=player.controlledObject();
    demand(navigation_&&actorTerrain_&&controlled&&player.soldier()&&controlled==&player.soldier()->state().object,
        "Medic requires the registered soldier, level and pathfinding owners");
    auto views=std::make_shared<MedicWorld>(world,vehicles);
    AiMedicAssistServices s;
    s.current=[views,&bot]{return views->resolve(bot.currentEquipment);};
    s.resolve=[views](uint32_t h){return views->resolve(h);};
    s.side=[&bot]{return bot.side;};
    s.grid=[&world](int side,bool units)->AiInformationGrid&{
        auto* grids=world.sources().grids();demand(grids,"Medic needs the published BFEnvironment grids");
        return grids->grid(side,units);
    };
    s.gridInformation=[views](void* token)->const AiMedicInformation&{return views->gridInformation(token);};
    s.armament=&world.primary().armament(*controlled);s.mobile=&world.primary().mobile(*controlled);
    s.strengthClasses=[]{return 6;}; // AISettings::getNBattleStrengths
    s.waterHeight=[this](float,float){return actorTerrain_->waterLevel;};
    s.terrainHeight=[this](float x,float z){return actorTerrain_->facetedCollisionSurfaceAt(x,z).height;};
    s.terrainNormal=[this](float x,float z){return actorTerrain_->facetedCollisionSurfaceAt(x,z).normal;};
    s.pointIsValid=[this](int type,AiMapPoint p){return navigation_->pathfinding.isValidPosition(type,p);};
    s.traceValidPoint=[this](int type,AiMapPoint from,AiMapPoint to,AiMapPoint& out){
        return originalAiCoverTraceValidPoint(navigation_->pathfinding,type,from,to,out);
    };
    s.isOrderedBehavior=[&bot](uint8_t id){return bot.orders().isOrderedBehavior(id);};
    s.isTakingOrders=[&bot]{return bot.morale().takingOrders();};
    s.orderList=[&bot](uint8_t id)->const auto&{return bot.orders().targets(id);};
    s.orderedMemoryFactor=[&bot]{return bot.memory().orderedFactor;};
    s.radioValue=[this,&bot](unsigned channel){
        auto* radio=navigation_->capacity.radio();demand(radio,"Medic needs the published radio");
        return radio->strength(channel,bot.id());
    };
    s.setFiringTarget=[this,&world,&bot](uint32_t target){
        originalAiSetFiringTarget(bot.firing,bot.fireCorrection,target,{
            [&world]{return world.time();},
            [&world](uint32_t h)->ObjectNode*{
                if(auto* real=world.information().lookup(h))return real->object;
                if(auto* known=world.knowledge().world().lookup(h))return &known->object();
                return nullptr;
            },[this,&bot]{actorMain_->collision().projectiles().remove(bot.id());}});
    };
    AiMedicPlanServices p;
    if(world.virtualInfantryShot)p.supportsVirtualWeapon=originalAiHostedVirtualHandWeaponSupported;
    p.targetUsesVirtualFire=[this,views](uint32_t h){
        const auto* view=views->resolve(h);
        if(!view)return false;
        auto& object=view->real?*view->real->object:view->known->object();
        auto* target=actorMain_->bots().objectMap().find(coverSight_->objectIdentity(object),actorMain_->bots().runtime());
        return target&&target->lod()!=0;
    };
    p.objects=s;p.control=&world.primary().control(*controlled);p.input=&bot.input;
    p.currentHandle=[&bot]{return bot.currentEquipment;};p.clearContext=[&bot]{bot.clearScriptContext();};
    p.isDead=registered.lifecycle().schedule().isDead;
    p.createMovement=[&bot](AiMoveToFindingArguments args){
        demand(bool(bot.movement),"Medic vehicle approach requires the bot's path planner");
        return bot.movement->moveToPoint(std::move(args));
    };
    p.createMoveToObject=[this,views,&bot](AiMoveToObjectFindingArguments args){
        demand(bot.movement&&navigation_,"Medic approach requires the registered bot's path planner");
        return bot.movement->moveToObject(std::move(args),navigation_->pathfinding,
            [views,&bot](uint32_t h){return views->movementTarget(h,bot.side);});
    };
    p.aim.information=&world.information();p.aim.control=p.control;p.aim.currentHandle=p.currentHandle;
    p.aim.resolve=s.resolve;
    p.conditions=[views](uint32_t h)->std::optional<AiConditionObject>{
        const auto* v=views->resolve(h);if(!v)return {};
        return AiConditionObject{[v]{return medicPosition(*v);},{},v->health};
    };
    return originalAiInfantryMedicBehavior(d,std::move(s),std::move(p));
}
}
