// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_plane_fire.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_bot_decisions.hpp"
#include "ai_infantry_fire_internal.hpp"
#include "ai_plan_combiners.hpp"
#include "ai_waypoints.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf { namespace {
template<class F,class... A> decltype(auto) read(const F& f,A&&... a){
    demand(bool(f),"Missing original aircraft Fire provider");return f(std::forward<A>(a)...);
}
V3 position(const AiFireTargetInformation& t){
    demand(bool(t.real)!=bool(t.known),"Aircraft target requires exactly one Information generation");
    const auto p=t.real?t.real->position():t.known->position();return {p[0],p[1],p[2]};
}
uint32_t types(const AiFireTargetInformation& t){return t.real?t.real->types:t.known->types();}
float dot(V3 a,V3 b){return std::fma(float(a.z),float(b.z),std::fma(float(a.x),float(b.x),float(a.y*b.y)));}
float length(V3 v){return float(std::sqrt(double(dot(v,v))));}
V3 unit(V3 v){
    const float n=dot(v,v),epsilon=std::numeric_limits<float>::epsilon();
    if(std::fabs(n-1.f)<epsilon)return v;
    return std::fabs(n)<epsilon?V3{}:v*(1.f/float(std::sqrt(double(n))));
}
V3 spottedPoint(const AiFireTargetInformation& info,const AiSpottedObject& seen){
    const auto& m=(info.real?*info.real->object:info.known->object()).worldTransform();
    const auto p=seen.localPoint;V3 out;
    for(unsigned i=0;i<3;++i){
        const float y=m.columns[1][i]*p.y,xy=std::fma(float(m.columns[0][i]),float(p.x),y);
        const float xyz=std::fma(float(m.columns[2][i]),float(p.z),xy);out[i]=m.columns[3][i]+xyz;
    }return out;
}
M4 initialAxes(){M4 m=matrix_identity_float4x4;m.columns[0]={0,0,1,0};m.columns[1]={0,1,0,0};m.columns[2]={1,0,0,0};return m;}
}
AiPlaneObjectPlan::AiPlaneObjectPlan(AiPlaneMotionServices motion,
        std::function<const AiFireTargetInformation*(uint32_t)> resolve,uint32_t h,
        float r,float maxSpeed,float speed,float height,AiPlanCondition stop,uint64_t mask,int behavior)
    :AiPlanStatement(behavior),motion_(std::move(motion)),resolve_(std::move(resolve)),stop_(std::move(stop)),
        controls_(mask),mobile_(false),target(h),radius(r),maximumSpeed(maxSpeed),fallbackSpeed(speed),clearance(height),previousPose(initialAxes()){
    demand(motion_.current&&motion_.airborne&&stop_,"Plane object approach requires actual aircraft services");
    if(const auto* t=read(resolve_,target))mobile_=t->mobile.has_value();
}
bool AiPlaneObjectPlan::executeDefault(AiPlanContext&,AiPlanFlow& f){f={false,true};return false;}
bool AiPlaneObjectPlan::executeEntry(AiPlanContext& c,AiPlanFlow& flow){
    flow.done=stop_(c);
    const auto own=motion_.current();const auto* t=read(resolve_,target);
    if(!own||!t){flow={false,true};return true;}
    float throttle=1;
    if(types(*t)&0x10u){
        throttle=c.input.admits(3)?c.input.values[3]:0.f;
        const auto difference=own->pose.columns[3].xyz-position(*t);const float square=dot(difference,difference);
        float targetSpeed=t->mobile?read(t->mobile->speedMagnitude):fallbackSpeed;
        if(square<=radius*radius)
            throttle=originalAiUpdateLinear(targetSpeed,own->speed,previousSpeed,throttle,-1,1,1,read(motion_.timeIncrease));
        else if(square<=(2.f*radius)*(2.f*radius)){
            // 63fa20..63fa34 divides by radius, deliberately not radius squared.
            targetSpeed=(targetSpeed*square)/radius;
            throttle=originalAiUpdateLinear(targetSpeed,own->speed,previousSpeed,throttle,-1,1,1,read(motion_.timeIncrease));
        }else throttle=1;
        previousSpeed=own->speed;
    }
    if(mobile_){demand(t->mobile.has_value(),"Aircraft approach target lost its construction-time Mobile");point_=read(t->mobile->positionEstimate);}
    else point_=position(*t);
    V3 destination=point_;
    if(!motion_.applyRoute(*own,destination,c.input)){
        const auto goal=originalAiPilotWaypoint(own->pose,own->velocity,own->speed,own->maxSpeed,destination,clearance,
            *motion_.airborne,motion_.terrain,own->airEquipment);
        originalAiPlaneWaypointControls(goal,own->pose,own->angularVelocity,own->base,own->flight,c.input,throttle);
    }
    previousPose=own->pose;flow.proceed=true;return true;
}
AiPlaneAimPlan::AiPlaneAimPlan(AiAimServices services,AiPlaneMotionServices motion,uint32_t h,V3 off,
        AiPlanCondition stop,uint64_t mask,int behavior,float height,float range)
    :AiPlanStatement(behavior),services_(std::move(services)),motion_(std::move(motion)),stop_(std::move(stop)),
        controls_(mask),target(h),offset(off),clearance(height),distance(range),previousPose(initialAxes()){
    demand(stop_&&motion_.current&&motion_.airborne,"Plane aim requires actual aircraft services");
}
bool AiPlaneAimPlan::sample(V3& output,const M4& world,V3 origin,V3 ownVelocity,
        const AiWeaponTemplate& definition,float quality,bool highArc){
    const auto* t=read(services_.resolve,target);if(!t)return false;
    launch_=world;
    for(unsigned i=0;i<3;++i){
        const float z=world.columns[2][i]*origin.z,y=world.columns[1][i]*origin.y,x=world.columns[0][i]*origin.x;
        const float tz=world.columns[3][i]+z,tzy=tz+y;launch_->columns[3][i]=tzy+x;
    }
    aimer.drag=definition.drag;aimer.speed=definition.exitVelocity;
    aimer.gravity=definition.gravityModifier*read(services_.gravity);
    const auto* sight=read(services_.spotted,target);
    const V3 point=sight?spottedPoint(*t,*sight):position(*t);
    V3 relative;for(unsigned i=0;i<3;++i)relative[i]=(point[i]-launch_->columns[3][i])+offset[i];
    const auto* moving=t;
    if(!moving->mobile&&!read(services_.primaryObject,target)){
        const auto primary=read(services_.primaryHandle,target);moving=primary==UINT32_MAX?nullptr:read(services_.resolve,primary);
    }
    const V3 velocity=moving&&moving->mobile?read(moving->mobile->velocity):V3{};
    aimer.addTargetSample(relative,velocity-ownVelocity,read(services_.time));
    float stamp=impact_.value_or(0);
    valid_=aimer.firingDirection(read(services_.time),quality,highArc,output,predicted_,&stamp);
    if(valid_)impact_=stamp;
    direction_=output;predicted_+=launch_->columns[3].xyz;
    return valid_;
}
bool AiPlaneAimPlan::executeDefault(AiPlanContext&,AiPlanFlow& f){f={false,true};return false;}
bool AiPlaneAimPlan::executeEntry(AiPlanContext& c,AiPlanFlow& flow){
    constexpr float pi=3.1415927410125732f,halfPi=1.5707963705062866f;
    flow={true,stop_(c)};
    const auto own=motion_.current();
    if(!own){flow={false,true};errors.yaw=pi;return true;}
    demand(services_.station,"Plane aim requires its actual mounted Armament");
    auto weapon=services_.station->activeFirearm(read(services_.currentHandle));
    demand(weapon&&weapon->definition.initialized,"Plane aim requires active initialized FireArms");
    const auto* t=read(services_.resolve,target);
    const bool air=!t||(types(*t)&0x10u);
    V3 direction{},ballistic{};float throttle=air?1.f:.5f;
    // EntryPlaneAimAt supplies current velocity only for air targets. The
    // non-air branches add aircraft speed to projectile speed and pass zero
    // relative launch velocity; their ballistic high-arc argument is false.
    AiWeaponTemplate definition=weapon->definition;
    if(!air)definition.exitVelocity+=own->speed;
    bool steeringValid=sample(direction,weapon->transformation,weapon->firearm.aiProjectileOrigin(),
        air?own->velocity:V3{},definition,air?.5f:.75f,air&&definition.indirect);
    V3 helicopterAim=direction;
    if(steeringValid){
        ballistic=direction;
        if(!air&&definition.indirect){direction.y=0;const float n=length(direction);if(n>=.001f)direction*=1.f/n;else steeringValid=false;}
    }
    if(!steeringValid){
        t=read(services_.resolve,target);if(!t){flow={false,true};return true;}
        direction=position(*t)-own->pose.columns[3].xyz;
        if(!air)direction.y=0;
        helicopterAim=direction;
        const float n=length(direction);if(n>1){direction*=1.f/n;steeringValid=true;}
    }
    if(!steeringValid)direction=unit(V3{own->pose.columns[2].x,0,own->pose.columns[2].z});
    if(steeringValid&&!air&&definition.indirect)helicopterAim.y=0;
    if(!steeringValid||!motion_.applyRoute(*own,helicopterAim,c.input,true)){
        const auto goal=originalAiPilotAim(own->pose,own->velocity,own->speed,own->maxSpeed,direction,clearance,
        *motion_.airborne,motion_.terrain,own->airEquipment);
        originalAiPlaneWaypointControls(goal,own->pose,own->angularVelocity,own->base,own->flight,c.input,throttle,true);
    }
    if(!valid_)errors={pi,pi};
    else {
        errors.pitch=float(std::acos(double(std::clamp(dot(weapon->transformation.columns[1].xyz,ballistic),-1.f,1.f))))-halfPi;
        errors.yaw=float(std::acos(double(std::clamp(dot(weapon->transformation.columns[0].xyz,ballistic),-1.f,1.f))))-halfPi;
        if(dot(weapon->transformation.columns[2].xyz,ballistic)<0)errors.yaw=std::fma(pi,errors.yaw<0?-1.f:1.f,-errors.yaw);
    }
    previousPose=own->pose;return true;
}
V3 AiPlaneAimPlan::impactPosition(double elapsed)const{
    demand(launch_.has_value(),"Aircraft impact requested before original launch transform");
    return aimer.impactPosition(launch_->columns[2].xyz,elapsed)+launch_->columns[3].xyz;
}
bool AiPlaneAimPlan::nearestImpactPosition(V3& point,float& elapsed)const{
    demand(launch_.has_value(),"Aircraft nearest impact requested before launch transform");
    if(!aimer.nearestImpactPoint(launch_->columns[2].xyz,point,elapsed))return false;
    point+=launch_->columns[3].xyz;return true;
}
V3 AiPlaneAimPlan::predictedPosition(float elapsed)const{
    demand(launch_.has_value(),"Aircraft prediction requested before launch transform");
    const float stamp=float(double(elapsed)+read(services_.time));
    return aimer.predictedTargetPosition(stamp)+launch_->columns[3].xyz;
}
AiPlaneBombPrecision::AiPlaneBombPrecision(std::shared_ptr<AiPlaneAimPlan> aim,float radius,bool single)
    :aim_(std::move(aim)),radiusSquared(std::max(radius*radius,.01f)),singleShot(single){demand(bool(aim_),"Bomb precision requires shared aim statement");}
bool AiPlaneBombPrecision::evaluate(){
    if(!aim_->valid())return false;const auto& s=aim_->services();
    if(!read(s.resolve,read(s.currentHandle)))return false;
    demand(aim_->impactTime().has_value(),"Valid aircraft Aimer has no impact timestamp");
    const auto delta=aim_->predictedPosition()-aim_->impactPosition(float(double(*aim_->impactTime())-read(s.time)));
    const float error=dot(delta,delta);auto stamp=[&]{read(s.setHadPrecisionTime,float(read(s.time)));};
    if(!singleShot){if(error<=radiusSquared){stamp();return true;}}
    else if(previous_<=.01f||previous_<error){
        if(previous_<=radiusSquared&&radiusSquared<nearestPrevious_){stamp();previous_=std::numeric_limits<float>::max();return true;}
    }else {previous_=error;if(error<=radiusSquared)stamp();}
    V3 nearest{};float elapsed=0;
    // Mac ignored the false return and then read an unwritten time. A failed
    // solve cannot establish precision; preserve both output and no-fire state.
    if(!aim_->nearestImpactPosition(nearest,elapsed))return false;
    const auto difference=aim_->predictedPosition(elapsed)-nearest;const float nearestError=dot(difference,difference);
    if(!singleShot){const bool okay=nearestError<=radiusSquared;if(okay)stamp();return okay;}
    if(nearestPrevious_<=.01f||nearestPrevious_<nearestError){
        if(nearestPrevious_<=radiusSquared){stamp();nearestPrevious_=std::numeric_limits<float>::max();return true;}
    }else {nearestPrevious_=nearestError;if(nearestError<=radiusSquared)stamp();}
    return false;
}
AiPlanCondition originalAiPlaneBombPrecision(std::shared_ptr<AiPlaneAimPlan> aim,float radius,bool single){
    auto condition=std::make_shared<AiPlaneBombPrecision>(std::move(aim),radius,single);
    return [condition](AiPlanContext&){return condition->evaluate();};
}
AiPlanePrecision::AiPlanePrecision(std::shared_ptr<AiPlaneAimPlan> aim,float radius,bool single)
    :aim_(std::move(aim)),radiusSquared(std::max(radius*radius,.01f)),singleShot(single){demand(bool(aim_),"Aircraft precision requires its shared aim statement");}
bool AiPlanePrecision::evaluate(){
    if(!aim_->valid())return false;const auto& s=aim_->services();
    if(!read(s.resolve,aim_->target))return false;
    (void)read(s.currentHandle);demand(aim_->impactTime().has_value(),"Valid aircraft Aimer has no original impact timestamp");
    const float elapsed=float(double(*aim_->impactTime())-read(s.time));
    const V3 delta=aim_->predictedPosition()-aim_->impactPosition(elapsed);const float error=dot(delta,delta);
    auto stamp=[&]{read(s.setHadPrecisionTime,float(read(s.time)));};
    if(!singleShot){const bool okay=error<=radiusSquared;if(okay)stamp();return okay;}
    const float previous=previous_;
    if(previous>.01f&&error<=previous){previous_=error;if(error<=radiusSquared)stamp();return false;}
    previous_=std::numeric_limits<float>::max();const bool okay=previous<=radiusSquared;if(okay)stamp();return okay;
}
AiPlanCondition originalAiPlanePrecision(std::shared_ptr<AiPlaneAimPlan> aim,float radius,bool single){
    auto condition=std::make_shared<AiPlanePrecision>(std::move(aim),radius,single);
    return [condition](AiPlanContext&){return condition->evaluate();};
}
bool originalAiPlaneObjectEntry(AiPlanStatement& p,AiPlanContext& c,AiPlanFlow& f){
    auto* move=dynamic_cast<AiPlaneObjectPlan*>(&p);demand(move,"PlaneMoveToObject requires original aircraft object statement");return move->executeEntry(c,f);
}
bool originalAiPlaneAimEntry(AiPlanStatement& p,AiPlanContext& c,AiPlanFlow& f){
    auto* aim=dynamic_cast<AiPlaneAimPlan*>(&p);demand(aim,"PlaneAimAt requires original aircraft aim statement");return aim->executeEntry(c,f);
}
namespace {
uint32_t handle(const AiFireTargetInformation& t){return t.real?t.real->handle:t.knownHandle;}
uint32_t flags(const AiFireTargetInformation& t){return t.real?t.real->flags:t.known->flags();}
int side(const AiFireTargetInformation& t){return t.real?t.real->side:t.known->side();}
int category(const AiFireTargetInformation& t){const int n=read(t.strengthType);demand(n>=0&&n<6,"Aircraft Fire strength class outside original table");return n;}
class PlaneTurnLock final:public AiPlanStatement {
    AiBotPlanState& bot_;bool locked_;
public:
    PlaneTurnLock(AiBotPlanState& bot,bool locked):AiPlanStatement(0),bot_(bot),locked_(locked){}
    unsigned id()const override{return 27;}
    bool executeDefault(AiPlanContext&,AiPlanFlow& flow)override{bot_.locked=locked_;flow={true,true};return true;}
};
uint64_t inputMask(unsigned input){const unsigned n=input&63u;return uint64_t(int64_t(int32_t(n<32?1u<<n:0)));}
AiPlanCondition insideBattleZone(float margin,const AiPlaneFireServices& s){
    return [margin,s](AiPlanContext&){
        const auto own=s.motion.current();if(!own)return false;
        const auto [width,height]=read(s.mapSize);const auto p=own->pose.columns[3].xyz;
        return p.x>=margin&&p.x<width-margin&&p.z>=margin&&p.z<height-margin;
    };
}
}
int originalAiPlaneChooseWeapon(const AiPlaneFireServices& s,int preferred,int type){
    demand(type>=0&&type<6&&s.urgency.station,"Aircraft weapon selection requires actual Armament and strength class");
    const auto* own=read(s.urgency.current);demand(own,"Aircraft weapon selection lost own Information");
    int best=0,selected=-1;
    for(int n=0;n<8;++n)if(const auto w=s.urgency.station->fireWeapon(handle(*own),n)){
        const int strength=w->definition().battleStrength[size_t(type)];
        if(w->ammunition()!=0&&strength>0){
            const int score=int32_t(uint32_t(strength)*(preferred==n?3u:1u));
            if(score>best){best=score;selected=n;}
        }
    }
    return selected;
}
std::shared_ptr<AiPlanStatement> originalAiPlaneFirePlan(AiPlaneFireGenerator& generator,int behavior,
        AiBotPlanState& bot,const AiPlaneFireServices& s){
    if(!generator.initiated){read(s.clearContext);bot.plan.reset();return {};}
    read(s.resetLookAndActions);
    if(!bot.invalid&&bot.plan&&bot.plan->behaviorId==behavior){
        const auto old=std::dynamic_pointer_cast<AiInfantryFireInfoPlan>(bot.plan);
        if(old&&old->target==generator.target&&old->flag24==generator.flag14)return old;
    }
    bot.plan.reset();read(s.clearContext);
    const auto* target=read(s.objects,generator.target);const auto* own=read(s.urgency.current);
    if(!target||!own)return {};
    const auto frame=s.motion.current();if(!frame)return {};
    demand(own->mobile&&own->real&&s.urgency.station,"Plane Fire requires its actual mobile aircraft owner");

    if(!(flags(*target)&1u)||!(flags(*own)&1u))return {};
    const int slot=originalAiPlaneChooseWeapon(s,generator.weapon,category(*target));if(slot<0)return {};
    const auto weapon=s.urgency.station->fireWeapon(handle(*own),slot);const auto& definition=weapon->definition();
    demand(definition.initialized&&definition.activationInput&&definition.fireInput,"Aircraft weapon lacks initialized authored inputs");
    const auto self=read(s.objects,handle(*own));demand(self,"Plane Fire lost Physical view");
    const float radius=2.f*(read(self->radius)+(target->mobile?read(target->radius):0.f));
    const auto bounds=read(s.targetBounds,generator.target);const auto extent=bounds.second-bounds.first;
    const unsigned state=!(flags(*own)&4u)?3u:(types(*target)&0x20u)?(definition.indirect?2u:1u):0u;
    const float precision=(state==1||state==2)?std::max(state==2?10.f:5.f,float((extent.x+extent.y)+extent.z)/3.f):
        std::max(.5f,.8f*std::max(float(extent.x),std::max(float(extent.y),float(extent.z))));
    s.urgency.station->selectFireWeapon(handle(*own),slot,side(*own));
    const auto lod=read(s.targetLod,generator.target);const bool distant=lod&&*lod>0;
    const auto current=s.conditions.aim.currentHandle;const auto targetHandle=generator.target;
    const auto no=[](AiPlanContext&){return false;};const auto yes=[](AiPlanContext&){return true;};
    const auto mask=originalAiPlaneFlightControls(*frame);
    std::vector<AiPlanCondition> keep{originalAiObjectExistsCondition(targetHandle,s.conditionObjects)};
    if(target->unit&&read(target->unitIsOccupied))keep.push_back(originalAiChangeObjectOccupied(targetHandle,s.objects));
    keep.push_back(originalAiNotCondition(originalAiObjectHealthCondition(targetHandle,0,s.conditionObjects)));
    const auto& firearm=weapon->firearm().definition();
    if(firearm.heatPerFire>firearm.coolingPerSecond)keep.push_back([weapon,cooling=false](AiPlanContext&)mutable{
        const float value=weapon->heat();if(cooling){if(value<=.5f)cooling=false;}else if(!(value<.5f))cooling=true;
        return !cooling;
    });
    auto attack=std::make_shared<AiSerialPlan>(behavior);
    auto reset=std::make_shared<AiResetControlsPlan>(false,true,true,behavior);
    if(*definition.activationInput==55)attack->append(reset);
    else {
        auto activation=std::make_shared<AiParallelPlan>(behavior);activation->append(reset);
        activation->append(std::make_shared<AiFireTriggerPlan>(*definition.activationInput,false,yes,no,
            AiPlanCondition{},inputMask(*definition.activationInput),behavior));attack->append(activation);
    }
    if(!firearm.autoReload&&weapon->magazines()!=1){
        const auto empty=originalAiWeaponMagazineCondition([weapon]{return weapon;},[]{return 0;},false);
        auto reload=std::make_shared<AiFireTriggerPlan>(24,false,yes,no,AiPlanCondition{},0x1000000u,behavior);
        attack->append(std::make_shared<AiIfPlan>(empty,reload,nullptr,behavior,false));
    }
    auto fire=std::make_shared<AiParallelPlan>(behavior);
    auto aim=std::make_shared<AiPlaneAimPlan>(s.conditions.aim,s.motion,targetHandle,V3{},no,originalAiPlaneAimControls(*frame),behavior,state==1?50.f:75.f,150);
    std::vector<AiPlanCondition> fireConditions;
    if(state!=2)fireConditions.push_back(originalAiObjectDistanceCondition(targetHandle,definition.maximumRange,false,false,s.conditionObjects,current));
    fireConditions.push_back(state==1||state==2?originalAiPlaneBombPrecision(aim,precision,state==2):originalAiPlanePrecision(aim,precision,!definition.burst));
    auto precise=originalAiAndCondition(std::move(fireConditions));
    fire->append(aim);
    fire->append(std::make_shared<AiFireTriggerPlan>(*definition.fireInput,definition.burst,precise,no,
        definition.burst?AiPlanCondition(no):AiPlanCondition{},inputMask(*definition.fireInput),behavior));
    attack->append(fire);
    std::shared_ptr<AiPlanStatement> body;
    if(state==3)body=attack;
    else {
        std::shared_ptr<AiPlanStatement> engage;
        if(state==0){
            auto withinRange=[&](float lower){return originalAiAndCondition({originalAiObjectDistanceCondition(targetHandle,
                lower,definition.maximumRange,false,false,s.conditionObjects,current),originalAiLineOfFireCondition(targetHandle,distant,s.conditions)});};
            auto approach=std::make_shared<AiPlaneObjectPlan>(s.motion,s.conditions.aim.resolve,targetHandle,radius,
                read(own->mobile->maximumSpeed),.5f*read(own->mobile->maximumSpeed),50,withinRange(.8f),mask,behavior);
            engage=std::make_shared<AiIfPlan>(withinRange(.9f),attack,approach,behavior,false);
        }else {
            auto inFront=[targetHandle,s](float offset)->AiPlanCondition{return [targetHandle,s,offset](AiPlanContext&){
                const auto* t=read(s.conditions.aim.resolve,targetHandle);const auto frame=s.motion.current();if(!t||!frame)return false;
                const auto forward=frame->pose.columns[2].xyz,p=frame->pose.columns[3].xyz;
                return dot(position(*t)-(p+forward*offset),forward)>0;
            };};
            auto firing=std::make_shared<AiParallelPlan>(behavior);firing->append(std::make_shared<PlaneTurnLock>(bot,true));firing->append(attack);
            auto retreat=std::make_shared<AiSerialPlan>(behavior);
            const float height=state==1?200.f:100.f;
            const float escapeRange=state==1?1.5f*definition.maximumRange:1.2999999523162842f*frame->turnRadius;
            auto escaped=originalAiNotCondition(originalAiObjectDistanceCondition(targetHandle,escapeRange,false,true,s.conditionObjects,current));
            std::shared_ptr<AiPlanStatement> direction;
            if(state==2)if(const auto point=originalAiPlaneBombEscape(*frame,read(s.mapSize).first))
                direction=std::make_shared<AiPlaneDirectionPlan>(s.motion,*point,frame->pose.columns[2].xyz,height,escaped,mask,behavior);
            if(!direction)direction=std::make_shared<AiPlaneDirectionPlan>(s.motion,1.5f*definition.maximumRange,height,escaped,mask,behavior);
            retreat->append(direction);
            retreat->append(std::make_shared<AiPlaneObjectPlan>(s.motion,s.conditions.aim.resolve,targetHandle,radius,
                read(own->mobile->maximumSpeed),read(own->mobile->maximumSpeed),height,inFront(0),mask,behavior));
            auto escaping=std::make_shared<AiParallelPlan>(behavior);escaping->append(std::make_shared<PlaneTurnLock>(bot,false));escaping->append(retreat);
            engage=std::make_shared<AiIfPlan>(inFront(10),firing,escaping,behavior,true);
        }
        // createPlanInternal reads Settings X twice for its original center;
        // InsideBattleZone separately reads X and Z.
        const float width=read(s.mapSize).first;
        auto returnToMap=std::make_shared<AiPlanePointPlan>(s.motion,V3{.5f*width,200,.5f*width},200,mask,behavior,insideBattleZone(200,s));
        auto choice=std::make_shared<AiIfPlan>(insideBattleZone(150,s),engage,returnToMap,behavior,true);
        body=std::make_shared<AiWhilePlan>(originalAiAndCondition(std::move(keep)),choice,behavior);
        if(state==1||state==2){auto serial=std::make_shared<AiSerialPlan>(behavior);serial->append(body);
            // 68f7b8's direct branch passes bool(behavior), not a literal false.
            serial->append(std::make_shared<PlaneTurnLock>(bot,state==1&&behavior!=0));body=serial;}
    }
    return std::make_shared<AiInfantryFireInfoPlan>(targetHandle,generator.flag14,false,slot,body,behavior);
}
namespace {
class PlaneFire final:public AiDecisionBehavior {
    AiPlaneFireServices services_;
    AiFireTargetState target_;
    AiPlaneFireGenerator generator_;
    bool initiated()const override{return generator_.initiated;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& plan)override{
        return originalAiPlaneFirePlan(generator_,definition.id,plan,services_);
    }
public:
    PlaneFire(const AiBehaviorDeclaration& d,AiPlaneFireServices s):AiDecisionBehavior(d),services_(std::move(s)){}
    const char* missingPlanProvider()const override{
        return nullptr;
    }
    void resetGenerator()override{generator_.initiated=false;}
    void forceInitiated()override{generator_.initiated=true;}
    void reset()override{
        resetGenerator();urgency=target_.urgency=0;activeUrgency=1e-4f;changed=target_.changed=true;target_.target=UINT32_MAX;
    }
    void calculate(bool reevaluate,float weight)override{
        urgency=originalAiPlaneFireUrgency(target_,generator_,definition.id,reevaluate,weight,services_);changed=target_.changed;
    }
};
}
std::shared_ptr<AiDecisionBehavior> originalAiPlaneFireBehavior(const AiBehaviorDeclaration& d,AiPlaneFireServices s){
    demand(d.urgencyGenerator=="BBFire3d"&&d.planGenerator=="BBPFire3d","Unsupported aircraft Fire declaration");
    return std::make_shared<PlaneFire>(d,std::move(s));
}
}
