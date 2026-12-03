// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_plane_fire.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf { namespace {
constexpr float pi=3.1415927410125732f,halfPi=1.5707963705062866f;
float dot(V3 a,V3 b){return std::fma(float(a.z),float(b.z),std::fma(float(a.x),float(b.x),float(a.y*b.y)));}
float length(V3 v){return float(std::sqrt(double(dot(v,v))));}
V3 unit(V3 v){const float n=dot(v,v),e=1.1920928955078125e-7f;
    if(std::fabs(n-1)<e)return v;return std::fabs(n)<e?V3{}:v*(1.f/float(std::sqrt(double(n))));}
V2 unit(V2 v){const float n=std::fma(float(v.x),float(v.x),float(v.y*v.y));
    if(std::fabs(n-1)<1.1920928955078125e-7f)return v;
    return std::fabs(n)<1.4210854715202004e-14f?V2{}:v*(1.f/float(std::sqrt(double(n))));}
float angle(float x){return float(std::acos(double(std::clamp(x,-1.f,1.f))));}
float sine(float x){return float(std::sin(double(std::clamp(x,-1000.f,1000.f))));}
float cosine(float x){return float(std::cos(double(std::clamp(x,-1000.f,1000.f))));}
float sign(float x){return x>0?1.f:x<0?-1.f:0.f;}
M4 initialAxes(){M4 m=matrix_identity_float4x4;m.columns[0]={0,0,1,0};m.columns[1]={0,1,0,0};m.columns[2]={1,0,0,0};return m;}
}
std::optional<V3> originalAiPlaneBombEscape(const AiPlaneFlightFrame& frame,float width){
    const auto p=frame.pose.columns[3].xyz,f=frame.pose.columns[2].xyz;
    const float distance=1.2999999523162842f*frame.turnRadius;
    const V2 displacement=V2{f.x,f.z}*distance,end=V2{p.x,p.z}+displacement;
    const V2 start={std::clamp(float(p.x),0.f,width),std::clamp(float(p.z),0.f,width)};
    // Original tests displacement.x for the final upper bound, and reads map X
    // for both dimensions. Preserve finite behavior, including these oddities.
    if(end.x>=0&&end.y>=0&&end.x<=width&&displacement.x<=width)return {};
    const bool xOutside=end.x<0||end.x>width,zOutside=end.y<0||end.y>width;
    if(!xOutside&&!zOutside)return {}; // otherwise the Mac result is unwritten
    float x=0,z=0;
    if(xOutside){x=end.x<0?0.f:width;const float difference=start.x-x;
        z=std::fma(sign(f.z),float(std::sqrt(double(distance-difference*difference))),float(start.y));}
    if(zOutside){z=end.y<0?0.f:width;const float difference=start.y-z;
        x=std::fma(sign(f.x),float(std::sqrt(double(distance-difference*difference))),float(start.x));}
    // Explicit invalid-output repair: the observed radicand uses distance,
    // not distance squared. Nonfinite destinations use the defined heading form.
    if(!std::isfinite(x)||!std::isfinite(z))return {};
    return V3{x,100,z};
}
float originalAiUpdateAngle(float error,float deltaAngle,float output,float gain,float prediction,float scale,double delta){
    const float dt=float(delta),rate=deltaAngle/dt,anticipated=std::fma(rate,prediction,error);
    const float direction=sign(anticipated),amount=std::fabs(anticipated);float factor;
    if(direction*rate>0){
        factor=amount<.01745329238474369f*scale?28.64788818359375f:
            amount<.03490658476948738f*scale?57.2957763671875f:85.94366455078125f;
    }else {
        if(amount<.008726646192371845f*scale)return output;
        factor=amount<.01745329238474369f*scale?.5729577541351318f:
            amount<.03490658476948738f*scale?11.459155082702637f:
            amount<.06981316953897476f*scale?45.83662033081055f:57.2957763671875f;
    }
    const float change=amount*(dt*(direction*gain));
    return std::clamp(-std::fma(factor,change,-output),-1.f,1.f);
}
AiPlaneDirectionPlan::AiPlaneDirectionPlan(AiPlaneMotionServices motion,V3 p,V3 d,float height,
        AiPlanCondition stop,uint64_t mask,int behavior)
    :AiPlanStatement(behavior),motion_(std::move(motion)),stop_(std::move(stop)),controls_(mask),
        point(p),direction(d),clearance(height),previousPose(initialAxes()){
    demand(motion_.current&&motion_.timeIncrease&&stop_,"Plane direction requires original motion/clock/condition services");
}
AiPlaneDirectionPlan::AiPlaneDirectionPlan(AiPlaneMotionServices motion,float distance,float height,
        AiPlanCondition stop,uint64_t mask,int behavior)
    :AiPlaneDirectionPlan(std::move(motion),V3{},V3{},height,std::move(stop),mask,behavior){headingDistance_=distance;}
void AiPlaneDirectionPlan::initializeHeading(const AiPlaneFlightFrame& own){
    if(!headingDistance_)return;const auto p=own.pose.columns[3].xyz,f=own.pose.columns[2].xyz;
    // Exact 6e27a0 default producer. The registered Mac entry bypassed this
    // initializer and read stale pool storage; native makes that case defined.
    point={p.x+f.x * *headingDistance_,clearance,p.z+f.z * *headingDistance_};
    direction=unit(V3{f.x,0,f.z});headingDistance_.reset();
}
bool AiPlaneDirectionPlan::executeDefault(AiPlanContext&,AiPlanFlow& flow){
    flow={false,true};if(const auto own=motion_.current())initializeHeading(*own);return false;
}
bool AiPlaneDirectionPlan::executeEntry(AiPlanContext& c,AiPlanFlow& flow){
    flow.done=stop_(c);const auto own=motion_.current();if(!own){flow={false,true};return true;}
    initializeHeading(*own);
    V3 destination=point;
    if(!flow.done&&motion_.applyRoute(*own,destination,c.input)){previousPose=own->pose;flow.proceed=true;return true;}
    const auto p=own->pose.columns[3].xyz,right=own->pose.columns[0].xyz,up=own->pose.columns[1].xyz,forward=own->pose.columns[2].xyz;
    const float deficit=clearance-originalAiPilotAltitudeAhead(p,own->velocity*10.f,motion_.terrain);
    destination.y=std::max(float(destination.y),float(deficit+p.y));
    const V2 normal=unit(V2{forward.z,-forward.x}),targetNormal=unit(V2{direction.z,-direction.x});
    const V2 center=V2{destination.x,destination.z}+targetNormal*80.f;
    const V2 difference=center-(V2{p.x,p.z}+normal*80.f);
    const float separation=float(std::sqrt(double(std::fma(float(difference.x),float(difference.x),float(difference.y*difference.y)))));
    V3 desired;
    // 63eb??'s <6m branch leaves f30 unwritten but computes the same desired
    // vector as 63ecb4..ecf8, whose lateral error is pi/2. Use that defined
    // same-purpose value here, without changing the other angle branches.
    float lateral=halfPi;
    auto fallback=[&]{return V3{normal.x,(destination.y-p.y)/length(p),normal.y};};
    if(separation>=6.f){
        float theta=angle(std::fabs(float(difference.y))/separation);if(difference.x<0)theta=2.f*pi-theta;
        float current=angle(normal.y);if(normal.x<0)current=2.f*pi-current;
        float delta=std::fabs(theta-current);if(delta>pi)delta=2.f*pi-delta;
        if(phase==1||delta<.18325957655906677f){
            const V3 tangent={-std::fma(80.f,sine(theta),-float(center.x)),destination.y,-std::fma(80.f,cosine(theta),-float(center.y))};
            desired=tangent-p;const V2 flat=unit(V2{desired.x,desired.z});
            lateral=angle(std::fma(float(normal.x),float(flat.x),float(normal.y*flat.y)))-halfPi;
            desired=unit(desired);phase=1;
        }else desired=fallback();
    }else {desired=fallback();phase=2;}
    desired=unit(desired);
    float bank=-(angle(right.y)-halfPi);
    const float yawDelta=angle(dot(right,previousPose.columns[2].xyz))-halfPi;
    // 63eec0..63ef58 repeats current right.y; the Mac delta is exactly zero.
    const float rollDelta=bank+(angle(right.y)-halfPi);
    const float pitchDelta=angle(dot(up,previousPose.columns[2].xyz))-halfPi;
    const float pitch=float(std::asin(double(std::clamp(float(forward.y),-1.f,1.f))));
    float pitchError;
    if(deficit>.1f*clearance){lateral=0;pitchError=-(.4363323152065277f-pitch)/(1.000100016593933f-sine(bank));}
    else if(std::fabs(lateral)<.0872664600610733f){
        const float limit=std::fma(halfPi,1.2f*(1.f-cosine(std::fabs(bank))),.4363323152065277f-pitch);
        const float desiredPitch=float(std::atan(double(float(desired.y)/std::fabs(float(desired.z)))));
        const float currentPitch=float(std::atan(double(float(forward.y)/std::fabs(float(forward.z)))));
        pitchError=-std::min(desiredPitch-currentPitch,limit);
        bank=sign(bank)*(bank*bank);lateral=sign(lateral)*(lateral*lateral);
    }else if(std::fabs(lateral)<.21816615760326385f){
        pitchError=-(.4363323152065277f-pitch)/(1.000100016593933f-sine(bank));
        pitchError=std::max(pitchError,angle(dot(up,desired))-halfPi);
        bank=std::fma(.9f,bank,-.1f*(angle(dot(right,desired))-halfPi));
    }else {
        lateral=0;pitchError=-halfPi;
        const float tangent=float(std::atan(double(dot(right,desired))))/std::fabs(dot(up,desired));
        bank=std::fma(.1f,bank,.9f*tangent);
    }
    const double dt=motion_.timeIncrease();
    if(c.input.admits(0))c.input.values[0]=originalAiUpdateAngle(lateral,yawDelta,c.input.get(0),1,1,1.5f,dt);
    if(c.input.admits(1))c.input.values[1]=originalAiUpdateAngle(pitchError,pitchDelta,c.input.get(1),-1,1,1.5f,dt);
    if(c.input.admits(2))c.input.values[2]=originalAiUpdateAngle(bank,rollDelta,c.input.get(2),-.5f,1,1.5f,dt);
    if(c.input.admits(3))c.input.values[3]=1;previousPose=own->pose;flow.proceed=true;return true;
}
bool originalAiPlaneDirectionEntry(AiPlanStatement& p,AiPlanContext& c,AiPlanFlow& f){
    auto* direction=dynamic_cast<AiPlaneDirectionPlan*>(&p);demand(direction,"PlaneMoveToDirection requires its original direction statement");return direction->executeEntry(c,f);
}
}
