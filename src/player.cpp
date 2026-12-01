// SPDX-License-Identifier: GPL-3.0-or-later
#include "player.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
using namespace simd;
namespace bf {
void Player::loadPoseCameras(const std::string& script) {
    std::istringstream lines(script);std::string line;float height=0,offsets[3]={};unsigned seen=0;bool block=false,hasHeight=false;
    while(std::getline(lines,line)) {
        std::istringstream tokens(line);std::string key;tokens>>key;key=canonical(key);
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}if(block||key=="rem")continue;
        if(key=="objecttemplate.setcharacterheight") {if(!(tokens>>height)||!std::isfinite(height))throw std::runtime_error("Invalid soldier height");hasHeight=true;}
        if(key!="objecttemplate.setposecamerapos")continue;
        std::string pose,vector;tokens>>pose>>vector;pose=canonical(pose);
        int index=pose=="c_bfsoldierstanding"?0:pose=="c_bfsoldiercrouching"?1:pose=="c_bfsoldierlying"?2:-1;
        if(index<0)continue;
        std::replace(vector.begin(),vector.end(),'/',' ');std::istringstream values(vector);float x,y,z;std::string extra;
        if(!(values>>x>>y>>z)||(values>>extra)||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||x!=0||z!=0)throw std::runtime_error("Unsupported soldier camera offset");
        offsets[index]=y;seen|=1u<<index;
    }
    if(seen!=7||!hasHeight)throw std::runtime_error("Incomplete soldier pose cameras");
    for(int i=0;i<3;++i)if(offsets[i]-height<=0||offsets[i]-height>3)throw std::runtime_error("Soldier camera outside supported range");
    for(int i=0;i<3;++i)cameraHeights[i]=offsets[i]-height;
}
bool Player::setPose(SoldierPose requested,const Scene& scene) {
    if(unsigned(requested)>2||!grounded)return false;
    const float radius=requested==SoldierPose::Prone?0.3f:0.35f;
    if(!scene.canOccupy(feet,radius,bodyHeights[unsigned(requested)]))return false;
    stance=requested;pendingJump=false;return true;
}
void Player::resetMotion() {
    motion={};accumulated=0;phase=0;pendingJump=false;walkSample=false;
}
void Player::update(const Terrain& terrain,const Scene& scene,const MoveInput& input,float yaw,float seconds) {
    if(!std::isfinite(seconds)||seconds<=0||!std::isfinite(yaw)||!std::isfinite(input.forward)||!std::isfinite(input.strafe))return;
    pendingJump=pendingJump||input.jump;
    // Bound stall catch-up to 250 ms, avoiding a teleport after app suspension.
    accumulated+=std::min(double(seconds),0.25);
    constexpr double tick=1.0/physicsHz;
    while(accumulated+1e-9>=tick) {
        step(terrain,scene,input,yaw);
        accumulated=std::max(0.0,accumulated-tick);
    }
}
void Player::step(const Terrain& terrain,const Scene& scene,const MoveInput& input,float yaw) {
    constexpr float dt=float(1.0/physicsHz);
    if(phase==0) {motion.advance(input.forward,input.strafe);walkSample=input.walk;}
    phase=(phase+1)%4;
    const auto velocity=motion.velocity(unsigned(stance),walkSample);
    const bool jump=pendingJump;pendingJump=false;
    const V3 forward={sinf(yaw),0,cosf(yaw)},right={cosf(yaw),0,-sinf(yaw)};
    const V3 direction=forward*velocity.forward+right*velocity.strafe;
    V3 before=feet;
    feet=scene.moveCapsule(feet,direction*dt,bodyRadius(),bodyHeight());
    const float edge=terrain.worldSize-terrain.worldSize/terrain.side;
    feet.x=std::clamp(feet.x,0.0f,edge);feet.z=std::clamp(feet.z,0.0f,edge);
    float base=std::max(terrain.heightAt(feet.x,feet.z),terrain.waterLevelAt(feet));
    float floor=scene.floorAt(V3{feet.x,before.y,feet.z},base);
    // Refuse a large upward terrain step rather than teleporting through it.
    if(grounded&&floor>before.y+0.4f){feet=before;base=std::max(terrain.heightAt(feet.x,feet.z),terrain.waterLevelAt(feet));floor=scene.floorAt(feet,base);}
    if(jump&&grounded&&stance==SoldierPose::Standing){verticalSpeed=5.0f;grounded=false;}
    if(grounded && floor>=feet.y-0.4f && verticalSpeed<=0){feet.y=floor;verticalSpeed=0;return;}
    grounded=false;verticalSpeed+=gravity*dt;
    const float requested=verticalSpeed*dt,oldY=feet.y;
    feet=scene.moveCapsule(feet,V3{0,requested,0},bodyRadius(),bodyHeight());
    if(verticalSpeed>0 && feet.y<oldY+requested-0.001f)verticalSpeed=0;
    if(feet.y<=floor+0.001f && verticalSpeed<=0){feet.y=floor;verticalSpeed=0;grounded=true;}
}
}
