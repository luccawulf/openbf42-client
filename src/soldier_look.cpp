// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_look.hpp"
#include "collision_transform.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
using V3=simd::float3;using M3=simd::float3x3;using M4=simd::float4x4;
constexpr float radiansPerDegree=0.01745329238474369f;
V3 cross(V3 a,V3 b) {
    float x=a.z*b.y,y=a.x*b.z,z=a.y*b.x;
    return {std::fma(a.y,b.z,-x),std::fma(a.z,b.x,-y),std::fma(a.x,b.y,-z)};
}
bool normalize(V3& v) {
    float nn=std::fma(v.x,v.x,v.y*v.y);nn=std::fma(v.z,v.z,nn);
    constexpr float epsilon=1.1920928955078125e-7f;
    if(std::abs(nn-1)<epsilon)return true;
    if(std::abs(nn)<epsilon){v={0,0,0};return false;}
    v*=1.0f/float(std::sqrt(double(nn)));return true;
}
M4 matrix(M3 r) {auto m=matrix_identity_float4x4;for(unsigned i=0;i<3;++i)m.columns[i].xyz=r.columns[i];return m;}
M3 rotation(M4 m){return {m.columns[0].xyz,m.columns[1].xyz,m.columns[2].xyz};}
std::pair<float,float> trig(float degrees) {
    float angle=std::clamp(degrees*radiansPerDegree,-1000.0f,1000.0f);
    return {float(std::sin(double(angle))),float(std::cos(double(angle)))};
}
}
SoldierLookLimits SoldierLookLimits::load(const std::string& script) {
    SoldierLookLimits out{};unsigned seen=0;bool block=false;std::istringstream lines(script);std::string line;
    while(std::getline(lines,line)) {
        std::istringstream t(line);std::string key;t>>key;key=canonical(key);
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}if(block||key=="rem")continue;
        float *a=nullptr,*b=nullptr;
        if(key=="objecttemplate.setturnleftrightangle"){a=&out.left;b=&out.right;seen|=1;}
        if(key=="objecttemplate.setpointupdownangle"){a=&out.up;b=&out.down;seen|=2;}
        if(a){std::string extra;demand(bool(t>>*a>>*b)&&!(t>>extra)&&std::isfinite(*a)&&std::isfinite(*b)&&*a>=0&&*b>=0,"Invalid soldier look limits");}
    }
    demand(seen==3,"Missing soldier look limits");return out;
}
SoldierMouseSettings SoldierMouseSettings::load(const std::string& script) {
    SoldierMouseSettings out{};unsigned seen=0;bool block=false;std::istringstream lines(script);std::string line;
    while(std::getline(lines,line)) {
        std::istringstream t(line);std::string key;t>>key;key=canonical(key);
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}if(block||key=="rem")continue;
        std::string extra;
        if(key=="game.setinfmousesensitivity") {
            demand(bool(t>>out.sensitivity)&&!(t>>extra)&&std::isfinite(out.sensitivity),"Invalid infantry mouse sensitivity");seen|=1;
        }
        if(key=="game.setinfmouseinvert") {
            unsigned v;demand(bool(t>>v)&&v<=1&&!(t>>extra),"Invalid infantry mouse invert");out.invert=v;seen|=2;
        }
    }
    demand(seen==3,"Missing infantry mouse settings");return out;
}
SoldierSeatLook SoldierSeatLook::load(const std::map<std::string,std::string>& properties) {
    SoldierSeatLook out;
    const std::pair<const char*,float*> fields[]={{"leftanglemultiplier",&out.left},{"rightanglemultiplier",&out.right},
        {"headmaxanglemultiplier",&out.head},{"upanglemultiplier",&out.up},{"downanglemultiplier",&out.down}};
    for(const auto& [key,value]:fields)if(auto i=properties.find(key);i!=properties.end()) {
        std::istringstream input(i->second);std::string extra;
        demand(bool(input>>*value)&&!(input>>extra)&&std::isfinite(*value),"Invalid seat look multiplier");
    }
    const std::pair<const char*,std::optional<float>*> passenger[]={
        {"passengerturnleftangle",&out.passengerLeft},{"passengerturnrightangle",&out.passengerRight},
        {"passengerupangle",&out.passengerUp},{"passengerdownangle",&out.passengerDown}};
    for(const auto& [key,value]:passenger)if(auto i=properties.find(key);i!=properties.end()){
        std::istringstream input(i->second);float angle;std::string extra;
        demand(bool(input>>angle)&&!(input>>extra)&&std::isfinite(angle),"Invalid passenger look angle");
        *value=angle;
    }
    return out;
}
SoldierLookLimits SoldierSeatLook::limits(const SoldierLookLimits& source) const {
    return {passengerLeft.value_or(source.left*left),passengerRight.value_or(source.right*right),
            passengerUp.value_or(source.up*up),passengerDown.value_or(source.down*down)};
}
float sanitizeSoldierLookAxis(float input) {
    demand(std::isfinite(input),"Nonfinite soldier look input");
    return std::abs(input)<.001f||input>99999.0f||input< -99999.0f?0:input;
}
float soldierMouseAxis(float delta,float dt,float sensitivity,bool invert) {
    demand(std::isfinite(delta)&&std::isfinite(dt)&&dt>0&&std::isfinite(sensitivity),"Invalid soldier mouse sample");
    float scale=std::fma(5.0f,sensitivity,.1f);
    float value=.001f*delta;value*=scale;value/=dt;return invert?-value:value;
}
float SoldierLook::beforeTransitions(float mouseX,float forward,float strafe,float fire,
    float dt,float fps,const SoldierLookLimits& limits,AnimationInput& input,float headLimit) {
    float turn=mouseX*dt;turn*=fps;yaw-=turn;
    if(fire!=0||((forward!=0||strafe!=0)&&turn==0)) {
        if(swayYaw!=0) {
            if(fire!=0){swayYaw=0;swayPitch=0;}
            else if(swayYaw>0)swayYaw=std::max(0.0f,std::fma(-150.0f,dt,swayYaw));
            else if(swayYaw<0)swayYaw=std::min(0.0f,std::fma(150.0f,dt,swayYaw));
        }
    } else swayYaw=std::fma(-2.0f,turn,swayYaw);
    // Keep the original ordered comparisons; authored multipliers are stored
    // verbatim, so std::clamp's ordered-bound precondition is not guaranteed.
    if(swayYaw>headLimit)swayYaw=headLimit;
    else if(swayYaw< -headLimit)swayYaw=-headLimit;
    if(yaw>limits.left)yaw=limits.left;
    else if(yaw< -limits.right)yaw=-limits.right;
    else {if((input.present&(uint64_t{1}<<4)))input.set(4,0);if(forward==0&&strafe==0)turn=0;}
    return turn;
}
M3 originalRotateAboutAxis(M3 body,V3 axis,float degrees) {
    demand(std::isfinite(degrees),"Nonfinite soldier yaw");if(degrees==0)return body;
    V3 seed={0,0,1};
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)demand(std::isfinite(body.columns[i][j]),"Nonfinite soldier basis");
    if(std::abs(axis.x)<.1f&&std::abs(axis.y)<.1f)seed={0,1,0};
    demand(normalize(axis)&&normalize(seed),"Degenerate soldier yaw basis");
    auto right=cross(axis,seed);demand(normalize(right),"Degenerate soldier yaw cross product");
    seed=cross(right,axis);normalize(seed);axis=cross(seed,right);normalize(axis);
    auto basis=matrix(M3{right,seed,axis});auto inverse=originalRigidInverse(basis);
    auto [s,c]=trig(degrees);auto z=matrix(M3{V3{c,-s,0},V3{s,c,0},V3{0,0,1}});
    auto turn=originalMatrixMultiply(originalMatrixMultiply(inverse,z),basis);
    return rotation(originalMatrixMultiply(matrix(body),turn));
}
M3 originalSoldierYaw(M3 body,float degrees) {return originalRotateAboutAxis(body,body.columns[1],degrees);}
M3 originalFreeCameraLook(M3 basis,float yawDegrees,float pitchDegrees){
    basis=originalRotateAboutAxis(basis,basis.columns[1],yawDegrees);
    basis=originalRotateAboutAxis(basis,basis.columns[0],pitchDegrees);
    // FreeCamera::handlePlayerInput levels the right vector, then rebuilds
    // up and forward in that order. There is no infantry pitch-angle clamp.
    auto& right=basis.columns[0];right.y=0;normalize(right);
    auto& up=basis.columns[1];up=cross(basis.columns[2],right);normalize(up);
    auto& forward=basis.columns[2];forward=cross(right,up);normalize(forward);
    return basis;
}
M3 SoldierLook::afterTransitions(M3 body,float turn,float mouseY,float forward,float strafe,float fire,
    float dt,float fps,const SoldierLookLimits& limits,float headLimit) {
    float change=mouseY*dt;change*=fps;pitch-=change;
    if(pitch>limits.up)pitch=limits.up;
    else if(pitch< -limits.down)pitch=-limits.down;
    if(turn!=0)body=originalSoldierYaw(body,3.0f*turn);
    if((forward!=0||strafe!=0)&&yaw!=0){body=originalSoldierYaw(body,-3.0f*yaw);yaw=0;}
    if(fire==0)swayPitch=std::fma(-2.0f,change,swayPitch);
    if(swayPitch>headLimit)swayPitch=headLimit;
    else if(swayPitch< -headLimit)swayPitch=-headLimit;
    return body;
}
M4 SoldierLook::cameraRelative(V3 offset) const {
    auto [sx,cx]=trig(-2.5f*pitch);auto [sy,cy]=trig(-3.0f*yaw);
    auto x=matrix(M3{V3{1,0,0},V3{0,cx,sx},V3{0,-sx,cx}});
    auto y=matrix(M3{V3{cy,0,-sy},V3{0,1,0},V3{sy,0,cy}});
    auto out=originalMatrixMultiply(x,y);out.columns[3].xyz=offset;return out;
}
}
