// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_behaviors.hpp"
#include "ai_naval_fire.hpp"
#include "ai_infantry_encounter_sight.hpp"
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
    AiInfantryFireDecisionServices planServices_;
    AiInfantryEncounterSight& sight_;
    struct Candidate {uint32_t target=UINT32_MAX;int weapon=-1;float score=0;bool area=false;};
    struct Scan {
        Candidate priority,secondary;
        unsigned orders=0;
        bool unresolved=false,previousFound=false;
        float previousScore=0,region=1;
    };
    Candidate selected_;
    bool needsRanking_=false,initialized_=false;

    bool orderApplies(uint32_t handle,unsigned count)const{
        if(!services_.isOrderedBehavior(definition.id)||!services_.isTakingOrders())return false;
        const auto& order=services_.orderList(definition.id);
        return order.size()>count&&std::find(order.begin(),order.end(),handle)!=order.end();
    }

    void consider(const AiLiveInformation& own,uint32_t handle,double now,const AiSpottedObject* seen,Scan& scan)const{
        const auto* t=targets_(handle);if(!t)return;
        const auto flags=t->real?t->real->flags:t->known->flags();
        const auto types=t->real?t->real->types:t->known->types();
        const auto side=t->real?t->real->side:t->known->side();
        if(side==bot_.side||!(flags&1u)||(types&(0x40000u|0x200000u|0x1000000u))||!(t->health()>0))return;
        if(seen&&seen->field28&&seen->field30&&*seen->field30<0)return;
        if(float(now-double(services_.shared->feedbackFor(handle)))<20.f)return;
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
            if(!control.validateDirection(own.handle,direction,true,false))return;
        }
        const auto origin=own.position();
        const V3 aim=t->mobile?t->mobile->positionEstimate():(seen?seen->worldPoint:point);
        const V3 relative=aim-V3{origin[0],origin[1],origin[2]};
        const float square=std::fma(float(relative.z),float(relative.z),
            std::fma(float(relative.x),float(relative.x),float(relative.y*relative.y)));
        const float distance=std::max(float(std::sqrt(double(square))),.5f);
        const auto choice=originalAiLargeBoreWeapon(station_,own.handle,t->strengthType(),distance,seen);
        if(choice.slot<0)return;
        const bool fixed=!(own.flags&4u);
        std::optional<V3> personalAim;
        if(seen&&fixed){
            const auto& pose=t->real?t->real->transformation():t->known->transformation();
            personalAim=originalAiVisionWorldPoint(pose,seen->localPoint);
            if(!seen->lost){
                auto& control=station_.control(*own.object);
                (void)control.cameraBasePosition(own.handle);
                const auto direction=*personalAim-station_.fireWeaponPosition(own.handle,choice.slot);
                if(!control.validateDirection(own.handle,direction,true,false))return;
            }
        }
        const bool groundGunAgainstAircraft=!(own.types&0x10u)&&(types&0x10u);
        const float speed=groundGunAgainstAircraft&&t->mobile?t->mobile->speedMagnitude():0.f;
        if(!originalAiLargeBoreTargetInRange(choice,!fixed,groundGunAgainstAircraft,
                groundGunAgainstAircraft&&station_.isAntiAircraft(own.handle),distance,speed))return;
        if(personalAim){
            if(t->mobile)*personalAim+=t->mobilePositionAt(float(now))-point;
            auto* targetObject=t->real?t->real->object:&t->known->object();
            if(services_.blockedFireLine(services_.cameraPosition(),*personalAim,
                    {own.object,targetObject,nullptr},false,.7f,true))return;
        }
        if((!seen||!(types&0x20000000u))&&(!(flags&8u)||!t->occupied(bot_.side)))return;
        if(!fixed||(seen&&(types&0x20000000u))||(seen&&seen->field28&&!seen->field30)){
            scan.unresolved=true;
            return;
        }
        const auto* self=targets_(own.handle);
        demand(self&&self->unit&&t->unit,"Large-bore Fire requires the current and candidate Units");
        const int targetClass=t->strengthType(),ownClass=self->strengthType();
        const float offense=self->unit().battle.at(targetClass);
        const float armour=services_.armourClassValues().at(targetClass);
        float units=0,enemyStrength=0;
        uint32_t cursor=t->childrenCursor(),childHandle=handle;
        const auto* child=t;
        while(child){
            const float threat=child->unit().battle.at(ownClass);
            enemyStrength+=threat;
            const float temperature=child->real?child->real->temperature:child->known->temperature();
            float multiplier=1;
            if(orderApplies(childHandle,scan.orders)){++scan.orders;multiplier=services_.orderedMemoryFactor();}
            const float rating=armour*(offense+(temperature+threat));
            units=std::fma(scan.region,multiplier*rating,units);
            childHandle=t->nextChild(cursor,bot_.side);child=targets_(childHandle);
        }
        const auto stamp=services_.attackingSince(handle);
        std::optional<float> attackAge;
        if(stamp)attackAge=float(now-double(*stamp));
        float lostAge=0;
        if(seen&&seen->lost){
            if(!seen->lostTime){scan.unresolved=true;return;}
            lostAge=float(now-double(*seen->lostTime));
        }
        const float targetSpeed=t->mobile?t->mobile->speedMagnitude():0;
        const auto score=originalAiFixedLargeBoreScore(units,enemyStrength,services_.harmlessThreshold(),choice,
            distance,targetSpeed,groundGunAgainstAircraft&&station_.isAntiAircraft(own.handle),seen,lostAge,attackAge);
        if(score.priority&&selected_.target==handle){scan.previousFound=true;scan.previousScore=score.value;}
        auto& winner=score.priority?scan.priority:scan.secondary;
        if(score.value>winner.score)winner={handle,choice.slot,score.value,!seen};
    }
    bool initiated()const override{return initialized_;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& plan)override{
        const auto* own=world_.information().lookup(bot_.currentEquipment);
        demand(own,"Large-bore Fire lost its current equipment");
        if(!initialized_){plan.plan.reset();bot_.clearScriptContext();return {};}
        originalAiBotResetControls(bot_.input,own->types,[this]{
            return originalAiBotIsDead(bot_.lifecycle,[this]{return bot_.player().getIsAlive();});},true,false,true);
        const auto* target=targets_(selected_.target);if(!target)return {};
        auto ownPosition=own->position();
        const auto to=target->real?target->real->position():target->known->position();
        const float x=to[0]-ownPosition[0],y=to[1]-ownPosition[1],z=to[2]-ownPosition[2];
        const float distance=float(std::sqrt(double(std::fma(z,z,std::fma(x,x,float(y*y))))));
        const int slot=originalAiChooseFireWeapon(originalAiFireSelectionWeapons(station_,own->handle),selected_.weapon,distance,target->strengthType(),false,false);
        if(slot<0)return {};
        auto weapon=station_.fireWeapon(own->handle,slot);
        station_.selectFireWeapon(own->handle,slot,bot_.side);
        auto* seen=bot_.vision.find(selected_.target);
        const auto mode=originalAiFire2dMode(false,distance,weapon->definition().maximumRange,seen&&!seen->lost,[&]{
            const auto end=seen?originalAiVisionWorldPoint(target->real?target->real->transformation():target->known->transformation(),seen->localPoint):V3{to[0],to[1],to[2]};
            const auto start=station_.fireWeaponPosition(own->handle,slot);
            return planServices_.selection->indirectLine(*weapon,start,end,{own->object,target->real?target->real->object:&target->known->object(),nullptr});
        });
        if(!plan.invalid&&plan.plan&&plan.plan->behaviorId==definition.id){
            auto* existing=dynamic_cast<const AiInfantryFireInfoPlan*>(plan.plan.get());
            if(existing&&existing->target==selected_.target&&existing->field28==int(mode))return plan.plan;
        }
        bot_.clearScriptContext();plan.plan.reset();
        if(mode==AiFire2dMode::NoShot){
            sight_.reportBlockedGunTarget(bot_.vision,bot_.side,selected_.target);
            return {};
        }
        const auto& control=station_.control(*own->object).property(own->handle);
        auto tree=originalAiFixedGunFiringTree(definition.id,selected_.target,slot,weapon,control,*planServices_.internal,distance);
        auto result=std::make_shared<AiInfantryFireInfoPlan>(selected_.target,false,false,slot,tree,definition.id);
        result->field28=int(mode);return result;
    }
public:
    FixedLargeBoreFire(const AiBehaviorDeclaration& d,AiBotMainOwner& bot,AiServerSoldierWorld& world,AiServerVehiclePositions& station,
        AiFireTargetServices services,AiChangeObjects targets,AiInfantryFireDecisionServices plan,AiInfantryEncounterSight& sight):
        AiDecisionBehavior(d),bot_(bot),world_(world),station_(station),services_(std::move(services)),targets_(std::move(targets)),
        planServices_(std::move(plan)),sight_(sight){}
    void calculate(bool full,float weight)override{
        if(!full){
            changed=false;
            if(!initialized_){urgency=0;return;}
            if(!targets_(selected_.target)){
                changed=true;services_.setFiringTarget(UINT32_MAX);resetGenerator();urgency=0;
            }else services_.addFireInclination(urgency);
            return;
        }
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
        Scan scan;
        const auto* area=services_.assignedArea();
        const auto position=own->position();
        if(area&&!originalAiStrategicAreaContains(*area,V3{position[0],position[1],position[2]}))scan.region=.75f;
        for(const auto* spotted:bot_.classifiedVision.enemies){
            if(spotted)consider(*own,spotted->information,now,spotted,scan);
        }
        if(!station_.isAntiAircraft(own->handle)){
            const auto candidates=originalAiServerEnemyObjects(world_,bot_.side,position,own->types,850.f,targets_);
            for(auto h:candidates)consider(*own,h,now,nullptr,scan);
        }
        needsRanking_=scan.unresolved;
        if(needsRanking_)return;
        const bool priority=scan.priority.score>0;
        const auto& winner=priority?scan.priority:scan.secondary;
        if(!(winner.score>0)){
            services_.setFiringTarget(UINT32_MAX);resetGenerator();urgency=0;changed=!scan.previousFound;selected_={};return;
        }
        const bool retained=priority&&scan.previousFound&&1.2f*scan.previousScore>winner.score;
        changed=!retained;
        if(!retained)selected_=winner;
        else selected_.weapon=winner.weapon;
        initialized_=true;
        services_.setFiringTarget(selected_.target);
        float radio=1.f+services_.radioValue(0x25);radio*=1.f+services_.radioValue(0x2b);radio*=1.f-services_.radioValue(0x26);
        const bool ordered=services_.isOrderedBehavior(definition.id)&&services_.isTakingOrders()&&services_.orderList(definition.id).empty();
        if(priority){
            // 0x6cc2a8 reads the previous slot for a new priority target.
            // The plan subsequently chooses its own weapon from the station.
            if(!retained)selected_.weapon=-1;
            const float value=ordered?winner.score*services_.orderedMemoryFactor():winner.score;
            urgency=(radio*weight)*originalAiFireDecliningCurve(2.f*value);
        }else{
            urgency=(radio*winner.score)*originalAiFireDecliningCurve(2.f*winner.score);
        }
        services_.addFireInclination(urgency);
        if(!priority&&ordered)urgency*=services_.orderedMemoryFactor();
    }
    const char* missingUrgencyProvider()const override{return needsRanking_?"Large-bore gun needs its mobile, predicted or special-target ranking":nullptr;}
    void resetGenerator()override{needsRanking_=false;initialized_=false;}
    void forceInitiated()override{initialized_=true;}
    void reset()override{resetGenerator();selected_={};urgency=0;activeUrgency=1e-4f;changed=true;}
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
        vehicle.hasOrdinaryMountedFire(node);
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
            const auto& common=infantryServices();
            demand(coverSight_&&common.internal&&common.selection,"Mounted gun requires its live aim and sight services");
            auto fire=common.urgency;
            fire.shared=activeFire_.at({equipment,d.id});
            fire.addFireInclination=[&bot](float value){bot.inclinations.pendingFire+=value;};
            fire.time=[&soldiers]{return soldiers.time();};
            behavior=std::make_shared<FixedLargeBoreFire>(d,bot,soldiers,*vehicle,std::move(fire),
                originalAiServerStationInformation(soldiers,*actors_,*placements_,resolve),common,*coverSight_);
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
