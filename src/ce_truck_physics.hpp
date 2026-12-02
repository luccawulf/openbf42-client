// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_truck_controls.hpp"
#include <simd/simd.h>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <stdexcept>
#include <vector>

namespace bf::ce {
struct GroundSurface {float height; simd::float3 normal;};
struct GroundHit {simd::float3 point,normal;float penetration;};
using GroundRay = std::function<std::optional<GroundHit>(simd::float3,simd::float3)>;
using GroundQuery = std::function<std::optional<GroundSurface>(float,float)>;

// CE velocities and forces are in original length units per fixed tick.
// Positions are relative to the spawn origin to preserve precision on large maps.
class TruckPhysics {
    using V = simd::float3;
    using M = simd::float4x4;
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
    static constexpr float scale=.1f, gravity=.11117316782474518f;
    static constexpr std::array<V,4> seats{{{-14.4f,-1.8f,36},{14.4f,-1.8f,36},
                                             {-12.6f,-1.8f,-18},{12.6f,-1.8f,-18}}};
    std::array<Part,5> parts;
    V origin{};
    M root{};
    std::array<M,4> wheels{};
    TruckControls controls;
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
    void publish() {
        root=pose(parts[0]);
        for(size_t i=0;i<wheels.size();++i) {
            auto& p=parts[i+1];
            wheels[i]=pose(p);
            auto visible=simd_mul(p.basis,rotate({1,0,0},p.spin));
            for(int j=0;j<3;++j)wheels[i].columns[j].xyz=visible.columns[j];
        }
    }
    static void drag(Part& p,float axial,float lateral) {
        // 0x467330 splits air resistance along the forward direction.
        V along=project(p.speed,p.basis.columns[2]), sideways=p.speed-along;
        p.acceleration-=along*(simd_length(along)*axial)+sideways*(simd_length(sideways)*lateral);
    }
    void wheelGrip(Part& p,bool body,bool driven) {
        // 0x467990 returns the contact-normal cubed limits for ordinary bodies.
        V n=normalOf(p);
        if(!p.contacts||simd_length_squared(n)==0)return;
        float vertical=n.y*n.y*n.y;
        if(vertical<=0)return;
        V forward=p.basis.columns[2],up=p.basis.columns[1];
        V velocity=p.speed-project(p.speed,n), desired{};
        float grip=vertical*.1f;
        if(body&&driven) {
            float ratio=controls.gearRatio(), forwardVelocity=simd_dot(velocity,forward);
            const float perDrive=gravity*.002f/.00015f*ratio;
            desired=forward*(controls.drive*perDrive);
            desired-=project(desired,n);
            float slip=simd_dot(desired-velocity,forward), threshold=.045f/ratio;
            if(std::abs(slip)>threshold && slip*forwardVelocity>0) {
                controls.drive*=(threshold+std::abs(forwardVelocity))/(std::abs(slip)+std::abs(forwardVelocity));
                desired=forward*(controls.drive*perDrive);
                desired-=project(desired,n);
            }
        }
        V delta=desired-velocity, friction=limited(delta,grip);
        float turningLimit=grip*vertical;
        // Original 0x467930 sets the slip bit when it clips the vector.
        if(simd_length(delta)>grip || !p.staticGrip) {
            V force=p.acceleration-project(p.acceleration,n);
            p.staticGrip=simd_length(force)>grip;
            friction-=limited(force,grip);
            turningLimit=2*grip;
        }
        p.force(project(-p.radius*n/6.f,up),friction);
        float targetYaw=body&&driven?simd_dot(forward,p.speed)*controls.steeringScale*controls.steering:0.f;
        p.angular+=up*std::min(turningLimit,targetYaw-simd_dot(p.angular,up));
    }
    void integrate(Part& p,bool body) {
        const V forward=p.basis.columns[2];
        const float radiusSquared=p.radius*p.radius;
        if(body) {
            // 0x467330 ordinary ground vehicle angular drag.
            p.torque+=simd_cross(forward,p.speed)*((.00025f-.00015f)*p.radius*.2f);
            p.torque-=p.angular*(radiusSquared*.00025f);
        }
        const float bounce=body?.001f:0;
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
    void bumper(size_t index) {
        // 0x4684b0 aligns X/Z to the chassis while retaining displacement
        // along its Y axis. The same displacement and relative velocity feed
        // the spring before the wheel snaps back to its anchor.
        Part& p=parts[index+1];Part& body=parts[0];
        V local=seats[index],up=body.basis.columns[1];
        V mount=simd_mul(body.basis,local);
        float observed=simd_dot(p.position-body.position,up);
        float gap=std::clamp(observed-local.y,-10.f,10.f);
        p.basis=body.basis;
        if(index<2)p.basis=simd_mul(rotate(up,body.radius*controls.steeringScale*controls.steering*.8f),p.basis);
        p.spin=static_cast<float>(p.spin-double(controls.gearRatio())/.00015f*(gravity*.002f)*controls.drive*.17261494505494507*.6);
        if(std::abs(p.spin)>6.283184)p.spin=std::fmod(p.spin,6.283184f);
        V horizontal=simd_mul(body.basis,V{local.x,0,local.z});
        V mountSpeed=body.speed+simd_cross(body.angular,horizontal);
        float force=(gap-simd_dot(mountSpeed-p.speed,up)*.75f)*(index<2?.1f:.2f);
        V n=normalOf(p);
        V spring=simd_length_squared(n)>0 ? n*(simd_dot(n,up)*force) : up*force;
        body.force(mount,spring);
        p.force(V{},-spring);
        p.position=body.position+mount;
        p.speed=mountSpeed;
    }
    void gather(Part& p,const GroundQuery& terrain,const GroundRay& ray) {
        // 0x470f50 / 0x465750 test transformed vertices against a land
        // face; 0x464ea0 combines the signed separation on each axis and
        // averages rotational response over all reported contacts.
        p.normal=p.separation=V{};
        p.contacts=0;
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

public:
    static constexpr double frequency=36.4;
    TruckPhysics(const M& spawn,const std::array<std::vector<V>,5>& localVertices,
                 const std::array<float,5>& visualRadiiMetres={}) {
        origin=spawn.columns[3].xyz;
        for(size_t i=0;i<parts.size();++i) {
            Part& p=parts[i];
            for(int j=0;j<3;++j)p.basis.columns[j]=spawn.columns[j].xyz;
            if(i)p.position=simd_mul(p.basis,seats[i-1]);
            p.previousCenter=p.position;
            p.radius=visualRadiiMetres[i]/scale;
            if(localVertices[i].empty())throw std::runtime_error("CE truck missing contact vertex list");
            for(V vertex:localVertices[i]){
                p.points.push_back(vertex/scale);
                p.radius=std::max(p.radius,simd_length(vertex/scale));
            }
            p.radius*=1.01f;
            if(!(p.radius>0))throw std::runtime_error("CE truck requires each original part's vertex list");
        }
        publish();
    }
    const M& rootPose() const {return root;}
    const std::array<M,4>& wheelPoses() const {return wheels;}
    V velocity() const {return parts[0].speed*float(frequency*scale);}
    void applyWorldCorrection(V translation,V velocityDelta) {
        origin+=translation;
        for(auto& p:parts)p.speed+=velocityDelta/float(frequency*scale);
        publish();
    }
    void step(float throttle,float steering,bool acceptsInput,float damageFraction,const GroundQuery& ground,
              const GroundRay& ray={}) {
        Part& body=parts[0];
        bool driven=false;
        for(size_t i=1;i<parts.size();++i)if(parts[i].contacts){
            driven=true;
            body.normal+=parts[i].normal;
            ++body.contacts;
        }
        for(size_t i=0;i<parts.size();++i) {
            auto& p=parts[i];
            p.acceleration.y-=gravity;
            drag(p,i==0?.00015f:.00025f,.00025f);
            wheelGrip(p,i==0,driven);
            integrate(p,i==0);
        }
        controls.update({steering,throttle,simd_length(body.speed),simd_dot(body.speed,body.basis.columns[2]),
                         damageFraction,false,acceptsInput,false});
        for(size_t i=0;i<4;++i)bumper(i);
        for(auto& p:parts)gather(p,ground,ray);
        publish();
    }
};
}
