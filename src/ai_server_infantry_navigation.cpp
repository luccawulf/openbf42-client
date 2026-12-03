// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_infantry_navigation.hpp"
#include "ai_plane_control.hpp"
#include "terrain.hpp"
#include "ai_bot_capacity.hpp"
#include "ai_strategic_area_registry.hpp"
#include "ai_infantry_avoid.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_server_spawn_behaviors.hpp"
#include "ai_server_bot_movement.hpp"
#include "ai_main_construction.hpp"
namespace bf {
namespace {
class AvoidWorld {
    AiServerSoldierWorld& soldiers_;
    AiServerVehicleResolver vehicle_;
    std::map<uint32_t,AiAvoidInformation> views_;
    std::map<uint32_t,AiObstacleInformation> obstacles_;
    template<class Physical>static AiAvoidPhysical physical(Physical& p,uint32_t h){
        return {[&p,h]{return p.sphereLocalOffset(h);},[&p,h]{return p.smallestRadius(h);},[&p,h]{return p.mass(h);},
            [&p,h]{return originalAiAvoidBoundingRadius(p.localBounds(h));},[&p,h]{return p.radius(h);}};
    }
    template<class Mobile>static AiAvoidMobile mobile(Mobile& m,uint32_t h){
        return {[&m,h]{return m.speed(h);},[&m,h]{return m.property(h).avoidCollisionLookAhead;},
            [&m,h]{return m.maximumSpeed(h);},[&m,h]{return m.speedMagnitude(h);}};
    }
public:
    AvoidWorld(AiServerSoldierWorld& s,AiServerVehicleResolver v):soldiers_(s),vehicle_(std::move(v)){}
    const AiAvoidInformation* resolve(uint32_t h){
        const auto* r=soldiers_.information().lookup(h);
        const auto* k=r?nullptr:soldiers_.knowledge().world().lookup(h);
        if(!r&&!k){views_.erase(h);return nullptr;}
        auto& view=views_[h];
        if(view.information==r&&view.known==k)return &view;
        view={};view.information=r;view.known=k;view.knownHandle=h;
        auto& object=r?*r->object:k->object();
        view.object=[&object]{return &object;};
        view.isPrimary=[this,&object]{return soldiers_.information().isPrimary(object);};
        view.observeObjectType=[&object]{(void)object.templateClass;};
        // Soldier candidates are rejected by type before any component query.
        // Only the current soldier and a qualified non-soldier candidate need
        // actual Physical/Mobile data. Known soldiers stay observed carriers.
        if(r&&soldiers_.primary().identity(object)){
            view.spawnerHolding=[] {return false;}; // Independent BFSoldier created by the player factory.
            if(r->flags&1u)view.physical=physical(soldiers_.primary().physical(object),h);
            if(r->flags&4u)view.mobile=mobile(soldiers_.primary().mobile(object),h);
        }else if(vehicle_){
            if(auto* v=vehicle_(object)){
                demand(v->owns(object),"Avoid vehicle resolver returned another object");
                const auto flags=r?r->flags:k->flags();
                if(flags&1u){
                    if(r)view.physical=physical(v->physical(object),h);
                    else{
                        auto radius=[v,h]{return originalAiAvoidBoundingRadius(v->knownLocalBounds(h));};
                        view.physical=AiAvoidPhysical{[v,h]{const auto b=v->knownLocalBounds(h);return (b.minimum+b.maximum)*.5f;},
                            radius,[v,h]{return v->knownMass(h);},radius,[v,h]{return v->knownRadius(h);}};
                    }
                }
                if(flags&4u){
                    if(r)view.mobile=mobile(v->mobile(),h);
                    else view.mobile=AiAvoidMobile{[v,h]{return v->knownVelocity(h);},
                        [v]{return v->mobile().objectProperty().avoidCollisionLookAhead;},
                        [v]{return v->mobile().objectProperty().maxSpeed;},
                        [v,h]{const auto s=v->knownVelocity(h);return float(std::sqrt(double(std::fma(float(s.z),float(s.z),
                            std::fma(float(s.x),float(s.x),float(s.y*s.y))))));}};
                }
                view.primaryObject=[this,v,&object,observer=k?k->observerSide():r->side]()->const AiAvoidInformation*{
                    auto* primary=v->position(object).primary;
                    return primary?resolve(v->informationForSide(primary->object,observer)):nullptr;
                };
                view.sideInformation=[v,&object](int side){return v->informationForSide(object,side);};
                view.spawnerHolding=[v,&object]{return v->spawnerHolding(object);};
                view.spawnerInformation=[this,v,&object](int side){
                    auto* node=v->spawnerPco(object);
                    if(!node)return UINT32_MAX;
                    auto* parent=vehicle_(*node);
                    return parent?parent->informationForSide(*node,side):UINT32_MAX;
                };
            }
        }
        return &view;
    }
    const AiObstacleInformation* obstacle(uint32_t h){
        const auto* view=resolve(h);
        if(!view){obstacles_.erase(h);return nullptr;}
        auto& out=obstacles_[h];
        if(out.information==view->information&&out.known==view->known)return &out;
        out={};out.information=view->information;out.known=view->known;out.knownHandle=view->knownHandle;
        out.object=view->object;out.isPrimary=view->isPrimary;out.spawnerHolding=view->spawnerHolding;
        out.spawnerInformation=view->spawnerInformation;out.sideInformation=view->sideInformation;
        out.primaryObject=[this,view]()->const AiObstacleInformation*{
            demand(bool(view->primaryObject),"Obstacle secondary lost its primary object");
            const auto* primary=view->primaryObject();
            if(!primary)return nullptr;
            return obstacle(primary->information?primary->information->handle:primary->knownHandle);
        };
        if(view->physical){
            const auto physical=*view->physical;
            out.physical=AiObstaclePhysical{physical.sphereLocalOffset,physical.smallestRadius,[this,view,h,physical]{
                auto bounds=[&]{
                    auto& node=*view->object();
                    if(auto* vehicle=vehicle_?vehicle_(node):nullptr)return view->known?
                        vehicle->knownLocalBounds(h):vehicle->physical(node).localBounds(h);
                    return view->known?soldiers_.knowledge().physical(h).localBounds():soldiers_.primary().physical(node).localBounds(h);
                };
                AiObstacleCircles circles;
                circles.radius=originalAiSubSpheres2d(bounds,physical.sphereLocalOffset,physical.smallestRadius,circles.points);
                return circles;
            },physical.radius};
        }
        if(view->mobile)out.mobile=AiObstacleMobile{view->mobile->speed,view->mobile->maximumSpeed};
        return &out;
    }
    const AiAvoidInformation& gridView(void* token){
        uint32_t h;
        if(const auto* r=soldiers_.information().identify(token))h=r->handle;
        else{
            auto* k=soldiers_.knowledge().world().identify(token);demand(k,"Avoid grid returned an unknown generation");
            h=soldiers_.knowledge().world().getInformation(k->object(),k->observerSide());
        }
        const auto* v=resolve(h);demand(v,"Avoid grid lost its generation");return *v;
    }
};
AiGotoWaypointUrgencyServices moveServices(AiBotMainOwner& bot,AiServerSoldierWorld& soldiers,
        AiServerVehiclePositions* vehicle,const std::optional<AiServerInfantryNavigationWorld>& environment){
    AiGotoWaypointUrgencyServices u;
    u.information=[&bot,&soldiers]{return soldiers.information().lookup(bot.currentEquipment);};
    u.isOrderedBehavior=[&bot](uint8_t id){return bot.orders().isOrderedBehavior(id);};
    u.isTakingOrders=[&bot]{return bot.morale().takingOrders();};
    u.orderedMemoryFactor=[&bot]{return bot.memory().orderedFactor;};
    u.addToMoveInclination=[&bot](float value){bot.inclinations.pendingMovement+=value;};
    u.waypoints.side=[&bot]{return bot.side;};
    u.waypoints.maximumPathPositionRemovalDistance=[&bot,&soldiers,vehicle]{
        auto current=[&]()->const AiLiveInformation&{
            auto* i=soldiers.information().lookup(bot.currentEquipment);demand(i,"Path removal lost the controlled equipment");return *i;
        };
        AiPathPhysicalProviders physical;
        physical.sphereLocalOffset=[&]{auto& i=current();return vehicle?vehicle->physical(*i.object).sphereLocalOffset(i.handle):
            soldiers.primary().physical(*i.object).sphereLocalOffset(i.handle);};
        physical.transformation=[&]()->const M4&{return current().transformation();};
        physical.smallestRadius=[&]{auto& i=current();return vehicle?vehicle->physical(*i.object).smallestRadius(i.handle):
            soldiers.primary().physical(*i.object).smallestRadius(i.handle);};
        return originalAiPathRemovalDistance(bot.field1ac,physical);
    };
    if(environment){
        u.radioStrength=[&capacity=environment->capacity,&bot](unsigned message){
            auto* radio=capacity.radio();demand(radio,"MoveTo requires the published AIRadio");
            return radio->strength(message,bot.id());
        };
        u.waypoints.area=[&areas=environment->areas](int id)->std::optional<AiWaypointArea>{
            auto* a=areas.areaById(id);if(!a)return std::nullopt;
            return AiWaypointArea{&a->spatial,[a](int side){return a->tacticalStatus(side);}};
        };
        u.waypoints.sharedUniform=environment->sharedUniform;
    }
    return u;
}
class FixedSeatMovement final:public AiDecisionBehavior {
    AiBotMainOwner& bot_;
    float& retained_;
    AiGotoWaypointUrgencyServices services_;
    std::function<bool()> outsideOrderedArea_;
    bool initiated()const override{throw std::runtime_error("Fixed movement has no plan generator");}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState&)override{throw std::runtime_error("Fixed movement has no plan");}
public:
    FixedSeatMovement(const AiBehaviorDeclaration& d,AiBotMainOwner& bot,float& retained,
            AiGotoWaypointUrgencyServices services,std::function<bool()> outsideOrderedArea):
        AiDecisionBehavior(d),bot_(bot),retained_(retained),services_(std::move(services)),outsideOrderedArea_(std::move(outsideOrderedArea)){}
    bool hasPlanGenerator()const override{return false;}
    void resetGenerator()override{throw std::runtime_error("Fixed movement has no generator to reset");}
    void forceInitiated()override{throw std::runtime_error("Fixed movement has no default plan generator");}
    void reset()override{urgency=0;activeUrgency=1e-4f;changed=true;}
    void calculate(bool reevaluate,float weight)override{
        originalAiFixedSeatMoveInclination(retained_,changed,bot_.waypoints,definition.id,reevaluate,weight,services_,outsideOrderedArea_);
        urgency=0;
    }
};
}
std::shared_ptr<AiDecisionBehavior> AiServerSpawnBehaviorCatalog::fixedSeatMovement(
        const AiBehaviorDeclaration& d,AiBotMainOwner& bot,AiServerSoldierWorld& soldiers,AiServerVehiclePositions& vehicle,int equipment){
    auto& retained=fixedMovement_.at({equipment,d.id}).at(bot.id());
    return std::make_shared<FixedSeatMovement>(d,bot,retained,moveServices(bot,soldiers,&vehicle,navigation_),[this,&bot]{
        demand(actorMain_,"Fixed movement requires the registered SAI world");
        const auto* roster=actorMain_->strategicRoster(bot.side);
        demand(roster,"Fixed movement requires the bot's strategic side");
        const int current=roster->currentObject(bot.id());
        return current!=roster->orderedObject(bot.id());
    });
}
AiPlaneMotionServices originalAiServerPlaneMotion(AiBotMainOwner& bot,AiServerSoldierWorld& soldiers,
        AiServerVehiclePositions& station,const Terrain& surface,std::function<double()> timeIncrease){
    auto* currentVehicle=&station;const auto* terrain=&surface;
    AiPlaneMotionServices flight;
        flight.terrain={[terrain](float x,float z){return terrain->facetedCollisionSurfaceAt(x,z).height;},
            [terrain](float,float){return terrain->waterLevel;}};
        flight.airborne=&bot.field225;
        flight.current=[currentVehicle,&soldiers,&bot]()->std::optional<AiPlaneFlightFrame>{
            const auto* i=soldiers.information().lookup(bot.currentEquipment);if(!i||!currentVehicle->owns(*i->object))return {};
            const auto h=i->handle;
            const auto& declaration=currentVehicle->position(*i->object).definition.plugins[5];
            demand(declaration&&declaration->control3d,"Aircraft needs its authored ControlInfo3d");
            auto& mobile=currentVehicle->mobile();
            return AiPlaneFlightFrame{i->transformation(),mobile.speed(h),mobile.rotationalSpeed(h),mobile.speedMagnitude(h),
                mobile.maximumSpeed(h),currentVehicle->control(*i->object).property(h),*declaration->control3d,bool(i->types&0x10u),mobile.property(h).turnRadius};
        };
    flight.route=station.botPilotRoute();
    flight.timeIncrease=std::move(timeIncrease);return flight;
}
std::shared_ptr<AiDecisionBehavior> originalAiServerInfantryNavigationRow(
        const AiBehaviorDeclaration& d,AiRegisteredBot& registration,AiServerSoldierWorld& soldiers,
        const AiServerVehicleResolver& vehicles,const std::optional<AiServerInfantryNavigationWorld>& environment,AiServerVehiclePositions* currentVehicle,const Terrain* terrain){
    auto& bot=registration.bot();
    auto ordered=[&bot](uint8_t id){return bot.orders().isOrderedBehavior(id);};
    auto taking=[&bot]{return bot.morale().takingOrders();};
    auto memory=[&bot]{return bot.memory().orderedFactor;};
    if(d.urgencyGenerator=="BBAvoid"){
        auto objects=std::make_shared<AvoidWorld>(soldiers,vehicles);
        AiAvoidUrgencyServices u;
        u.current=[objects,&bot]{return objects->resolve(bot.currentEquipment);};
        u.resolve=[objects](uint32_t h){return objects->resolve(h);};
        u.gridInformation=[objects](void* p)->const AiAvoidInformation&{return objects->gridView(p);};
        u.grid=[&soldiers](int side,bool unit)->AiInformationGrid&{
            auto* grids=soldiers.sources().grids();demand(grids,"Avoid requires the active BFEnvironment grids");
            return grids->grid(side,unit);
        };
        u.side=[&bot]{return bot.side;};u.changeTarget=[&bot]{return bot.plan.changedTarget;};
        u.isOrderedBehavior=ordered;u.isTakingOrders=taking;u.orderedMemoryFactor=memory;
        if(environment){
            auto& path=environment->pathfinding;
            u.maximumObstacleSpeed=[&path]{return path.potentialObstacleMaxSpeed();};
            if(!bot.obstacleWorld){
                AiPotentialObstacleProviders providers;
                providers.resolve=[objects](uint32_t h){return objects->obstacle(h);};
                providers.side=u.side;providers.time=[&soldiers]{return soldiers.time();};
                providers.maximumAge=[&path]{return path.potentialObstacleMaxAge();};
                providers.maximumSpeed=u.maximumObstacleSpeed;providers.goal=bot.waypoints.obstacleGoal();
                bot.obstacleWorld=std::make_shared<AiPotentialObstacles>(bot,std::move(providers));
            }
            u.addPotentialObstacle=[&bot](uint32_t h){bot.obstacleWorld->add(h);};
        }
        AiInfantryAvoidPlanServices p;
        p.current=u.current;p.resolve=u.resolve;p.clearContext=[&bot]{bot.clearScriptContext();};
        if(bot.movement&&environment)bot.movement->bindAvoid(p,environment->pathfinding);
        if(currentVehicle)return originalAiVehicleAvoidBehavior(d,std::move(u),std::move(p));
        return originalAiInfantryAvoidBehavior(d,std::move(u),std::move(p));
    }
    auto planeMotion=[&]{
        demand(currentVehicle&&terrain,"Aircraft requires its occupied station and level terrain");
        return originalAiServerPlaneMotion(bot,soldiers,*currentVehicle,*terrain);
    };
    if(d.planGenerator=="BBPIdle3d")return originalAiPlaneIdleBehavior(d,planeMotion(),[&bot]{bot.clearScriptContext();});
    demand(d.urgencyGenerator=="BBMoveTo","Unknown infantry navigation row");
    auto u=moveServices(bot,soldiers,currentVehicle,environment);
    AiGotoWaypointPlanServices p;p.information=u.information;p.clearContext=[&bot]{bot.clearScriptContext();};
    if(bot.movement)bot.movement->bind(p,currentVehicle);
    if(currentVehicle){
        p.controlProperty=[currentVehicle](const AiLiveInformation& i)->const AiControlProperty&{
            return currentVehicle->control(*i.object).property(i.handle);};
        p.physicalRadius=[currentVehicle](const AiLiveInformation& i){return currentVehicle->physical(*i.object).radius(i.handle);};
        p.mobileMaximumSpeed=[currentVehicle](const AiLiveInformation& i){return currentVehicle->mobile().maximumSpeed(i.handle);};
        if(d.planGenerator=="BBPGotoWaypoint3d"){
            auto flight=planeMotion();
            p.createPlanePoint=[flight](V3 target,float height,float radius,int behavior){
                return originalAiPlanePoint(flight,target,height,radius,behavior);
            };
        }
        return originalAiVehicleGotoBehavior(d,bot.waypoints,std::move(u),std::move(p));
    }
    p.controlProperty=[&soldiers](const AiLiveInformation& i)->const AiControlProperty&{
        return soldiers.primary().control(*i.object).property(i.handle);};
    p.physicalRadius=[&soldiers](const AiLiveInformation& i){return soldiers.primary().physical(*i.object).radius(i.handle);};
    p.mobileMaximumSpeed=[&soldiers](const AiLiveInformation& i){return soldiers.primary().mobile(*i.object).maximumSpeed(i.handle);};
    return originalAiInfantryGotoBehavior(d,bot.waypoints,std::move(u),std::move(p));
}
std::shared_ptr<AiDecisionBehavior> AiServerSpawnBehaviorCatalog::onFootScout(
        const AiBehaviorDeclaration& d,AiRegisteredBot& registered,AiServerSoldierWorld& world,AiScoutDummyWorld& dummy,AiFireTargetServices perception){
    demand(infantryFire&&navigation_&&camera_.selectedCamera,"Scout requires the original infantry perception, navigation and camera owners");
    auto& bot=registered.bot();auto& player=registered.lifecycle().player();
    auto& root=player.soldier()->state().object;
    perception.time=[&world]{return world.time();};
    AiInfantryScoutPlanServices plan;
    plan.look.information=&world.information();plan.look.control=&world.primary().control(root);
    plan.look.currentHandle=[&bot]{return bot.currentEquipment;};
    plan.look.playerCamera=[this,&bot]()->std::optional<M4>{return bot.player().getCameraTransformation(camera_);};
    plan.clearContext=[&bot]{bot.clearScriptContext();};plan.sharedUniform=navigation_->sharedUniform;
    auto& movement=plan.pose.movement;
    movement.information=[&world,&bot]{return world.information().lookup(bot.currentEquipment);};
    movement.time=perception.time;movement.waterLevel=perception.waterHeight;movement.terrainHeight=perception.terrainHeight;
    movement.controlLevel=[this,&bot]{
        const auto* roster=actorMain_->strategicRoster(bot.side);demand(roster,"Scout pose requires the bot's strategic side");
        const auto* info=roster->info(bot.id());
        auto* area=info?navigation_->areas.areaById(info->presentObject):nullptr;
        return area?area->control(bot.side):0.f;
    };
    movement.attackerStrength=[&bot]{return bot.incomingFire.attackerStrength();};
    movement.requestSoldierPose=[&bot](unsigned pose){bot.requestedPose.requested=int(pose);};
    plan.pose.currentPose=[&player](const AiLiveInformation& info){
        auto* actor=player.soldier();demand(actor&&info.object==&actor->state().object,"Scout pose lost its current soldier");
        return int(originalAiObjectSoldierPose(true,int(actor->pose())));
    };
    return originalAiInfantryScoutDecision(d,dummy,bot.id(),{bot.plan,bot.field38,bot.sense.directions,bot.hearing,bot.incomingFire},
        perception,world.primary().mobile(root),std::move(plan));
}

}
