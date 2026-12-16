// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Opt-in local map extension. These are authored movement parameters and
// baked vertex poses, independent of the retail soldier and vehicle solvers.
#include "binary.hpp"
#include "scene.hpp"
#include "terrain.hpp"
#include "jeep_live.hpp"
#include <functional>
namespace bf {
struct LocalWalker {
    struct Sample {int16_t x,y,z,nx,ny,nz;};
    struct Clip {size_t begin,count;};
    size_t instance=SIZE_MAX,vertices=0;
    std::string performance,caption="walker";
    std::vector<Sample> poses;
    Clip idle{},walk{},run{},low{};
    Bytes mask;
    unsigned side=0;
    V3 start{},root{},velocity{};
    float yaw=0,pitch=0,height=0,radius=0,slow=0,fast=0,stride=0,sprint=0;
    float phase=0,air=0,vertical=0,blend=0,pace=0,crouch=0,turn=0,clock=0,wake=0;
    bool occupied=false,down=false,inside=false,jumping=false,blocked=false;
    unsigned steps=0;
    bool sprintKey=false;
    float startup=0,impulse=0,jumpHeight=0;
    static constexpr float linkTime=2.65f;
    std::function<void(unsigned)> effect;
    static float approach(float v,float target,float step){
        return v+std::clamp(target-v,-step,step);
    }
    LocalWalker(Scene& scene,const Terrain& t,const Bytes& bytes) {
        Reader r{bytes};
        const auto version=r.u32();sprintKey=version==0x324b4c57;
        demand(sprintKey||version==0x314b4c57,"Unsupported walker data version");
        const auto object=canonical(r.string());
        for(size_t i=0;i<scene.instances.size();++i)if(canonical(scene.instances[i].object)==object){
            demand(instance==SIZE_MAX,"Duplicate walker placement");
            instance=i;
        }
        demand(instance<scene.instances.size(),"Walker placement missing");
        auto& model=scene.instances[instance];
        const auto& mesh=scene.meshes.at(model.mesh);
        vertices=r.count(65535);
        demand(!model.moving&&mesh.parts.size()==1&&vertices&&vertices==mesh.parts[0].vertices.size(),
               "Walker requires one matching surface");
        start=model.matrix.columns[3].xyz;
        height=r.f32();radius=r.f32();slow=r.f32();fast=r.f32();stride=r.f32();sprint=r.f32();
        demand(height>=2&&height<=150&&radius>=1&&radius<=height&&slow>0&&slow<fast&&fast<100&&
               stride>1&&sprint>1,"Invalid walker dimensions");
        jumpHeight=sprintKey?r.f32():height*.18f;
        demand(jumpHeight>0&&jumpHeight<=height,"Invalid walker jump height");
        side=r.count(8192);demand(side>=128,"Invalid walker clearance grid");
        r.need(size_t(side)*side);
        mask.assign(bytes.begin()+r.p,bytes.begin()+r.p+size_t(side)*side);
        r.skip(mask.size());
        auto clip=[&](){
            const auto frames=r.count(240);
            demand(frames>0,"Empty walker animation");
            Clip c{poses.size(),frames};
            size_t n=vertices*frames,amount=n*sizeof(Sample);
            demand((poses.size()+n)*sizeof(Sample)<=96*1024*1024,"Walker animation too large");
            r.need(amount);poses.resize(poses.size()+n);
            std::memcpy(poses.data()+c.begin,bytes.data()+r.p,amount);r.skip(amount);
            return c;
        };
        idle=clip();walk=clip();run=clip();low=clip();
        if(r.p<bytes.size()){
            auto label=r.string();
            demand(label.size()>0&&label.size()<=30&&std::all_of(label.begin(),label.end(),
                   [](unsigned char c){return c>=32&&c<127;}),"Invalid walker name");
            caption=label;
        }
        demand(r.p==bytes.size(),"Walker data trailing bytes");
        performance=t.prefix+"/openbf42/walker.ssc";
        reset(scene);
    }
    void reset(Scene& scene) {
        auto& m=scene.instances[instance];
        root=start;velocity={};yaw=std::atan2(-m.matrix.columns[2].x,-m.matrix.columns[2].z);
        pitch=-.15f;phase=air=vertical=blend=pace=crouch=turn=clock=wake=0;
        down=inside=jumping=blocked=occupied=false;steps=0;startup=impulse=0;
        ++m.poseRevision;
    }
    V3 forward(float a)const{return {std::sin(a),0,std::cos(a)};}
    V3 right()const{return {std::cos(yaw),0,-std::sin(yaw)};}
    float clearance(V3 p,const Terrain& t)const{
        if(p.x<0||p.z<0||p.x>=t.worldSize||p.z>=t.worldSize)return 0;
        auto x=std::min(side-1,unsigned(p.x*side/t.worldSize));
        auto z=std::min(side-1,unsigned(p.z*side/t.worldSize));
        return float(mask[size_t(z)*side+x])*.25f;
    }
    bool nearby(const SoldierPreview& s)const {
        if(occupied||s.seated()||s.dead()||s.removed())return false;
        V3 d=s.state().object.worldPosition()-root;
        return std::abs(d.y)<height*.25f&&simd_length(d.xz)<=radius+9.f;
    }
    void moveRider(SoldierPreview& s,V3 p)const {
        auto transform=s.state().object.worldTransform();
        transform.columns[3].xyz=p;
        s.relocateLiving(transform);s.resetServerVehicleExitPhysics();s.setPhysicsAwake();
    }
    void sound(unsigned i){if(effect)effect(i);}
    bool leave(SoldierPreview& s,const Terrain& t){
        if(air>0||vertical>0)return false;
        for(float angle:{1.57f,-1.57f,0.f,3.14f,.78f,-.78f,2.35f,-2.35f}){
            V3 p=root+forward(yaw+angle)*(radius+2.7f);
            p.y=t.heightAt(p.x,p.z);
            if(clearance(p,t)<1.2f||p.y<=t.waterLevelAt(p)+.35f||std::abs(p.y-root.y)>2.5f)continue;
            p.y+=1.05f;moveRider(s,p);occupied=false;inside=false;velocity={};vertical=0;
            wake=blend=pace=crouch=turn=0;
            sound(1);return true;
        }
        return false;
    }
    // Called once per hosted 30 Hz input sample, before the on-foot action
    // dispatcher. A consumed Use edge must never reach a nearby second vehicle.
    void sample(Scene& scene,const Terrain& t,SoldierPreview& s,JeepLiveInput& input){
        const bool pressed=input.use&&!down&&!input.cancelPilotUse;
        down=input.use;
        if(s.seated()||s.dead()||s.removed()){
            if(occupied){occupied=false;air=vertical=0;velocity={};++scene.instances[instance].poseRevision;}
            return;
        }
        if(!occupied){
            if(!pressed||!nearby(s))return;
            occupied=true;inside=sprintKey;velocity={};pitch=sprintKey?-.325f:-.18f;
            startup=sprintKey?linkTime:0.f;clock=phase=impulse=0;jumping=false;sound(0);
        }else if(pressed&&leave(s,t)){
            input={};++scene.instances[instance].poseRevision;return;
        }
        const auto controls=input.cancelPilotUse?SoldierPreviewInput{}:input.soldier;
        input={};input.cancelPilotUse=true;
        constexpr float dt=1.f/30;
        clock+=dt;
        if(startup>0){
            const float was=startup;
            startup=std::max(0.f,startup-dt);
            if(was>1.55f&&startup<=1.55f)sound(5);
            if(was>.48f&&startup<=.48f)sound(6);
        }
        impulse*=.77f;
        yaw=std::remainder(yaw+std::clamp(controls.mouseX,-24.f,24.f)*.01745329252f,6.2831853f);
        pitch=std::clamp(pitch-std::clamp(controls.mouseY,-24.f,24.f)*.01745329252f,-1.16f,.95f);
        V3 dir=forward(yaw)*controls.forward+right()*controls.strafe;
        if(startup>0)dir={};
        dir/=std::max(1.f,simd_length(dir));
        const float targetSpeed=controls.crouch?slow*.48f:(controls.walk==sprintKey?fast:slow);
        const V3 dv=dir*targetSpeed-velocity;
        const float accel=fast*dt*(air>.01f?1.4f:sprintKey?2.85f:4.5f);
        velocity+=dv*std::min(1.f,accel/std::max(.0001f,simd_length(dv)));
        V3 was=root;blocked=false;
        for(int k:{0,2}){
            if(std::abs(velocity[k])<.0001f)continue;
            V3 p=root;p[k]+=velocity[k]*dt;
            const auto ground=t.heightAt(p.x,p.z);
            const float room=clearance(p,t);
            // Keep the upper body back from walls on avenues. A narrower
            // clearance is allowed while leaving a confined starting bay.
            const float margin=std::min(radius*1.42f,radius+simd_length((root-start).xz)*.12f);
            if((room>=margin||room>clearance(root,t))&&ground>t.waterLevelAt(p)+.25f&&
               std::abs(ground+.105f-root.y)<1.25f){
                root=p;root.y=ground+.105f;
            }else {velocity[k]=0;blocked=true;}
        }
        const float travel=simd_length((root-was).xz);
        if(startup==0&&controls.jump&&!jumping&&air<=0&&!controls.crouch){vertical=std::sqrt(2.f*32.f*jumpHeight)+(sprintKey?16.f*dt:0.f);sound(3);}
        jumping=controls.jump;
        if(air>0||vertical>0){
            vertical-=32.f*dt;air+=vertical*dt;
            if(air<=0){air=vertical=0;impulse=1.25f;sound(3);}
        }
        float speed=travel/dt;
        blend=approach(blend,std::min(1.f,speed/slow),dt*4);
        pace=approach(pace,std::clamp((speed-slow)/(fast-slow),0.f,1.f),dt*3);
        crouch=approach(crouch,controls.crouch?1.f:0.f,dt*3.2f);
        wake=approach(wake,1.f,dt*2.25f);
        const float before=phase;
        const float ahead=simd_dot(velocity,forward(yaw));
        const float lateral=simd_dot(velocity,right());
        const bool reverse=ahead<-.15f;
        float aim=speed>.2f?std::atan2(reverse?-lateral:lateral,std::abs(ahead)):0;
        turn=approach(turn,aim,dt*5.f);
        phase+=travel*(reverse?-1.f:1.f)/(stride+(sprint-stride)*pace);
        if(air==0&&std::floor(before*2)!=std::floor(phase*2)){sound(steps%2?4:2);++steps;impulse=.36f+.44f*pace;}
        phase-=std::floor(phase);
        V3 rider=root;rider.y+=height*.47f+air;
        moveRider(s,rider);
        ++scene.instances[instance].poseRevision;
    }
    M4 matrix()const{
        float a=yaw+turn;
        M4 out=matrix_identity_float4x4;
        out.columns[0].xyz=V3{-std::cos(a),0,std::sin(a)};
        out.columns[2].xyz=-forward(a);
        out.columns[3].xyz=root+V3{0,air,0};
        return out;
    }
    M4 camera(const Terrain& t)const {
        const float angle=phase*6.2831853f;
        const float weight=inside&&sprintKey?blend:0;
        const float tilt=pitch-.018f*impulse+.009f*weight*std::sin(angle*2);
        V3 f=forward(yaw)*std::cos(tilt)+V3{0,std::sin(tilt),0};
        float stand=.835f-.067f*pace*blend-.13f*crouch;
        if(sprintKey)stand=.89f-.066f*pace*blend-.157f*crouch;
        V3 eye=root+V3{0,air+height*stand,0}+forward(yaw)*(height*.128f);
        if(inside&&sprintKey){
            eye+=right()*(.56f*weight*std::sin(angle));
            eye.y-=.56f*impulse+height*.15f*std::max(0.f,startup/linkTime);
        }
        if(!inside){
            V3 center=root+V3{0,air+height*((sprintKey?.465f:.59f)-.15f*crouch),0};
            eye=center;
            // Pull in on narrow blocks. Do not push the camera through the
            // gantry or an adjacent tower when the pilot turns in place.
            for(float distance=1;distance<height*(sprintKey?1.31f:1.7f);distance+=1.f){
                V3 here=center-f*distance;
                if(clearance(here,t)<.75f||here.y<t.heightAt(here.x,here.z)+1.5f)break;
                eye=here;
            }
            if(simd_length(eye-center)<height*.57f)
                eye=root+V3{0,air+height*stand,0}+forward(yaw)*(height*.13f);
        }else eye.y+=(sprintKey?.54f+.51f*pace:.26f)*blend*std::sin(angle*2);
        M4 m=matrix_identity_float4x4;
        const auto bank=.013f*weight*std::sin(angle);
        m.columns[0].xyz=right()*std::cos(bank)+simd_cross(f,right())*std::sin(bank);
        m.columns[1].xyz=simd_cross(f,m.columns[0].xyz);
        m.columns[2].xyz=f;m.columns[3].xyz=eye;
        return m;
    }
    bool hideBody(const Terrain& t)const{
        return occupied&&(inside||simd_length((camera(t).columns[3].xyz-root).xz)<height*.22f);
    }
    void animate(MeshPart& part)const {
        if(wake==0)return;
        auto fetch=[&](Clip clip,float t,size_t i,bool normal){
            float frame=(t-std::floor(t))*clip.count;
            unsigned j=unsigned(frame)%clip.count;
            auto point=[&](size_t k){
                const auto& p=poses[clip.begin+k*vertices+i];
                return normal?V3{float(p.nx),float(p.ny),float(p.nz)}/32767.f:
                    V3{float(p.x),float(p.y),float(p.z)}/256.f;
            };
            return simd_mix(point(j),point((j+1)%clip.count),frame-std::floor(frame));
        };
        for(size_t i=0;i<part.vertices.size();i++){
            auto& v=part.vertices[i];
            float leg=std::clamp((.52f-v.position.y/height)*4.f,0.f,1.f);
            for(bool normal:{false,true}){
                auto rest=fetch(idle,clock*.4f,i,normal);
                auto active=simd_mix(fetch(walk,phase,i,normal),fetch(run,phase+.16f,i,normal),pace);
                auto value=simd_mix(rest,active,blend);
                // Retain the walking legs under the low upper-body stance.
                value=simd_mix(value,fetch(low,phase,i,normal),crouch*(1.f-blend*leg));
                if(normal){
                    auto n=simd_mix(v.normal,value,wake);
                    if(simd_length_squared(n)>.00001f)v.normal=simd_normalize(n);
                }else v.position=simd_mix(v.position,value,wake);
            }
        }
    }
};
}
