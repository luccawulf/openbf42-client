// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_behaviors.hpp"
#include "ai_server_vehicle_score.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_server_spawn_selection.hpp"
#include "ai_main_construction.hpp"
#include "ai_strategic_area_registry.hpp"
#include "ai_strategic_side.hpp"
#include "server_soldier_actor.hpp"
#include "server_numbered_seat.hpp"
#include "terrain.hpp"

namespace bf {
namespace {
class StationInformation {
    AiServerSoldierWorld& world_;
    const ServerSoldierActors& actors_;
    const AiServerPlacedSpawnWorld& placements_;
    AiServerVehicleResolver vehicles_;
    std::map<uint32_t,AiChangeInformation> views_;
public:
    StationInformation(AiServerSoldierWorld& w,const ServerSoldierActors& actors,
        const AiServerPlacedSpawnWorld& placed,AiServerVehicleResolver v)
        :world_(w),actors_(actors),placements_(placed),vehicles_(std::move(v)){}
    const AiChangeInformation* resolve(uint32_t h){
        const auto* real=world_.information().lookup(h);
        const auto* known=real?nullptr:world_.knowledge().world().lookup(h);
        if(!real&&!known){views_.erase(h);return nullptr;}
        auto& v=views_[h];
        if(v.real==real&&v.known==known)return &v;
        v={};v.real=real;v.known=known;v.knownHandle=h;
        auto& object=real?*real->object:known->object();
        const uint32_t flags=real?real->flags:known->flags();
        if(flags&8u)v.occupied=[this,h](int side){
            return originalAiChangeVehicleOccupied(h,side,[this](uint32_t id){return resolve(id);});
        };
        v.isPrimary=[this,&object]{return world_.information().isPrimary(object);};
        if(auto* vehicle=vehicles_?vehicles_(object):nullptr){
            const auto& station=vehicle->position(object);
            if(flags&1u)v.health=[vehicle,&object,real,h]{
                return real?vehicle->physical(object).health(h):vehicle->knownHealth(h);
            };
            if(flags&4u){
                if(real)v.mobileSearchType=[vehicle,h]{return vehicle->mobile().searchType(h);};
                v.mobile.emplace();
                v.mobile->velocity=[vehicle,real,h]{return real?vehicle->mobile().speed(h):vehicle->knownVelocity(h);};
                v.mobile->speedMagnitude=[vehicle,real,h]{
                    if(real)return vehicle->mobile().speedMagnitude(h);
                    const V3 p=vehicle->knownVelocity(h);
                    return float(std::sqrt(double(std::fma(p.z,p.z,std::fma(p.x,p.x,p.y*p.y)))));
                };
                v.mobile->maximumSpeed=[vehicle,real,h]{
                    return real?vehicle->mobile().maximumSpeed(h):vehicle->mobile().objectProperty().maxSpeed;
                };
                v.mobilePositionAt=[vehicle,real,h](float time){
                    return real?vehicle->mobile().positionEstimate(h,time):vehicle->knownPositionEstimateAt(h,time);
                };
                v.mobile->positionEstimate=[vehicle,real,h]{
                    return real?vehicle->mobile().positionEstimate(h):vehicle->knownPositionEstimate(h);
                };
            }
            if(flags&1u)v.strengthType=[vehicle,&object,real,h]{
                return real?vehicle->physical(object).strengthType(h):vehicle->knownStrengthType(h);
            };
            if(flags&8u)v.unit=[vehicle,&object,real,h]()->const auto&{
                return real?vehicle->unit(object).information(h):vehicle->knownUnit(h);
            };
            // AIObjectUnit::getOccupiedObject returns immediately for a non-BFSoldier.
            v.occupiedObject=[](int){return UINT32_MAX;};
            v.primaryInformation=[vehicle,&station](int side){
                const auto* root=station.isPrimary()?&station:station.primary;
                return root?vehicle->informationForSide(root->object,side):UINT32_MAX;
            };
            v.childrenCursor=[&station]{return station.isPrimary()?0u:UINT32_MAX;};
            v.nextChild=[vehicle,&station](uint32_t& cursor,int side){
                if(cursor<station.secondaries.size()){
                    const auto* child=station.secondaries[cursor++];
                    return child?vehicle->informationForSide(child->object,side):UINT32_MAX;
                }
                cursor=UINT32_MAX;return UINT32_MAX;
            };
            v.unitIsOccupied=[this,vehicle,&object]{
                const auto& graph=vehicle->graph();
                auto pco=graph.modelIndex.controlOwner(graph.index(object));
                demand(pco.has_value(),"Vehicle Unit has no controlling PCO");
                return placements_.pcoOccupied(graph.nodes[*pco]->object);
            };
            v.unitProperty=[vehicle,&object]()->const auto&{return vehicle->unit(object).objectProperty();};
            if(flags&1u)v.radius=[vehicle,&object,real,h]{
                return real?vehicle->physical(object).radius(h):vehicle->knownRadius(h);
            };
        }else if(world_.primary().identity(object)){
            if(flags&1u)v.health=[this,&object,real,h]{
                return real?world_.primary().physical(object).health(h):world_.knowledge().physical(h).health();
            };
            if(flags&4u){
                v.mobile.emplace();
                v.mobile->velocity=[this,&object,real,h]{
                    return real?world_.primary().mobile(object).speed(h):world_.knowledge().mobile(h).speed();
                };
                v.mobile->speedMagnitude=[this,&object,real,h]{
                    return real?world_.primary().mobile(object).speedMagnitude(h):world_.knowledge().mobile(h).speedMagnitude();
                };
                v.mobile->maximumSpeed=[this,&object,real,h]{
                    return real?world_.primary().mobile(object).maximumSpeed(h):world_.knowledge().mobile(h).maximumSpeed();
                };
                v.mobilePositionAt=[this,&object,real,h](float time){
                    return real?world_.primary().mobile(object).positionEstimate(h,time):world_.knowledge().mobile(h).positionEstimateAt(time);
                };
                v.mobile->positionEstimate=[this,&object,real,h]{
                    return real?world_.primary().mobile(object).positionEstimate(h):world_.knowledge().mobile(h).positionEstimate();
                };
            }
            if(flags&1u)v.strengthType=[this,&object,real,h]{
                return real?world_.primary().physical(object).strengthType(h):world_.knowledge().physical(h).strengthType();
            };
            if(flags&8u)v.unit=[this,&object,real,h]()->const auto&{
                return real?world_.primary().unit(object).information(h):world_.knowledge().unit(h).state();
            };
            v.occupiedObject=[this,&object](int side){
                for(auto* parent=object.parent;parent;parent=parent->parent){
                    if(parent->templateClass!=playerControlTemplateClass)continue;
                    auto* vehicle=vehicles_?vehicles_(*parent):nullptr;
                    return vehicle?vehicle->informationForSide(*parent,side):UINT32_MAX;
                }
                return UINT32_MAX;
            };
            v.primaryInformation=[this,&object](int side){return world_.knowledge().world().getInformation(object,side);};
            v.childrenCursor=[]{return 0u;};
            v.nextChild=[](uint32_t& cursor,int){cursor=UINT32_MAX;return UINT32_MAX;};
            v.unitIsOccupied=[this,&object]{return actors_.occupied(object);};
            v.unitProperty=[this,&object]()->const auto&{
                const auto& own=world_.information().getOwnInformation(object);
                return world_.primary().unit(object).property(own.handle);
            };
            if(flags&1u)v.radius=[this,&object,real,h]{
                return real?world_.primary().physical(object).radius(h):world_.knowledge().physical(h).radius();
            };
        }
        return &v;
    }
};
}

AiChangeObjects originalAiServerStationInformation(AiServerSoldierWorld& world,const ServerSoldierActors& actors,
        const AiServerPlacedSpawnWorld& placed,AiServerVehicleResolver vehicles){
    auto sources=std::make_shared<StationInformation>(world,actors,placed,std::move(vehicles));
    return [sources](uint32_t h){return sources->resolve(h);};
}

std::function<const char*(uint32_t)> AiServerSpawnBehaviorCatalog::seatSwitchAdmission(AiRegisteredBot& registered,
        AiServerSoldierWorld& world,AiServerVehicleResolver vehicles,const AiBehaviorRegistry& registry){
    auto& bot=registered.bot();auto& player=registered.lifecycle().player();
    return [this,&bot,&player,&world,vehicles,&registry](uint32_t h)->const char*{
        const auto* real=world.information().lookup(h);
        const auto* known=real?nullptr:world.knowledge().world().lookup(h);
        if(!real&&!known)return "Selected seat no longer exists";
        auto& target=real?*real->object:known->object();
        auto* vehicle=vehicles(target);
        auto occupied=placements_->occupiedStation(player);
        if(!vehicle||&vehicle->graph()!=&occupied.graph)return "Selected seat has a different hull";
        const auto& property=vehicle->unit(target).objectProperty();
        const auto& graph=occupied.graph;
        // Change requests this Information generation but emits the Unit's
        // authored key. The server resolves that key against the current hull.
        if(property.selectKey<14||property.selectKey>22)return "Selected station uses a non-numbered AI control";
        const auto* station=originalServerSeatForNumberedKey(property.selectKey,occupied.position,
            occupied.registeredPositions,[&](size_t index){return placements_->pcoOccupied(graph.nodes.at(index)->object);});
        if(!station)return nullptr;
        auto& receiver=graph.nodes.at(station->owner)->object;
        if(auto missing=placements_->missingBotStationProvider(receiver,bot.side))return missing;
        if(!supportsMountedChange(*vehicle,receiver,registry))
            return "Selected station needs its mounted AI behaviors";
        return nullptr;
    };
}

std::shared_ptr<AiDecisionBehavior> AiServerSpawnBehaviorCatalog::landingCraftChange(
        const AiBehaviorDeclaration& d,AiRegisteredBot& registered,AiServerSoldierWorld& world,
        const AiServerVehicleResolver& vehicles,const AiBehaviorRegistry& registry){
    demand(vehicles&&actorMain_&&actorTerrain_&&actors_&&placements_&&navigation_,
        "Landing craft Change requires its vehicle, occupants and strategic world");
    auto& bot=registered.bot();
    auto& player=registered.lifecycle().player();
    AiLandingCraftChangeServices s;
    s.resolve=originalAiServerStationInformation(world,*actors_,*placements_,vehicles);
    s.currentHandle=[&bot]{return bot.currentEquipment;};
    s.requestedPco=[&bot]{return bot.requestedPco;};
    s.lod=[&bot]{return bot.lod;};
    if(teleportBot)s.teleport=[this,&player]{teleportBot(player);};
    s.time=[&world]{return world.time();};
    s.side=[&bot]{return bot.side;};
    s.moveInclination=[&bot]{return bot.inclinations.movement;};
    s.fireInclination=[&bot]{return bot.inclinations.fire;};
    s.orderFactor=[&bot,id=d.id]{
        if(bot.orders().isOrderedBehavior(id)&&bot.morale().takingOrders()&&bot.orders().targets(id).empty())
            return bot.memory().orderedFactor;
        return 1.f;
    };
    auto sideStrengths=[this,&bot]()->const AiStrategicStrengths&{
        auto* side=actorMain_->strategicSide(bot.side);
        demand(side,"Landing craft Change lost its strategic side");return side->strengths();
    };
    s.enemyTypes=[sideStrengths]()->const auto&{return sideStrengths().enemyCategories;};
    s.enemyStrengths=[sideStrengths]()->const auto&{return sideStrengths().enemyBattle;};
    s.vehicleScorer=[this,&registered,&world,vehicles,resolve=s.resolve](const auto& strengths,const auto& types){
        auto score=originalAiServerVehicleUrgency(registered,world,vehicles,*placements_,*actorMain_,
            navigation_->areas,resolve,strengths,types);
        return [score=std::move(score)](uint32_t candidate,uint32_t current,bool alternative,float fire,float movement){
            demand(score.current==current,"Landing craft lost its current station during scoring");
            return originalAiVehicleUrgency(candidate,alternative,fire,movement,score);
        };
    };
    s.radioValue=[this,&bot](unsigned channel){
        auto* radio=navigation_->capacity.radio();demand(radio,"Landing craft Change requires the registered radio");
        return radio->strength(channel,bot.id());
    };
    s.inLandingZone=[this](V3 p){return navigation_->areas.landingZoneAt({p.x,p.z})!=nullptr;};
    // A passenger and its linked primary belong to the same AI side after entry.
    auto hull=[&world,vehicles](uint32_t h)->AiServerVehiclePositions&{
        const auto* own=world.information().lookup(h);
        auto* v=own?vehicles(*own->object):nullptr;
        demand(v&&v->position(*own->object).isPrimary(),"Landing craft lost its controlled primary generation");
        return *v;
    };
    s.landContact=[hull](uint32_t h){V3 point{};return hull(h).touchingLand(h,point);};
    s.speed=[hull](uint32_t h){return hull(h).mobile().speedMagnitude(h);};
    s.soldierHandle=[&bot,&world,&player]{
        auto* soldier=player.soldier();
        demand(soldier&&world.primary().identity(soldier->state().object),"Landing query lost the bot's default soldier");
        return world.knowledge().world().getInformation(soldier->state().object,bot.side);
    };
    s.validSoldierPosition=[this,&world](uint32_t h,V3 p){
        const auto* own=world.information().lookup(h);
        demand(own&&world.primary().identity(*own->object),"Landing query requires the soldier's Mobile");
        return navigation_->pathfinding.isValidPosition(world.primary().mobile(*own->object).searchType(h),{p.x,p.z});
    };
    s.terrainHeight=[this](float x,float z){return actorTerrain_->facetedCollisionSurfaceAt(x,z).height;};
    s.terrainNormal=[this](float x,float z){return actorTerrain_->facetedCollisionSurfaceAt(x,z).normal;};
    s.waterHeight=[this](float,float){return actorTerrain_->waterLevel;};
    s.missingSeatSwitch=seatSwitchAdmission(registered,world,vehicles,registry);
    s.onDisembark=[&bot,&world,hull,dead=registered.lifecycle().schedule().isDead](uint32_t h,bool currentIsPrimary){
        auto& physical=hull(h).physical();
        const auto* own=world.information().lookup(bot.currentEquipment);demand(own,"Disembark lost current station");
        originalAiBotResetControls(bot.input,own->types,dead,true,true,true);
        if(currentIsPrimary&&physical.hasPhysicsEnabled(h))physical.disablePhysics(h,bot.side);
    };
    s.clearContext=[&bot]{bot.clearScriptContext();};
    return originalAiLandingCraftChange(d,std::move(s));
}

std::shared_ptr<AiDecisionBehavior> AiServerSpawnBehaviorCatalog::vehicleScout(const AiBehaviorDeclaration& d,
        AiRegisteredBot& registered,AiServerSoldierWorld& world,const AiServerVehicleResolver& vehicles,
        AiScoutDummyWorld& dummy){
    demand(vehicles&&actors_&&placements_&&navigation_&&camera_.selectedCamera,"Vehicle Scout requires its station and perception world");
    auto& bot=registered.bot();
    auto* controlled=registered.lifecycle().player().controlledObject();
    auto* vehicle=controlled?vehicles(*controlled):nullptr;
    demand(vehicle&&vehicle->owns(*controlled),"Vehicle Scout lost its current PCO");
    auto& control=vehicle->control(*controlled);
    AiInfantryScoutBehaviorServices scout;
    auto resolve=originalAiServerStationInformation(world,*actors_,*placements_,vehicles);
    scout.resolve=resolve;
    scout.current=[resolve,&bot]{return resolve(bot.currentEquipment);};
    scout.currentMobileProperty=[&bot,&world,vehicle]()->const AiMobileProperty*{
        const auto* own=world.information().lookup(bot.currentEquipment);
        demand(own,"Vehicle Scout lost its Information generation");
        return (own->flags&4u)?&vehicle->mobile().property(own->handle):nullptr;
    };
    scout.vehicleControl=&control;
    scout.vehicleAntiAircraft=[vehicle,&bot]{return vehicle->isAntiAircraft(bot.currentEquipment);};
    scout.hearing=&bot.hearing;scout.incomingFire=&bot.incomingFire;
    scout.enemies=[&bot]()->const auto&{return bot.classifiedVision.enemies;};
    scout.sensing=&bot.sense.directions;scout.bot=&bot.plan;scout.inverseAttention=&bot.field38;
    scout.dummy=&dummy;scout.botSlot=bot.id();scout.time=[&world]{return world.time();};
    scout.sharedUniform=navigation_->sharedUniform;
    scout.radioValue=[this,&bot](unsigned channel){
        auto* radio=navigation_->capacity.radio();demand(radio,"Vehicle Scout requires the published radio");
        return radio->strength(channel,bot.id());
    };
    AiInfantryScoutPlanServices plan;plan.station=vehicle;
    plan.look.information=&world.information();plan.look.vehicleControl=&control;
    plan.look.currentHandle=[&bot]{return bot.currentEquipment;};
    plan.look.playerCamera=[this,&bot]()->std::optional<M4>{return bot.player().getCameraTransformation(camera_);};
    plan.clearContext=[&bot]{bot.clearScriptContext();};plan.sharedUniform=navigation_->sharedUniform;
    plan.resetScoutControls=[&bot,&world,dead=registered.lifecycle().schedule().isDead]{
        const auto* own=world.information().lookup(bot.currentEquipment);
        demand(own,"Vehicle Scout control reset lost the current station");
        originalAiBotResetControls(bot.input,own->types,dead,true,false,true);
    };
    return originalAiVehicleScoutBehavior(d,std::move(scout),std::move(plan));
}
}
