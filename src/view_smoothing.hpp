// SPDX-License-Identifier: GPL-3.0-or-later
// The simulation moves the player 30 times a second. This spreads each step over
// the frames drawn until the next one. It changes only what is drawn.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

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
        const auto old=camera.rotation;
        if(!travels){ // a standing camera aims level, as it was built: the shortest turn would add roll
            if(std::fabs(to[1])>.999f)return camera; // straight up or down has no level heading
            const float sideways=std::sqrt(to[0]*to[0]+to[2]*to[2]);
            std::array<float,3> right{to[2]/sideways,0,-to[0]/sideways}; // up x ahead
            if(right[0]*old[0]+right[2]*old[2]<0)for(float& v:right)v=-v;
            // The same handedness as before: up is ahead x right, or the reverse.
            const float hand=(old[1]*old[5]-old[2]*old[4])*old[6]+(old[2]*old[3]-old[0]*old[5])*old[7]+(old[0]*old[4]-old[1]*old[3])*old[8];
            const float s=hand<0?-1.f:1.f;
            const std::array<float,3> up{s*(to[1]*right[2]-to[2]*right[1]),s*(to[2]*right[0]-to[0]*right[2]),s*(to[0]*right[1]-to[1]*right[0])};
            camera.rotation={right[0],right[1],right[2],up[0],up[1],up[2],to[0],to[1],to[2]};
            return camera;
        }
        const auto turn=turnBetween(from,to);
        for(int column=0;column<3;++column)for(int row=0;row<3;++row){
            float v=0;for(int k=0;k<3;++k)v+=turn[k*3+row]*old[column*3+k];camera.rotation[column*3+row]=v;
        }
    }
    camera.position=eye;return camera;
}
// A pose in the frame of a root pose, and back: how a turret or camera mount sits on its
// vehicle. Rotations are orthonormal, so the transpose is the inverse.
inline ViewPose poseRelativeTo(const ViewPose& world,const ViewPose& root){
    ViewPose out;const auto& r=root.rotation;float d[3];
    for(int i=0;i<3;++i)d[i]=world.position[i]-root.position[i];
    for(int c=0;c<3;++c)out.position[c]=r[c*3]*d[0]+r[c*3+1]*d[1]+r[c*3+2]*d[2];
    for(int column=0;column<3;++column)for(int row=0;row<3;++row){
        float v=0;for(int k=0;k<3;++k)v+=r[row*3+k]*world.rotation[column*3+k];out.rotation[column*3+row]=v;
    }
    return out;
}
inline ViewPose poseOn(const ViewPose& relative,const ViewPose& root){
    ViewPose out;const auto& r=root.rotation;
    for(int i=0;i<3;++i)out.position[i]=root.position[i]+r[i]*relative.position[0]+r[3+i]*relative.position[1]+r[6+i]*relative.position[2];
    for(int column=0;column<3;++column)for(int row=0;row<3;++row){
        float v=0;for(int k=0;k<3;++k)v+=r[k*3+row]*relative.rotation[column*3+k];out.rotation[column*3+row]=v;
    }
    return out;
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
// Which bots' vehicles are smoothed. Soldiers stand on ships' decks, and soldiers on foot are drawn
// where the step left them, so a ship drawn between steps would slide under them; the same goes
// for whatever the player is standing on. Those keep stepping with the soldiers on them.
inline bool fleetSmooths(bool ship,bool playerStandsOnIt){return !ship&&!playerStandsOnIt;}
// Every vehicle the player isn't driving (bots' planes, tanks and ships in a local game): each
// one's hull is spread over the frames between steps like the player's own. Indices are the
// game's model indices.
class FleetSmoother {
    std::vector<ViewSmoother> roots_;
    std::vector<ViewPose> shown_;
public:
    // Where each vehicle is before a step.
    void record(const std::vector<ViewPose>& roots){shown_=roots;}
    // Where the step left them. A vehicle added since the record starts unsmoothed.
    void step(const std::vector<ViewPose>& roots){
        roots_.resize(roots.size(),ViewSmoother(ViewSmoother::vehicleReach));
        for(size_t i=0;i<roots.size();++i)if(i<shown_.size())roots_[i].step(shown_[i],roots[i]);else roots_[i].reset();
    }
    ViewPose apply(size_t model,const ViewPose& stepped,float part)const{return model<roots_.size()?roots_[model].apply(stepped,part):stepped;}
    void clear(){roots_.clear();shown_.clear();}
};
}
