// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_drive_axes.hpp"
#include "ce_campaign_route.hpp"
#include "ce_rigid_body.hpp"

namespace bf::ce {
// The multiplayer airship controller at 0x423110 is neutrally buoyant.
// Pitch input raises/lowers the hull in world coordinates; steering applies
// a force couple at the bow and stern. Neither command tilts the thrust axis.
class AirshipPhysics : private RigidBodySolver {
    Part hull;
    DriveAxes axes;
    float drive=0;
    size_t segment=0;
public:
    using RigidBodySolver::hullContact;
    static constexpr double frequency=36.4;
    AirshipPhysics(M transform,const std::vector<V>& contacts,float radiusMetres) {
        origin=transform.columns[3].xyz;
        for(size_t i=0;i<3;++i)hull.basis.columns[i]=transform.columns[i].xyz;
        for(V vertex:contacts)hull.points.push_back(vertex/scale);
        hull.radius=1.01f*radiusMetres/scale;
        if(hull.points.empty()||!(hull.radius>0))throw std::runtime_error("Missing airship hull contact geometry");
    }
    void step(bool piloted,float throttle,float yaw,float pitch,const GroundQuery& ground,const GroundRay& ray,
              const CampaignRoute* route) {
        if(route&&!piloted){
            // The original guard state clears both movement and the mobile
            // flag. Only a patrol or possession re-enables the envelope.
            if(route->mode=='g'){
                hull.speed=hull.angular=hull.acceleration=hull.torque=V{};
                return;
            }
            const auto position=rootPose().columns[3].xyz;
            const auto delta=position-campaignTarget(*route,segment,position);
            const V away=simd_length_squared(delta)>0?simd_normalize(delta):V{};
            pitch=simd_dot(away,hull.basis.columns[1]);
            const auto ahead=hull.basis.columns[2];
            yaw=simd_dot(away,hull.basis.columns[0]);
            if((ahead.z*away.x-ahead.x*away.z)*yaw>=0)yaw=yaw==0?1.f:-yaw;
            yaw=std::clamp(yaw,-1.f,1.f)-hull.angular.y*.5f;
            throttle=drive>1.f-.4f*(std::abs(yaw)+std::abs(pitch))?-1.f:1.f;
        }
        const bool active=piloted||route;
        axes.sample(active,throttle,yaw,.015f);
        drag(hull,.1f,.1f);
        hull.torque-=hull.angular*(hull.radius*hull.radius*.1f);
        integrateBody(hull,.001f);
        const V right=hull.basis.columns[0],down=-hull.basis.columns[1],ahead=hull.basis.columns[2];
        if(!route&&piloted)hull.acceleration.y-=.5f*pitch;
        // 423288..4233f3 uses last tick's drive to damp body tilt.
        const V horizontal={down.x,0,down.z};
        const V restoring=(simd_cross(down,hull.angular)-horizontal*.025f)*drive;
        const V arm=down*hull.radius;
        hull.force(arm,restoring);hull.force(-arm,-restoring);
        const V stern=-ahead*hull.radius;
        const V rudder=right*(axes.yaw*(route?1.f:.25f)*.4712388f);
        hull.force(stern,rudder);hull.force(-stern,-rudder);
        if(route){
            if((drive<1.f&&axes.throttle>0)||(drive>0&&axes.throttle<0))
                drive=std::clamp(float(drive+axes.throttle*(.25/frequency)),-1.f,1.f);
            const V rudderAhead=simd_mul(rotate(right,(active?pitch:0.f)*1.570796f),ahead);
            hull.acceleration+=rudderAhead*(gravity*1.25f*drive);
        }else{
            drive=axes.throttle;
            hull.acceleration+=ahead*(gravity*15.f*drive);
        }
        gather(hull,ground,ray,true);
    }
    M rootPose()const{return pose(hull);}
    V velocity()const{return hull.speed*float(scale*frequency);}
    void applyWorldCorrection(V translation,V velocityDelta){
        origin+=translation;hull.speed+=velocityDelta/float(scale*frequency);
    }
};
}
