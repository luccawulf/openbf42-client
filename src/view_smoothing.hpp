// SPDX-License-Identifier: GPL-3.0-or-later
// The simulation moves the player 30 times a second. This spreads each step over
// the frames drawn until the next one. It changes only what is drawn.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace bf {
struct ViewPose {
    std::array<float,9> rotation{1,0,0,0,1,0,0,0,1}; // columns: right, up, ahead
    std::array<float,3> position{};
};
// The shortest turn that takes one unit direction to another, as columns.
inline std::array<float,9> turnBetween(const std::array<float,3>& from,const std::array<float,3>& to){
    const float k[3]={from[1]*to[2]-from[2]*to[1],from[2]*to[0]-from[0]*to[2],from[0]*to[1]-from[1]*to[0]};
    const float c=from[0]*to[0]+from[1]*to[1]+from[2]*to[2];
    std::array<float,9> m{1,0,0,0,1,0,0,0,1};
    if(c<=-.999f)return m; // opposite: no single shortest turn, and never one frame's correction
    const float f=1/(1+c); // Rodrigues with the axis left unnormalised
    const float r[3][3]={{c+k[0]*k[0]*f,k[0]*k[1]*f-k[2],k[0]*k[2]*f+k[1]},
        {k[1]*k[0]*f+k[2],c+k[1]*k[1]*f,k[1]*k[2]*f-k[0]},{k[2]*k[0]*f-k[1],k[2]*k[1]*f+k[0],c+k[2]*k[2]*f}};
    for(int column=0;column<3;++column)for(int row=0;row<3;++row)m[column*3+row]=r[row][column];
    return m;
}
// An outside camera follows the vehicle as it is drawn without taking on its turns, rolls
// and pitches: a chase camera travels by the vehicle's shift, a standing one only turns to aim.
inline ViewPose aimAtShown(ViewPose camera,const std::array<float,3>& target,const std::array<float,3>& shownTarget,bool travels){
    std::array<float,3> eye=camera.position,from{},to{};float a=0,b=0;
    if(travels)for(int i=0;i<3;++i)eye[i]+=shownTarget[i]-target[i];
    for(int i=0;i<3;++i){from[i]=target[i]-camera.position[i];to[i]=shownTarget[i]-eye[i];a+=from[i]*from[i];b+=to[i]*to[i];}
    if(a>.01f&&b>.01f){
        a=std::sqrt(a);b=std::sqrt(b);for(int i=0;i<3;++i){from[i]/=a;to[i]/=b;}
        const auto turn=turnBetween(from,to);const auto old=camera.rotation;
        for(int column=0;column<3;++column)for(int row=0;row<3;++row){
            float v=0;for(int k=0;k<3;++k)v+=turn[k*3+row]*old[column*3+k];camera.rotation[column*3+row]=v;
        }
    }
    camera.position=eye;return camera;
}
class ViewSmoother {
    std::array<float,3> offset_{},axis_{0,1,0};
    float angle_=0,farthest_;
    static constexpr float widest=1.2f; // more than one step can turn or move: a respawn or a teleport
    // The rotation by angle around axis, then the pose's own.
    static std::array<float,9> turned(const std::array<float,3>& k,float angle,const std::array<float,9>& m){
        const float c=std::cos(angle),s=std::sin(angle),t=1-c;
        const float r[3][3]={{c+k[0]*k[0]*t,k[0]*k[1]*t-k[2]*s,k[0]*k[2]*t+k[1]*s},
            {k[1]*k[0]*t+k[2]*s,c+k[1]*k[1]*t,k[1]*k[2]*t-k[0]*s},{k[2]*k[0]*t-k[1]*s,k[2]*k[1]*t+k[0]*s,c+k[2]*k[2]*t}};
        std::array<float,9> out{};
        for(int column=0;column<3;++column)for(int row=0;row<3;++row)for(int i=0;i<3;++i)out[column*3+row]+=r[row][i]*m[column*3+i];
        return out;
    }
public:
    static constexpr float footReach=4,vehicleReach=15; // metres in one step; a fast jet covers about 10
    explicit ViewSmoother(float farthest=footReach):farthest_(farthest){}
    void reset(){offset_={};angle_=0;}
    // shown is what the last frame would show now, stepped the pose after the step.
    void step(const ViewPose& shown,const ViewPose& stepped,bool movePosition=true){
        reset();float distance=0;
        for(int i=0;i<3;++i){offset_[i]=shown.position[i]-stepped.position[i];distance+=offset_[i]*offset_[i];}
        // d = shown * inverse(stepped), as axis and angle
        float d[3][3]={};for(int r=0;r<3;++r)for(int c=0;c<3;++c)for(int i=0;i<3;++i)d[r][c]+=shown.rotation[i*3+r]*stepped.rotation[i*3+c];
        const float x=d[2][1]-d[1][2],y=d[0][2]-d[2][0],z=d[1][0]-d[0][1],length=std::sqrt(x*x+y*y+z*z);
        const float angle=std::atan2(length,d[0][0]+d[1][1]+d[2][2]-1);
        if(!(distance<=farthest_*farthest_)||!(angle<=widest)){offset_={};return;}
        if(!movePosition)offset_={};
        if(length>1e-6f){axis_={x/length,y/length,z/length};angle_=angle;}
    }
    // part is how much of the step has passed, 0 to 1.
    ViewPose apply(ViewPose pose,float part)const{
        const float left=1-std::clamp(part,0.f,1.f);
        for(int i=0;i<3;++i)pose.position[i]+=offset_[i]*left;
        if(angle_!=0&&left>0)pose.rotation=turned(axis_,angle_*left,pose.rotation);
        return pose;
    }
};
}
