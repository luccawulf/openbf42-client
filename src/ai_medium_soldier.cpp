// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_medium_soldier.hpp"
#include "ai_infantry_avoid.hpp"
#include "ai_move_to_object.hpp"

#include <cmath>
#include <limits>

#pragma STDC FP_CONTRACT OFF
namespace bf { namespace {
template<class F,class... Args>
decltype(auto) required(const F& source,Args&&... args){
    demand(bool(source),"MoveToMediumSoldier requires its original equipment, clock and ground services");
    return source(std::forward<Args>(args)...);
}
V3 position(const AiLiveInformation& info){
    const auto p=info.position();return {p[0],p[1],p[2]};
}
V3 normalize(V3 v){
    const float square=std::fma(v.z,v.z,std::fma(v.x,v.x,float(v.y*v.y)));
    constexpr float epsilon=std::numeric_limits<float>::epsilon(); // retail 0x8eff58
    if(std::fabs(square-1.f)<epsilon)return v;
    if(std::fabs(square)<epsilon)return {0,0,0};
    return v*(1.f/float(std::sqrt(double(square))));
}
V3 cross(V3 a,V3 b){
    return {std::fma(a.y,b.z,-float(a.z*b.y)),std::fma(a.z,b.x,-float(a.x*b.z)),
        std::fma(a.x,b.y,-float(a.y*b.x))};
}
float poseSpeed(float maxSpeed,int pose){
    switch(pose){
    case 1:return maxSpeed;
    case 2:return .5f*maxSpeed;
    case 3:return .25f*maxSpeed;
    default:return 0;
    }
}
bool placeOnGround(const AiMediumSoldierServices& m,const AiLiveInformation& info,
        const AiMobileProperty& mobile,int actualPose,V3 p,V3 forward,M4& transform,unsigned& status){
    const float previousHeight=position(info).y;
    const auto ground=required(m.ground,float(p.x),float(p.z));
    if(previousHeight<=ground.height||previousHeight-ground.height<=2.f*ground.fallStep)
        p.y=ground.height+mobile.lodHeight;
    else p.y=previousHeight-ground.fallStep;
    V3 up={0,1,0},right;
    if(actualPose==3){
        p.y-=.5f;
        up=ground.normal;
        right=normalize(cross(up,forward));
        forward=normalize(cross(right,up));
    }else right=cross(up,forward);
    transform.columns[0].xyz=right;transform.columns[1].xyz=up;
    transform.columns[2].xyz=forward;transform.columns[3].xyz=p;
    required(m.setTransform,info,transform);
    status=0;return true;
}
// Both concrete point statements implement the three path virtuals below.
// The object-target statement has a different entry and different call order.
template<class Break,class Point,class Removal,class Reached>
bool movePoint(AiPlanContext& context,AiPlanFlow& flow,const AiMoveToServices& s,
        AiMoveToSoldierPose& pose,unsigned& status,Break shouldBreak,
        Point updateAndReadPoint,Removal removalDistance,Reached reachedEnd){
    if(shouldBreak()){flow.done=true;flow.proceed=true;return true;}
    flow.done=false;
    const auto* info=required(s.information);
    if(!info){flow.done=true;flow.proceed=false;return true;}
    const auto& m=s.medium;
    if(m.aloft&&m.aloft()){originalAiInfantryResetControls(context.input,true,false,false);flow.proceed=true;return true;}
    if(required(s.physicsEnabled,*info))required(m.disablePhysics,*info);
    originalAiInfantryResetControls(context.input,true,false,false);
    auto p=required(m.objectPosition,*info);
    const auto next=updateAndReadPoint(flow.proceed);
    if(!flow.proceed){flow.done=true;return true;}
    const float dx=next[0]-p.x,dz=next[1]-p.z;
    const float distance=float(std::sqrt(double(std::fma(dx,dx,float(dz*dz)))));
    if(distance<removalDistance()){flow.done=reachedEnd();return true;}
    const auto& mobile=required(m.mobileProperty,*info);
    const float delta=float(required(m.timeIncrease)); // IAITimer converts its stored float to double
    const float maximum=mobile.maxSpeed;
    const V3 poseAt=position(*info);
    const double time=required(s.time);
    const float control=required(s.controlLevel),attackers=required(s.attackerStrength);
    required(s.requestSoldierPose,pose.compute(attackers,control,time,poseAt,s.waterLevel,s.terrainHeight));
    const int actualPose=required(m.currentSoldierPose,*info);
    const float speed=poseSpeed(maximum,actualPose);
    M4 transform=required(m.objectTransform,*info);
    V3 forward;
    if(distance>=float(delta*speed)){
        demand(distance!=0&&std::isfinite(distance),"Medium movement cannot normalize its zero-length waypoint delta");
        const float reciprocal=1.f/distance;
        forward={dx*reciprocal,0,dz*reciprocal};
        p.x=std::fma(speed,float(delta*forward.x),p.x);
        p.z=std::fma(speed,float(delta*forward.z),p.z);
    }else if(distance>.5f){
        p.x+=dx;p.z+=dz;forward={dx,0,dz};
    }else{
        forward=transform.columns[2].xyz;
        p.x=std::fma(.5f,forward.x,p.x);p.z=std::fma(.5f,forward.z,p.z);
    }
    forward=normalize(forward);
    return placeOnGround(m,*info,mobile,actualPose,p,forward,transform,status);
}
}
bool AiMoveToFindingPlan::mediumEntry(AiPlanContext& context,AiPlanFlow& flow){
    return movePoint(context,flow,services_,pose_,status_,arguments_.breakCondition,
        [this](bool& valid){update();valid=valid_;return second_;},
        [this]{return progress_.removalDistance(physical_);},
        [this]{return originalAiReachedEndOfPath(progress_.active());});
}
bool AiMoveToDirectPlan::mediumEntry(AiPlanContext& context,AiPlanFlow& flow){
    return movePoint(context,flow,services_,pose_,status_,[&]{return arguments_.breakCondition(context);},
        [this](bool& valid){valid=true;return std::array<float,2>{arguments_.target.x,arguments_.target.z};},
        []{return .1f;},[this]{return required(reachedEndOfPath_);});
}
bool AiMoveToObjectFindingPlan::mediumEntry(AiPlanContext& context,AiPlanFlow& flow){
    if(arguments_.breakCondition(context)){flow={true,true};return true;}
    flow.done=false;
    const auto& s=services_.movement;
    const auto* own=required(s.information);
    if(!own){flow={false,true};return true;}
    const auto& m=s.medium;
    const auto& mobile=required(m.mobileProperty,*own);
    if(m.aloft&&m.aloft()){originalAiInfantryResetControls(context.input,true,false,false);flow.proceed=true;return true;}
    if(required(s.physicsEnabled,*own))required(m.disablePhysics,*own);
    originalAiInfantryResetControls(context.input,true,false,false);
    auto target=required(services_.target,arguments_.target);
    if(!target){flow={true,true};return true;}
    update(context);flow.proceed=valid_;
    if(!valid_){flow.done=true;return true;}

    const float z=position(*own).z,x=position(*own).x;
    (void)required(target->position);
    (void)position(*own);
    const float dx=second_[0]-x,dz=second_[1]-z;
    const float distance=float(std::sqrt(double(std::fma(dx,dx,float(dz*dz)))));
    if(distance<progress_.removalDistance(physical_))return true;

    M4 transform=required(m.objectTransform,*own);
    const float delta=float(required(m.timeIncrease));
    const auto poseAt=position(*own);
    const double time=required(s.time);
    const float control=required(s.controlLevel),attackers=required(s.attackerStrength);
    required(s.requestSoldierPose,pose_.compute(attackers,control,time,poseAt,s.waterLevel,s.terrainHeight));
    const float maximum=mobile.maxSpeed;
    const int actualPose=required(m.currentSoldierPose,*own);
    const float speed=poseSpeed(maximum,actualPose);
    V3 p=required(m.objectPosition,*own);
    // Object movement uses two single-precision divides. Its overshoot always
    // lands at the waypoint, including the final half metre.
    const V3 forward={dx/distance,0,dz/distance};
    if(distance>=float(delta*speed)){
        p.x=std::fma(speed,float(delta*forward.x),p.x);
        p.z=std::fma(speed,float(delta*forward.z),p.z);
    }else{
        p.x+=dx;p.z+=dz;
    }
    return placeOnGround(m,*own,mobile,actualPose,p,forward,transform,status_);
}
bool originalAiMediumSoldierObjectEntry(AiPlanStatement& statement,AiPlanContext& context,AiPlanFlow& flow){
    auto* finding=dynamic_cast<AiMoveToObjectFindingPlan*>(&statement);
    demand(finding,"MoveToObjectMediumSoldier requires an original object movement statement");
    return finding->mediumEntry(context,flow);
}
bool originalAiMediumSoldierPointEntry(AiPlanStatement& statement,AiPlanContext& context,AiPlanFlow& flow){
    if(auto* finding=dynamic_cast<AiMoveToFindingPlan*>(&statement))return finding->mediumEntry(context,flow);
    auto* direct=dynamic_cast<AiMoveToDirectPlan*>(&statement);
    demand(direct,"MoveToMediumSoldier requires an original point movement statement");
    return direct->mediumEntry(context,flow);
}
}
