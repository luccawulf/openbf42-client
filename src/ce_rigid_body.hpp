// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_ground_contact.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <stdexcept>
#include <vector>

namespace bf::ce {
// Shared 1.43 rigid-body integration (0x466b80) and landscape contacts.
struct RigidBodySolver {
    using V = simd::float3;
    using M = simd::float4x4;
    static constexpr float scale=.1f, gravity=.11117316782474518f;
    V origin{};
    // Placed vehicles have a parked controller until a pilot activates it
    // (44dc7d, 474280, 474570). A subsequent exit does not repeat placement.
    bool placedAircraftActive=false;
    bool activatePlacedAircraft(bool pilotPresent){
        placedAircraftActive|=pilotPresent;
        return placedAircraftActive;
    }
    // DamageVehicle receives one callback per landscape check or project pair.
    // Only a controller's unattached root can lose hull health (436e86).
    struct HullContact {
        V point{},velocity{},angular{};
        float speedSquared=0;
    } hullContact;
    static float vertexImpactShare(float vertexMass,float faceMass){
        // 465c27..465c87: a face at least ten times as heavy receives no linear response.
        return faceMass>=vertexMass*10.f?1.f:faceMass/(faceMass+vertexMass);
    }
    // 464f71 passes the x87 result of 469280, x*x + y*y + z*z.
    // 436ff7 compares that value directly, without taking a square root.
    static int solidImpactDamage(float speedSquared){
        if(speedSquared>30.f)return 1000;
        if(!(speedSquared>7.5f))return 0;
        // The two FMULs retain x87 precision before the truncating __ftol.
        return int(double(speedSquared)*double(.025f)*20.);
    }
    struct Part {
        std::vector<V> points;
        V position{}, previousCenter{}, speed{}, angular{}, acceleration{}, torque{};
        V separation{}, correction{}, impact{}, angularImpact{}, normal{};
        unsigned contacts=0;
        bool staticGrip=false;
        float radius=0, spin=0;
        simd::float3x3 basis=matrix_identity_float3x3;
        void force(V arm,V amount) { acceleration+=amount; torque+=simd_cross(arm,amount); }
    };
    static V project(V v,V axis){return axis*simd_dot(v,axis);}
    static V limited(V v,float maximum) {
        float len=simd_length(v);
        return len>maximum&&len>0?v*(maximum/len):v;
    }
    static float maximumSigned(float a,float b) {
        if(a*b<0)return a+b;
        return std::abs(a)>std::abs(b)?a:b;
    }
    static V combined(V old,V value) {
        return {maximumSigned(old.x,value.x),maximumSigned(old.y,value.y),maximumSigned(old.z,value.z)};
    }
    static simd::float3x3 rotate(V axis,float radians) {
        return simd_matrix3x3(simd_quaternion(radians,axis));
    }
    static V normalOf(const Part& p) {
        return simd_length_squared(p.normal)>0?simd_normalize(p.normal):V{};
    }
    M pose(const Part& p) const {
        M m=matrix_identity_float4x4;
        for(int i=0;i<3;++i)m.columns[i].xyz=p.basis.columns[i];
        m.columns[3].xyz=origin+p.position*scale;
        return m;
    }
    static void drag(Part& p,float axial,float lateral) {
        // 0x467330 splits air resistance along the forward direction.
        V along=project(p.speed,p.basis.columns[2]), sideways=p.speed-along;
        p.acceleration-=along*(simd_length(along)*axial)+sideways*(simd_length(sideways)*lateral);
    }
    // 0x4684b0, suspension flags selecting an anchored wheel. Static and
    // steering wheel orientation are handled by each controller before this.
    static void applyBumperSpring(Part& body,Part& wheel,V local,float spring,float damping,bool retainTravel=false) {
        const V up=body.basis.columns[1],mount=simd_mul(body.basis,local);
        const float gap=std::clamp(simd_dot(wheel.position-body.position,up)-local.y,-10.f,10.f);
        const V horizontal=simd_mul(body.basis,V{local.x,0,local.z});
        const V mountSpeed=body.speed+simd_cross(body.angular,horizontal);
        const float force=(gap-simd_dot(mountSpeed-wheel.speed,up)*damping)*spring;
        const V n=normalOf(wheel);
        const V impulse=simd_length_squared(n)>0?n*(simd_dot(n,up)*force):up*force;
        body.force(mount,impulse);
        wheel.force(V{},-impulse);
        if(retainTravel){
            wheel.position=body.position+horizontal+project(wheel.position-body.position,up);
        }else{
            wheel.position=body.position+mount;
            wheel.speed=mountSpeed;
        }
    }
    static void integrateBody(Part& p,float bounce,float inertiaMultiplier=1.f) {
        const float radiusSquared=p.radius*p.radius*inertiaMultiplier;
        p.angular+=p.angularImpact*((1+bounce)/radiusSquared);
        V angularStep=p.angular+p.torque/radiusSquared;
        float angle=simd_length(angularStep);
        if(angle>0 && angle<1000) {
            p.basis=simd_mul(rotate(angularStep/angle,angle),p.basis);
            p.angular+=2.f*p.torque/radiusSquared;
        }
        p.speed+=p.correction;
        if(simd_length_squared(p.impact)<10000)p.speed+=bounce*p.impact;
        p.position+=p.speed+.5f*p.acceleration;
        p.speed+=p.acceleration;
        p.acceleration=p.torque=p.correction=p.impact=p.angularImpact=V{};
    }
    void gather(Part& p,const GroundQuery& terrain,const GroundRay& ray,bool hull=false) {
        // 0x470f50 / 0x465750 test transformed vertices against a land
        // face; 0x464ea0 combines the signed separation on each axis and
        // averages rotational response over all reported contacts.
        p.normal=p.separation=V{};
        p.contacts=0;
        if(hull){hullContact={};hullContact.angular=p.angular;}
        V center=origin+p.position*scale;
        V start=origin+p.previousCenter*scale;
        for(V vertex:p.points) {
            V tip=center+simd_mul(p.basis,vertex)*scale;
            V n,pointArm;
            float distance;
            if(ray) {
                const auto hit=ray(start,tip-start);
                if(!hit||hit->penetration<=0)continue;
                n=hit->normal;
                pointArm=(hit->point-center)/scale;
                distance=hit->penetration/scale;
            }else{
                auto land=terrain(tip.x,tip.z);
                if(!land||land->normal.y<=0 || tip.y>=land->height)continue;
                n=land->normal;
                distance=(land->height-tip.y)*n.y/scale;
                float startHeight=simd_dot(start-V{tip.x,land->height,tip.z},n)/scale;
                if(startHeight<0)continue;
                float fraction=startHeight/(distance+startHeight);
                pointArm=(start-center+(tip-start)*fraction)/scale;
            }
            V reverse=project(-p.speed,n);
            V pointImpulse=project(reverse-simd_cross(p.angular,pointArm),n);
            if(hull&&p.contacts==0){
                hullContact.speedSquared=simd_length_squared(pointImpulse);
                hullContact.point=center+pointArm*scale;
                hullContact.velocity=(p.speed+simd_cross(p.angular,pointArm))*float(scale*36.4);
            }
            p.separation=combined(p.separation,n*distance);
            p.correction=combined(p.correction,reverse);
            p.impact+=(pointImpulse-p.impact)/float(p.contacts+1);
            V moment=simd_cross(pointArm,pointImpulse);
            p.angularImpact+=(moment-p.angularImpact)/float(p.contacts+1);
            p.normal+=n;
            ++p.contacts;
        }
        p.previousCenter=p.position;
        p.position+=p.separation;
    }
};
}
