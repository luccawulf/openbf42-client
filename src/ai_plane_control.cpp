// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_plane_control.hpp"
#include "ai_bot_runtime.hpp"
#include "ai_bot_decisions.hpp"
#include "ai_goto_waypoint.hpp"
#include "ai_plan_conditions.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
float dot(V3 a,V3 b){
    return std::fma(float(a.z),float(b.z),std::fma(float(a.x),float(b.x),float(a.y*b.y)));
}
V3 cross(V3 a,V3 b){
    return {std::fma(float(a.y),float(b.z),-float(a.z*b.y)),
            std::fma(float(a.z),float(b.x),-float(a.x*b.z)),
            std::fma(float(a.x),float(b.y),-float(a.y*b.x))};
}
V3 unit(V3 a){
    constexpr float epsilon=std::numeric_limits<float>::epsilon();
    const float n=dot(a,a);
    if(std::fabs(n-1.f)<epsilon)return a;
    return std::fabs(n)<epsilon?V3{}:a*(1.f/float(std::sqrt(double(n))));
}
float signedControl(float value){
    const float clamped=std::clamp(value,-1.f,1.f);
    const float log=float(std::log10(double(std::fma(9.f,std::abs(clamped),1.f))));
    return clamped<0?-log:log;
}
}
float originalAiPilotAltitude(V3 p,const AiPilotGround& terrain){
    const float land=p.y-terrain.groundHeight(p.x,p.z);
    const float water=p.y-terrain.waterHeight(p.x,p.z);
    return std::min(water,land);
}
float originalAiPilotAltitudeAhead(V3 p,V3 displacement,const AiPilotGround& terrain){
    const float length=float(std::sqrt(double(dot(displacement,displacement))));
    float altitude=originalAiPilotAltitude(p,terrain);
    const float stride=length/10.f;
    const V3 delta=displacement*.1f;
    p+=delta;
    // The initial point gets sampled; the loop advances the position again
    // before its first probe. Its counter is the rounded distance, not an index.
    for(float travelled=stride;travelled<length;travelled+=stride){
        p+=delta;
        altitude=std::min(altitude,originalAiPilotAltitude(p,terrain));
    }
    return altitude;
}
AiPilotWaypoint originalAiPilotWaypoint(const M4& pose,V3 velocity,float speed,float maxSpeed,V3 target,
        float desiredClearance,bool& airborne,const AiPilotGround& terrain,bool airEquipment){
    const V3 p=pose.columns[3].xyz;
    const auto x=p.x-target.x,z=p.z-target.z;
    const float horizontal=std::fma(x,x,float(z*z));
    if(horizontal<10000.f){
        const float ground=terrain.groundHeight(target.x,target.z);
        const float surface=std::max(ground,terrain.waterHeight(target.x,target.z));
        const float nearHeight=std::max(float(p.y),surface+desiredClearance);
        target.y=std::max(float(target.y),std::fma(.0001f,horizontal*(target.y-nearHeight),nearHeight));
    }
    const bool takingOff=!airborne;
    const V3 ahead=(speed!=0?velocity*(1.f/speed):velocity)*100.f;
    if(takingOff&&originalAiPilotAltitude(p,terrain)>50.f&&speed/maxSpeed>.5f&&airEquipment)airborne=true;
    float clearance=originalAiPilotAltitudeAhead(p,ahead,terrain);
    if(ahead.y < -50.f){
        const V3 flat=unit(V3{velocity.x,0,velocity.z})*100.f;
        clearance=std::min(clearance,originalAiPilotAltitudeAhead(p,flat,terrain));
    }
    if(takingOff)target.y=200.f;
    const V3 delta=target-p;
    const float distance=float(std::sqrt(double(dot(delta,delta))));
    return {distance!=0?delta*(1.f/distance):pose.columns[2].xyz,distance,desiredClearance-clearance,desiredClearance,speed,takingOff};
}
void originalAiPlaneWaypointControls(const AiPilotWaypoint& waypoint,const M4& pose,V3 angular,
        const AiControlProperty& base,const AiControl3dProperty& flight,AiPlayerInput& input,float minimumThrottle,bool aimMode){
    const V3 target=unit(waypoint.direction),forward=pose.columns[2].xyz;
    const V3 worldUp={0,1,0},right=unit(cross(worldUp,forward));
    const V3 levelUp=cross(forward,right),flatForward=cross(right,worldUp);
    const auto bodyRight=pose.columns[0].xyz,bodyUp=pose.columns[1].xyz;
    const bool behind=dot(target,forward)<0||dot(target,flatForward)<0;
    const float pitchRate=dot(right,angular),yawRate=dot(levelUp,angular),rollRate=dot(forward,angular);
    const float deficit=std::clamp(waypoint.clearanceDeficit/waypoint.clearance,0.f,1.f);
    const float lowSpeed=1.f-std::clamp(waypoint.speed/43.f,0.f,1.f);
    const float exponential=float(std::exp(double(2.3025851249694824f*lowSpeed)));
    const float climb=std::min(flight.maxClimbAngle,std::max(-1.f,std::fma(-.833f,(exponential-1.f)/9.f,.333f)));
    float maxElevation=1.f;
    if(levelUp.y>0){
        maxElevation=forward.y>0?climb*(climb<0?1.f-levelUp.y:levelUp.y):climb/levelUp.y;
    }
    float elevation=std::fma(1.f-deficit,std::min(dot(levelUp,target),maxElevation),deficit);
    float bank=waypoint.takingOff?0.f:dot(right,target);
    if(!waypoint.takingOff&&behind)bank=bank>0?1.f:(bank<0?-1.f:0.f);
    if(aimMode&&elevation<0&&dot(forward,target)>.9f&&bank<.1f)
        elevation=-std::clamp(std::max(.3f,float(std::log10(double(std::fma(-18.f,elevation,1.f))))),0.f,1.f);
    if(forward.y>climb)elevation=std::min(elevation,-float(std::log10(double(std::fma(9.f,forward.y-climb,1.f)))));
    const float pitch=std::clamp(elevation+std::clamp(pitchRate,-1.f,1.f),-1.f,1.f);
    bank=std::clamp(std::fma(-.1f,std::clamp(yawRate,-1.f,1.f),bank),-1.f,1.f);
    const float upAlignment=dot(levelUp,bodyUp);
    float bankAngle=dot(levelUp,bodyRight);
    const float stickPitch=-std::fma(upAlignment,pitch,bank*dot(bodyUp,right));
    const float stickYaw=std::fma(bank,dot(bodyRight,right),pitch*bankAngle);
    if(upAlignment<0)bankAngle=std::fma(2.f,bankAngle>0?1.f:(bankAngle<0?-1.f:0.f),-bankAngle);
    const float desiredRoll=pitch>=.866f?bank*((1.f-pitch)/.134f):bank;
    const float stickRoll=std::fma(.5f,std::clamp(rollRate,-1.f,1.f),
        bankAngle+std::clamp(desiredRoll,-flight.maxRollAngle,flight.maxRollAngle));
    auto write=[&](unsigned key,float v){if(input.admits(key))input.values[key]=v;};
    demand(flight.drivePitch&&flight.driveRoll,"Plane control requires both authored flight axes");
    // Store in retail order for aliases. Ordinary waypoints supply 1;
    // object approaches supply the original relative-speed controller output.
    write(base.controls[0],std::max(deficit,minimumThrottle));
    write(*flight.drivePitch,signedControl(stickPitch));
    write(*flight.driveRoll,signedControl(stickRoll));
    write(base.controls[1],signedControl(stickYaw));
}
AiPilotWaypoint originalAiPilotAim(const M4& pose,V3 velocity,float speed,float maxSpeed,V3 direction,
        float clearance,bool& airborne,const AiPilotGround& terrain,bool airEquipment){
    const auto p=pose.columns[3].xyz;
    const V3 ahead=(speed!=0?velocity*(1.f/speed):velocity)*50.f;
    // 633bb8..633bc4 retains the larger of the two deficits, not their average.
    const float deficit=std::max(2.f*(clearance-originalAiPilotAltitudeAhead(p,ahead,terrain)),
        2.f*(clearance-originalAiPilotAltitudeAhead(p,V3{ahead.x,0,ahead.z},terrain)));
    const bool takingOff=!airborne;
    if(takingOff){
        direction.y=.33329999446868896f;
        if(originalAiPilotAltitude(p,terrain)>50.f&&speed/maxSpeed>.5f&&airEquipment)airborne=true;
    }
    return {direction,1.f,deficit,clearance,speed,takingOff};
}
float originalAiUpdateLinear(float desired,float current,float previous,float output,
        float gain,float prediction,float thresholdScale,double delta){
    const float dt=float(delta),rate=(current-previous)/dt;
    const float error=desired-std::fma(rate,prediction,current);
    const float sign=error>0?1.f:(error<0?-1.f:0.f),absolute=std::abs(error);
    const float fraction=desired!=0?absolute/std::abs(desired):absolute;
    float factor;
    if(sign*rate>0){
        factor=fraction<.01f*thresholdScale?.02f:fraction<.05f*thresholdScale?.27f:
            fraction<.1f*thresholdScale?.55f:1.f;
    }else{
        if(fraction<.01f*thresholdScale)return output;
        factor=fraction<.05f*thresholdScale?.02f:fraction<.1f*thresholdScale?.27f:
            fraction<.4f*thresholdScale?.55f:1.f;
    }
    const float signedGain=sign*gain,timeGain=dt*signedGain,change=absolute*timeGain;
    return std::clamp(-std::fma(factor,change,-output),-1.f,1.f);
}
AiPlanePointPlan::AiPlanePointPlan(AiPlaneMotionServices services,V3 target,float clearance,uint64_t controls,int behavior,
        std::function<bool(AiPlanContext&)> stop):AiPlanStatement(behavior),services_(std::move(services)),stop_(std::move(stop)),
        controls_(controls),target_(target),clearance_(clearance){
    demand(services_.current&&services_.airborne&&stop_,"Plane MoveTo requires the issuing bot and original stop condition");
    const auto frame=services_.current();demand(frame.has_value(),"Plane MoveTo constructor lost its Mobile");
    previousPose=frame->pose;
    initialAheadAltitude=originalAiPilotAltitudeAhead(previousPose.columns[3].xyz,frame->velocity,services_.terrain);
}
bool AiPlaneMotionServices::applyRoute(const AiPlaneFlightFrame& frame,V3& destination,AiPlayerInput& input,bool aiming)const{
    if(!route||!airborne||!frame.flight.drivePitch||!frame.flight.driveRoll)return false;
    const auto controls=route({frame,destination,originalAiPilotAltitude(frame.pose.columns[3].xyz,terrain),*airborne,terrain,aiming});
    if(!controls)return false;
    *airborne=controls->airborne;
    if(controls->waypoint){destination=*controls->waypoint;return false;}
    const auto write=[&](unsigned key,float value){if(input.admits(key))input.values[key]=value;};
    write(frame.base.controls[0],controls->throttle);
    write(*frame.flight.drivePitch,controls->pitch);
    write(*frame.flight.driveRoll,controls->roll);
    write(frame.base.controls[1],controls->yaw);
    return true;
}
uint64_t originalAiPlaneFlightControls(const AiPlaneFlightFrame& frame){
    const auto& mapping=frame.flight;demand(mapping.drivePitch&&mapping.driveRoll,"Unwritten aircraft drive input");
    const auto shift=[](unsigned key){return (key&63u)<32u?1u<<(key&63u):0u;};
    const uint32_t mask=shift(frame.base.controls[0])|shift(frame.base.controls[1])|
        shift(*mapping.drivePitch)|shift(*mapping.driveRoll);
    return uint64_t(int64_t(int32_t(mask)));
}
uint64_t originalAiPlaneAimControls(const AiPlaneFlightFrame& frame){
    const auto& mapping=frame.flight;demand(mapping.aimThrottle&&mapping.aimRoll,"Unwritten aircraft aim input");
    const auto shift=[](unsigned key){return (key&63u)<32u?1u<<(key&63u):0u;};
    const uint32_t mask=shift(frame.base.controls[2])|shift(frame.base.controls[3])|
        shift(*mapping.aimThrottle)|shift(*mapping.aimRoll);
    return uint64_t(int64_t(int32_t(mask)));
}
namespace {
class PlaneIdle final:public AiDecisionBehavior {
    AiPlaneMotionServices motion_;
    std::function<void()> clear_;
    bool ready_=false;
    float clearance_=100; // BBPIdle3d constructor initializes every slot.
    bool initiated()const override{return ready_;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& p)override{
        if(!ready_){clear_();p.plan.reset();return {};}
        auto frame=motion_.current();demand(bool(frame),"Plane Idle lost current Mobile");
        if(!p.invalid&&p.plan&&p.plan->behaviorId==definition.id&&p.plan->infoType()==3)return p.plan;
        p.plan.reset();clear_();
        const auto mask=originalAiPlaneFlightControls(*frame);
        auto serial=std::make_shared<AiSerialPlan>(definition.id);
        serial->append(std::make_shared<AiResetControlsPlan>(false,true,true,definition.id));
        const V3 own=frame->pose.columns[3].xyz;
        if(frame->speed>.1f||*motion_.airborne){
            serial->append(std::make_shared<AiPlanePointPlan>(motion_,own,clearance_,mask,definition.id,
                [](AiPlanContext&){return false;}));
        }
        return std::make_shared<AiPlaneIdlePlan>(own,std::move(serial),definition.id);
    }
public:
    PlaneIdle(const AiBehaviorDeclaration& d,AiPlaneMotionServices m,std::function<void()> clear):
        AiDecisionBehavior(d),motion_(std::move(m)),clear_(std::move(clear)){urgency=1;changed=false;}
    void calculate(bool,float weight)override{clearance_=50;ready_=true;urgency=weight;}
    void reset()override{urgency=1;}
    void resetGenerator()override{ready_=false;}
    void forceInitiated()override{ready_=true;}
};
}
AiPlaneIdlePlan::AiPlaneIdlePlan(V3 p,std::shared_ptr<AiPlanStatement> child,int behavior):
    AiPlanStatement(behavior),origin(p),body(std::move(child)){demand(bool(body),"Plane Idle requires its serial body");}
bool AiPlaneIdlePlan::executeDefault(AiPlanContext& context,AiPlanFlow& flow){return context.interpreter.execute(*body,context,flow);}
std::shared_ptr<AiDecisionBehavior> originalAiPlaneIdleBehavior(const AiBehaviorDeclaration& d,AiPlaneMotionServices motion,
        std::function<void()> clearContext){
    demand(d.urgencyGenerator=="BBIdle"&&d.planGenerator=="BBPIdle3d","Wrong plane Idle declaration");
    return std::make_shared<PlaneIdle>(d,std::move(motion),std::move(clearContext));
}
std::shared_ptr<AiPlanePointPlan> originalAiPlanePoint(AiPlaneMotionServices flight,V3 target,float clearance,float radius,int behavior){
    const auto frame=flight.current();demand(frame.has_value(),"No live aircraft for route");
    const auto mask=originalAiPlaneFlightControls(*frame);
    auto stop=originalAiPositionCondition(target,radius,[get=flight.current]()->std::optional<V3>{
        const auto f=get();if(!f)return {};return f->pose.columns[3].xyz;});
    return std::make_shared<AiPlanePointPlan>(std::move(flight),target,clearance,mask,behavior,std::move(stop));
}
bool AiPlanePointPlan::executeDefault(AiPlanContext&,AiPlanFlow& flow){flow={false,true};return false;}
bool AiPlanePointPlan::executeEntry(AiPlanContext& c,AiPlanFlow& flow){
    // The retail entry still runs towardsPoint on the update that meets the stop condition.
    flow.done=stop_(c);
    const auto frame=services_.current();
    if(!frame){flow={false,true};return true;}
    V3 destination=target_;
    if(!services_.applyRoute(*frame,destination,c.input)){
        const auto goal=originalAiPilotWaypoint(frame->pose,frame->velocity,frame->speed,frame->maxSpeed,
            destination,clearance_,*services_.airborne,services_.terrain,frame->airEquipment);
        originalAiPlaneWaypointControls(goal,frame->pose,frame->angularVelocity,frame->base,frame->flight,c.input);
    }
    previousPose=frame->pose;flow.proceed=true;return true;
}
bool originalAiPlanePointEntry(AiPlanStatement& statement,AiPlanContext& c,AiPlanFlow& flow){
    auto* move=dynamic_cast<AiPlanePointPlan*>(&statement);
    demand(move,"PlaneMoveTo requires the original BAPAMoveTo3d");
    return move->executeEntry(c,flow);
}
std::shared_ptr<AiPlanStatement> originalAiGotoAltitudeWaypointPlan(AiGotoWaypointState& state,AiWaypointList& points,
        int behavior,AiBotPlanState& bot,const AiGotoWaypointPlanServices& s){
    const auto clear=[&]{if(s.clearDebugger)s.clearDebugger();s.clearContext();};
    if(!state.initiated){clear();bot.plan.reset();return {};}
    const auto* own=s.information();demand(own,"Flight waypoint lost its equipment");
    if(bot.invalid)bot.plan.reset();
    else if(points.changed()){points.clearChanged();bot.plan.reset();}
    else if(bot.plan&&bot.plan->behaviorId==behavior)return bot.plan;
    clear();
    const float radius=4.f*s.physicalRadius(*own);
    (void)s.mobileMaximumSpeed(*own);
    if(auto* altitude=dynamic_cast<AiAltitudeRoute*>(&points)){
        V3 target;
        if(!altitude->goalPoint(target))return {};
        return s.createPlanePoint(target,altitude->desiredClearance,radius,behavior);
    }
    if(points.id()==5||points.id()==7)throw std::runtime_error("Plane waypoint requires its directed object or position plan");
    return {};
}
bool originalAiPlaneResetEntry(AiPlanStatement& statement,AiPlanContext& context,AiPlanFlow& flow){
    auto* reset=dynamic_cast<AiResetControlsPlan*>(&statement);
    demand(reset,"Plane reset requires a ResetControls statement");
    if(reset->controls())return originalAiInfantryResetEntry(statement,context,flow);
    demand(context.planeAirborne&&context.planeSpeed,"Plane reset requires the current aircraft and bot");
    originalAiResetPlaneControls(context.input,reset->movement,reset->look,reset->actions,
        context.planeAirborne(),context.planeSpeed);
    flow={true,true};return true;
}
void originalAiResetPlaneControls(AiPlayerInput& input,bool movement,bool look,bool actions,bool airborne,
        const std::function<float()>& speed){
    const bool stopped=!airborne&&speed()<.1f;
    auto clear=[&](unsigned i){if(input.admits(i))input.values[i]=0;};
    if(stopped&&movement)for(auto i:{0u,2u,1u,3u})clear(i);
    if(look){clear(4);clear(5);}
    if(actions)for(auto i:{8u,23u,14u,15u,16u,29u,28u,10u,24u})clear(i);
}
}
