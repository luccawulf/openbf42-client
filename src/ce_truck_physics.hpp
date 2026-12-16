// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_truck_controls.hpp"
#include "ce_wheel_settings.hpp"
#include "ce_vehicle_sound_state.hpp"
#include "ce_ground_contact.hpp"
#include "ce_rigid_body.hpp"

namespace bf::ce {
class TruckPhysics : private RigidBodySolver {
    std::array<V,6> seats{};
    WheelSettings settings;
    std::array<Part,7> parts;
    M root{};
    std::array<M,6> wheels{};
    TruckControls controls;
    std::array<float,2> beltPhase{};
    simd::float4 steeringPose{1,0,0,0};
    void publish() {
        root=pose(parts[0]);
        for(size_t i=0;i<settings.partCount();++i) {
            auto& p=parts[i+1];
            wheels[i]=pose(p);
            auto visible=simd_mul(p.basis,rotate({1,0,0},p.spin));
            for(int j=0;j<3;++j)wheels[i].columns[j].xyz=visible.columns[j];
        }
    }
    float fixedRatio()const{
        if(settings.boat)return settings.boat->ratio;
        return settings.tracks?settings.tracks->ratio:controls.gearRatio();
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
            float ratio=fixedRatio(), forwardVelocity=simd_dot(velocity,forward);
            const float perDrive=gravity*settings.thrustFactor/settings.axialDrag()*ratio;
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
        if(simd_length(delta)<=grip)p.staticGrip=false;
        if(!p.staticGrip) {
            V force=p.acceleration-project(p.acceleration,n);
            p.staticGrip=simd_length(force)>grip;
            friction-=limited(force,grip);
            turningLimit=2*grip;
        }
        p.force(project(-p.radius*n/6.f,up),friction);
        const float turn=controls.steeringScale*controls.steering;
        float targetYaw=body&&driven?(settings.tracks?turn:simd_dot(forward,p.speed)*turn):0.f;
        p.angular+=up*std::min(turningLimit,targetYaw-simd_dot(p.angular,up));
    }
    void integrate(Part& p,bool body) {
        const V forward=p.basis.columns[2];
        const float radiusSquared=p.radius*p.radius;
        if(body||settings.tracks||settings.boat) {
            // 0x467330 ordinary ground vehicle angular drag.
            const float lateral=settings.boat&&!body?settings.boat->floatDrag:settings.lateralDrag();
            const float axial=settings.boat&&!body?settings.boat->floatDrag:settings.axialDrag();
            p.torque+=simd_cross(forward,p.speed)*((lateral-axial)*p.radius*.2f);
            p.torque-=p.angular*(radiusSquared*lateral);
        }
        float inertia=settings.tracks?1.5f:1.f;
        if(settings.boat)inertia=settings.boat->inertia*(body?1.f:parts[0].radius/p.radius);
        integrateBody(p,body?(settings.tracks?.1f:.001f):0,inertia);
    }
    void trackBumper(size_t side) {
        Part& body=parts[0];Part& band=parts[side+1];
        const V seat=seats[side],up=body.basis.columns[1],right=body.basis.columns[0];
        // 4684b0 flag 1 preserves band pitch. Both joints constrain the
        // band center horizontally and apply a spring at its own end.
        const V relative=band.position-body.position;
        band.position=body.position+simd_mul(body.basis,V{seat.x,simd_dot(relative,up),seat.z});
        V vertical=simd_cross(band.basis.columns[2],right);
        if(simd_length_squared(vertical)>1.e-10f){
            band.basis.columns[0]=right;
            band.basis.columns[1]=simd_normalize(vertical);
            band.basis.columns[2]=simd_normalize(simd_cross(right,band.basis.columns[1]));
        }
        for(const float sign:{1.f,-1.f}){
            const float end=sign*band.radius*(2.f/3.f);
            const V bodyArm=simd_mul(body.basis,seat+V{0,0,end}),bandArm=band.basis.columns[2]*end;
            const float displacement=std::clamp(simd_dot(band.position+bandArm-body.position-bodyArm,up),-10.f,10.f);
            const V bodySpeed=body.speed+simd_cross(body.angular,simd_mul(body.basis,V{seat.x,0,seat.z+end}));
            const V bandSpeed=band.speed+simd_cross(band.angular,bandArm);
            const float force=(displacement-simd_dot(bodySpeed-bandSpeed,up))*.1f;
            const V normal=normalOf(band);
            const V impulse=simd_length_squared(normal)>0?normal*(simd_dot(normal,up)*force):up*force;
            body.force(bodyArm,impulse);
            band.force(bandArm,-impulse);
        }
    }
    void bumper(size_t index) {
        // 0x4684b0 aligns X/Z to the chassis while retaining displacement
        // along its Y axis. The same displacement and relative velocity feed
        // the spring before the wheel snaps back to its anchor.
        Part& p=parts[index+1];Part& body=parts[0];
        const V up=body.basis.columns[1];
        p.basis=body.basis;
        if(settings.springs[index].flags&8)p.basis=simd_mul(rotate(up,body.radius*controls.steeringScale*controls.steering*.8f),p.basis);
        if(!settings.boat)p.spin=static_cast<float>(p.spin-double(fixedRatio())/settings.axialDrag()*(gravity*settings.thrustFactor)*controls.drive*.17261494505494507*.6);
        if(std::abs(p.spin)>6.283184)p.spin=std::fmod(p.spin,6.283184f);
        const auto& spring=settings.springs[index];
        applyBumperSpring(body,p,seats[index],spring.stiffness,spring.damping,settings.boat.has_value());
    }

public:
    using RigidBodySolver::hullContact;
    static constexpr double frequency=36.4;
    template<size_t N,size_t W>
    TruckPhysics(const M& spawn,const std::array<std::vector<V>,N>& localVertices,
                 const std::array<float,N>& visualRadiiMetres,const std::array<V,W>& mounts,
                 const WheelSettings& wheelSettings):settings(wheelSettings) {
        if(settings.partCount()>W||settings.partCount()>=N||W>seats.size())throw std::runtime_error("Invalid CE part count");
        std::copy_n(mounts.begin(),settings.partCount(),seats.begin());
        origin=spawn.columns[3].xyz;
        for(size_t i=0;i<=settings.partCount();++i) {
            Part& p=parts[i];
            for(int j=0;j<3;++j)p.basis.columns[j]=spawn.columns[j].xyz;
            if(i){
                V mount=seats[i-1];
                if(settings.boat)mount.y+=settings.boat->initialLift;
                p.position=simd_mul(p.basis,mount);
            }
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
    void cannonRecoil(V direction) {
        // 44edb2 transforms (0,10,0) from CE body space. 467260 adds
        // equal and opposite forces, so the shot produces only a pitching moment.
        auto& hull=parts[0];
        const V arm=hull.basis.columns[1]*-10.f;
        const V force=direction*1.5f;
        hull.force(arm,force);
        hull.force(-arm,-force);
    }
    float& fuelLevel(){return controls.fuel;}
    float inputIncrement()const{return settings.boat?.015f:settings.tracks?.03f:.025f;}
    bool floatsOnWater()const{return settings.boat.has_value();}
    float driveCommand()const{return controls.drive;}
    const auto& trackPhases()const{return beltPhase;}
    simd::float4 steeringMorph()const{return steeringPose;}
    float rudderAngle()const{return -controls.steeringScale*controls.steering;}
    const M& rootPose() const {return root;}
    const std::array<M,6>& wheelPoses() const {return wheels;}
    V velocity() const {return parts[0].speed*float(frequency*scale);}
    VehicleSoundSample soundSample(bool occupied,uint64_t tick,float damage) const {
        const float speed=simd_length(parts[0].speed)/(gravity*settings.thrustFactor)*settings.axialDrag();
        return {occupied,tick,controls.drive,std::clamp(speed,0.f,1.f),controls.fuel,damage};
    }
    void applyWorldCorrection(V translation,V velocityDelta) {
        origin+=translation;
        for(auto& p:parts)p.speed+=velocityDelta/float(frequency*scale);
        publish();
    }
    void step(float throttle,float steering,bool acceptsInput,float damageFraction,const GroundQuery& ground,
              const GroundRay& ray={},const GroundRay& waterRay={},const GroundQuery& surface={}) {
        Part& body=parts[0];
        bool driven=false;
        for(size_t i=1;i<=settings.partCount();++i)if(parts[i].contacts){
            driven=true;
            body.normal+=parts[i].normal;
            ++body.contacts;
        }
        if(settings.boat){
            for(size_t i=1;i<=settings.partCount();++i){
                auto& p=parts[i];const V up=body.basis.columns[1];
                p.speed=body.speed-project(body.speed,up)+project(p.speed,up);
            }
            driven=body.contacts!=0;
        }
        for(size_t i=0;i<=settings.partCount();++i) {
            auto& p=parts[i];
            p.acceleration.y-=gravity;
            const float axial=i&&!settings.tracks?(settings.boat?settings.boat->floatDrag:.00025f):settings.axialDrag();
            drag(p,axial,i&&settings.boat?settings.boat->floatDrag:settings.lateralDrag());
            wheelGrip(p,i==0,driven);
            integrate(p,i==0);
        }
        if(settings.boat&&settings.boat->clearanceLimit>0&&surface){
            // HeightR uses the area's linked water face when one exists.
            // 421a60 / 41c950 limit clearance before reading driver input.
            const V center=origin+body.position*scale;
            if(auto level=surface(center.x,center.z)){
                if(center.y>level->height+settings.boat->clearanceLimit*scale)
                    body.position.y=(level->height-origin.y)/scale+settings.boat->clearanceReset;
            }
        }
        controls.update({steering,throttle,simd_length(body.speed),simd_dot(body.speed,body.basis.columns[2]),
                         damageFraction,false,acceptsInput,false},settings.steeringNumerator,settings.independentSteering,
                         settings.steeringLimit,settings.tracks?-.5f:settings.reverseLimit,settings.fuelBeforeInput,settings.tracks.has_value(),settings.boat?settings.boat->count:0,!settings.boat||settings.boat->burnsFuel,settings.boat&&!settings.boat->propeller.empty());
        if(!settings.steeringFrames.empty()){
            const float phase=(1-std::clamp(controls.steering,-1.f,1.f))*.5f*float(settings.steeringFrames.size()-1);
            const size_t frame=size_t(phase);
            const auto& a=settings.steeringFrames[frame];
            const auto& b=settings.steeringFrames[std::min(frame+1,settings.steeringFrames.size()-1)];
            // Morph mixes every vertex by .9 after sampling adjacent frames.
            // These homogeneous coefficients give the same linear combination.
            const float blend=phase-float(frame);
            for(unsigned i=0;i<4;++i)steeringPose[i]=.1f*steeringPose[i]+.9f*(a[i]+(b[i]-a[i])*blend);
        }
        for(size_t i=0;i<settings.partCount();++i){
            if(settings.tracks){
                trackBumper(i);
                const float delta=float(controls.drive*.4)+(i?1.f:-1.f)*controls.steering*.1f;
                beltPhase[i]=std::remainder(beltPhase[i]+settings.tracks->textureDirection*delta,1.f);
            }else bumper(i);
        }
        for(size_t i=0;i<=settings.partCount();++i){
            const bool floating=settings.boat&&(i||settings.boat->waterHull);
            gather(parts[i],ground,floating&&waterRay?waterRay:ray,i==0);
        }
        publish();
    }
};
}
