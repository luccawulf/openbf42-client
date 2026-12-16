// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_seat.hpp"
#include "frame_share.hpp"
#include "vehicle_turret.hpp"
#include "console_reused_float.hpp"
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
float cameraDot(V3 a,V3 b){return std::fma(a.z,b.z,std::fma(a.x,b.x,a.y*b.y));}
V3 cameraCross(V3 a,V3 b){return V3{std::fma(a.y,b.z,-float(a.z*b.y)),std::fma(a.z,b.x,-float(a.x*b.z)),std::fma(a.x,b.y,-float(a.y*b.x))};}
V3 cameraUnit(V3 v){
    float square=cameraDot(v,v);
    if(std::fabs(float(square-1))<0x1p-23f)return v;
    if(std::fabs(square)<0x1p-23f)return V3{0,0,0};
    return v*float(1.f/float(std::sqrt(double(square))));
}
// Inlined original look-at construction, including its partial-basis return
// for a vertical direction. viewTrace assigns position even on that branch.
M4 cameraLookAt(V3 eye,V3 target,bool tracePosition=false,V3 up={0,1,0}){
    M4 m=matrix_identity_float4x4;V3 forward=target-eye;
    float length=float(std::sqrt(double(cameraDot(forward,forward))));
    if(length>=0x1p-23f){
        forward*=float(1.f/length);m.columns[2].xyz=forward;
        float d=cameraDot(forward,up);
        if(std::fabs(float(d-1))>=0x1p-23f&&std::fabs(float(d+1))>=0x1p-23f){
            V3 right=cameraUnit(cameraCross(up,forward));up=cameraUnit(cameraCross(forward,right));
            m.columns[0].xyz=right;m.columns[1].xyz=up;m.columns[3].xyz=eye;
        }
    }
    if(tracePosition)m.columns[3].xyz=eye;
    return m;
}
}
VehicleViewSettings VehicleViewSettings::load(const std::string& land,const std::string& video,bool aircraft) {
    VehicleViewSettings result{};unsigned found=0;
    const std::string sensitivity=aircraft?"game.setairmousesensitivity":"game.setlandseamousesensitivity",invert=aircraft?"game.setairmouseinvert":"game.setlandseamouseinvert";
    for(const auto& script:{land,video}) {
        std::istringstream lines(script);std::string line;bool block=false;
        while(std::getline(lines,line)) {
            std::istringstream in(line);std::string key,extra;in>>key;key=canonical(key);
            if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}if(block)continue;
            if(key==sensitivity||key==invert||key=="renderer.fieldofview") {
                float value;demand(bool(in>>value)&&!(in>>extra)&&std::isfinite(value),"Invalid retail vehicle view setting");
                if(key==sensitivity){demand(value>=0,"Negative mouse sensitivity");result.mouseSensitivity=value;found|=1;}
                else if(key=="renderer.fieldofview"){demand(value>0&&value<3.1415927f,"Invalid retail field of view");result.fieldOfView=value;found|=2;}
                else {demand(value==0||value==1,"Invalid mouse inversion");result.invert=value!=0;found|=4;}
            }
        }
    }
    demand(found==7,"Missing installed vehicle view settings");return result;
}

VehicleSeatCamera::VehicleSeatCamera(const VehicleNode& n):rotation(AircraftRotation::load(n)),
    toggleMouseLook(n.properties.count("togglemouselook")&&n.scalar("togglemouselook")!=0) {
    rotation.publish();
    if(n.properties.count("cvmexterntrace"))allowExternTrace=n.scalar("cvmexterntrace")!=0;
    if(n.properties.count("outsidehudoffset"))outsideHudOffset=n.vector("outsidehudoffset");
    const char* permission[]={"cvminside","cvmchase","cvmfrontchase","cvmflyby"};
    for(unsigned i=0;i<4;++i)if(n.properties.count(permission[i]))allowed[i]=n.scalar(permission[i])!=0;
    const char* keys[]={"setinputtoyaw","setinputtopitch","setinputtoroll"};
    for(unsigned i=0;i<3;++i) {
        // M3A1's passenger camera binds MenuSelect3 to its disabled pitch
        // axis. RotationalBundle::handleUpdate 0x190f90 skips that axis before
        // angle calculation, so unused bindings must not reject the camera.
        if(rotation.axes[i].maxSpeed==0)continue;
        auto binding=n.properties.find(keys[i]);
        if(binding==n.properties.end())continue;
        try{bindings[i]=VehicleTurretInput::channel(binding->second);}
        catch(const std::exception& e){throw std::runtime_error(n.source+":"+std::to_string(n.sourceLine)+": "+n.name+"."+keys[i]+": "+e.what());}
    }
}
bool VehicleSeatCamera::input(const VehicleTurretInput& input,bool freeLook,bool critical,bool use,bool action) {
    // 0x16370c..84: temporary view suppresses input; either enabled Use or
    // Action (> .5, sampled by the caller) resets it but still returns.
    if(temporaryTime!=-1){if(use||action)resetTemporaryTransformation();return false;}
    if(toggleMouseLook&&!freeLook){
        const auto before=rotation.angles();sampled={0,0,0};
        for(auto& axis:rotation.axes){axis.speed=0;axis.angle*=.75f;}
        // 0x1637cc..0x16389c leaves excess memory intact and calls setState
        // only when an angle changed. The subsequent normal update still runs.
        if(simd::any(before!=rotation.angles())){rotation.publish();return true;}
        return false;
    }
    for(unsigned i=0;i<3;++i){
        if(rotation.axes[i].maxSpeed==0){sampled[i]=0;continue;}
        const float value=input.value(bindings[i]);demand(std::isfinite(value),"Invalid camera input");
        sampled[i]=critical?float(.2*double(value)):value;
    }
    return false;
}
bool VehicleSeatCamera::normalUpdate(float dt,unsigned flags,std::optional<V3> rootVelocity,bool parented){
    demand(std::isfinite(dt)&&dt>=0,"Invalid camera normal update");
    if(flags&4)return false;
    updateTemporary(dt,flags);
    if(!parented)return false;
    rotation.update(sampled,dt,rootVelocity);return rotation.changed;
}
void VehicleSeatCamera::update(float x,float y,bool freeLook) {
    VehicleTurretInput controls;controls.lookX=x;controls.lookY=y;
    input(controls,freeLook);normalUpdate(1.f/30,0,{});
}
void VehicleSeatCamera::selectView(VehicleCameraCommand command,bool allowExternal,bool allowOutsideHud){
    // GameClient::predictPlayerTriggers 0x403a24. C inserts outside-HUD mode
    // only when an offset exists; direct F9 toggles even a zero offset.
    if(!allowExternal)return;
    if(command==VehicleCameraCommand::Cockpit){
        if(!allowed[0])return;
        outside=allowOutsideHud&&firstPerson()?!outside:false;mode=VehicleCameraMode::Cockpit;return;
    }
    if(command==VehicleCameraCommand::Cycle){
        if(firstPerson()&&allowOutsideHud&&!outside&&simd::any(outsideHudOffset!=V3{0,0,0})){if(allowed[0])outside=true;return;}
        const VehicleCameraMode modes[]={VehicleCameraMode::Cockpit,VehicleCameraMode::Chase,VehicleCameraMode::Front,VehicleCameraMode::Flyby};
        unsigned index=mode==VehicleCameraMode::Cockpit?0:unsigned(mode)-11;
        for(unsigned n=0;n<4;++n){index=(index+1)%4;if(allowed[index]){mode=modes[index];if(index==0)outside=false;break;}}
        return;
    }
    unsigned index=command==VehicleCameraCommand::Chase?1:command==VehicleCameraCommand::Front?2:3;
    if(!allowed[index])return;
    mode=command==VehicleCameraCommand::Chase?VehicleCameraMode::Chase:
        command==VehicleCameraCommand::Front?VehicleCameraMode::Front:VehicleCameraMode::Flyby;
    // setViewMode writes +0x270 only for mode3; the flag survives external modes.
}
bool VehicleSeatCamera::beginScoutView(const M4& world){
    // GameServer copies the external matrix before setViewMode's permission
    // and nonzero-origin guards. Every successful switch resets the look point.
    externCamera=world;
    if(mode!=VehicleCameraMode::Target)beforeScout=mode;
    if(!allowExternTrace||simd::all(world.columns[3].xyz==V3{0,0,0}))return false;
    for(unsigned i=0;i<3;++i)history.targetLook[i]=world.columns[3][i]+float(world.columns[2][i]*20.f);
    mode=VehicleCameraMode::Target;return true;
}
void VehicleSeatCamera::endScoutView(){
    mode=beforeScout;if(firstPerson())outside=false;externCamera=matrix_identity_float4x4;
}
void VehicleSeatCamera::setTemporaryTransformation(const M4& world,float delay){
    demand(std::isfinite(delay),"Invalid temporary camera delay");
    // 0x16776c: nested assignments retain the first external matrix and keep
    // the longer remaining duration, while replacing the requested pose.
    if(temporaryTime==-1) savedExternCamera=externCamera;
    beginScoutView(world);
    temporaryTime=std::max(temporaryTime,delay);
}
void VehicleSeatCamera::resetTemporaryTransformation(){
    // 0x1678e0 restores the external matrix and requests mode3, not the
    // preceding chase/scout view. CVMInside can reject that request.
    externCamera=savedExternCamera;
    if(allowed[0]){mode=VehicleCameraMode::Cockpit;outside=false;}
    temporaryTime=-1;
}
void VehicleSeatCamera::updateTemporary(float dt,unsigned flags){
    demand(std::isfinite(dt)&&dt>=0,"Invalid temporary camera update");
    // Camera::handleUpdate0x163ad8 skips flag4 and ticks before base update.
    if(!(flags&4)&&temporaryTime!=-1){
        temporaryTime-=dt;
        if(temporaryTime<=0)resetTemporaryTransformation();
    }
}
void VehicleSeatCamera::resetView(){
    if(temporaryTime!=-1)resetTemporaryTransformation();
    mode=VehicleCameraMode::Cockpit;outside=false;
    externCamera=matrix_identity_float4x4;
    history.reset();
    // Original resetCameraView/resetTempCamera preserve RotationalBundle angles.
}
M4 VehicleSeatCamera::relative() const {
    // RotationalBundle::setState 0x191eb8..0x192dc4. This is +pivot,
    // followed by rotation and the authored bundle-child transform; no -pivot.
    return rotation.transformation();
}
M4 VehicleSeatCamera::applyViewOffset(M4 world) const {
    // Camera::getTransformation 0x164ecc..0x165578 begins with identity,
    // adds OutsideHudOffset locally, then multiplies the camera world pose.
    // Composing the parent first preserves the original float operation order.
    return outside?originalMatrixMultiply(placementTransform(outsideHudOffset,V3{0,0,0}),world):world;
}
M4 VehicleSeatCamera::applyViewOffset(M4 world,M4 shake) const {
    // Mode3 copies soldier shake first, then adds F9 offset to its translation.
    // The offset is not rotated by the shake (0x1647fc..0x164834).
    if(outside)shake.columns[3].xyz+=outsideHudOffset;
    return originalMatrixMultiply(shake,world);
}
M4 VehicleSeatCamera::transformation(float dt,M4 cameraWorld,M4 rootWorld,V3 velocity,
    float radius,float waterLevel,const std::function<float(float,float)>& terrainHeight,std::optional<M4> localShake,std::optional<V3> tracedPosition){
    const auto cockpit=localShake?applyViewOffset(cameraWorld,*localShake):applyViewOffset(cameraWorld);
    return history.transformation(mode,dt,cameraWorld,cockpit,rootWorld,rootWorld,velocity,radius,waterLevel,
        terrainHeight,externCamera,tracedPosition);
}
void VehicleCameraFrameHistory::reset(){
    lastRenderedMode=VehicleCameraMode::Cockpit;
    previousDelta=matrix_identity_float4x4;trace.clear();ready=false;
}
M4 VehicleCameraFrameHistory::transformation(VehicleCameraMode mode,float dt,M4 cameraWorld,M4 cockpit,M4 parentWorld,
    M4 rootWorld,V3 velocity,float radius,float waterLevel,const std::function<float(float,float)>& terrainHeight,
    M4 externCamera,std::optional<V3> tracedPosition){
    demand(std::isfinite(dt)&&dt>=0&&std::isfinite(radius)&&radius>=0,"Invalid vehicle camera frame");
    M4 result;
    if(dt==0){
        for(unsigned c=0;c<4;++c)result.columns[c]=previousDelta.columns[c]+cameraWorld.columns[c];
    }else{
        traceTime+=dt;
        if(mode==VehicleCameraMode::Cockpit)result=cockpit;
        else if(mode==VehicleCameraMode::Trace){
            const V3 eye=cameraWorld.columns[3].xyz,forward=parentWorld.columns[2].xyz;
            targetLook+=eye-lastTraceEye;
            if(tracedPosition&&simd_length(*tracedPosition-eye)>2.f)
                targetLook+=(*tracedPosition-targetLook)*frameBlend(.2f);
            else{
                const V3 target=eye+forward*20.f;
                if(double(std::fabs(cameraDot(forward,cameraUnit(targetLook-eye))))>.9)targetLook=target;
                else targetLook+=(target-targetLook)*frameBlend(.1f);
            }
            result=cameraLookAt(eye,targetLook,false,parentWorld.columns[1].xyz);
            lastTraceEye=result.columns[3].xyz;
        }
        else if(mode==VehicleCameraMode::Target){
            V3 target;
            if(tracedPosition)target=*tracedPosition;
            else for(unsigned a=0;a<3;++a)target[a]=externCamera.columns[3][a]+float(externCamera.columns[2][a]*20.f);
            for(unsigned a=0;a<3;++a)targetLook[a]=targetLook[a]+float(float(target[a]-targetLook[a])*frameBlend(.1f));
            result=cameraLookAt(externCamera.columns[3].xyz,targetLook,false,externCamera.columns[1].xyz);
        }else if(mode==VehicleCameraMode::Chase||mode==VehicleCameraMode::Front){
            demand(bool(terrainHeight),"External vehicle camera needs original terrain height");
            const float distance=radius*1.2f;
            const bool front=mode==VehicleCameraMode::Front;
            V3 old=previousDelta.columns[3].xyz,delta;
            // 0x165608..0x165af4: separate fmuls/fadds/fsubs, no contraction.
            for(unsigned a=0;a<3;++a){
                float forward=(front?rootWorld.columns[2][a]:-rootWorld.columns[2][a])*distance;
                float up=float(rootWorld.columns[1][a]*distance)*.3f;
                delta[a]=float(forward+up)-old[a];
                float speed=velocity[a]*.6f;delta[a]=front?delta[a]+speed:delta[a]-speed;
            }
            float blend=1.f-float(std::exp(double(float(-2.f*dt))));
            V3 eye;
            for(unsigned a=0;a<3;++a)eye[a]=float(old[a]+float(delta[a]*blend))+cameraWorld.columns[3][a];
            eye.y=std::max(eye.y,float(1.f+terrainHeight(eye.x,eye.z)));
            result=cameraLookAt(eye,cameraWorld.columns[3].xyz);
        }else{
            // 0x165d0c..0x165e84. The constructor's retained field is8.0f;
            // writeFrame's period is 60.0f*8.0f, not a guessed short flyby.
            if(lastRenderedMode!=VehicleCameraMode::Flyby)trace.clear();
            const float distance=radius*1.2f,factor=.4f*8.f;
            V3 point;
            for(unsigned a=0;a<3;++a){
                float offset=float(rootWorld.columns[2][a]*distance)+float(velocity[a]*.3f);
                point[a]=cameraWorld.columns[3][a]+float(offset*factor);
            }
            point.y=std::max(point.y,float(1.0+double(waterLevel)));
            if(trace.empty()||float(60.f*8.f+trace.front().time)<=traceTime)trace.push_back({point,traceTime});
            // readFrame discards the oldest only when NEXT timestamp < now.
            while(trace.size()>1&&trace[1].time<traceTime)trace.erase(trace.begin());
            V3 eye=trace.front().point;
            if(trace.size()>1){
                float f=std::max(0.f,float(traceTime-trace[0].time)/float(trace[1].time-trace[0].time));
                for(unsigned a=0;a<3;++a)eye[a]=float(trace[1].point[a]*f)+float(trace[0].point[a]*float(1.f-f));
            }
            result=cameraLookAt(eye,cameraWorld.columns[3].xyz,true);
        }
        for(unsigned c=0;c<4;++c)previousDelta.columns[c]=result.columns[c]-cameraWorld.columns[c];
        lastRenderedMode=mode;
        ready=true;
    }
    // Final flyby floor correction also runs on zero-dt reads and occurs AFTER
    // the stored delta update (0x166ba4..0x166da8).
    if(mode==VehicleCameraMode::Flyby){
        demand(bool(terrainHeight),"Flyby camera needs original terrain height/normal query");
        V3 eye=result.columns[3].xyz;float floor=.5f+terrainHeight(eye.x,eye.z);
        if(eye.y<floor){eye.y=floor;result=cameraLookAt(eye,cameraWorld.columns[3].xyz);}
    }
    return result;
}
VehicleExit VehicleExit::load(const VehicleNode& n) {
    // PlayerControlObjectTemplate0x15911c..159158 initializes both vectors
    // to zero. A rejected setter must not manufacture a partial position.
    VehicleExit e{};
    if(const auto found=n.properties.find("setsoldierexitlocation");found!=n.properties.end()){
        auto text=found->second;std::replace(text.begin(),text.end(),'/',' ');
        std::istringstream in(text);std::string extra;
        float x,y,z,a,b,c;demand(bool(in>>x>>y>>z>>a>>b>>c)&&!(in>>extra),"Invalid vehicle exit transform");
        e.position={x,y,z};e.rotation={a,b,c};
    }
    e.restricted=n.properties.count("hasrestrictedexit")&&n.scalar("hasrestrictedexit")==1;
    e.speedModifier=n.properties.count("exitspeedmod")?n.scalar("exitspeedmod"):1;
    if(auto found=n.properties.find("altsoldierexitposition");found!=n.properties.end()){
        const auto offset=originalConsoleReusedFloatComponents<3>(found->second,"altSoldierExitPosition");
        e.alternatePosition={offset[0],offset[1],offset[2]};
    }
    return e;
}
std::optional<M4> VehicleExit::resolve(M4 owner,const std::function<bool(V3,V3)>& blocked) const {
    auto exit=[&](V3 p){return originalMatrixMultiply(placementTransform(p,rotation),owner);};
    if(!restricted)return exit(position);
    demand(bool(blocked),"Restricted exit requires world line query");
    auto probe=position;probe.y=float(double(probe.y)+.5);
    if(!blocked(owner.columns[3].xyz,exit(probe).columns[3].xyz))return exit(position);
    probe.x=-probe.x;
    if(blocked(owner.columns[3].xyz,exit(probe).columns[3].xyz))return {};
    // 0x156244..0x1562a4 seeds an all-zero PCO offset from the mirrored
    // probe but still tests that probe when the PCO already has an offset.
    // PCO::exit 0x156e74..0x156ec8 consumes the cached local offset.
    return exit(simd::any(alternatePosition!=V3{0,0,0})?alternatePosition:probe);
}
std::optional<float> vehicleOccupiedEntryDistance(V3 player,V3 entry,float radius,float search) {
    auto d=entry-player;
    const float squared=std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
    const float distance=float(std::sqrt(double(squared)));
    if(!std::isfinite(distance)||distance>=radius||distance>search*search)return {};
    return distance;
}
std::optional<float> vehicleEntryDistance(V3 player,V3 entry,float radius,float search) {
    auto d=entry-player;float squared=std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
    float distance=float(std::sqrt(double(squared)));
    if(!std::isfinite(distance))return {};
    // BFfindEntryPoint0x15aec4..0x15af2c truncates the linear distance,
    // checks the authored entry radius, then compares with search squared.
    // The spatial query finds the vehicle root and expands its descendants;
    // its radius is NOT an additional per-entry distance limit.
    distance=float(int(distance*100))/100;
    if(distance>=radius||distance>search*search)return {};
    return distance;
}
}
