// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_physics.hpp"
namespace bf {
struct VehicleTurretInput;
// A force contribution in world coordinates. Call the original root angular /
// positional addAccelerationAtAbsolutePosition adapter with this point.
struct PassiveVehicleForce {
    V3 point={0,0,0},acceleration={0,0,0};
    bool apply=false,wake=false;
};
// PhysicsWing's calculateLift. Its nominal forward vector argument is unused
// by the retail PPC function; only the surface normal participates.
float originalWingLift(V3 relativeVelocity,V3 surfaceNormal,float liftScale);
struct PassiveVehicleWing {
    float wingLift=1,flapLift=.1f,pitchOffset=0;
    float authoredWingLift=1,authoredFlapLift=.1f;
    V3 positionOffset={0,0,0};
    bool regulated=false,automaticReset=false,rememberExcessInput=false;
    float regulateToLift=4.909999847412109f,wingToRegulatorRatio=1;
    RateVehicleAxis pitch{0,0,1,.1f,0,0,0};
    float regulatorInput=0,excessInput=0;
    M4 forceBasis=matrix_identity_float4x4;
    static PassiveVehicleWing load(const VehicleNode&);
    // Dispatch only during the ancestor Armor's real message20. Message19
    // restores the template lift; final destruction (21) does not change it.
    void critical(V3 ownPosition,V3 rootPosition,float rootBoundingRadius,V3 lastHitPlace);
    void restoreLift();
    // Wing::handleUpdate caches a blended wing/flap basis, then restores the
    // visible flap pose. Call once in object-update phase before physics.
    M4 inputUpdate(M4 parentWorld,M4 authoredRelative,float seconds,float playerInput=0);
    PassiveVehicleForce physics(M4 rootWorld,M4 parentWorld,M4 authoredRelative,
        V3 nodeRelativePosition,V3 rootLinearVelocity,V3 rootAngularVelocity,
        float gravity,float waterLevel,V3 wind,float airDensityZeroAtHeight=1000);
};
struct PassiveVehicleFloater {
    float hullHeight=1,maxLift=10,minLift=10,sinkingSpeedModifier=1;
    // FloatingBundle inherits player-input sampling, but its own normal
    // update consumes pitch as a depth control without rotating the object.
    RateVehicleAxis pitch{0,0,1,.1f,0,0,0};
    std::string pitchBinding="c_pinone";
    float sampledPitch=0;
    bool automaticReset=false;
    // Constructor initializes this to zero. The template setWaterHeight value
    // does not initialize the live field; normal update publishes -pitch.
    float waterHeightControl=0,sinkingOffset=0,sinkingStep=0;
    bool reaches(float own,float water) const{return own-hullHeight<water;} // its hull is in this water
    static PassiveVehicleFloater load(const VehicleNode&);
    void input(const VehicleTurretInput&,bool critical=false);
    void normalUpdate(float seconds,bool parented);
    // Call only on ancestor Armor's original critical message20, not each frame.
    void startSinking(V3 rootPosition,V3 ownPosition,float rootBoundingRadius);
    // Computes original parent wake / sleep gate and buoyancy + vertical drag.
    // The caller copies root sleepiness to the floater after any returned wake.
    PassiveVehicleForce physics(V3 ownPosition,float worldWaterLevel,int rootSleepiness,
        const std::function<std::optional<GeometryBounds>()>& parentGeometry,float parentDrag,float parentMass,float tangentVelocityY,float gravity=-14.729999542236328f);
};
struct PassivePropeller {
    bool waterPropeller=false;
    float noEffectAtSpeed=100,differential=10;
    unsigned gears=1;
    static PassivePropeller load(const VehicleNode&);
    // Stopped engine (running=false, RPM=0, first gear) physics branch. Wind is
    // deliberately absent: the original reads ROOT LINEAR velocity here.
    PassiveVehicleForce physics(M4 engineWorld,V3 rootLinearVelocity,float worldWaterLevel,
        float airDensityZeroAtHeight=1000) const;
};
}
