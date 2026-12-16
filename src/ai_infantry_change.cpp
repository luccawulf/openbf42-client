// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_infantry_change.hpp"
#include "ai_infantry_special.hpp"
#include "ai_soldier_knowledge.hpp"
#include "ai_environment_grids.hpp"
#include "ai_goto_waypoint.hpp"
#include "ai_plan_combiners.hpp"
#include "ai_cover_selection.hpp"
#include "ai_plane_fire.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {namespace {
template<class F,class... A> decltype(auto) call(const F& f,A&&... a){
    demand(bool(f),"Missing original Change provider");return f(std::forward<A>(a)...);
}
struct View {
    const AiChangeInformation& object;
    explicit View(const AiChangeInformation& o):object(o){demand(bool(o.real)!=bool(o.known),"Change needs exactly one actual Information carrier");}
    uint32_t handle()const{return object.real?object.real->handle:object.knownHandle;}
    uint32_t types()const{return object.real?object.real->types:object.known->types();}
    uint32_t flags()const{return object.real?object.real->flags:object.known->flags();}
    int side()const{return object.real?object.real->side:object.known->side();}
    V3 position()const{const auto p=object.real?object.real->position():object.known->position();return {p[0],p[1],p[2]};}
    const M4& transformation()const{return object.real?object.real->transformation():object.known->transformation();}
};
std::shared_ptr<AiPlanStatement> mountedSeatTrigger(AiBotPlanState& bot,int behavior,const AiChangeInformation& station,
        uint32_t target,bool samePrimary){
    auto parallel=std::make_shared<AiParallelPlan>(behavior);
    parallel->append(std::make_shared<AiChangeVehicleRequestPlan>(target,bot));
    unsigned key=10;
    uint64_t mask=0x400u;
    if(samePrimary){
        key=call(station.unitProperty).selectKey;
        const auto shift=call(station.unitProperty).selectKey;
        mask=uint64_t(1)<<(shift&63u);
    }
    parallel->append(std::make_shared<AiFireTriggerPlan>(key,false,[](AiPlanContext&){return true;},
        [](AiPlanContext&){return false;},AiPlanCondition{},mask,behavior));
    return std::make_shared<AiChangeInfoPlan>(target,parallel,behavior);
}
class TurnLockPlan final:public AiPlanStatement {
    AiBotPlanState& bot_;bool locked_;
public:
    TurnLockPlan(AiBotPlanState& bot,bool locked):AiPlanStatement(0),bot_(bot),locked_(locked){}
    unsigned id()const override{return 27;}
    bool executeDefault(AiPlanContext&,AiPlanFlow& flow)override{bot_.locked=locked_;flow={true,true};return true;}
};
float square(V3 v){return std::fma(float(v.z),float(v.z),std::fma(float(v.x),float(v.x),float(v.y*v.y)));}
simd::float2 normalizedXZ(simd::float2 v){
    const float length2=std::fma(v.x,v.x,float(v.y*v.y));
    if(std::fabs(length2-1.f)<0x1p-23f)return v;
    if(std::fabs(length2)>=0x1p-46f)return v*(1.f/float(std::sqrt(double(length2))));
    return {0,0};
}
bool objectOccupied(uint32_t h,const AiChangeObjects& objects){
    const auto* o=call(objects,h);
    return o&&(View(*o).flags()&8u)&&call(o->unitIsOccupied);
}
bool enemyOccupied(uint32_t h,const AiChangeObjects& objects,const std::function<int()>& side){
    if(!originalAiChangeVehicleOccupied(h,call(side),objects))return false;
    const auto* o=call(objects,h);
    return o&&call(side)!=View(*o).side();
}
// Non-estimated BAPConObjectBehind uses horizontal position and facing.
std::function<bool()> behindStation(uint32_t h,AiChangeObjects objects,std::function<uint32_t()> current,float threshold){
    return [=]{
        const auto* target=call(objects,h);if(!target)return true;
        const auto* own=call(objects,call(current));demand(own,"ObjectBehind lost its current equipment");
        const auto p=View(*target).position(),q=View(*own).position();
        const auto forward=normalizedXZ(View(*target).transformation().columns[2].xz);
        const auto offset=normalizedXZ(q.xz-p.xz);
        return std::fma(forward.x,offset.x,float(forward.y*offset.y))<=threshold;
    };
}

V3 stationApproachPoint(const AiChangeInformation& target,const AiPathfindingSetup& navigation,
        const std::function<int()>& searchType,bool fromStation){
    const auto position=View(target).position();
    const auto forward=normalizedXZ(View(target).transformation().columns[2].xz);
    const AiMapPoint station{position.x,position.z};
    const AiMapPoint aft{position.x-forward.x*12.f,position.z-forward.y*12.f};
    AiMapPoint result{};
    // 0x67c6b8 and 0x67d998 pass opposite segment directions to the same
    // routine. Both consume its zero-initialized output even if it found no point.
    originalAiCoverTraceValidPoint(navigation,call(searchType),
        fromStation?station:aft,fromStation?aft:station,result);
    return {result[0],0,result[1]};
}
std::shared_ptr<AiPlanStatement> driverChange(AiBotPlanState& bot,int behavior,const AiChangeInformation& current,
        const AiChangeInformation& target,uint32_t handle,uint64_t controls,bool& update,const AiInfantryChangePlanServices& s){
    demand(bool(current.mobile),"Driver Change requires Mobile equipment");
    const V3 there=View(target).position(),here=View(current).position();
    const float dx=there.x-here.x,dz=there.z-here.z;
    const float radius=float(std::sqrt(double(std::fma(dx,dx,dz*dz))))-5.f;
    const float targetZ=View(target).position().z,targetX=View(target).position().x;
    auto reached=originalAiPositionXZ({targetX,targetZ},radius,[current=s.current]()->std::optional<V3>{
        const auto* info=call(current);
        return info?std::optional<V3>(View(*info).position()):std::nullopt;
    });
    std::shared_ptr<AiPlanStatement> movement;
    const bool noPathfinding=call(target.unitProperty).useNoPathfindingToGetToObject;
    if(View(current).types()&0x10u){
        demand(s.flight.has_value(),"Aircraft Change requires flight controls");
        auto stop=[reached](AiPlanContext&){return reached();};
        const float maximum=call(current.mobile->maximumSpeed);
        const float nextSpeed=call(current.mobile->maximumSpeed);
        if(noPathfinding){
            // 0x67c4dc constructs the point leaf from the target's current position.
            // Its registered PlaneMoveTo entry reads clearance and owns the throttle.
            movement=std::make_shared<AiPlanePointPlan>(*s.flight,View(target).position(),25.f,controls,behavior,stop);
        }else{
            movement=std::make_shared<AiPlaneObjectPlan>(*s.flight,s.resolve,handle,.5f,maximum,
                .5f*nextSpeed,25.f,stop,controls,behavior);
        }
    }else if(noPathfinding){
        AiMoveToFindingArguments args;
        demand(s.navigation,"Vehicle station approach requires the level navigation map");
        args.target=stationApproachPoint(target,*s.navigation,current.mobileSearchType,true);
        args.controls=controls;args.behavior=behavior;
        args.property44=call(current.mobile->maximumSpeed);args.property48=.75f*call(current.mobile->maximumSpeed);
        auto behind=behindStation(handle,s.resolve,s.currentHandle,-.95f);
        args.breakCondition=[reached,behind]{return reached()&&behind();};
        movement=call(s.createMovement,std::move(args));
    }else{
        AiMoveToObjectFindingArguments args;
        args.target=handle;args.range=.5f;args.behavior=behavior;args.controls=controls;
        args.property44=call(current.mobile->maximumSpeed);args.property48=.5f*call(current.mobile->maximumSpeed);
        args.breakCondition=[reached](AiPlanContext&){return reached();};
        args.reinitializeCondition=originalAiObjectMovedCondition(handle,10.f,s.conditions);
        movement=call(s.createMoveToObject,std::move(args));
    }
    demand(bool(movement),"Driver Change lost its approach movement");
    auto serial=std::make_shared<AiSerialPlan>(behavior);
    serial->append(movement);serial->append(std::make_shared<TurnLockPlan>(bot,true));
    serial->append(std::make_shared<AiFireTriggerPlan>(10,false,[](AiPlanContext&){return true;},
        originalAiChangeObjectEnemyOccupied(handle,s.resolve,s.side),AiPlanCondition{},0x400u,behavior));
    serial->append(std::make_shared<AiUpdateVehiclePlan>(update,behavior));
    serial->append(std::make_shared<TurnLockPlan>(bot,false));
    auto all=std::make_shared<AiParallelPlan>(behavior);
    all->append(std::make_shared<AiChangeVehicleRequestPlan>(handle,bot));all->append(serial);
    return std::make_shared<AiChangeInfoPlan>(handle,all,behavior);
}

}
bool originalAiChangeVehicleOccupied(uint32_t handle,int side,AiChangeObjects objects){
    const auto* object=call(objects,handle);if(!object)return false;
    if(!call(object->isPrimary)){
        object=call(objects,call(object->primaryInformation,side));
        demand(object,"Original vehicleOccupied dereferences absent primary Information");
    }
    if(!(View(*object).flags()&8u))return false;
    if(call(object->unitIsOccupied))return true;
    uint32_t cursor=call(object->childrenCursor);
    for(;;){const auto* child=call(objects,call(object->nextChild,cursor,side));if(!child)break;
        if((View(*child).flags()&8u)&&call(child->unitIsOccupied))return true;
    }
    return false;
}
AiPlanCondition originalAiChangeObjectOccupied(uint32_t handle,AiChangeObjects objects){
    return [=](AiPlanContext&){return objectOccupied(handle,objects);};
}
AiPlanCondition originalAiChangeObjectEnemyOccupied(uint32_t handle,AiChangeObjects objects,
    std::function<int()> side){
    return [=](AiPlanContext&){return enemyOccupied(handle,objects,side);};
}
std::pair<float,float> originalAiChangeWeights(float fire,float move){
    if(move>0.f&&fire>0.f){const float total=fire+move;return {fire/total,move/total};}
    if(move>0.f)return {0.f,1.f};
    if(fire>0.f)return {1.f,0.f};
    return {.5f,.5f};
}
float originalAiChangeDriverFactor(const AiChangeInformation& object,bool sameDriver){
    if(!sameDriver&&call(object.unitIsOccupied))return 1.f;
    const View view(object);if(!(view.flags()&4u)||(view.types()&0x40u))return 1.f;
    if(view.types()&0x20u)return 0x1.8a3d7p-1f;
    if(view.types()&0x10u)return .5f;
    return 1.f;
}
float originalAiChangeRadioFactor(const AiChangeInformation& object,std::function<float(unsigned)> radio){
    const View view(object);if(view.types()&0x400000u)return 1.f;
    const float first=call(radio,0x33u)+1.f;
    return first*float(1.f-call(radio,(view.types()&0x40u)?0x35u:0x2au));
}
bool originalAiChangeUpsideDown(const AiChangeInformation& object,float threshold,
    std::function<V3(float,float)> terrainNormal){
    const View view(object);const V3 p=view.position();const V3 normal=call(terrainNormal,p.x,p.z);
    const V3 up=view.transformation().columns[1].xyz;
    return std::fma(float(up.z),float(normal.z),std::fma(float(up.x),float(normal.x),float(up.y*normal.y)))<threshold;
}
void originalAiChangeInitialize(AiChangeGeneratorState& state,uint32_t target,bool samePrimary){
    state.initiated=true;state.samePrimary=samePrimary;state.target=target;
}
AiChangeVehicleRequestPlan::AiChangeVehicleRequestPlan(uint32_t value,AiBotPlanState& bot):
    // Retail leaves this internal call's unused behavior word unwritten.
    AiPlanStatement(0),bot_(bot),target(value){}
bool AiChangeVehicleRequestPlan::executeDefault(AiPlanContext&,AiPlanFlow& flow){bot_.changedTarget=target;flow={true,true};return true;}
AiUpdateVehiclePlan::AiUpdateVehiclePlan(bool& requested,int behavior):AiPlanStatement(behavior),updateCurrentEquipment_(requested){}
bool AiUpdateVehiclePlan::executeDefault(AiPlanContext&,AiPlanFlow& flow){updateCurrentEquipment_=true;flow={true,true};return true;}
AiChangeInfoPlan::AiChangeInfoPlan(uint32_t value,std::shared_ptr<AiPlanStatement> plan,int behavior):
    AiPlanStatement(behavior),target(value),child(std::move(plan)){demand(bool(child),"Change wrapper requires its actual child");}
bool AiChangeInfoPlan::executeDefault(AiPlanContext& context,AiPlanFlow& flow){return context.interpreter.execute(*child,context,flow);}
std::shared_ptr<AiPlanStatement> originalAiInfantryChangePlan(AiChangeGeneratorState& state,
    int behavior,AiBotPlanState& bot,bool* updateCurrentEquipment,const AiInfantryChangePlanServices& s){
    if(state.initiated){
        demand(state.target&&state.samePrimary.has_value(),"Change generator forced before original target/primary initialization");
        if(bot.plan&&bot.plan->behaviorId==behavior){
            const auto old=std::dynamic_pointer_cast<AiChangeInfoPlan>(bot.plan);
            demand(bool(old),"Change behavior current plan lacks concrete Change wrapper");
            if(old->target==*state.target)return bot.plan;
        }
    }else{
        if(s.clearDebugger)s.clearDebugger();call(s.clearContext);bot.plan.reset();return {};
    }
    demand(s.input,"Change plan lacks actual BotMain input");
    const auto* resetObject=call(s.current);demand(resetObject,"Change reset lacks current Information");
    originalAiBotResetControls(*s.input,View(*resetObject).types(),s.isDead,true,true,true);
    const auto* current=call(s.current);demand(current&&current->real,"Infantry Change requires actual current Real Information");
    const View own(*current);
    if(!s.vehicleControls)demand(s.control&&s.control->hasInformation(*current->real),"Change needs this generation's actual Control");
    uint64_t controls;
    if(s.flight){
        const auto frame=call(s.flight->current);
        demand(frame.has_value(),"Aircraft Change lost its issuing pilot");
        controls=originalAiPlaneFlightControls(*frame);
    }else{
        const auto& property=s.vehicleControls?s.vehicleControls(own.handle()):s.control->property(own.handle());
        controls=uint64_t(int64_t(originalAiWaypointDriveControls(property)));
    }
    const auto* target=call(s.resolve,*state.target);demand(target,"Original Change factory dereferences stale target Information");
    const auto* physical=target;
    if(!call(target->isPrimary))physical=call(s.resolve,call(target->primaryInformation,call(s.side)));
    demand(physical,"Original Change factory lacks primary Physical Information");
    (void)call(physical->radius); // Called even though PPC then loads fixed 12.5.
    if(s.clearDebugger)s.clearDebugger();bot.plan.reset();call(s.clearContext);
    if(!(own.types()&0x400000u)){
        demand(bool(s.vehicleControls),"Mounted Change requires vehicle Control");
        if(!*state.samePrimary&&(own.flags()&4u)){
            demand(updateCurrentEquipment,"Mobile Change lacks its deferred equipment update");
            return driverChange(bot,behavior,*current,*target,*state.target,controls,*updateCurrentEquipment,s);
        }
        return mountedSeatTrigger(bot,behavior,*target,*state.target,*state.samePrimary);
    }
    const bool special=call(target->unitProperty).useNoPathfindingToGetToObject;
    auto approach=std::make_shared<AiParallelPlan>(behavior,false);
    const V3 targetPoint=View(*target).position(),currentPoint=own.position();
    const float distanceSquared=square(targetPoint-currentPoint);
    if(special){
        AiMoveToFindingArguments args;
        demand(s.mobile&&s.mobile->hasInformation(*current->real)&&s.navigation,"Rear station approach needs the soldier Mobile and navigation map");
        args.target=stationApproachPoint(*target,*s.navigation,[&]{return s.mobile->searchType(own.handle());},false);
        args.tolerance=.5f;
        args.property44=s.mobile->maximumSpeed(own.handle());
        args.property48=.75f*s.mobile->maximumSpeed(own.handle());
        args.controls=controls;args.behavior=behavior;args.cacheZero=false;
        args.breakCondition=[h=*state.target,objects=s.resolve,side=s.side]{
            return objectOccupied(h,objects)||enemyOccupied(h,objects,side);
        };
        auto movement=call(s.createMovement,std::move(args));
        demand(bool(movement),"Rear station approach requires MoveToFinding");approach->append(movement);
    }else if(distanceSquared>float(12.5f*12.5f)){
        demand(s.mobile&&s.mobile->hasInformation(*current->real),"Change approach needs this generation's actual Mobile");
        AiMoveToObjectFindingArguments args;args.target=*state.target;args.range=6.25f;
        args.property44=s.mobile->maximumSpeed(own.handle());
        args.property48=.5f*s.mobile->maximumSpeed(own.handle());
        args.breakCondition=originalAiOrCondition({originalAiChangeObjectOccupied(*state.target,s.resolve),
            originalAiChangeObjectEnemyOccupied(*state.target,s.resolve,s.side)});
        args.controls=controls;args.behavior=behavior;args.cacheTwo=false;
        args.reinitializeCondition=originalAiObjectMovedCondition(*state.target,5.f,s.conditions);args.minimumDistance=0;
        auto movement=call(s.createMoveToObject,std::move(args));demand(bool(movement),"Change requires concrete MoveToObjectFinding");approach->append(movement);
    }
    // 0x67db28 loads .99; the trigger radius is 12.375, not 6.25 or a
    // recomputed vehicle bounding radius. Input10 is the authored use action.
    auto use=originalAiObjectDistanceCondition(*state.target,float(.99f*12.5f),false,false,s.conditions,s.currentHandle);
    if(special){
        auto behind=behindStation(*state.target,s.resolve,s.currentHandle,-.8f);
        use=originalAiAndCondition({std::move(use),[behind](AiPlanContext&){return behind();}});
    }
    approach->append(std::make_shared<AiFireTriggerPlan>(10,false,std::move(use),
        originalAiChangeObjectOccupied(*state.target,s.resolve),AiPlanCondition{},0x400u,behavior));
    auto serial=std::make_shared<AiSerialPlan>(behavior);serial->append(approach);
    demand(updateCurrentEquipment,"Change plan requires the deferred update-equipment owner");
    serial->append(std::make_shared<AiUpdateVehiclePlan>(*updateCurrentEquipment,behavior));
    auto all=std::make_shared<AiParallelPlan>(behavior);
    all->append(std::make_shared<AiChangeVehicleRequestPlan>(*state.target,bot));all->append(serial);
    return std::make_shared<AiChangeInfoPlan>(*state.target,all,behavior);
}
std::shared_ptr<AiPlanStatement> originalAiInfantryChangePlan(AiChangeGeneratorState& state,
        int behavior,AiBotPlanState& bot,bool& updateCurrentEquipment,const AiInfantryChangePlanServices& plan){
    return originalAiInfantryChangePlan(state,behavior,bot,&updateCurrentEquipment,plan);
}
namespace {
class OnFootChange final:public AiDecisionBehavior {
    AiChangeGeneratorState generator_;
    AiOnFootChangeServices services_;
    uint32_t retained_=UINT32_MAX;
    AiInfantryChangePlanServices plan_;
    bool* updateEquipment_;
    const char* unavailable_=nullptr;
    bool initiated()const override{return generator_.initiated;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& current)override{
        if(const char* missing=missingPlanProvider())throw std::runtime_error(missing);
        return originalAiInfantryChangePlan(generator_,definition.id,current,updateEquipment_,plan_);
    }
public:
    const char* missingPlanProvider()const override{
        if(unavailable_)return unavailable_;
        return generator_.initiated&&generator_.target&&services_.missingEntryProvider?
            services_.missingEntryProvider(*generator_.target):nullptr;
    }
    OnFootChange(const AiBehaviorDeclaration& d,AiOnFootChangeServices services,AiInfantryChangePlanServices s,bool* update)
        :AiDecisionBehavior(d),services_(std::move(services)),plan_(std::move(s)),updateEquipment_(update){}
    void resetGenerator()override{generator_.initiated=false;}
    void forceInitiated()override{generator_.initiated=true;}
    void reset()override{resetGenerator();urgency=0;activeUrgency=1e-4f;changed=true;retained_=UINT32_MAX;}
    void calculate(bool full,float weight)override{
        unavailable_=nullptr;
        const bool passenger=bool(services_.cheapPassengerSearch);
        const bool allowed=(passenger||!full)&&services_.bailAllowed&&services_.bailAllowed();
        if((full||passenger)&&(!passenger||allowed)){
            const auto choice=full?call(services_.search):call(services_.cheapPassengerSearch);
            if(choice.best.handle!=choice.current){
                bool samePrimary=false;
                if(full){
                    const int side=call(plan_.side);
                    const auto* own=call(plan_.resolve,choice.current);
                    const auto* other=call(plan_.resolve,choice.best.handle);
                    demand(own&&other,"Change lost the selected equipment generation");
                    const auto ownPrimary=call(own->primaryInformation,side);
                    samePrimary=ownPrimary==call(other->primaryInformation,side);
                }
                changed=retained_!=choice.best.handle;
                retained_=choice.best.handle;
                originalAiChangeInitialize(generator_,retained_,samePrimary);
                if((unavailable_=choice.unavailable)){urgency=0.f;return;}
                const float timeFactor=full?std::min(.1f*call(services_.equipmentAge),1.f):1.f;
                const float halfScore=.5f*choice.best.score;
                const float ratio=choice.ownScore==0.f?halfScore:halfScore/choice.ownScore;
                // The requested-PCO store at 6bde64 is overwritten on BOTH branches.
                urgency=(4.f*(timeFactor*weight))*originalAiFireDecliningCurve(ratio);
                if(full){
                    urgency=call(services_.orderFactor)*urgency;
                    if(choice.choseSoldier)urgency*=2.f;
                }
                return;
            }
        }
        if(!full){
            const auto* target=call(plan_.resolve,retained_);
            if(allowed&&target&&!call(target->unitIsOccupied)&&initiated()){
                changed=false;
                return;
            }
        }
        // Neither the cheap invalidation nor current-equipment win clears +8.
        changed=initiated();resetGenerator();urgency=0;
    }
};
}
namespace {
struct LandingPositionWeights {
    float current,otherPrimary,otherSecondary;
};
// ITAir, ITGround or ITNaval. A BFV passenger seat can name none of them (a
// Huey's is ITUnit, ITBiological and ITObstructedView). BFV's own server then
// multiplies by whatever its stack held (bfv_linded 0x8518c31 skips both
// stores), so there is no original number to keep: use the vehicle's medium.
uint32_t seatMedium(const AiChangeInformation& own,const AiChangeInformation& hull){
    constexpr uint32_t media=0x70u;
    if(const uint32_t seat=View(own).types()&media)return seat;
    if(const uint32_t vehicle=View(hull).types()&media)return vehicle;
    return 0x20u;
}
LandingPositionWeights landingWeights(const AiChangeInformation& own,const AiChangeInformation& hull,bool atPrimary){
    if(atPrimary)return {1.f,1.f,.25f};
    if(call(hull.unitIsOccupied))return {1.f,.25f,.25f};
    const uint32_t medium=seatMedium(own,hull);
    if(medium&0x40u)return {.5f,1.f,.25f};
    if(medium&0x20u)return {.25f,1.f,.25f};
    return {.25f,1.5f,.25f};
}
bool shouldDisembark(const AiLandingCraftChangeServices& s,const AiChangeInformation& hull,const V3 position){
    const View primary(hull);
    const bool air=(primary.types()&0x10u)!=0;
    bool leave=call(s.inLandingZone,primary.position());
    if(leave&&!air)leave=(primary.flags()&1u)&&call(s.landContact,primary.handle());
    if(leave){
        if(!air)leave=call(s.speed,primary.handle())<2.f;
        // 6bf278 resolves the soldier even when the speed test failed. A
        // missing soldier or missing Mobile leaves the preceding result intact.
        const uint32_t soldier=call(s.soldierHandle);
        const auto* infantry=call(s.resolve,soldier);
        if(leave&&infantry&&(View(*infantry).flags()&4u))
            leave=call(s.validSoldierPosition,soldier,position);
    }
    if(!air&&!(primary.types()&0x400000u)){
        const float shallow=2.f+call(s.terrainHeight,position.x,position.z);
        const float water=call(s.waterHeight,position.x,position.z);
        const V3 normal=call(s.terrainNormal,position.x,position.z);
        if(!leave){
            const V3 up=primary.transformation().columns[1].xyz;
            const float cosine=water>shallow?float(up.y):
                std::fma(float(up.z),float(normal.z),std::fma(float(up.x),float(normal.x),float(up.y*normal.y)));
            leave=cosine<.707099974f;
        }
    }
    return leave;
}
// Register order in BBChangeTeleport differs from BBChangeLandingCraft:
// the scorer always receives the hull and a per-candidate alternative flag.
class ShipStationChange final:public AiDecisionBehavior {
    AiLandingCraftChangeServices s_;
    AiChangeGeneratorState generator_;
    uint32_t lastTarget_=UINT32_MAX;
    bool initiated()const override{return generator_.initiated;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& bot)override{
        const auto target=generator_.target.value();
        if(bot.plan&&bot.plan->behaviorId==definition.id){
            auto old=std::dynamic_pointer_cast<AiChangeInfoPlan>(bot.plan);
            demand(bool(old),"Ship Change expected its current Change wrapper");
            if(old->target==target)return old;
        }
        const auto* own=call(s_.resolve,call(s_.currentHandle));
        const auto* station=call(s_.resolve,target);
        demand(station,"Ship Change lost the selected station");
        if(s_.clearDebugger)s_.clearDebugger();
        bot.plan.reset();call(s_.clearContext);
        if(!own)return {};
        bot.changedTarget=target;
        if(generator_.samePrimary.value())return mountedSeatTrigger(bot,definition.id,*station,target,true);
        // 680920..680930 transfers the player before constructing the plan.
        // Keep these values across BotManager's synchronous equipment refresh.
        const int behavior=definition.id;const auto time=s_.time;
        call(s_.teleport);
        auto parallel=std::make_shared<AiParallelPlan>(behavior);
        parallel->append(std::make_shared<AiChangeVehicleRequestPlan>(target,bot));
        parallel->append(std::make_shared<AiWaitPlan>(originalAiTimeCondition(2.f,false,false,time),behavior));
        return std::make_shared<AiChangeInfoPlan>(target,parallel,behavior);
    }
    void choose(uint32_t handle,bool switchSeat,float value){
        const uint32_t retained=switchSeat?handle:UINT32_MAX;
        changed=lastTarget_!=retained;
        lastTarget_=retained;originalAiChangeInitialize(generator_,handle,switchSeat);urgency=value;
    }
public:
    ShipStationChange(const AiBehaviorDeclaration& d,AiLandingCraftChangeServices s):
        AiDecisionBehavior(d),s_(std::move(s)){}
    void resetGenerator()override{generator_.initiated=false;}
    void forceInitiated()override{generator_.initiated=true;}
    void reset()override{resetGenerator();lastTarget_=UINT32_MAX;urgency=0;activeUrgency=1e-4f;changed=true;}
    const char* missingPlanProvider()const override{
        if(!initiated())return nullptr;
        if(!generator_.samePrimary.value_or(false))
            return s_.teleport&&s_.time?nullptr:"Ship Change requires SAI::handleTeleportingBot and the server's spawn transfer";
        return s_.missingSeatSwitch?s_.missingSeatSwitch(generator_.target.value()):nullptr;
    }
    void calculate(bool reevaluate,float)override{
        if(!reevaluate){urgency=0;changed=initiated();resetGenerator();return;}
        const float move=call(s_.moveInclination),fire=call(s_.fireInclination);
        const auto [fireWeight,moveWeight]=originalAiChangeWeights(fire,move);
        const int side=call(s_.side);
        const uint32_t current=call(s_.currentHandle);
        const auto* own=call(s_.resolve,current);demand(own,"Ship Change lost its current station");
        const float order=call(s_.orderFactor);
        const auto& types=call(s_.enemyTypes);const auto& strengths=call(s_.enemyStrengths);
        const auto scorer=call(s_.vehicleScorer,strengths,types);
        const bool primary=call(own->isPrimary);
        const auto* hull=primary?own:call(s_.resolve,call(own->primaryInformation,side));
        demand(hull,"Ship Change lost its primary station");
        const auto ownTypes=View(*own).types();
        LandingPositionWeights factors{1.f,1.f,.5f};
        if(!primary){
            if(call(hull->unitIsOccupied))factors={1.f,.5f,.5f};
            else if(const uint32_t medium=seatMedium(*own,*hull);medium&0x40u)factors={.5f,1.f,.65f};
            else if(medium&0x20u)factors={.5f,1.f,.7f};
            else factors={.5f,1.5f,.5f};
        }
        const float radio=1.f-call(s_.radioValue,(ownTypes&0x40u)?53u:42u);
        const uint32_t root=View(*hull).handle();
        uint32_t winner=root;
        // 6c0100/6c01e4 pass r21 (primary) both for the hull and for every child.
        const float hullScore=(call(scorer,root,current,!primary,fireWeight,moveWeight)*
            (primary?factors.current:factors.otherPrimary))*radio;
        float best=primary?hullScore:hullScore*order;
        std::optional<float> currentScore;
        if(primary)currentScore=hullScore;
        uint32_t cursor=call(hull->childrenCursor);
        for(uint32_t h=call(hull->nextChild,cursor,side);const auto* child=call(s_.resolve,h);h=call(hull->nextChild,cursor,side)){
            const bool same=View(*child).handle()==current;
            const float value=(call(scorer,root,current,!same,fireWeight,moveWeight)*
                (same?factors.current:factors.otherSecondary))*radio;
            if(same)currentScore=value;
            const float score=same?value:value*order;
            if(score>best){winner=h;best=score;}
        }
        if(winner!=current){
            demand(currentScore.has_value(),"Ship Change lacks its current station score");
            const float half=.5f*best;
            choose(winner,true,4.f*originalAiFireDecliningCurve(*currentScore>0.f?half/ *currentScore:half));
        }else if(call(s_.requestedPco)==current)choose(winner,false,6.f);
        else if(fireWeight<.05f&&call(s_.lod)!=0)choose(winner,false,2.f);
        else{changed=initiated();resetGenerator();lastTarget_=UINT32_MAX;urgency=0;}
    }
};
class LandingCraftChange final:public AiDecisionBehavior {
    AiLandingCraftChangeServices s_;
    AiChangeGeneratorState generator_;
    uint32_t target_=UINT32_MAX;
    bool initiated()const override{return generator_.initiated;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& bot)override{
        demand(generator_.target&&generator_.samePrimary.has_value(),"Landing craft Change requires its initialized target and mode");
        const uint32_t target=*generator_.target;
        if(bot.plan&&bot.plan->behaviorId==definition.id){
            const auto previous=std::dynamic_pointer_cast<AiChangeInfoPlan>(bot.plan);
            demand(bool(previous),"Landing craft Change expected its current Change wrapper");
            if(previous->target==target)return bot.plan;
        }
        const auto* own=call(s_.resolve,call(s_.currentHandle));
        const auto* station=call(s_.resolve,target);
        demand(station,"Landing craft Change plan would dereference a stale target");
        if(s_.clearDebugger)s_.clearDebugger();
        bot.plan.reset();call(s_.clearContext);
        if(!own)return {};
        return mountedSeatTrigger(bot,definition.id,*station,target,*generator_.samePrimary);
    }
public:
    const char* missingPlanProvider()const override{
        if(generator_.initiated&&generator_.samePrimary.value_or(false)&&s_.missingSeatSwitch)
            return s_.missingSeatSwitch(generator_.target.value());
        return nullptr;
    }
    LandingCraftChange(const AiBehaviorDeclaration& d,AiLandingCraftChangeServices s):
        AiDecisionBehavior(d),s_(std::move(s)){}
    void resetGenerator()override{generator_.initiated=false;}
    void forceInitiated()override{generator_.initiated=true;}
    void reset()override{resetGenerator();urgency=0;activeUrgency=1e-4f;changed=true;target_=UINT32_MAX;}
    void calculate(bool reevaluate,float)override{
        if(!reevaluate){
            // 6beb24..6bebb8 does not write the behavior target.
            urgency=0;changed=initiated();resetGenerator();return;
        }
        const float move=call(s_.moveInclination),fire=call(s_.fireInclination);
        const auto [fireWeight,moveWeight]=originalAiChangeWeights(fire,move);
        const int side=call(s_.side);
        const uint32_t current=call(s_.currentHandle);
        const auto* own=call(s_.resolve,current);
        demand(own,"Landing craft Change requires the current equipment generation");
        const float order=call(s_.orderFactor);
        const auto& types=call(s_.enemyTypes);
        const auto& strengths=call(s_.enemyStrengths);
        const auto scorePosition=call(s_.vehicleScorer,strengths,types);
        const bool atPrimary=call(own->isPrimary);
        const auto* hull=own;
        if(!atPrimary)hull=call(s_.resolve,call(own->primaryInformation,side));
        demand(hull,"Landing craft Change requires the side's primary Information");
        const auto weights=landingWeights(*own,*hull,atPrimary);
        const float radio=1.f-call(s_.radioValue,(View(*own).types()&0x40u)?53u:42u);
        uint32_t cursor=call(hull->childrenCursor);
        uint32_t candidateHandle=call(own->primaryInformation,side);
        uint32_t winner=current;
        float best=0.f;
        std::optional<float> currentScore;
        for(const auto* candidate=hull;candidate;candidate=call(s_.resolve,candidateHandle)){
            const bool same=View(*candidate).handle()==current;
            const float value=call(scorePosition,View(*candidate).handle(),current,!same,fireWeight,moveWeight);
            const float factor=same?weights.current:(call(candidate->isPrimary)?weights.otherPrimary:weights.otherSecondary);
            const float score=((value*factor)*order)*radio;
            if(same)currentScore=score;
            if(score>best){best=score;winner=candidateHandle;}
            candidateHandle=call(hull->nextChild,cursor,side);
        }
        if(shouldDisembark(s_,*hull,View(*own).position())){
            changed=target_!=UINT32_MAX;target_=UINT32_MAX;
            originalAiChangeInitialize(generator_,winner,false);
            call(s_.onDisembark,View(*hull).handle(),View(*hull).handle()==current);
            urgency=4.f;
        }else if(winner==call(s_.currentHandle)){
            changed=initiated();resetGenerator();target_=UINT32_MAX;urgency=0;
        }else{
            changed=target_!=winner;target_=winner;
            originalAiChangeInitialize(generator_,winner,true);
            const uint32_t now=call(s_.currentHandle);
            if(call(s_.requestedPco)==now)urgency=6.f;
            else{
                demand(currentScore.has_value(),"Landing craft Change would read an unwritten score for a missing current station");
                const float half=.5f*best;
                urgency=4.f*originalAiFireDecliningCurve(*currentScore>0.f?half/currentScore.value():half);
            }
        }
    }
};
}
std::shared_ptr<AiDecisionBehavior> originalAiLandingCraftChange(const AiBehaviorDeclaration& d,AiLandingCraftChangeServices s){
    if(d.urgencyGenerator=="BBChangeTeleport"&&d.planGenerator=="BBPChangeTeleport")return std::make_shared<ShipStationChange>(d,std::move(s));
    demand(d.urgencyGenerator=="BBChangeLandingCraft"&&d.planGenerator=="BBPChangeLandingCraft","Incorrect landing craft Change declaration");
    return std::make_shared<LandingCraftChange>(d,std::move(s));
}
std::shared_ptr<AiDecisionBehavior> originalAiOnFootCurrentEquipmentChange(const AiBehaviorDeclaration& d,
        AiOnFootChangeServices search,AiInfantryChangePlanServices plan,bool* requestUpdate){
    return std::make_shared<OnFootChange>(d,std::move(search),std::move(plan),requestUpdate);
}
void originalAiRankOnFootHardware(const AiChangeInformation& candidate,V3 origin,int side,
        int pathType,float radius,const AiOnFootHardwareServices& services,const AiChangeObjects& resolve,AiHardwareRanking& best){
    const View target(candidate);
    demand(call(candidate.isPrimary)&&(target.flags()&8u),"On-foot hardware grid requires primary Unit information");
    const V3 pos=target.position();
    const bool mobile=(target.flags()&4u)!=0,air=(target.types()&0x10u)!=0;
    if(mobile&&!air&&!(target.types()&0x400000u)&&
            originalAiChangeUpsideDown(candidate,.7071f,services.terrainNormal))return;
    const float distance2=square(pos-origin),radius2=radius*radius;
    const float proximity=.5f+std::min(.5f,(radius2-distance2)/radius2);
    demand(pathType!=-1,"Infantry Change requires its alternate soldier path type");
    bool approach=true;
    if(services.alwaysCheckSoldierApproach)approach=call(services.validPosition,pathType,pos);
    else if(call(candidate.unitProperty).useNoPathfindingToGetToObject){
        const auto& forward=target.transformation().columns[2];
        const std::array<float,2> from{pos.x,pos.z},to{pos.x+(-forward.x)*12.f,pos.z+(-forward.z)*12.f};
        approach=call(services.traceValidPoint,pathType,from,to);
    }else if(!(distance2<=144.f))approach=call(services.validPosition,pathType,pos);
    // The equipment's navigation query runs even when the soldier approach failed.
    if(mobile&&!air&&!call(services.validPosition,call(services.equipmentPathType,candidate),pos))return;
    if(!approach)return;
    const float radio=originalAiChangeRadioFactor(candidate,services.radioStrength);
    const float score=(call(services.score,target.handle(),true)*proximity)*radio;
    if(score>best.score&&(!air||call(services.runwayClear,candidate,side)))best={target.handle(),score};
    uint32_t cursor=call(candidate.childrenCursor);
    uint32_t child=call(candidate.nextChild,cursor,side);
    const float driver=originalAiChangeDriverFactor(candidate,false);
    for(;child!=UINT32_MAX&&call(resolve,child);child=call(candidate.nextChild,cursor,side)){
        const float value=((call(services.score,child,true)*radio)*proximity)*driver;
        if(value>best.score)best={child,value};
    }
}
static void searchGridHardware(AiLiveInformationWorld& live,AiSoldierKnowledge& knowledge,AiEnvironmentGrids& grids,
        const AiChangeInformation& current,V3 pos,int side,int pathType,const AiChangeObjects& resolve,
        const AiOnFootHardwareServices* services,AiHardwareRanking& best){
    std::vector<uint32_t> candidates;
    auto unitExceptSelf=[&](void* token){
        if(auto* r=live.identify(token))return (r->flags&8u)&&r!=current.real;
        auto* k=knowledge.world().identify(token);demand(k,"Change hardware query returned unknown Information");
        return (k->flags()&8u)!=0;
    };
    constexpr float radius=50.f; // BFEnvironment::getHardware returns this same query radius.
    for(int gridSide:{0,side})grids.grid(gridSide,true).withinCircle({pos.x,pos.z},radius,candidates,unitExceptSelf);
    for(uint32_t h:candidates){
        const auto* candidate=resolve(h);demand(candidate,"Change hardware has no registered component view");
        const int team=candidate->known?candidate->known->side():candidate->real->side;
        if(team!=side&&originalAiChangeVehicleOccupied(h,side,resolve))continue;
        demand(services,"Infantry Change found alternative hardware requiring vehicle urgency scoring");
        originalAiRankOnFootHardware(*candidate,pos,side,pathType,radius,*services,resolve,best);
    }
}
// BBChange 0x6bd1bc..0x6bd508 keeps f24 (the current score) separate
// from the leading candidate. The primary's radio factor affects only the latter.
AiOnFootHardwareChoice originalAiRankMountedHardware(uint32_t handle,uint32_t soldier,int side,bool full,
        const AiChangeObjects& resolve,const AiOnFootHardwareServices& services,const AiMountedHardwareSearch& search){
    const auto* seat=call(resolve,handle);
    demand(seat&&seat->real,"Mounted Change lost its occupied station");
    const uint32_t primary=call(seat->primaryInformation,side);
    const bool driving=handle==primary;
    demand(driving||(View(*seat).flags()&4u)==0,"Mobile secondary Change requires its own station branch");
    const auto* hull=call(resolve,primary);demand(hull,"Mounted Change lost its primary Information");
    if(!full){
        float current=1.25f*call(services.score,handle,false);
        if(!driving)current*=originalAiChangeDriverFactor(*hull,false);
        const float foot=call(services.score,soldier,false);
        return {handle,current,current<=foot?AiHardwareRanking{soldier,foot}:AiHardwareRanking{handle,current}};
    }
    float score=call(services.score,primary,!driving);
    if(driving)score*=1.25f;
    AiOnFootHardwareChoice choice{handle,driving?score:0.f,{primary,score}};
    const int driveType=driving&&(View(*hull).flags()&4u)?call(services.equipmentPathType,*hull):-1;
    const View root(*hull);
    if(!(root.types()&0x10u)&&originalAiChangeUpsideDown(*hull,.7071f,services.terrainNormal)){
        choice.best.score=0.f;
        // f24 is unwritten if the current secondary is skipped. A hosted
        // chooser must defer that exact full-pass result instead of guessing it.
        if(!driving)choice.unavailable="Overturned passenger hull lacks a defined current-position score";
    }else{
        const float radio=originalAiChangeRadioFactor(*hull,services.radioStrength);
        choice.best.score*=radio;
        auto cursor=call(hull->childrenCursor);
        auto child=call(hull->nextChild,cursor,side);
        const float driver=originalAiChangeDriverFactor(*hull,driving);
        for(;child!=UINT32_MAX&&call(resolve,child);child=call(hull->nextChild,cursor,side)){
            float score=call(services.score,child,child!=handle);
            if(child==handle)score*=1.25f;
            score=(score*driver)*radio;
            if(child==handle)choice.ownScore=score;
            if(score>choice.best.score)choice.best={child,score};
        }
    }
    const float foot=call(services.score,soldier,false);
    const int pathType=call(services.soldierPathType);
    if(foot>choice.best.score){
        choice.best={soldier,foot};choice.choseSoldier=true;
    }else call(search,*seat,driveType,pathType,choice.best);
    return choice;
}
AiOnFootHardwareChoice originalAiCheckMountedHardware(AiLiveInformationWorld& live,AiSoldierKnowledge& knowledge,
        AiEnvironmentGrids& grids,uint32_t handle,uint32_t soldier,int side,bool full,
        const AiChangeObjects& resolve,const AiOnFootHardwareServices& services){
    return originalAiRankMountedHardware(handle,soldier,side,full,resolve,services,
        [&](const AiChangeInformation& current,int driveType,int footType,AiHardwareRanking& best){
            auto candidates=services;
            candidates.alwaysCheckSoldierApproach=driveType==-1;
            searchGridHardware(live,knowledge,grids,current,View(current).position(),side,
                driveType==-1?footType:driveType,resolve,&candidates,best);
        });
}
AiOnFootHardwareChoice originalAiCheckOnFootHardware(AiLiveInformationWorld& live,AiSoldierKnowledge& knowledge,
        AiEnvironmentGrids& grids,uint32_t handle,int side,const AiChangeObjects& resolve){
    return originalAiCheckOnFootHardware(live,knowledge,grids,handle,side,resolve,nullptr);
}
AiOnFootHardwareChoice originalAiCheckOnFootHardware(AiLiveInformationWorld& live,AiSoldierKnowledge& knowledge,
        AiEnvironmentGrids& grids,uint32_t handle,int side,const AiChangeObjects& resolve,const AiOnFootHardwareServices* services){
    const auto* current=resolve(handle);
    demand(current&&current->real&&current->isPrimary()&&(current->real->types&0x400000u),"Change requires current soldier equipment");
    auto cursor=current->childrenCursor();
    demand(current->nextChild(cursor,side)==UINT32_MAX,"Infantry Change requires current secondary hardware selection");
    // The comparison baseline is distinct from the score used by the final urgency.
    const V3 pos=View(*current).position();
    AiHardwareRanking best{handle,0.f};
    float ownScore=0.f;
    int pathType=-1;
    if(services){
        ownScore=1.25f*call(services->score,handle,false);
        best.score=ownScore;
        demand(current->real->flags&4u,"Infantry hardware scoring requires its actual Mobile plugin");
        pathType=call(services->soldierPathType);
        if(pathType!=-1&&!call(services->validPosition,pathType,pos))best.score=0.f;
    }
    searchGridHardware(live,knowledge,grids,*current,pos,side,pathType,resolve,services,best);
    return {handle,ownScore,best};
}

}
