// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_rigid_body.hpp"
#include "ce_vehicle_sound_state.hpp"

namespace bf::ce {
// PC 1.43 type 60. Distances and velocities inside the solver use CE units/tick.
class HelicopterPhysics : private RigidBodySolver {
public:
    using RigidBodySolver::hullContact;
    static constexpr double frequency=36.4;
    struct Input {float throttle=0,pitch=0,roll=0,yaw=0,damage=0;bool occupied=false;};
private:
    static constexpr float resistance=.0022f,power=gravity*2.2f;
    static constexpr std::array<V,3> anchors{{{0,-14,-20},{-13.5f,-14,10},{13.5f,-14,10}}};
    std::array<Part,4> parts;
    VehicleIgnition ignition;
    unsigned ignitionTicks;
    uint64_t ticks=0;
    float lever=0,drive=0,fuel=1;
    float mainAngle=0,tailAngle=0;
    static void grip(Part& p) {
        const V n=normalOf(p);
        if(!p.contacts||n.y<=0)return;
        const float normalCube=n.y*n.y*n.y,limit=normalCube*.1f;
        const V tangent=p.speed-project(p.speed,n);
        V friction=limited(-tangent,limit);
        float angularLimit=limit*normalCube;
        if(simd_length(tangent)<=limit)p.staticGrip=false;
        if(!p.staticGrip) {
            const V contactForce=p.acceleration-project(p.acceleration,n);
            p.staticGrip=simd_length(contactForce)>limit;
            friction-=limited(contactForce,limit);
            angularLimit=2*limit;
        }
        p.force(project(-p.radius*n/6.f,p.basis.columns[1]),friction);
        const V down=-p.basis.columns[1];
        p.angular+=down*std::min(-simd_dot(p.angular,down),angularLimit);
    }
    void controller(const Input& in,float verticalAcceleration) {
        Part& body=parts.front();
        const V right=body.basis.columns[0], down=-body.basis.columns[1], ahead=body.basis.columns[2];
        const V tail=-ahead*body.radius;
        const float yaw=in.occupied?in.yaw:0;
        const float pitch=in.occupied?in.pitch:0;
        const float roll=in.damage>=.8f?1.f:(in.occupied?in.roll:0.f);
        tailAngle=std::fmod(tailAngle+(1.5f-.5f*yaw)*10.f/float(frequency),6.2831853f);
        // The invisible HeliTBla uses a freshly reset basis each tick. Its
        // tilt controls the lift vector independently of the two visible rotors.
        const float tilt=(ahead.x*down.x+ahead.z*down.z)*-45.f/float(frequency);
        const V rotorDown=simd_mul(rotate(right,tilt),down);
        body.force(tail,right*(yaw*.048f)+project(simd_cross(tail,body.angular),right)*.02f);
        // 409b10 and 409b1b both call the fuel debit against previous drive.
        for(int i=0;i<2;++i){
            fuel-=std::abs(drive)*.0001f;
            if(fuel<=.0001f){fuel=0;drive=0;}
        }
        const auto silent=[](unsigned){};
        ignition.sample({in.occupied,ticks++,drive,soundSpeedContribution(),fuel,in.damage},
                        ignitionTicks,silent,silent);
        if(ignition.engineRunning()&&fuel>0&&in.damage<.8f){
            // 46c352 copies the last integrated acceleration; CE world Y is down.
            lever+=(-20.f*verticalAcceleration-body.speed.y)*(.5f/float(frequency));
            if((lever<1&&in.throttle>0)||(lever>0&&in.throttle<0))lever+=2.f*in.throttle/float(frequency);
            lever=std::clamp(lever,0.f,1.f);
        }else if(in.occupied&&fuel>0&&!ignition.engineRunning()){
            lever=.25f;
        }else if(std::abs(lever)<.005f){
            lever=0;
        }else if(std::abs(lever)>.005f){
            lever-=std::copysign(.25f/float(frequency),lever);
        }
        if(!in.occupied)lever=0;
        drive=std::clamp(lever,-1.f,1.f);
        mainAngle=std::fmod(mainAngle+(std::abs(drive)+.1f)*30.f/float(frequency),6.2831853f);
        body.acceleration-=rotorDown*(power*drive);
        body.force(tail,down*(pitch*drive*-.054f));
        V side=-right*body.radius;
        V force=down*(roll*drive*.036f);
        body.force(side,force);body.force(-side,-force);
        const V horizontal={down.x,0,down.z};
        force=(simd_cross(down,body.angular)-horizontal*.025f)*drive;
        const V lower=down*body.radius;
        body.force(lower,force);body.force(-lower,-force);
    }
public:
    HelicopterPhysics(const M& spawn,const std::array<std::vector<V>,2>& points,
                      const std::array<float,2>& radii,unsigned delay):ignitionTicks(delay) {
        origin=spawn.columns[3].xyz;
        for(size_t i=0;i<parts.size();++i){
            auto& p=parts[i];
            for(size_t j=0;j<3;++j)p.basis.columns[j]=spawn.columns[j].xyz;
            if(i)p.position=simd_mul(p.basis,anchors[i-1]);
            p.previousCenter=p.position;
            const auto mesh=size_t(i!=0);
            if(points[mesh].empty())throw std::runtime_error("Missing CE helicopter contact geometry");
            p.radius=radii[mesh]/scale;
            for(auto v:points[mesh]){p.points.push_back(v/scale);p.radius=std::max(p.radius,simd_length(v)/scale);}
            p.radius*=1.01f;
            if(!(p.radius>0))throw std::runtime_error("Invalid CE helicopter collision radius");
        }
    }
    void step(const Input& in,const GroundQuery& ground,const GroundRay& ray={}) {
        if(!activatePlacedAircraft(in.occupied))return;
        auto& body=parts.front();
        for(size_t i=1;i<parts.size();++i)if(parts[i].contacts){body.normal+=parts[i].normal;++body.contacts;}
        float previousAcceleration=0;
        for(size_t i=0;i<parts.size();++i){
            auto& p=parts[i];p.acceleration.y-=gravity;
            drag(p,resistance,resistance);
            if(!i)p.torque-=p.angular*(p.radius*p.radius*resistance);
            grip(p);
            if(!i)previousAcceleration=p.acceleration.y;
            integrateBody(p,0);
        }
        controller(in,previousAcceleration);
        for(size_t i=0;i<anchors.size();++i){
            parts[i+1].basis=body.basis;
            applyBumperSpring(body,parts[i+1],anchors[i],.15f,1.f);
        }
        for(auto& p:parts)gather(p,ground,ray,&p==&parts.front());
    }
    float& fuelLevel(){return fuel;}
    M rootPose()const{return pose(parts[0]);}
    M wheelPose(size_t i)const{return pose(parts.at(i+1));}
    float rotorAngle()const{return mainAngle;}
    float tailRotorAngle()const{return tailAngle;}
    V velocity()const{return parts[0].speed*float(scale*frequency);}
    void applyWorldCorrection(V translation,V velocityDelta){
        origin+=translation;
        for(auto& p:parts)p.speed+=velocityDelta/float(scale*frequency);
    }
    float soundSpeedContribution()const{return std::min(1.f,simd_length(parts[0].speed)*resistance/power);}
    VehicleSoundSample sample(const Input& in)const{
        return {in.occupied,ticks,drive,soundSpeedContribution(),fuel,in.damage};
    }
};
}
