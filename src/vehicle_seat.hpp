// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aircraft_controls.hpp"
#include "vehicle_turret.hpp"
#include "collision_transform.hpp"
#include <functional>
namespace bf {
struct ObjectNode;
// BFSoldier +0x5b0 is a notification shortcut, NOT permission to pass through
// the vehicle. ObjectManager uses a float clock and dispatches at deadline <= now.
struct VehicleExitCollisionWindow {
    const ObjectNode* vehicle=nullptr;
    float time=0,deadline=0;
    // setExitedFromVehicle 0xda304 loads 2.0f from 0x8efec0.
    void remember(const ObjectNode& n){vehicle=&n;deadline=time+2.f;}
    void advance(float dt){time+=dt;if(vehicle&&deadline<=time)vehicle=nullptr;}
    bool matches(const ObjectNode& n) const{return vehicle==&n;}
};
struct VehicleViewSettings {
    float mouseSensitivity,fieldOfView;
    bool invert;
    static VehicleViewSettings load(const std::string& landControls,const std::string& videoDefault,bool aircraft=false);
};
// Installed Air/Common controls: F9/F10/F11/F12 and C, respectively.
enum class VehicleCameraCommand {Cockpit,Chase,Front,Flyby,Cycle};
enum class VehicleCameraMode {Cockpit=3,Chase=12,Front=13,Flyby=14,Trace=16,Target=17};
struct VehicleCameraFrameHistory {
    VehicleCameraMode lastRenderedMode=VehicleCameraMode::Cockpit;
    M4 previousDelta=matrix_identity_float4x4;
    float traceTime=0;
    bool ready=false;
    V3 targetLook={0,0,0},lastTraceEye={0,0,0};
    struct TraceFrame {V3 point;float time;};
    std::vector<TraceFrame> trace;
    void reset();
    M4 transformation(VehicleCameraMode,float dt,M4 cameraWorld,M4 cockpit,M4 parentWorld,M4 rootWorld,
        V3 velocity,float radius,float waterLevel,const std::function<float(float,float)>& terrainHeight,
        M4 external,std::optional<V3> target);
};
// Camera RotationalBundle branches: Willy look and Corsair gated free look.
class VehicleSeatCamera {
    AircraftRotation rotation;
    V3 sampled={0,0,0};
    bool toggleMouseLook;
    V3 outsideHudOffset={0,0,0};
    bool outside=false,allowExternTrace=false;
    M4 externCamera=matrix_identity_float4x4;
    M4 savedExternCamera=matrix_identity_float4x4;
    float temporaryTime=-1;
    void resetTemporaryTransformation();
    VehicleCameraFrameHistory history;
    uint64_t traceObject=0;
    VehicleCameraMode beforeScout=VehicleCameraMode::Cockpit;
    VehicleCameraMode mode=VehicleCameraMode::Cockpit;
    std::array<bool,4> allowed={true,true,true,true};
    std::array<unsigned,3> bindings{55,55,55};
public:
    float savedVehicleFov=1;
    std::optional<float> enclosingPcoFov;
    explicit VehicleSeatCamera(const VehicleNode&);
    // Camera::handlePlayerInput only samples, except the immediate .75 return
    // to center. Use/Action cancel a temporary view without sampling that call.
    bool input(const VehicleTurretInput&,bool freeLook=false,bool critical=false,bool use=false,bool action=false);
    // The normal object phase runs once, whether occupied or empty. Flag4 skips
    // timer AND base rotation; an unparented Camera skips base rotation only.
    bool normalUpdate(float dt,unsigned flags,std::optional<V3> rootVelocity,bool parented=true);
    // Isolated component convenience. Live managers use input/normalUpdate.
    void update(float x,float y,bool freeLook=false);
    bool togglesMouseLook()const{return toggleMouseLook;}
    // Original CVMInside/CVMChase/CVMFrontChase/CVMFlyBy template permissions;
    // server policies are supplied separately. CVMExternTrace gates scout mode17.
    void selectView(VehicleCameraCommand,bool allowExternal=true,bool allowOutsideHud=true);
    void toggleOutsideHud(){selectView(VehicleCameraCommand::Cockpit);}
    void resetView();
    bool beginScoutView(const M4&);
    void endScoutView();
    // Camera::setTemporaryTransformation and its normal handleUpdate clock.
    // Assignment requests authored external-trace mode; timer advancement is
    // separate from player input and rendered-frame transformation reads.
    void setTemporaryTransformation(const M4&,float delay);
    void updateTemporary(float dt,unsigned flags=0);
    float temporaryTimeRemaining() const{return temporaryTime;}
    void setTraceObject(uint64_t value){traceObject=value;}
    uint64_t tracedObject() const{return traceObject;}
    bool usesOutsideHud() const{return outside;}
    VehicleCameraMode viewMode() const{return mode;}
    bool firstPerson() const{return mode==VehicleCameraMode::Cockpit;}
    M4 relative() const;
    M4 applyViewOffset(M4 cameraWorld) const;
    M4 applyViewOffset(M4 cameraWorld,M4 localShake) const;
    bool hasTransformation() const{return history.ready;}
    // Camera::getTransformation. Advance ONCE per rendered frame with the
    // original render dt. Subsequent reads use dt=0 and the cached matrix
    // difference plus current camera world pose; they never advance lag/trace.
    // Call with dt>0 once after entry/reset before requesting a zero-dt view.
    // rootRadius is Object::getBoundingRadius over the retained object graph.
    M4 transformation(float dt,M4 cameraWorld,M4 rootWorld,V3 rootVelocity,
        float rootRadius,float waterLevel,const std::function<float(float,float)>& terrainHeight,
        std::optional<M4> localShake={},std::optional<V3> tracedPosition={});
};
struct VehicleExit {
    V3 position,rotation;
    bool restricted;
    float speedModifier=1; // Normal Use exit only, after resetPhysics.
    V3 alternatePosition={0,0,0};
    static VehicleExit load(const VehicleNode&);
    // Original probe starts at owner origin and adds .5 to local exit Y.
    // The fallback obstruction probe always mirrors X. An authored alternate
    // overrides the final dismount offset, including its height.
    std::optional<M4> resolve(M4 owner,const std::function<bool(V3,V3)>& blocked) const;
};
// BFfindEntryPoint's admitted nearby-candidate branch: centimetre-truncated
// linear distance, strict authored radius and <= searchRadius squared. The
// caller owns root spatial-query/child expansion, not a per-entry search cap.
std::optional<float> vehicleEntryDistance(V3 player,V3 entry,float radius,float searchRadius=3);
// Occupied fallback 15b144..15b1b8 keeps raw float distance (no centimetre
// truncation). Its winner is separate and is consulted only without an empty seat.
std::optional<float> vehicleOccupiedEntryDistance(V3 player,V3 entry,float radius,float searchRadius=3);
}
