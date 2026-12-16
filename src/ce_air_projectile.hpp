// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_rigid_body.hpp"

namespace bf::ce {
// 44ea20 / 450e80 assign the same axial/lateral drag. 467330 selects
// rotational response using the owning vehicle; 46c352 advances position.
class AirProjectile : private RigidBodySolver {
    Part body;
    bool aircraftOwner,flamePoint;
    float gravityMultiplier;
    static constexpr float frequency=36.4f, axial=.0001f, lateral=.001f;
public:
    V sweepVelocity{};
    AirProjectile(const M& world,V velocity,float radiusMetres,bool bomb,float gravityScale,bool flame=false)
        :aircraftOwner(bomb),flamePoint(flame),gravityMultiplier(gravityScale){
        if(!(radiusMetres>0))throw std::runtime_error("Missing CE aircraft projectile geometry radius");
        origin=world.columns[3].xyz;
        for(size_t i=0;i<3;++i)body.basis.columns[i]=world.columns[i].xyz;
        body.radius=radiusMetres/scale*1.01f;
        body.speed=velocity/(scale*frequency);
    }
    template<class Observer> void advance(unsigned ticks,V ownerAngularInput,Observer observe){
        const V previous=body.position;
        for(unsigned i=0;i<ticks;++i){
            body.acceleration.y-=gravity*gravityMultiplier;
            if(flamePoint){
                drag(body,.006f,.006f);
                integrateBody(body,0);
                continue;
            }
            drag(body,axial,lateral);
            const V forward=body.basis.columns[2],align=simd_cross(forward,body.speed);
            const float radius2=body.radius*body.radius;
            if(aircraftOwner){
                body.torque+=align*(simd_length(align)*(lateral-axial)*radius2*.025f);
                const V desired=simd_mul(body.basis,ownerAngularInput)*.011f;
                const float speed=simd_dot(forward,body.speed);
                body.torque-=(body.angular-desired)*(speed*std::abs(speed)*radius2*lateral*.06f);
            }else{
                body.torque+=align*((lateral-axial)*body.radius*.2f);
            }
            body.torque-=body.angular*(radius2*lateral);
            integrateBody(body,0);
            if(!aircraftOwner)observe(i+1,origin+body.position*scale,body.speed);
        }
        // Host collision collection follows integration once per 30 Hz
        // frame. Sweep over the actual traversed distance, including gravity.
        sweepVelocity=(body.position-previous)*(scale*30.f);
    }
    M world() const {return pose(body);}
    V velocity() const {return body.speed*(scale*frequency);}
};
}
