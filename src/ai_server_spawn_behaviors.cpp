// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_behaviors.hpp"
#include "ai_naval_fire.hpp"
#include "ai_plane_fire.hpp"
#include "ai_live_information.hpp"
#include "ai_server_bot_movement.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_server_vehicle_score.hpp"
#include "ai_spawn_selection.hpp"
#include "ai_main_construction.hpp"
#include "ai_bot_capacity.hpp"
#include "ai_strategic_area_registry.hpp"
#include "ai_infantry_avoid.hpp"
#include "ai_infantry_change.hpp"
#include "ai_infantry_special.hpp"
#include "ai_infantry_take_cover_behavior.hpp"
#include "player_ownership.hpp"

namespace bf {
namespace {
// These generator-backed rows use the common reset/applicability and
// BBPPattern unInit/forceInit slots. Their target queries remain distinct.
class SpawnTargetBehavior final:public AiDecisionBehavior {
    bool initiated_=false;
    std::optional<uint32_t> target_;
    bool initiated()const override{return initiated_;}
    [[noreturn]] void missing(const char* method)const{
        throw std::runtime_error("Spawned "+definition.urgencyGenerator+" "+method+
            " requires its live target-selection and plan services");
    }
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState&)override{missing("plan");}
public:
    explicit SpawnTargetBehavior(const AiBehaviorDeclaration& declaration):AiDecisionBehavior(declaration){
        if(definition.urgencyGenerator!="BBScout")target_=UINT32_MAX;
    }
    void resetGenerator()override{initiated_=false;}
    void forceInitiated()override{initiated_=true;}
    void reset()override{
        resetGenerator();urgency=0;activeUrgency=1e-4f;changed=true;if(target_)target_=UINT32_MAX;
    }
    void calculate(bool,float)override{missing("decision");}
};
// BBFireUnarmed has no plan generator. Its +30 score contributes to the
// bot's fire inclination. An empty enemy scan clears the existing fire target.
class SeatUnarmedFire final:public AiDecisionBehavior {
    AiFireTargetServices services_;
    AiFireTargetState threat_;
    bool initiated()const override{throw std::runtime_error("Unarmed fire has no plan generator");}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState&)override{throw std::runtime_error("Unarmed fire has no plan");}
public:
    SeatUnarmedFire(const AiBehaviorDeclaration& d,AiFireTargetServices services):
        AiDecisionBehavior(d),services_(std::move(services)){}
    bool hasPlanGenerator()const override{return false;}
    void resetGenerator()override{throw std::runtime_error("Unarmed fire has no generator to reset");}
    void forceInitiated()override{throw std::runtime_error("Unarmed fire cannot be a default plan");}
    void reset()override{urgency=0;activeUrgency=1e-4f;changed=true;threat_.target=UINT32_MAX;}
    void calculate(bool reevaluate,float weight)override{
        originalAiUnarmedFireTarget(threat_,definition.id,reevaluate,weight,services_);
        changed=threat_.changed;
    }
};
// BBFireLargeBore, 0x6c9828. A non-AA station also searches the two
// observer-side primary grids at 850m, even if its personal vision list is empty.
class FixedLargeBoreFire final:public AiDecisionBehavior {
    AiBotMainOwner& bot_;
    AiServerSoldierWorld& world_;
    AiServerVehiclePositions& station_;
    AiFireTargetServices services_;
    AiChangeObjects targets_;
    bool needsRanking_=false;

    bool potential(const AiLiveInformation& own,uint32_t handle,double now,const AiSpottedObject* seen)const{
        const auto* t=targets_(handle);if(!t)return false;
        const auto flags=t->real?t->real->flags:t->known->flags();
        const auto types=t->real?t->real->types:t->known->types();
        const auto side=t->real?t->real->side:t->known->side();
        if(side==bot_.side||!(flags&1u)||(types&(0x40000u|0x200000u|0x1000000u))||!(t->health()>0))return false;
        if(seen&&seen->field28){
            if(!seen->field30)return true; // The original counter has no established value yet.
            if(*seen->field30<0)return false;
        }
        if(float(now-double(services_.shared->feedbackFor(handle)))<20.f)return false;
        const auto position=t->real?t->real->position():t->known->position();
        const V3 point={position[0],position[1],position[2]};
        if(!seen&&!(own.flags&4u)){
            auto& control=station_.control(*own.object);
            V3 direction=point-control.cameraBasePosition(own.handle);
            const float square=std::fma(float(direction.z),float(direction.z),
                std::fma(float(direction.x),float(direction.x),float(direction.y*direction.y)));
            if(std::fabs(square-1.f)>=0x1p-23f){
                if(std::fabs(square)<0x1p-23f)direction={0,0,0};
                else direction*=1.f/float(std::sqrt(double(square)));
            }
            if(!control.validateDirection(own.handle,direction,true,false))return false;
        }
        const auto origin=own.position();
        const V3 aim=t->mobile?t->mobile->positionEstimate():(seen?seen->worldPoint:point);
        const V3 relative=aim-V3{origin[0],origin[1],origin[2]};
        const float square=std::fma(float(relative.z),float(relative.z),
            std::fma(float(relative.x),float(relative.x),float(relative.y*relative.y)));
        const float distance=std::max(float(std::sqrt(double(square))),.5f);
        const int slot=originalAiLargeBoreWeapon(station_,own.handle,t->strengthType(),distance,seen);
        if(slot<0)return false;
        if(seen&&!seen->lost&&!(own.flags&4u)){
            auto& control=station_.control(*own.object);
            (void)control.cameraBasePosition(own.handle);
            const auto& pose=t->real?t->real->transformation():t->known->transformation();
            const auto point=originalAiVisionWorldPoint(pose,seen->localPoint);
            const auto direction=point-station_.fireWeaponPosition(own.handle,slot);
            // The personal branch passes the offset directly to the yaw check.
            if(!control.validateDirection(own.handle,direction,true,false))return false;
        }
        return true;
    }
    bool initiated()const override{return false;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState&)override{throw std::logic_error("Large-bore Fire has no initialized target");}
public:
    FixedLargeBoreFire(const AiBehaviorDeclaration& d,AiBotMainOwner& bot,AiServerSoldierWorld& world,AiServerVehiclePositions& station,
        AiFireTargetServices services,AiChangeObjects targets):
        AiDecisionBehavior(d),bot_(bot),world_(world),station_(station),services_(std::move(services)),targets_(std::move(targets)){}
    void calculate(bool full,float)override{
        if(!full){urgency=0;changed=false;return;}
        const auto* own=world_.information().lookup(bot_.currentEquipment);
        demand(own,"Large-bore Fire lost its current station");
        auto& feedback=*services_.shared;
        const double now=services_.time();
        if(float(now-double(feedback.feedbackSweep))>60.f){
            for(auto i=feedback.feedback.begin();i!=feedback.feedback.end();){
                if(!services_.resolve(i->first))i=feedback.feedback.erase(i);else ++i;
            }
            feedback.feedbackSweep=float(now);
        }
        needsRanking_=false;
        for(const auto* spotted:bot_.classifiedVision.enemies){
            if(spotted&&potential(*own,spotted->information,now,spotted))needsRanking_=true;
        }
        if(!station_.isAntiAircraft(own->handle)){
            const auto candidates=originalAiServerEnemyObjects(world_,bot_.side,own->position(),own->types,850.f,targets_);
            for(auto h:candidates)if(potential(*own,h,now,nullptr))needsRanking_=true;
        }
        changed=true;
        if(!needsRanking_){
            services_.setFiringTarget(UINT32_MAX);
            urgency=0;
        }
    }
    const char* missingUrgencyProvider()const override{return needsRanking_?"Large-bore gun needs its spotted and area target ranking":nullptr;}
    void resetGenerator()override{needsRanking_=false;}
    void forceInitiated()override{throw std::logic_error("Large-bore Fire requires a selected target before forcing a plan");}
    void reset()override{resetGenerator();urgency=0;activeUrgency=1e-4f;changed=true;}
};
class Idle2D final:public AiDecisionBehavior {
    AiBotMainOwner& bot_;
    bool initiated_=false;
    bool initiated()const override{return initiated_;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& plan)override{
        if(!plan.invalid){
            demand(bool(plan.plan),"Idle2d valid plan has no statement owner");
            if(plan.plan->behaviorId==definition.id)return plan.plan;
        }else plan.plan.reset();
        bot_.clearScriptContext();
        auto body=std::make_shared<AiResetControlsPlan>(true,true,true,definition.id);
        return std::make_shared<AiWhilePlan>([](AiPlanContext&){return true;},std::move(body),definition.id);
    }
public:
    Idle2D(const AiBehaviorDeclaration& d,AiBotMainOwner& bot):AiDecisionBehavior(d),bot_(bot){
        urgency=1;changed=false;
    }
    void calculate(bool,float weight)override{initiated_=true;urgency=weight;}
    void reset()override{urgency=1;}
    void resetGenerator()override{initiated_=false;}
    void forceInitiated()override{initiated_=true;}
};
}
bool AiServerSpawnBehaviorCatalog::supportsMountedChange(AiServerVehiclePositions& vehicle,ObjectNode& node,const AiBehaviorRegistry& registry)const{
    const auto& position=vehicle.position(node);
    const bool fixedPassenger=!position.isPrimary()&&!position.definition.plugins[2];
    const int type=vehicle.unit(node).objectProperty().equipmentType;
    const bool trackedDriver=position.isPrimary()&&position.definition.plugins[2]&&settings_&&settings_->hasFullEntry(type,"TankMoveTo");
    const bool carDriver=position.isPrimary()&&position.definition.plugins[2]&&settings_&&
        settings_->hasFullEntry(type,"CarMoveTo")&&settings_->hasFullEntry(type,"CarMoveToObject")&&settings_->hasFullEntry(type,"CarResetControls");
    const bool groundDriver=trackedDriver||carDriver;
    const bool pilot=position.isPrimary()&&position.definition.plugins[2]&&position.definition.plugins[5]&&
        position.definition.plugins[5]->control3d&&settings_&&settings_->hasFullEntry(type,"PlaneMoveTo")&&
        settings_->hasFullEntry(type,"PlaneResetControls")&&settings_->hasFullEntry(type,"InfoWrapper");
    const bool firingStation=position.definition.plugins[4]&&position.definition.plugins[5]&&
        settings_&&settings_->hasFullEntry(type,"MouseTurretAimAt")&&settings_->hasFullEntry(type,"MouseTurretLookAt")&&
        vehicle.supportsOrdinaryMountedFire(node);
    const bool fixedGunner=firingStation&&!position.definition.plugins[2];
    const bool trackedGunner=firingStation&&trackedDriver&&settings_->hasFullEntry(type,"TankTurnTo")&&
        position.definition.plugins[2]->mobile->isTurnable&&
        (uint32_t(originalAiFireAimControls(*position.definition.plugins[5]->control))&
         uint32_t(originalAiWaypointDriveControls(*position.definition.plugins[5]->control)))==0;
    const auto& rows=registry.vehicle(type);
    if(!rows.count(registry.defaultBehavior(type)))return false;
    for(const auto& [id,row]:rows){
        const auto& urgency=row.urgencyGenerator;const auto& plan=row.planGenerator;
        if(pilot&&((urgency=="BBIdle"&&plan=="BBPIdle3d")||(urgency=="BBMoveTo"&&plan=="BBPGotoWaypoint3d")||
            (urgency=="BBFire3d"&&plan=="BBPFire3d"&&position.definition.plugins[4]&&id!=registry.defaultBehavior(type))))continue;
        if(fixedPassenger&&position.definition.plugins[4]&&position.definition.plugins[5]&&settings_&&
            settings_->hasFullEntry(type,"MouseTurretAimAt")&&settings_->hasFullEntry(type,"MouseTurretLookAt")&&
            urgency=="BBFireLargeBore"&&plan=="BBPFire2d"&&id!=registry.defaultBehavior(type))continue;
        if(groundDriver&&urgency=="BBTakeCover"&&plan=="BBPTakeCover"&&id!=registry.defaultBehavior(type))continue;
        if((urgency=="BBIdle"&&plan=="BBPIdle2d")||
           (urgency=="BBMoveTo"&&(plan=="BBPGotoWaypointBoat"||(groundDriver&&plan=="BBPGotoWaypoint2d")))||
           (urgency=="BBAvoid"&&plan=="BBPAvoidCollision2d")||
           (urgency=="BBChangeLandingCraft"&&plan=="BBPChangeLandingCraft")||
           (fixedPassenger&&urgency=="BBChangeTeleport"&&plan=="BBPChangeTeleport")||
           (urgency=="BBChange"&&plan=="BBPChange"&&(fixedPassenger||groundDriver||fixedGunner||pilot))||
           ((fixedGunner||trackedGunner)&&urgency=="BBFireInfantery"&&plan=="BBPFireInfantery")||
           (urgency=="BBScout"&&plan=="BBPScout")||
           (urgency=="BBMoveToFixed"&&plan=="UnRelated")||
           (urgency=="BBFireUnarmed"&&id!=registry.defaultBehavior(type)))continue;
        return false;
    }
    return true;
}
void AiServerSpawnBehaviorCatalog::constructed(int vehicle,const AiBehaviorDeclaration& d){
    const Key key{vehicle,d.id};
    if(d.urgencyGenerator=="BBMoveToFixed"){
        const int count=maxBots_();demand(count>=0,"Invalid fixed movement slot capacity");
        fixedMovement_[key].assign(size_t(count),0.f);
    }else fixedMovement_.erase(key);
    if(d.urgencyGenerator=="BBScout"){
        // Every admitted constructor call allocates a fresh array of dummies,
        // even where other equipment uses the same named urgency/generator pair.
        auto owner=std::make_unique<AiScoutDummyWorld>(world_,maxBots_);
        auto* scout=owner.get();scoutOwners_.push_back(std::move(owner));activeScouts_[key]=scout;
    }else activeScouts_.erase(key);
    if(d.urgencyGenerator=="BBFireInfantery"||d.urgencyGenerator=="BBFireLargeBore"||d.urgencyGenerator=="BBFire3d"){
        auto owner=std::make_unique<AiFireTargetShared>();activeFire_[key]=owner.get();
        fireOwners_.push_back(std::move(owner));
    }else activeFire_.erase(key);
}
const AiScoutDummyWorld* AiServerSpawnBehaviorCatalog::scout(int vehicle,int behavior)const{
    const auto it=activeScouts_.find({vehicle,behavior});return it==activeScouts_.end()?nullptr:it->second;
}
std::unique_ptr<AiBotBehaviorSet> AiServerSpawnBehaviorCatalog::soldier(AiRegisteredBot& registered,
        AiServerSoldierWorld& soldiers,const AiBehaviorRegistry& registry,AiInterpreterSetup& settings){
    return controlled(registered,soldiers,registry,settings,{});
}
std::unique_ptr<AiBotBehaviorSet> AiServerSpawnBehaviorCatalog::controlled(AiRegisteredBot& registered,
        AiServerSoldierWorld& soldiers,const AiBehaviorRegistry& registry,AiInterpreterSetup& settings,
        const AiServerVehicleResolver& resolve){
    auto& player=registered.lifecycle().player();auto* actor=player.soldier();
    auto* object=player.controlledObject();
    demand(actor&&object,"Behavior declaration selection requires an entered player");
    auto* vehicle=resolve?resolve(*object):nullptr;
    demand(vehicle?vehicle->owns(*object):object==&actor->state().object,"Missing actual controlled vehicle AI owner");
    auto& root=*object;auto& bot=registered.bot();
    bot.fireEntry.reset();bot.fireWrapperEntry.reset();
    const auto* info=soldiers.information().information(root);
    demand(info&&info->side==bot.side,"Behavior declarations require the current controlled equipment");
    const int equipment=vehicle?vehicle->unit(root).property(info->handle).equipmentType:
        soldiers.primary().unit(root).property(info->handle).equipmentType;
    demand(equipment>=0&&equipment<settings.vehicleCount(),"Unit has no registered equipment type");
    // Fire, Scout and Medic can share one equipment generation's perception,
    // trigger and wrapper services even if a mod declares no Fire behavior.
    std::optional<AiInfantryFireDecisionServices> fireServices;
    auto infantryServices=[&]() -> const AiInfantryFireDecisionServices& {
        if(!fireServices)fireServices=infantryFire?infantryFire(registered,soldiers):AiInfantryFireDecisionServices{};
        return *fireServices;
    };
    auto out=std::make_unique<AiBotBehaviorSet>(registry);
    for(const auto& [id,d]:registry.vehicle(equipment)){
        const bool vehicleRoute=vehicle&&d.urgencyGenerator=="BBMoveTo"&&
            (d.planGenerator=="BBPGotoWaypointBoat"||d.planGenerator=="BBPGotoWaypoint2d");
        const bool airRoute=vehicle&&d.urgencyGenerator=="BBMoveTo"&&d.planGenerator=="BBPGotoWaypoint3d";
        const bool vehicleAvoid=vehicle&&d.urgencyGenerator=="BBAvoid"&&d.planGenerator=="BBPAvoidCollision2d";
        const bool groundCover=vehicle&&d.urgencyGenerator=="BBTakeCover"&&d.planGenerator=="BBPTakeCover";
        const bool usesCover=!vehicle&&infantryCover&&d.urgencyGenerator=="BBTakeCoverInfantry";
        const bool infantryMovement=!vehicle&&(d.urgencyGenerator=="BBMoveTo"||d.urgencyGenerator=="BBAvoid"||d.urgencyGenerator=="BBMedicAssist");
        if(actorMain_&&!bot.movement&&(vehicleRoute||vehicleAvoid||groundCover||usesCover||infantryMovement)){
            demand(navigation_&&actorTerrain_,"Bot navigation requires the level world");
            bot.movement=std::make_shared<AiServerBotMovement>(registered,soldiers,*actorMain_,
                *actorTerrain_,navigation_->areas,camera_,navigation_->sharedUniform,resolve);
        }
        std::shared_ptr<AiDecisionBehavior> behavior;
        if(vehicle&&d.urgencyGenerator=="BBIdle"&&d.planGenerator=="BBPIdle3d")
            behavior=originalAiServerInfantryNavigationRow(d,registered,soldiers,resolve,navigation_,vehicle,actorTerrain_);
        else if(d.urgencyGenerator=="BBIdle"&&d.planGenerator=="BBPIdle2d")behavior=std::make_shared<Idle2D>(d,bot);
        else if(d.urgencyGenerator=="BBIdle")behavior=originalAiInfantryIdleBehavior(d,{[&bot]{bot.clearScriptContext();},{}});
        else if(vehicle&&d.urgencyGenerator=="BBFireLargeBore"&&d.planGenerator=="BBPFire2d"){
            auto fire=infantryServices().urgency;
            fire.shared=activeFire_.at({equipment,d.id});
            fire.time=[&soldiers]{return soldiers.time();};
            behavior=std::make_shared<FixedLargeBoreFire>(d,bot,soldiers,*vehicle,std::move(fire),
                originalAiServerStationInformation(soldiers,*actors_,*placements_,resolve));
        }
        else if(vehicle&&d.urgencyGenerator=="BBFire3d"&&d.planGenerator=="BBPFire3d"){
            demand(actorMain_&&actorTerrain_&&navigation_,"Plane Fire requires its actual AI world");
            const auto& common=infantryServices();demand(common.internal,"Plane Fire lacks shared original firing services");
            AiPlaneFireServices fire;fire.urgency=common.urgency;fire.urgency.shared=activeFire_.at({equipment,d.id});
            fire.urgency.time=[&soldiers]{return soldiers.time();};
            fire.urgency.addFireInclination=[&bot](float value){bot.inclinations.pendingFire+=value;};
            fire.objects=originalAiServerStationInformation(soldiers,*actors_,*placements_,resolve);
            fire.conditions=common.internal->conditions;fire.conditionObjects=common.internal->final.objects;
            fire.targetBounds=common.internal->final.targetBounds;fire.clearContext=common.internal->clearContext;
            fire.motion=originalAiServerPlaneMotion(bot,soldiers,*vehicle,*actorTerrain_,[this]{return actorMain_->clock().timeIncrease();});
            fire.enemyObjects=[&soldiers,&bot,objects=fire.objects]{
                const auto* own=soldiers.information().lookup(bot.currentEquipment);demand(own,"Plane environment query lost current equipment");
                return originalAiServerEnemyObjects(soldiers,bot.side,own->position(),own->types,-1,objects);
            };
            fire.validPosition=[this,vehicle,&bot](V3 point){
                return navigation_->pathfinding.isValidPosition(vehicle->mobile().property(bot.currentEquipment).vehicleNumber,{point.x,point.z});
            };
            fire.targetLod=[this,objects=fire.objects,identity=fire.conditions.objectAiIdentity](uint32_t h)->std::optional<int>{
                const auto* target=objects(h);if(!target)return {};
                auto& object=target->real?*target->real->object:target->known->object();
                auto* entry=actorMain_->bots().objectMap().find(identity(object),actorMain_->bots().runtime());
                return entry?std::optional<int>(entry->lod()):std::nullopt;
            };
            fire.mapSize=[this]{const auto& map=actorMain_->worldMapSettings();return std::make_pair(map.x,map.z);};
            fire.resetLookAndActions=[&bot,&soldiers,&registered]{
                const auto* own=soldiers.information().lookup(bot.currentEquipment);demand(own,"Plane controls lost current equipment");
                originalAiBotResetControls(bot.input,own->types,[&registered]{return originalAiLiveBotIsDead(registered.lifecycle().player());},false,true,true);
            };
            behavior=originalAiPlaneFireBehavior(d,std::move(fire));
        }
        else if(groundCover)
            behavior=groundVehicleCover(d,registered,soldiers,*vehicle,resolve,infantryServices());
        else if(vehicleRoute||airRoute||vehicleAvoid)
            behavior=originalAiServerInfantryNavigationRow(d,registered,soldiers,resolve,navigation_,vehicle,actorTerrain_);
        else if(!vehicle&&(d.urgencyGenerator=="BBMoveTo"||d.urgencyGenerator=="BBAvoid")){
            behavior=originalAiServerInfantryNavigationRow(d,registered,soldiers,resolve,navigation_);
        }
        else if(!vehicle&&actorMain_&&d.urgencyGenerator=="BBMedicAssist"){
            infantryServices();behavior=onFootMedic(d,registered,soldiers,resolve);
        }
        else if(d.urgencyGenerator=="BBMedicAssist"){
            AiMedicAssistServices medic;medic.armament=&soldiers.primary().armament(root);medic.mobile=&soldiers.primary().mobile(root);
            behavior=originalAiInfantryMedicBehavior(d,std::move(medic),{});
        }else if(d.urgencyGenerator=="BBTakeCoverInfantry"){
            auto inputs=usesCover?infantryCover(registered,soldiers):AiInfantryTakeCoverBehaviorServices{};
            auto plan=usesCover?onFootCoverPlan(registered,soldiers,inputs):AiInfantryTakeCoverPlanServices{};
            behavior=originalAiInfantryTakeCoverBehavior(d,std::move(inputs),std::move(plan));
        }
        else if(d.urgencyGenerator=="BBScout"&&d.planGenerator=="BBPScoutInfantery"){
            auto it=activeScouts_.find({equipment,id});
            demand(it!=activeScouts_.end(),"Missing original BBScout startup owner for the declared equipment");
            if(!vehicle&&actorMain_)behavior=onFootScout(d,registered,soldiers,*it->second,infantryServices().urgency);
            else{
                AiInfantryScoutBehaviorServices scout;scout.bot=&bot.plan;scout.inverseAttention=&bot.field38;
                scout.botSlot=bot.id();scout.dummy=it->second;scout.hearing=&bot.hearing;scout.incomingFire=&bot.incomingFire;
                behavior=originalAiInfantryScoutBehavior(d,std::move(scout),{});
            }
        }else if(d.urgencyGenerator=="BBFireInfantery"&&d.planGenerator=="BBPFireInfantery"&&
                  (!vehicle||supportsMountedChange(*vehicle,root,registry))){
            auto fire=infantryServices();
            fire.urgency.shared=activeFire_.at({equipment,id});
            fire.urgency.time=[&soldiers]{return soldiers.time();};
            fire.urgency.addFireInclination=[&bot](float value){bot.inclinations.pendingFire+=value;};
            behavior=originalAiInfantryFireBehavior(d,std::move(fire));
        }else if(actors_&&d.urgencyGenerator=="BBChange"&&d.planGenerator=="BBPChange")
            behavior=ordinaryChange(d,registered,soldiers,resolve,registry);
        else if((d.urgencyGenerator=="BBChangeLandingCraft"&&d.planGenerator=="BBPChangeLandingCraft")||
                (d.urgencyGenerator=="BBChangeTeleport"&&d.planGenerator=="BBPChangeTeleport"))
            behavior=actorMain_?landingCraftChange(d,registered,soldiers,resolve,registry):originalAiLandingCraftChange(d);
        else if((d.urgencyGenerator=="BBFireInfantery"&&d.planGenerator=="BBPFireInfantery")||
                (d.urgencyGenerator=="BBChange"&&d.planGenerator=="BBPChange"))
            behavior=std::make_shared<SpawnTargetBehavior>(d);
        else if(vehicle&&d.planGenerator=="UnRelated"&&d.urgencyGenerator=="BBMoveToFixed")
            behavior=fixedSeatMovement(d,bot,soldiers,*vehicle,equipment);
        // BBCreateFunctionFireUnarmed (0x71aeac) ignores the declared plan
        // name. Stock Car even supplies the unused BBPFireDriveAttack string.
        else if(d.urgencyGenerator=="BBFireUnarmed"){
            AiFireTargetServices s;
            if(actors_&&placements_&&vehicle){
                auto views=originalAiServerStationInformation(soldiers,*actors_,*placements_,resolve);
                s.resolve=views;
                s.current=[views,&bot]{return views(bot.currentEquipment);};
            }
            s.armourClassValues=[]()->const auto&{static const auto values=originalAiArmourClassValues();return values;};
            s.assignedArea=[this,&bot]()->const AiStrategicAreaSpatial*{
                demand(actorMain_&&navigation_,"Unarmed Fire requires the strategic world");
                const auto* roster=actorMain_->strategicRoster(bot.side);
                demand(roster,"Missing strategic side for unarmed Fire");
                const auto* area=navigation_->areas.areaById(roster->orderedObject(bot.id()));
                return area?&area->spatial:nullptr;
            };
            s.enemies=[&bot]()->const auto&{return bot.classifiedVision.enemies;};
            s.time=[&soldiers]{return soldiers.time();};
            s.isOrderedBehavior=[&bot](uint8_t id){return bot.orders().isOrderedBehavior(id);};
            s.isTakingOrders=[&bot]{return bot.morale().takingOrders();};
            s.orderList=[&bot](uint8_t id)->const auto&{return bot.orders().targets(id);};
            s.orderedMemoryFactor=[&bot]{return bot.memory().orderedFactor;};
            s.radioValue=[this,&bot](unsigned channel){
                auto* radio=navigation_->capacity.radio();demand(radio,"Unarmed Fire requires the published radio");
                return radio->strength(channel,bot.id());
            };
            s.harmlessThreshold=[]{return 0;};
            s.addFireInclination=[&bot](float value){bot.inclinations.pendingFire+=value;};
            s.setFiringTarget=[this,&bot,&soldiers](uint32_t target){
                originalAiSetFiringTarget(bot.firing,bot.fireCorrection,target,{
                    [&soldiers]{return soldiers.time();},[&soldiers](uint32_t h)->ObjectNode*{
                        if(const auto* i=soldiers.information().lookup(h))return i->object;
                        if(const auto* i=soldiers.knowledge().world().lookup(h))return &i->object();
                        return nullptr;
                    },[this,&bot]{demand(actorMain_,"Missing projectile manager");actorMain_->collision().projectiles().remove(bot.id());}});
            };
            behavior=std::make_shared<SeatUnarmedFire>(d,std::move(s));
        }
        else if(d.urgencyGenerator=="BBScout"&&d.planGenerator=="BBPScout"){
            auto& owner=requireScout(equipment,id);
            if(vehicle&&actorMain_)behavior=vehicleScout(d,registered,soldiers,resolve,owner);
            else{
                owner.information(bot.id());
                behavior=std::make_shared<SpawnTargetBehavior>(d);
            }
        }
        else throw std::runtime_error("Unrecovered original equipment behavior "+d.urgencyGenerator+"/"+d.planGenerator);
        out->admit(equipment,std::move(behavior));
    }
    return out;
}
}
